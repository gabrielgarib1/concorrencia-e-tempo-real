// Seleção do experimento (E1 = Giulia, E2 = Felipe, E3 = Gabriel)
#pragma once

#include <Arduino.h>
#include "comum.h"
#include "controle.h"

// =====================================================================
//   Troque os números abaixo, compile e rode o simulador.
//
//   EXPERIMENTO
//   0 = sistema normal, sem experimento
//   1 = E1, latência da emergência             (cenário em CENARIO_E1)
//   2 = E2, inversão de prioridade             (cenário em CENARIO_E2)
//   3 = E3, sobrecarga e comparação de políticas (cenário em CENARIO_E3)
// =====================================================================
#define EXPERIMENTO 0

// E1: 1 = sem carga, emergência com prioridade 5 (referência)
//     2 = com carga, emergência com prioridade 5 (política correta)
//     3 = com carga, emergência com prioridade 1 (contraexemplo)
#define CENARIO_E1 1

// E2: 1 = trava com semáforo binário (inversão sem limite)
//     2 = trava com mutex (herança de prioridade limita o bloqueio)
#define CENARIO_E2 1

// E3: 1 = Rate Monotonic, sem carga extra (referência e teste de escalonabilidade)
//     2 = Rate Monotonic, carga na T_ctrl aumentando até U > 1
//     3 = Rate Monotonic, T_log com +150 ms de busy-wait (U bem abaixo de 1)
//     4 = mesma carga do cenário 3 com as prioridades invertidas (contra o RM)
#define CENARIO_E3 1

// Parâmetros que o experimento escolhido muda na inicialização das partes
constexpr UBaseType_t PRIORIDADE_EMERGENCIA_EXPERIMENTO =
    (EXPERIMENTO == 1 && CENARIO_E1 == 3) ? 1 : PRIORIDADE_EMERGENCIA;
constexpr TipoTrava TRAVA_EXPERIMENTO =
    (EXPERIMENTO == 2 && CENARIO_E2 == 1) ? TipoTrava::SemaforoBinario : TipoTrava::Mutex;

// Cria as tarefas extras de cada experimento. Chamar no fim do setup().
void iniciarExperimentoE1();
void iniciarExperimentoE2();
void iniciarExperimentoE3();
