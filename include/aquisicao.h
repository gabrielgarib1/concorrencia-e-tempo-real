// Parte A (Giulia): aquisição de sensores, ISR do botão e tarefa de emergência
#pragma once

#include <Arduino.h>
#include "comum.h"

// Fila T_aquis -> T_ctrl com AmostraSensores (criada em iniciarAquisicaoEmergencia)
extern QueueHandle_t filaAmostras;

// Vira true quando o botão de emergência é pressionado.
// A T_ctrl deve conferir esta flag e NÃO religar carga/bateria enquanto ela for true.
extern volatile bool emergenciaAtiva;

// Amostras descartadas porque a fila estava cheia (deveria ficar em 0)
extern volatile uint32_t amostrasPerdidas;

// EXPERIMENTO E1 (opcional): se apontar para uma função, a T_emerg a chama a cada
// acionamento com o instante da interrupção e a latência medida. nullptr = desligado.
extern void (*ganchoExperimentoE1)(int64_t instanteInterrupcaoUs, int64_t latenciaUs);

// Configura pinos e ADC, cria fila e semáforo, cria T_aquis e T_emerg
// e habilita a interrupção do botão. Chamar uma vez no setup().
// prioridadeEmergencia só deve ser alterada no experimento E1 (cenário 3).
void iniciarAquisicaoEmergencia(UBaseType_t prioridadeEmergencia = PRIORIDADE_EMERGENCIA);
