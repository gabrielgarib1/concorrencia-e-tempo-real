// Parte C (Gabriel): display LCD (T_disp) e telemetria serial (T_log)
#include "monitoramento.h"
#include <LiquidCrystal_I2C.h>
#include "aquisicao.h"
#include "controle.h"
#include "medicao.h"

// ---------------------------------------------------------------------
// Objetos compartilhados (declarados em monitoramento.h)
// ---------------------------------------------------------------------
volatile bool relatorioEscalonabilidade = true;

namespace {

constexpr uint8_t ENDERECO_LCD = 0x27;
constexpr uint32_t PILHA_TAREFA = 4096;
constexpr uint32_t RELATORIO_TEMPOS_A_CADA = 5;  // execuções da T_log (5 s)

LiquidCrystal_I2C lcd(ENDERECO_LCD, 16, 2);  // só a T_disp usa depois do init

const char *nomeCurto(ModoOperacao m) {  // 6 caracteres, para o LCD
  switch (m) {
    case ModoOperacao::Espera: return "ESPERA";
    case ModoOperacao::Carregando: return "CARREG";
    case ModoOperacao::Descarregando: return "DESCAR";
    case ModoOperacao::ProtecaoTermica: return "TERMIC";
    case ModoOperacao::Emergencia: return "EMERG!";
  }
  return "?";
}

const char *nomeCompleto(ModoOperacao m) {
  switch (m) {
    case ModoOperacao::Espera: return "ESPERA";
    case ModoOperacao::Carregando: return "CARREGANDO";
    case ModoOperacao::Descarregando: return "DESCARREGANDO";
    case ModoOperacao::ProtecaoTermica: return "PROTECAO_TERMICA";
    case ModoOperacao::Emergencia: return "EMERGENCIA";
  }
  return "?";
}

// Escreve uma linha inteira (16 colunas, completa com espaços). Mais rápido
// e sem piscar, ao contrário de lcd.clear() a cada atualização.
void escreverLinha(uint8_t linha, const char *texto) {
  char buf[17];
  snprintf(buf, sizeof(buf), "%-16s", texto);
  lcd.setCursor(0, linha);
  lcd.print(buf);
}

// ---------------------------------------------------------------------
// T_disp: periódica (período e prioridade vêm do comum.h)
//   linha 0: modo, SoC e temperatura   ex.: "CARREG  54%  31C"
//   linha 1: potências em kW           ex.: "G1.5 D0.8 B+0.7"
// ---------------------------------------------------------------------
void tarefaDisplay(void *) {
  const TarefaPeriodica &cfg = TAREFAS_PERIODICAS[static_cast<size_t>(Tarefa::Display)];
  const TickType_t periodo = pdMS_TO_TICKS(cfg.periodoMs);
  TickType_t ultimoDespertar = xTaskGetTickCount();

  for (;;) {
    vTaskDelayUntil(&ultimoDespertar, periodo);  // período fixo, sem deriva
    const int64_t liberacaoUs = instanteLiberacaoUs(ultimoDespertar);
    const int64_t inicioUs = esp_timer_get_time();

    const EstadoSistema e = lerEstado();  // cópia; a trava é solta antes do I2C

    char linha[24];
    if (e.temperaturaValida) {
      snprintf(linha, sizeof(linha), "%s %3d%% %3dC", nomeCurto(e.modo),
               static_cast<int>(lroundf(e.socPct)), static_cast<int>(lroundf(e.temperaturaC)));
    } else {
      snprintf(linha, sizeof(linha), "%s %3d%% ---C", nomeCurto(e.modo),
               static_cast<int>(lroundf(e.socPct)));
    }
    escreverLinha(0, linha);

    if (e.modo == ModoOperacao::Emergencia) {
      escreverLinha(1, "PARADA EMERG.");
    } else {
      snprintf(linha, sizeof(linha), "G%.1f D%.1f B%+.1f", e.geracaoW / 1000.0f,
               e.demandaW / 1000.0f, e.potenciaBateriaW / 1000.0f);
      escreverLinha(1, linha);
    }

    executarCargaExtra(Tarefa::Display);
    registrarTempo(Tarefa::Display, liberacaoUs, inicioUs, esp_timer_get_time());
  }
}

// ---------------------------------------------------------------------
// T_log: periódica, prioridade mínima
//   a cada 1 s: telemetria do estado
//   a cada 5 s: tabela de tempos por tarefa e teste de escalonabilidade
// ---------------------------------------------------------------------
void imprimirTempos(uint32_t perdidosAntes[NUM_TAREFAS_PERIODICAS]) {
  Serial.printf("[TEMPOS] tarefa       n   C max us   R max us  jitter us  perdidos (ult. %lu s / total)\r\n",
                (unsigned long)RELATORIO_TEMPOS_A_CADA);
  for (size_t i = 0; i < NUM_TAREFAS_PERIODICAS; i++) {
    const EstatisticasTarefa s = lerEstatisticas(static_cast<Tarefa>(i));
    const int64_t jitter = s.execucoes > 0 ? s.atrasoMaxUs - s.atrasoMinUs : 0;
    Serial.printf("         %-8s %6lu %10lld %10lld %10lld  %lu / %lu\r\n", TAREFAS_PERIODICAS[i].nome,
                  (unsigned long)s.execucoes, (long long)s.execucaoMaxUs, (long long)s.respostaMaxUs,
                  (long long)jitter, (unsigned long)(s.deadlinesPerdidos - perdidosAntes[i]),
                  (unsigned long)s.deadlinesPerdidos);
    perdidosAntes[i] = s.deadlinesPerdidos;
  }
}

void tarefaLog(void *) {
  const TarefaPeriodica &cfg = TAREFAS_PERIODICAS[static_cast<size_t>(Tarefa::Log)];
  const TickType_t periodo = pdMS_TO_TICKS(cfg.periodoMs);
  TickType_t ultimoDespertar = xTaskGetTickCount();
  uint32_t execucao = 0;
  uint32_t perdidosAntes[NUM_TAREFAS_PERIODICAS] = {};

  for (;;) {
    vTaskDelayUntil(&ultimoDespertar, periodo);  // período fixo, sem deriva
    const int64_t liberacaoUs = instanteLiberacaoUs(ultimoDespertar);
    const int64_t inicioUs = esp_timer_get_time();

    const EstadoSistema e = lerEstado();  // cópia; nada de Serial com a trava presa
    Serial.printf("[LOG] %7.1f s | %-16s | SoC %5.1f%% | FV %5.0f W | demanda %5.0f W | "
                  "bateria %+6.0f W | %5.1f C%s | carga %s | alarme %s | amostras perdidas %lu\r\n",
                  inicioUs / 1e6, nomeCompleto(e.modo), e.socPct, e.geracaoW, e.demandaW,
                  e.potenciaBateriaW, e.temperaturaC, e.temperaturaValida ? "" : " (invalida)",
                  e.cargaLigada ? "ON" : "OFF", e.alarme ? "ON" : "OFF",
                  (unsigned long)amostrasPerdidas);

    if (++execucao % RELATORIO_TEMPOS_A_CADA == 0) {
      imprimirTempos(perdidosAntes);
      if (relatorioEscalonabilidade) {
        imprimirEscalonabilidade();
      }
    }

    executarCargaExtra(Tarefa::Log);
    registrarTempo(Tarefa::Log, liberacaoUs, inicioUs, esp_timer_get_time());
  }
}

}  // namespace

// ---------------------------------------------------------------------
void iniciarMonitoramento() {
  lcd.init();  // já chama Wire.begin() nos pinos padrão (21 e 22, os do comum.h)
  lcd.backlight();
  escreverLinha(0, "Microrrede FV");
  escreverLinha(1, "Iniciando...");

  const TarefaPeriodica &disp = TAREFAS_PERIODICAS[static_cast<size_t>(Tarefa::Display)];
  const TarefaPeriodica &log = TAREFAS_PERIODICAS[static_cast<size_t>(Tarefa::Log)];
  xTaskCreatePinnedToCore(tarefaDisplay, disp.nome, PILHA_TAREFA, nullptr,
                          disp.prioridade, nullptr, NUCLEO_TAREFAS);
  xTaskCreatePinnedToCore(tarefaLog, log.nome, PILHA_TAREFA, nullptr,
                          log.prioridade, nullptr, NUCLEO_TAREFAS);
}
