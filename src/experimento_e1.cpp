// EXPERIMENTO E1 (Giulia): latência ISR -> tarefa de emergência
// Cenário escolhido em experimentos.h. Com carga, uma tarefa de prioridade 3
// ocupa 70% da CPU; no cenário 3 a emergência é rebaixada para prioridade 1.
#include "experimentos.h"
#include "aquisicao.h"

namespace {

// Tarefa de carga: a cada 100 ms ocupa a CPU por 70 ms (70% de utilização).
// Prioridade 3: abaixo da emergência (5), acima da emergência rebaixada (1).
constexpr UBaseType_t PRIO_CARGA = 3;
constexpr uint32_t CARGA_PERIODO_MS = 100;
constexpr int64_t CARGA_OCUPADA_US = 70000;

// Janela em que a carga está (ou esteve por último) ocupando a CPU
volatile int64_t inicioCargaUs = 0;
volatile int64_t fimCargaUs = 0;

void tarefaCarga(void *) {
  TickType_t ultimoDespertar = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&ultimoDespertar, pdMS_TO_TICKS(CARGA_PERIODO_MS));
    const int64_t inicio = esp_timer_get_time();
    const int64_t fim = inicio + CARGA_OCUPADA_US;
    inicioCargaUs = inicio;
    fimCargaUs = fim;
    while (esp_timer_get_time() < fim) {
      // busy-wait: simula um processamento pesado
    }
  }
}

// Chamado pela T_emerg a cada acionamento: diz se a carga estava ocupando
// a CPU no instante do aperto e quanto faltava para ela terminar.
void analisarAcionamentoE1(int64_t instanteInterrupcaoUs, int64_t latenciaUs) {
  const int64_t inicio = inicioCargaUs;
  const int64_t fim = fimCargaUs;
  if (instanteInterrupcaoUs >= inicio && instanteInterrupcaoUs < fim) {
    Serial.printf("   -> carga OCUPADA no aperto | %lld us depois do inicio da carga | "
                  "faltavam %lld us para ela terminar | latencia %lld us\r\n",
                  (long long)(instanteInterrupcaoUs - inicio),
                  (long long)(fim - instanteInterrupcaoUs), (long long)latenciaUs);
  } else {
    Serial.printf("   -> carga LIVRE no aperto | %lld us depois do fim da ultima carga | "
                  "latencia %lld us\r\n",
                  (long long)(instanteInterrupcaoUs - fim), (long long)latenciaUs);
  }
}

}  // namespace

void iniciarExperimentoE1() {
  const bool comCarga = (CENARIO_E1 != 1);
  if (comCarga) {
    ganchoExperimentoE1 = analisarAcionamentoE1;
    xTaskCreatePinnedToCore(tarefaCarga, "T_carga", 4096, nullptr,
                            PRIO_CARGA, nullptr, NUCLEO_TAREFAS);
  }

  Serial.printf("=== Experimento E1 | cenario %d | carga: %s | prioridade da emergencia: %u ===\r\n",
                CENARIO_E1, comCarga ? "SIM (70%)" : "nao", (unsigned)PRIORIDADE_EMERGENCIA_EXPERIMENTO);
}
