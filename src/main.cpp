// main.cpp de TESTE da Parte A (branch parte-a) + EXPERIMENTO E1.
// Na integração, o main.cpp final chama iniciarAquisicaoEmergencia()
// e as funções de inicialização das partes do Felipe e do Gabriel.
#include <Arduino.h>
#include "comum.h"
#include "aquisicao.h"

// =====================================================================
// EXPERIMENTO E1 — latência ISR -> tarefa de emergência
//
//   Troque o número abaixo, compile (✓) e rode o simulador:
//   1 = sem carga, emergência com prioridade 5 (referência)
//   2 = com carga, emergência com prioridade 5 (política correta)
//   3 = com carga, emergência com prioridade 1 (contraexemplo)
// =====================================================================
#define CENARIO_E1 1


constexpr bool COM_CARGA = (CENARIO_E1 != 1);
constexpr UBaseType_t PRIO_EMERG_TESTE = (CENARIO_E1 == 3) ? 1 : PRIORIDADE_EMERGENCIA;

// Tarefa de carga: a cada 100 ms ocupa a CPU por 70 ms (70% de utilização).
// Prioridade 3: abaixo da emergência (5), acima da emergência rebaixada (1).
constexpr UBaseType_t PRIO_CARGA = 3;
constexpr uint32_t CARGA_PERIODO_MS = 100;
constexpr int64_t CARGA_OCUPADA_US = 70000;

static void tarefaCarga(void *) {
  TickType_t ultimoDespertar = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&ultimoDespertar, pdMS_TO_TICKS(CARGA_PERIODO_MS));
    const int64_t fim = esp_timer_get_time() + CARGA_OCUPADA_US;
    while (esp_timer_get_time() < fim) {
      // busy-wait: simula um processamento pesado
    }
  }
}

// PROVISÓRIO: consumidor da fila no lugar da T_ctrl do Felipe.
// Imprime só a cada 2 s para as linhas [EMERG] ficarem fáceis de ler.
static void tarefaCtrlProvisoria(void *) {
  AmostraSensores a;
  for (;;) {
    if (xQueueReceive(filaAmostras, &a, portMAX_DELAY) == pdTRUE && a.seq % 40 == 0) {
      Serial.printf("#%lu | Geracao: %6.0f W | Demanda: %6.0f W | Bateria: %5.1f C | "
                    "perdidas: %lu | emergencia: %s\r\n",
                    (unsigned long)a.seq, a.geracaoW, a.demandaW, a.temperaturaC,
                    (unsigned long)amostrasPerdidas, emergenciaAtiva ? "SIM" : "nao");
    }
  }
}

void setup() {
  Serial.begin(115200);
  iniciarAquisicaoEmergencia(PRIO_EMERG_TESTE);

  const TarefaPeriodica &cfg = TAREFAS_PERIODICAS[static_cast<size_t>(Tarefa::Controle)];
  xTaskCreatePinnedToCore(tarefaCtrlProvisoria, cfg.nome, 4096, nullptr,
                          cfg.prioridade, nullptr, NUCLEO_TAREFAS);

  if (COM_CARGA) {
    xTaskCreatePinnedToCore(tarefaCarga, "T_carga", 4096, nullptr,
                            PRIO_CARGA, nullptr, NUCLEO_TAREFAS);
  }

  Serial.printf("=== Experimento E1 | cenario %d | carga: %s | prioridade da emergencia: %u ===\r\n",
                CENARIO_E1, COM_CARGA ? "SIM (70%)" : "nao", (unsigned)PRIO_EMERG_TESTE);
}

void loop() {
  vTaskDelete(nullptr);  // tudo roda nas tarefas do FreeRTOS
}
