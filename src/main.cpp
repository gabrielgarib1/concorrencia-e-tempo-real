// main.cpp de TESTE da Parte A (branch parte-a).
// Na integração, o main.cpp final chama iniciarAquisicaoEmergencia()
// e as funções de inicialização das partes do Felipe e do Gabriel.
#include <Arduino.h>
#include "comum.h"
#include "aquisicao.h"

// PROVISÓRIO: consumidor da fila no lugar da T_ctrl do Felipe
static void tarefaCtrlProvisoria(void *) {
  AmostraSensores a;
  for (;;) {
    if (xQueueReceive(filaAmostras, &a, portMAX_DELAY) == pdTRUE && a.seq % 10 == 0) {
      // DIAGNÓSTICO: valores crus do ADC e estado do pino do botão
      Serial.printf("#%lu | Geracao: %6.0f W (raw %4d) | Demanda: %6.0f W (raw %4d) | "
                    "Bateria: %5.1f C | botao: %d | perdidas: %lu | emergencia: %s\r\n",
                    (unsigned long)a.seq, a.geracaoW, analogRead(Pinos::geracao),
                    a.demandaW, analogRead(Pinos::demanda), a.temperaturaC,
                    digitalRead(Pinos::botao), (unsigned long)amostrasPerdidas,
                    emergenciaAtiva ? "SIM" : "nao");
    }
  }
}

void setup() {
  Serial.begin(115200);
  iniciarAquisicaoEmergencia();

  const TarefaPeriodica &cfg = TAREFAS_PERIODICAS[static_cast<size_t>(Tarefa::Controle)];
  xTaskCreatePinnedToCore(tarefaCtrlProvisoria, cfg.nome, 4096, nullptr,
                          cfg.prioridade, nullptr, NUCLEO_TAREFAS);

  Serial.println("Teste da Parte A: aquisicao + emergencia");
}

void loop() {
  vTaskDelete(nullptr);  // tudo roda nas tarefas do FreeRTOS
}