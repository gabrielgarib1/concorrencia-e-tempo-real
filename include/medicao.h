// Parte C (Gabriel): biblioteca de medição de tempo
// (timestamps, tempo de resposta, jitter, deadlines perdidos e escalonabilidade)
#pragma once

#include <Arduino.h>
#include "comum.h"

// Estatísticas acumuladas de uma tarefa periódica desde o início.
// Todos os tempos em us. registrarTempo() (declarada no comum.h) atualiza.
struct EstatisticasTarefa {
  uint32_t execucoes;
  int64_t execucaoMaxUs;   // C medido = fim - início (inclui preempções)
  int64_t respostaMaxUs;   // R medido = fim - liberação
  int64_t atrasoMinUs;     // atraso de início = início - liberação
  int64_t atrasoMaxUs;     // jitter = atrasoMax - atrasoMin
  uint32_t deadlinesPerdidos;  // fim > liberação + período (deadline = período)
};

// EXPERIMENTO E3: tempo extra de CPU (busy-wait) que cada tarefa gasta por
// execução. 0 = sem sobrecarga. Pode ser alterado a qualquer momento.
extern volatile int64_t cargaExtraUs[NUM_TAREFAS_PERIODICAS];

// Converte o tick de liberação (o ultimoDespertar logo depois do
// vTaskDelayUntil) para o relógio do esp_timer_get_time(). Chamar logo depois
// do vTaskDelayUntil: a primeira chamada calibra os dois relógios.
int64_t instanteLiberacaoUs(TickType_t ultimoDespertar);

// Gasta cargaExtraUs[tarefa] de CPU. Cada tarefa periódica chama no fim da
// execução, antes de medir o instante de fim.
void executarCargaExtra(Tarefa tarefa);

// Busy-wait que conta só o tempo em que a tarefa estava de fato rodando:
// um salto grande no relógio significa que ela foi preemptada e não conta.
void ocuparCpuUs(int64_t duracaoUs);

// Cópia consistente das estatísticas de uma tarefa.
EstatisticasTarefa lerEstatisticas(Tarefa tarefa);

// Teste de escalonabilidade com os C máximos medidos até agora, assumindo
// prioridades Rate Monotonic (as do comum.h). Imprime no Serial:
// U = Σ C/T, limite de Liu & Layland e tempo de resposta teórico (RTA).
void imprimirEscalonabilidade();
