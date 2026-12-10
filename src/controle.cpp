// Parte B (Felipe): tarefa de controle e estado compartilhado protegido por mutex
#include "controle.h"
#include "aquisicao.h"

// ---------------------------------------------------------------------
// Objetos compartilhados (declarados em controle.h)
// ---------------------------------------------------------------------
void (*ganchoExperimentoE2)(int64_t, int64_t) = nullptr;

namespace {

// Bateria em escala reduzida para a demonstração: com 1500 W ela vai de
// 0 a 100% em 2 minutos, dá para ver o SoC mudando no vídeo.
constexpr float CAPACIDADE_WH = 50.0f;
constexpr float SOC_INICIAL_PCT = 50.0f;
constexpr float EFICIENCIA = 0.95f;          // perdas na carga e na descarga
constexpr float P_CARGA_MAX_W = 1500.0f;
constexpr float P_DESCARGA_MAX_W = 1500.0f;
constexpr float ZONA_MORTA_W = 20.0f;        // evita LEDs piscando com saldo ~0

// Histereses: corta em um valor e só libera em outro, para não oscilar
constexpr float SOC_MAX_PCT = 95.0f;         // para de carregar
constexpr float SOC_CORTE_PCT = 20.0f;       // proíbe descarga
constexpr float SOC_RELIGA_PCT = 30.0f;      // volta a permitir descarga
constexpr float TEMP_CORTE_C = 45.0f;        // entra em proteção térmica
constexpr float TEMP_RELIGA_C = 40.0f;       // sai da proteção térmica

constexpr uint32_t PILHA_TAREFA = 4096;

EstadoSistema estadoInicial() {
  EstadoSistema e{};
  e.socPct = SOC_INICIAL_PCT;
  e.modo = ModoOperacao::Espera;
  return e;
}

SemaphoreHandle_t travaEstado = nullptr;
EstadoSistema estado = estadoInicial();  // só acessar com a trava

// ---------------------------------------------------------------------
// Lógica de despacho: função pura, recebe a amostra, o estado anterior e a
// flag de emergência e devolve o novo estado. Não lê globais nem mexe em
// pinos ou objetos do FreeRTOS.
// ---------------------------------------------------------------------
struct Histereses {
  bool corteSoc = false;
  bool protecaoTermica = false;
};

EstadoSistema despachar(const AmostraSensores &a, const EstadoSistema &anterior,
                        bool emergencia, Histereses &h, float dtS) {
  EstadoSistema novo = anterior;
  novo.ultimaSeq = a.seq;
  novo.geracaoW = a.geracaoW;
  novo.demandaW = a.demandaW;
  novo.temperaturaC = a.temperaturaC;
  novo.temperaturaValida = a.temperaturaValida;

  // Emergência: travado até o reset, só mantém tudo desligado
  if (emergencia) {
    novo.modo = ModoOperacao::Emergencia;
    novo.cargaLigada = false;
    novo.potenciaBateriaW = 0;
    novo.alarme = true;
    return novo;
  }

  // Proteção térmica com histerese. Sensor inválido conta como superaquecido.
  if (!a.temperaturaValida || a.temperaturaC >= TEMP_CORTE_C) {
    h.protecaoTermica = true;
  } else if (a.temperaturaC <= TEMP_RELIGA_C) {
    h.protecaoTermica = false;
  }

  // Corte por SoC com histerese
  if (anterior.socPct <= SOC_CORTE_PCT) {
    h.corteSoc = true;
  } else if (anterior.socPct >= SOC_RELIGA_PCT) {
    h.corteSoc = false;
  }

  const bool podeDescarregar = !h.protecaoTermica && !h.corteSoc;
  const bool podeCarregar = !h.protecaoTermica && anterior.socPct < SOC_MAX_PCT;

  // A carga fica ligada se o painel dá conta sozinho ou se a bateria cobre o déficit
  const float deficit = a.demandaW - a.geracaoW;
  novo.cargaLigada = deficit <= 0 || (podeDescarregar && deficit <= P_DESCARGA_MAX_W);

  // Saldo positivo carrega a bateria, negativo descarrega
  const float saldo = a.geracaoW - (novo.cargaLigada ? a.demandaW : 0.0f);
  if (saldo > ZONA_MORTA_W && podeCarregar) {
    novo.potenciaBateriaW = min(saldo, P_CARGA_MAX_W);
    novo.modo = ModoOperacao::Carregando;
  } else if (saldo < -ZONA_MORTA_W && podeDescarregar) {
    novo.potenciaBateriaW = max(saldo, -P_DESCARGA_MAX_W);
    novo.modo = ModoOperacao::Descarregando;
  } else {
    novo.potenciaBateriaW = 0;
    novo.modo = ModoOperacao::Espera;
  }
  if (h.protecaoTermica) {
    novo.modo = ModoOperacao::ProtecaoTermica;
  }
  novo.alarme = h.protecaoTermica;

  // Estimativa de SoC por integração da potência (contagem de energia)
  const float energiaWh = novo.potenciaBateriaW * dtS / 3600.0f;
  const float energiaArmazenadaWh = energiaWh > 0 ? energiaWh * EFICIENCIA : energiaWh / EFICIENCIA;
  novo.socPct = constrain(anterior.socPct + 100.0f * energiaArmazenadaWh / CAPACIDADE_WH, 0.0f, 100.0f);
  return novo;
}

// ---------------------------------------------------------------------
// Aciona os LEDs/relés. Com o escalonador suspenso a T_emerg não consegue
// entrar entre a conferência da flag e os digitalWrite, então a T_ctrl
// nunca religa nada depois que a emergência já desligou.
// ---------------------------------------------------------------------
void aplicarSaidas(const EstadoSistema &e) {
  vTaskSuspendAll();
  if (!emergenciaAtiva) {
    digitalWrite(Pinos::carregando, e.modo == ModoOperacao::Carregando);
    digitalWrite(Pinos::descarregando, e.modo == ModoOperacao::Descarregando);
    digitalWrite(Pinos::cargaLigada, e.cargaLigada);
    digitalWrite(Pinos::alarme, e.alarme);
  }
  xTaskResumeAll();
}

// ---------------------------------------------------------------------
// T_ctrl: periódica (período e prioridade vêm do comum.h)
// ---------------------------------------------------------------------
void tarefaControle(void *) {
  const TarefaPeriodica &cfg = TAREFAS_PERIODICAS[static_cast<size_t>(Tarefa::Controle)];
  const TickType_t periodo = pdMS_TO_TICKS(cfg.periodoMs);
  const int64_t periodoUs = static_cast<int64_t>(cfg.periodoMs) * 1000;
  TickType_t ultimoDespertar = xTaskGetTickCount();

  // Instante de liberação esperado no relógio do esp_timer
  int64_t liberacaoUs = esp_timer_get_time();
  int64_t ultimaExecucaoUs = liberacaoUs;

  EstadoSistema local = lerEstado();
  Histereses h;
  AmostraSensores amostra{};
  bool temAmostra = false;

  for (;;) {
    vTaskDelayUntil(&ultimoDespertar, periodo);  // período fixo, sem deriva
    liberacaoUs += periodoUs;
    const int64_t inicioUs = esp_timer_get_time();

    // Esvazia a fila e fica com a amostra mais recente (chegam ~2 por período)
    while (xQueueReceive(filaAmostras, &amostra, 0) == pdTRUE) {
      temAmostra = true;
    }

    const float dtS = (inicioUs - ultimaExecucaoUs) / 1e6f;
    ultimaExecucaoUs = inicioUs;
    if (temAmostra) {
      local = despachar(amostra, local, emergenciaAtiva, h, dtS);
    }

    // Seção crítica curta: só a cópia da estrutura
    const int64_t pedidoTravaUs = esp_timer_get_time();
    xSemaphoreTake(travaEstado, portMAX_DELAY);
    const int64_t esperaTravaUs = esp_timer_get_time() - pedidoTravaUs;
    estado = local;
    xSemaphoreGive(travaEstado);

    aplicarSaidas(local);

    const int64_t fimUs = esp_timer_get_time();
    if (ganchoExperimentoE2 != nullptr) {
      ganchoExperimentoE2(esperaTravaUs, fimUs - liberacaoUs);
    }

    // TODO: quando o Gabriel implementar registrarTempo(), chamar aqui:
    // registrarTempo(Tarefa::Controle, liberacaoUs, inicioUs, fimUs);
  }
}

}  // namespace

// ---------------------------------------------------------------------
void iniciarControle(TipoTrava trava) {
  pinMode(Pinos::carregando, OUTPUT);
  pinMode(Pinos::descarregando, OUTPUT);
  pinMode(Pinos::cargaLigada, OUTPUT);
  pinMode(Pinos::alarme, OUTPUT);

  if (trava == TipoTrava::Mutex) {
    travaEstado = xSemaphoreCreateMutex();
  } else {
    travaEstado = xSemaphoreCreateBinary();
    xSemaphoreGive(travaEstado);  // semáforo binário nasce vazio
  }

  estado = estadoInicial();

  const TarefaPeriodica &cfg = TAREFAS_PERIODICAS[static_cast<size_t>(Tarefa::Controle)];
  xTaskCreatePinnedToCore(tarefaControle, cfg.nome, PILHA_TAREFA, nullptr,
                          cfg.prioridade, nullptr, NUCLEO_TAREFAS);
}

// Antes de iniciarControle() a trava ainda não existe; ninguém escreve no
// estado nesse intervalo, então devolve o estado inicial sem travar.
EstadoSistema lerEstado() {
  if (travaEstado == nullptr) {
    return estado;
  }
  xSemaphoreTake(travaEstado, portMAX_DELAY);
  const EstadoSistema copia = estado;
  xSemaphoreGive(travaEstado);
  return copia;
}

const EstadoSistema &travarEstado() {
  xSemaphoreTake(travaEstado, portMAX_DELAY);
  return estado;
}

void liberarEstado() {
  xSemaphoreGive(travaEstado);
}
