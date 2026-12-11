// Parte C (Gabriel): display LCD (T_disp) e telemetria serial (T_log)
#pragma once

#include <Arduino.h>
#include "comum.h"

// Se false, a T_log não imprime o teste de escalonabilidade. O teste assume
// prioridades Rate Monotonic; desligar quando o E3 inverte as prioridades.
extern volatile bool relatorioEscalonabilidade;

// Inicializa o LCD e cria a T_disp e a T_log.
// Chamar no setup() depois de iniciarControle().
void iniciarMonitoramento();
