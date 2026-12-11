// Controlador de microrrede FV + bateria com FreeRTOS (ESP32 no Wokwi)
//   Parte A (Giulia):  aquisição, ISR do botão e emergência
//   Parte B (Felipe):  controle e estado compartilhado
//   Parte C (Gabriel): display, log e medição de tempo
// O experimento (E1, E2, E3 ou nenhum) é escolhido em include/experimentos.h.
#include <Arduino.h>
#include "comum.h"
#include "aquisicao.h"
#include "controle.h"
#include "monitoramento.h"
#include "experimentos.h"

void setup() {
  Serial.begin(115200);
  iniciarAquisicaoEmergencia(PRIORIDADE_EMERGENCIA_EXPERIMENTO);
  iniciarControle(TRAVA_EXPERIMENTO);
  iniciarMonitoramento();

  switch (EXPERIMENTO) {
    case 1: iniciarExperimentoE1(); break;
    case 2: iniciarExperimentoE2(); break;
    case 3: iniciarExperimentoE3(); break;
    default: Serial.printf("=== Sistema normal (sem experimento) ===\r\n"); break;
  }
}

void loop() {
  vTaskDelete(nullptr);  // tudo roda nas tarefas do FreeRTOS
}
