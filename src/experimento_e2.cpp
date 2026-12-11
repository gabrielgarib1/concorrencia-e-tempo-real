// EXPERIMENTO E2 (Felipe): inversão de prioridade
//
//   T_ctrl  (prioridade 3, alta)  escreve o estado a cada 100 ms
//   T_media (prioridade 2, média) não usa o estado, só ocupa a CPU
//   T_baixa (prioridade 1, baixa) lê o estado devagar, segurando a trava
//
//   A T_baixa pega a trava e acorda a T_media, que a preempta. Quando a
//   T_ctrl precisa da trava, ela fica presa atrás da T_baixa, que por sua
//   vez está presa atrás da T_media. O tipo da trava (semáforo binário ou
//   mutex) é escolhido em experimentos.h.
#include "experimentos.h"
#include "medicao.h"

namespace {

constexpr UBaseType_t PRIO_BAIXA = 1;
constexpr UBaseType_t PRIO_MEDIA = 2;
constexpr uint32_t BAIXA_PERIODO_MS = 1000;
constexpr int64_t BAIXA_SECAO_CRITICA_US = 20000;  // 20 ms de CPU segurando a trava
constexpr int64_t MEDIA_OCUPADA_US = 300000;       // 300 ms de CPU (3 períodos da T_ctrl)
constexpr int64_t DEADLINE_CTRL_US = 100000;       // deadline = período da T_ctrl

TaskHandle_t tarefaMediaHandle = nullptr;

// Estatísticas da T_ctrl na janela atual (escritas pelo gancho, lidas pela T_baixa)
portMUX_TYPE muxEstatisticas = portMUX_INITIALIZER_UNLOCKED;
int64_t esperaMaxUs = 0;
int64_t respostaMaxUs = 0;
uint32_t deadlinesPerdidos = 0;
uint32_t execucoes = 0;

// Chamado pela T_ctrl a cada período
void registrarExecucaoE2(int64_t esperaTravaUs, int64_t respostaUs) {
  taskENTER_CRITICAL(&muxEstatisticas);
  if (esperaTravaUs > esperaMaxUs) esperaMaxUs = esperaTravaUs;
  if (respostaUs > respostaMaxUs) respostaMaxUs = respostaUs;
  if (respostaUs > DEADLINE_CTRL_US) deadlinesPerdidos++;
  execucoes++;
  taskEXIT_CRITICAL(&muxEstatisticas);
}

// Média prioridade: acorda quando a T_baixa pega a trava e ocupa a CPU
void tarefaMedia(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    ocuparCpuUs(MEDIA_OCUPADA_US);
  }
}

// Baixa prioridade: faz o papel de um leitor lento, que segura o estado
// enquanto "formata" um relatório. Imprime só depois de soltar a trava.
void tarefaBaixa(void *) {
  TickType_t ultimoDespertar = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&ultimoDespertar, pdMS_TO_TICKS(BAIXA_PERIODO_MS));

    travarEstado();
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
  }
}

}  // namespace

void iniciarExperimentoE2() {
  ganchoExperimentoE2 = registrarExecucaoE2;
  xTaskCreatePinnedToCore(tarefaMedia, "T_media", 4096, nullptr,
                          PRIO_MEDIA, &tarefaMediaHandle, NUCLEO_TAREFAS);
  xTaskCreatePinnedToCore(tarefaBaixa, "T_baixa", 4096, nullptr,
                          PRIO_BAIXA, nullptr, NUCLEO_TAREFAS);

  Serial.printf("=== Experimento E2 | cenario %d | trava: %s ===\r\n", CENARIO_E2,
                CENARIO_E2 == 1 ? "semaforo binario" : "mutex");
}
