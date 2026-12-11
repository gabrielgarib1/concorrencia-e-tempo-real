// Parte C (Gabriel): biblioteca de medição de tempo
#include "medicao.h"
#include <math.h>

// ---------------------------------------------------------------------
// Objetos compartilhados (declarados em medicao.h)
// ---------------------------------------------------------------------
volatile int64_t cargaExtraUs[NUM_TAREFAS_PERIODICAS] = {};

namespace {

// As tarefas escrevem as estatísticas e a T_log lê. A seção crítica é de
// poucas instruções, então um spinlock basta (sem bloquear a tarefa).
portMUX_TYPE muxEstatisticas = portMUX_INITIALIZER_UNLOCKED;
EstatisticasTarefa estatisticas[NUM_TAREFAS_PERIODICAS] = {};

// Origem para converter ticks do FreeRTOS em us do esp_timer
bool calibrado = false;
TickType_t origemTick = 0;
int64_t origemUs = 0;

}  // namespace

// ---------------------------------------------------------------------
int64_t instanteLiberacaoUs(TickType_t ultimoDespertar) {
  // A primeira tarefa que chega acabou de acordar do vTaskDelayUntil, ou seja,
  // estamos no começo do tick ultimoDespertar: os dois relógios ficam
  // alinhados com erro de poucos us, sem precisar de função de inicialização.
  taskENTER_CRITICAL(&muxEstatisticas);
  if (!calibrado) {
    origemTick = ultimoDespertar;
    origemUs = esp_timer_get_time();
    calibrado = true;
  }
  taskEXIT_CRITICAL(&muxEstatisticas);

  const TickType_t ticks = ultimoDespertar - origemTick;  // sem sinal: aguenta o overflow
  return origemUs + static_cast<int64_t>(ticks) * portTICK_PERIOD_MS * 1000;
}

void ocuparCpuUs(int64_t duracaoUs) {
  int64_t executado = 0;
  int64_t anterior = esp_timer_get_time();
  while (executado < duracaoUs) {
    const int64_t agora = esp_timer_get_time();
    if (agora - anterior < 50) {
      executado += agora - anterior;
    }
    anterior = agora;
  }
}

void executarCargaExtra(Tarefa tarefa) {
  const int64_t extra = cargaExtraUs[static_cast<size_t>(tarefa)];
  if (extra > 0) {
    ocuparCpuUs(extra);
  }
}

// Declarada no comum.h. Chamada por cada tarefa periódica no fim da execução.
void registrarTempo(Tarefa tarefa, int64_t liberacaoUs, int64_t inicioUs, int64_t fimUs) {
  const size_t i = static_cast<size_t>(tarefa);
  const int64_t deadlineUs = liberacaoUs + static_cast<int64_t>(TAREFAS_PERIODICAS[i].periodoMs) * 1000;
  const int64_t execucao = fimUs - inicioUs;
  const int64_t resposta = fimUs - liberacaoUs;
  const int64_t atraso = inicioUs - liberacaoUs;

  taskENTER_CRITICAL(&muxEstatisticas);
  EstatisticasTarefa &e = estatisticas[i];
  if (e.execucoes++ == 0) {
    e.atrasoMinUs = e.atrasoMaxUs = atraso;
  }
  if (execucao > e.execucaoMaxUs) e.execucaoMaxUs = execucao;
  if (resposta > e.respostaMaxUs) e.respostaMaxUs = resposta;
  if (atraso < e.atrasoMinUs) e.atrasoMinUs = atraso;
  if (atraso > e.atrasoMaxUs) e.atrasoMaxUs = atraso;
  if (fimUs > deadlineUs) e.deadlinesPerdidos++;
  taskEXIT_CRITICAL(&muxEstatisticas);
}

EstatisticasTarefa lerEstatisticas(Tarefa tarefa) {
  taskENTER_CRITICAL(&muxEstatisticas);
  const EstatisticasTarefa copia = estatisticas[static_cast<size_t>(tarefa)];
  taskEXIT_CRITICAL(&muxEstatisticas);
  return copia;
}

// ---------------------------------------------------------------------
// Teste de escalonabilidade (Rate Monotonic, deadline = período)
//   U = Σ Ci/Ti, comparado com o limite de Liu & Layland n(2^(1/n) - 1)
//   RTA: Ri = Ci + Σ_{j de maior prioridade} ceil(Ri/Tj)·Cj, iterado até
//   convergir; a tarefa é escalonável se Ri <= Ti.
// ---------------------------------------------------------------------
void imprimirEscalonabilidade() {
  int64_t c[NUM_TAREFAS_PERIODICAS];
  int64_t t[NUM_TAREFAS_PERIODICAS];
  float u = 0;
  for (size_t i = 0; i < NUM_TAREFAS_PERIODICAS; i++) {
    c[i] = lerEstatisticas(static_cast<Tarefa>(i)).execucaoMaxUs;
    t[i] = static_cast<int64_t>(TAREFAS_PERIODICAS[i].periodoMs) * 1000;
    u += static_cast<float>(c[i]) / t[i];
  }
  const float n = NUM_TAREFAS_PERIODICAS;
  const float limite = n * (powf(2.0f, 1.0f / n) - 1.0f);

  Serial.printf("[ESCALONABILIDADE] U = %.3f | limite Liu & Layland (n=%u) = %.3f -> %s\r\n",
                u, (unsigned)NUM_TAREFAS_PERIODICAS, limite,
                u <= limite ? "escalonavel (suficiente)"
                            : (u <= 1.0f ? "inconclusivo, ver RTA" : "U > 1, nao escalonavel"));

  for (size_t i = 0; i < NUM_TAREFAS_PERIODICAS; i++) {
    int64_t r = c[i];
    for (;;) {
      int64_t proximo = c[i];
      for (size_t j = 0; j < NUM_TAREFAS_PERIODICAS; j++) {
        if (TAREFAS_PERIODICAS[j].prioridade > TAREFAS_PERIODICAS[i].prioridade) {
          proximo += ((r + t[j] - 1) / t[j]) * c[j];  // ceil(r / Tj) * Cj
        }
      }
      if (proximo == r || proximo > t[i]) {
        r = proximo;
        break;
      }
      r = proximo;
    }
    const int64_t medido = lerEstatisticas(static_cast<Tarefa>(i)).respostaMaxUs;
    Serial.printf("   %-8s C %7lld us | R teorico %8lld us | R medido %8lld us | T %7lld us | %s\r\n",
                  TAREFAS_PERIODICAS[i].nome, (long long)c[i], (long long)r, (long long)medido,
                  (long long)t[i], r <= t[i] ? "ok" : "PERDE DEADLINE");
  }
}
