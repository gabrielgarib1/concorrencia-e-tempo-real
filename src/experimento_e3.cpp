// EXPERIMENTO E3 (Gabriel): sobrecarga e comparação de políticas
// Cenário escolhido em experimentos.h. Em qualquer cenário, aperte o botão:
// a linha [EMERG] mostra que a emergência continua respondendo.
#include "experimentos.h"
#include "medicao.h"
#include "monitoramento.h"

namespace {

// Cenário 2: a carga extra da T_ctrl sobe em degraus até a primeira perda
// de deadline (U > 1) e fica parada ali, para a T_log continuar imprimindo.
constexpr int64_t RAMPA_INICIAL_US = 50000;
constexpr int64_t RAMPA_PASSO_US = 5000;
constexpr int64_t RAMPA_MAXIMA_US = 95000;
constexpr uint32_t RAMPA_INTERVALO_MS = 3000;

// Cenários 3 e 4: mesma carga, só muda a política de prioridades
constexpr int64_t CARGA_LOG_US = 150000;

// Prioridades contra o RM: quanto MAIOR o período, maior a prioridade.
// A emergência continua acima de todas (5).
void inverterPrioridades() {
  vTaskPrioritySet(xTaskGetHandle("T_log"), 4);
  vTaskPrioritySet(xTaskGetHandle("T_disp"), 3);
  vTaskPrioritySet(xTaskGetHandle("T_ctrl"), 2);
  vTaskPrioritySet(xTaskGetHandle("T_aquis"), 1);
}

uint32_t perdidosMenorPrioridade() {
  return lerEstatisticas(Tarefa::Display).deadlinesPerdidos +
         lerEstatisticas(Tarefa::Log).deadlinesPerdidos;
}

// Roda no núcleo 0, fora do sistema medido: assim ela não sofre com a
// sobrecarga do núcleo 1 e não interfere nos tempos das tarefas.
void tarefaRampa(void *) {
  const uint32_t perdidosAntes = perdidosMenorPrioridade();
  int64_t carga = RAMPA_INICIAL_US;
  for (;;) {
    cargaExtraUs[static_cast<size_t>(Tarefa::Controle)] = carga;
    Serial.printf("[E3] T_ctrl com +%lld ms de busy-wait a cada 100 ms\r\n",
                  (long long)(carga / 1000));
    vTaskDelay(pdMS_TO_TICKS(RAMPA_INTERVALO_MS));

    if (perdidosMenorPrioridade() > perdidosAntes) {
      Serial.printf("[E3] T_disp/T_log perderam deadline com +%lld ms: rampa parada aqui\r\n",
                    (long long)(carga / 1000));
      vTaskDelete(nullptr);
    }
    if (carga + RAMPA_PASSO_US > RAMPA_MAXIMA_US) {
      Serial.printf("[E3] rampa chegou ao maximo (+%lld ms)\r\n", (long long)(carga / 1000));
      vTaskDelete(nullptr);
    }
    carga += RAMPA_PASSO_US;
  }
}

}  // namespace

void iniciarExperimentoE3() {
  if (CENARIO_E3 == 2) {
    xTaskCreatePinnedToCore(tarefaRampa, "T_rampa", 4096, nullptr, 1, nullptr, 0);
  }
  if (CENARIO_E3 == 3 || CENARIO_E3 == 4) {
    cargaExtraUs[static_cast<size_t>(Tarefa::Log)] = CARGA_LOG_US;
  }
  if (CENARIO_E3 == 4) {
    relatorioEscalonabilidade = false;  // o teste assume RM
    inverterPrioridades();
  }

  Serial.printf("=== Experimento E3 | cenario %d | prioridades: %s ===\r\n", CENARIO_E3,
                CENARIO_E3 == 4 ? "INVERTIDAS (contra o RM)" : "Rate Monotonic");
}
