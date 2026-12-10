// main.cpp de TESTE da Parte B (branch parte-b) + EXPERIMENTO E2.
// Usa a Parte A (aquisição + emergência) de verdade. Na integração, o main.cpp
// final chama iniciarAquisicaoEmergencia(), iniciarControle() e a inicialização
// da parte do Gabriel.
#include <Arduino.h>
#include "comum.h"
#include "aquisicao.h"
#include "controle.h"

// =====================================================================
// EXPERIMENTO E2 — inversão de prioridade
//
//   T_ctrl  (prioridade 3, alta)  escreve o estado a cada 100 ms
//   T_media (prioridade 2, média) não usa o estado, só ocupa a CPU
//   T_baixa (prioridade 1, baixa) lê o estado devagar, segurando a trava
//
//   A T_baixa pega a trava e acorda a T_media, que a preempta. Quando a
//   T_ctrl precisa da trava, ela fica presa atrás da T_baixa, que por sua
//   vez está presa atrás da T_media.
//
//   Troque o número abaixo, compile e rode o simulador:
//   1 = trava com semáforo binário (inversão sem limite)
//   2 = trava com mutex (herança de prioridade limita o bloqueio)
// =====================================================================
#define CENARIO_E2 2

constexpr TipoTrava TRAVA_TESTE = (CENARIO_E2 == 1) ? TipoTrava::SemaforoBinario : TipoTrava::Mutex;

constexpr UBaseType_t PRIO_BAIXA = 1;
constexpr UBaseType_t PRIO_MEDIA = 2;
constexpr uint32_t BAIXA_PERIODO_MS = 1000;
constexpr int64_t BAIXA_SECAO_CRITICA_US = 20000;  // 20 ms de CPU segurando a trava
constexpr int64_t MEDIA_OCUPADA_US = 300000;       // 300 ms de CPU (3 períodos da T_ctrl)
constexpr int64_t DEADLINE_CTRL_US = 100000;       // deadline = período da T_ctrl

static TaskHandle_t tarefaMediaHandle = nullptr;

// Busy-wait que conta só o tempo em que a tarefa realmente estava rodando:
// um salto grande no relógio significa que ela foi preemptada e não conta.
static void ocuparCpuUs(int64_t duracaoUs) {
  int64_t executado = 0;
  int64_t anterior = esp_timer_get_time();
  while (executado < duracaoUs) {
    const int64_t agora = esp_timer_get_time();
    if (agora - anterior < 50) {
      executado += agora - anterior;
    }
    anterior = agora;
  }
}

// Estatísticas da T_ctrl na janela atual (escritas pelo gancho, lidas pela T_baixa)
static portMUX_TYPE muxEstatisticas = portMUX_INITIALIZER_UNLOCKED;
static int64_t esperaMaxUs = 0;
static int64_t respostaMaxUs = 0;
static uint32_t deadlinesPerdidos = 0;
static uint32_t execucoes = 0;

// Chamado pela T_ctrl a cada período
static void registrarExecucaoE2(int64_t esperaTravaUs, int64_t respostaUs) {
  taskENTER_CRITICAL(&muxEstatisticas);
  if (esperaTravaUs > esperaMaxUs) esperaMaxUs = esperaTravaUs;
  if (respostaUs > respostaMaxUs) respostaMaxUs = respostaUs;
  if (respostaUs > DEADLINE_CTRL_US) deadlinesPerdidos++;
  execucoes++;
  taskEXIT_CRITICAL(&muxEstatisticas);
}

static const char *nomeModo(ModoOperacao m) {
  switch (m) {
    case ModoOperacao::Espera: return "ESPERA";
    case ModoOperacao::Carregando: return "CARREGANDO";
    case ModoOperacao::Descarregando: return "DESCARREGANDO";
    case ModoOperacao::ProtecaoTermica: return "PROT_TERMICA";
    case ModoOperacao::Emergencia: return "EMERGENCIA";
  }
  return "?";
}

// Média prioridade: acorda quando a T_baixa pega a trava e ocupa a CPU
static void tarefaMedia(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    ocuparCpuUs(MEDIA_OCUPADA_US);
  }
}

// Baixa prioridade: faz o papel de uma T_log lenta, que segura o estado
// enquanto "formata" o relatório. Imprime só depois de soltar a trava.
static void tarefaBaixa(void *) {
  TickType_t ultimoDespertar = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&ultimoDespertar, pdMS_TO_TICKS(BAIXA_PERIODO_MS));

    const EstadoSistema e = travarEstado();
    xTaskNotifyGive(tarefaMediaHandle);  // a média preempta a baixa aqui
    ocuparCpuUs(BAIXA_SECAO_CRITICA_US);
    liberarEstado();

    taskENTER_CRITICAL(&muxEstatisticas);
    const int64_t espera = esperaMaxUs, resposta = respostaMaxUs;
    const uint32_t perdidos = deadlinesPerdidos, n = execucoes;
    esperaMaxUs = respostaMaxUs = 0;
    deadlinesPerdidos = execucoes = 0;
    taskEXIT_CRITICAL(&muxEstatisticas);

    Serial.printf("[E2] T_ctrl em %lu execucoes | espera max na trava %6lld us | "
                  "resposta max %6lld us | deadlines perdidos %lu\r\n",
                  (unsigned long)n, (long long)espera, (long long)resposta,
                  (unsigned long)perdidos);
    Serial.printf("     %s | SoC %5.1f%% | FV %5.0f W | demanda %5.0f W | bateria %+6.0f W | "
                  "%4.1f C | carga %s\r\n",
                  nomeModo(e.modo), e.socPct, e.geracaoW, e.demandaW, e.potenciaBateriaW,
                  e.temperaturaC, e.cargaLigada ? "ON" : "OFF");
  }
}

void setup() {
  Serial.begin(115200);
  iniciarAquisicaoEmergencia();
  iniciarControle(TRAVA_TESTE);

  ganchoExperimentoE2 = registrarExecucaoE2;
  xTaskCreatePinnedToCore(tarefaMedia, "T_media", 4096, nullptr,
                          PRIO_MEDIA, &tarefaMediaHandle, NUCLEO_TAREFAS);
  xTaskCreatePinnedToCore(tarefaBaixa, "T_baixa", 4096, nullptr,
                          PRIO_BAIXA, nullptr, NUCLEO_TAREFAS);

  Serial.printf("=== Experimento E2 | cenario %d | trava: %s ===\r\n", CENARIO_E2,
                CENARIO_E2 == 1 ? "semaforo binario" : "mutex");
}

void loop() {
  vTaskDelete(nullptr);  // tudo roda nas tarefas do FreeRTOS
}
