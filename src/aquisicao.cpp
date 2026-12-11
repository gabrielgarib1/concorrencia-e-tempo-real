// Parte A (Giulia): aquisição de sensores, ISR do botão e tarefa de emergência
#include "aquisicao.h"
#include "medicao.h"
#include <math.h>

// ---------------------------------------------------------------------
// Objetos compartilhados (declarados em aquisicao.h)
// ---------------------------------------------------------------------
QueueHandle_t filaAmostras = nullptr;
volatile bool emergenciaAtiva = false;
volatile uint32_t amostrasPerdidas = 0;
void (*ganchoExperimentoE1)(int64_t, int64_t) = nullptr;

namespace {

constexpr float GERACAO_MAX_W = 3000.0f;  // escala do potenciômetro de geração FV
constexpr float DEMANDA_MAX_W = 2500.0f;  // escala do potenciômetro de demanda
constexpr float ALFA = 0.3f;              // filtro passa-baixas (média móvel exponencial)
constexpr UBaseType_t TAMANHO_FILA = 10;
constexpr uint32_t PILHA_TAREFA = 4096;

SemaphoreHandle_t semEmergencia = nullptr;
volatile int64_t tInterrupcaoUs = 0;      // instante da interrupção (experimento E1)

// ---------------------------------------------------------------------
// Leitura do NTC (fórmula da documentação do Wokwi, Beta = 3950,
// adaptada para o ADC de 12 bits do ESP32).
// Retorna false se a leitura estiver no limite do ADC (sensor aberto/curto).
// ---------------------------------------------------------------------
bool lerTemperatura(float &tempC) {
  int raw = analogRead(Pinos::ntc);
  if (raw <= 0 || raw >= 4095) {
    return false;
  }
  constexpr float BETA = 3950.0f;
  tempC = 1.0f / (logf(1.0f / (4095.0f / raw - 1.0f)) / BETA + 1.0f / 298.15f) - 273.15f;
  return true;
}

// ---------------------------------------------------------------------
// ISR do botão: só registra o instante e acorda a T_emerg
// (deferred interrupt processing). Nada de Serial ou delay aqui.
// ---------------------------------------------------------------------
void IRAM_ATTR isrBotaoEmergencia() {
  tInterrupcaoUs = esp_timer_get_time();
  BaseType_t acordouMaisPrioritaria = pdFALSE;
  xSemaphoreGiveFromISR(semEmergencia, &acordouMaisPrioritaria);
  if (acordouMaisPrioritaria == pdTRUE) {
    portYIELD_FROM_ISR();  // troca de contexto já na saída da ISR
  }
}

// ---------------------------------------------------------------------
// T_emerg: esporádica, prioridade máxima
// ---------------------------------------------------------------------
void tarefaEmergencia(void *) {
  uint32_t n = 0;
  int64_t latMin = INT64_MAX, latMax = 0, latSoma = 0;

  for (;;) {
    xSemaphoreTake(semEmergencia, portMAX_DELAY);
    const int64_t instanteInterrupcao = tInterrupcaoUs;
    const int64_t latencia = esp_timer_get_time() - instanteInterrupcao;

    // Primeiro age: corta tudo e acende o alarme
    emergenciaAtiva = true;
    digitalWrite(Pinos::carregando, LOW);
    digitalWrite(Pinos::descarregando, LOW);
    digitalWrite(Pinos::cargaLigada, LOW);
    digitalWrite(Pinos::alarme, HIGH);

    // Depois registra a latência ISR -> tarefa (E1)
    n++;
    latSoma += latencia;
    if (latencia < latMin) latMin = latencia;
    if (latencia > latMax) latMax = latencia;

    Serial.printf("[EMERG] #%lu | latencia = %lld us (min %lld, max %lld, media %lld)\r\n",
                  (unsigned long)n, (long long)latencia, (long long)latMin,
                  (long long)latMax, (long long)(latSoma / n));

    if (ganchoExperimentoE1 != nullptr) {
      ganchoExperimentoE1(instanteInterrupcao, latencia);
    }
  }
}

// ---------------------------------------------------------------------
// T_aquis: periódica (período e prioridade vêm do comum.h)
// ---------------------------------------------------------------------
void tarefaAquisicao(void *) {
  const TarefaPeriodica &cfg = TAREFAS_PERIODICAS[static_cast<size_t>(Tarefa::Aquisicao)];
  const TickType_t periodo = pdMS_TO_TICKS(cfg.periodoMs);
  TickType_t ultimoDespertar = xTaskGetTickCount();

  uint32_t seq = 0;
  float geracao = 0, demanda = 0, temperatura = 25;
  bool primeira = true, temperaturaIniciada = false;

  for (;;) {
    vTaskDelayUntil(&ultimoDespertar, periodo);  // período fixo, sem deriva
    const int64_t liberacaoUs = instanteLiberacaoUs(ultimoDespertar);
    const int64_t inicioUs = esp_timer_get_time();

    const float geracaoBruta = analogRead(Pinos::geracao) * (GERACAO_MAX_W / 4095.0f);
    const float demandaBruta = analogRead(Pinos::demanda) * (DEMANDA_MAX_W / 4095.0f);
    float temperaturaBruta = 0;
    const bool temperaturaValida = lerTemperatura(temperaturaBruta);

    if (primeira) {
      geracao = geracaoBruta;
      demanda = demandaBruta;
      primeira = false;
    } else {
      geracao += ALFA * (geracaoBruta - geracao);
      demanda += ALFA * (demandaBruta - demanda);
    }

    if (temperaturaValida) {
      if (!temperaturaIniciada) {
        temperatura = temperaturaBruta;
        temperaturaIniciada = true;
      } else {
        temperatura += ALFA * (temperaturaBruta - temperatura);
      }
    }

    AmostraSensores amostra{seq++, inicioUs, geracao, demanda, temperatura, temperaturaValida};

    // timeout 0: a aquisição nunca bloqueia; fila cheia = amostra perdida
    if (xQueueSend(filaAmostras, &amostra, 0) != pdTRUE) {
      amostrasPerdidas++;
    }

    executarCargaExtra(Tarefa::Aquisicao);
    registrarTempo(Tarefa::Aquisicao, liberacaoUs, inicioUs, esp_timer_get_time());
  }
}

}  // namespace

// ---------------------------------------------------------------------
void iniciarAquisicaoEmergencia(UBaseType_t prioridadeEmergencia) {
  analogReadResolution(12);

  pinMode(Pinos::botao, INPUT_PULLUP);  // botão ligado ao GND
  // Saídas usadas pela T_emerg (as mesmas que a T_ctrl aciona)
  pinMode(Pinos::carregando, OUTPUT);
  pinMode(Pinos::descarregando, OUTPUT);
  pinMode(Pinos::cargaLigada, OUTPUT);
  pinMode(Pinos::alarme, OUTPUT);
  digitalWrite(Pinos::alarme, LOW);

  filaAmostras = xQueueCreate(TAMANHO_FILA, sizeof(AmostraSensores));
  semEmergencia = xSemaphoreCreateBinary();

  const TarefaPeriodica &cfg = TAREFAS_PERIODICAS[static_cast<size_t>(Tarefa::Aquisicao)];
  xTaskCreatePinnedToCore(tarefaEmergencia, "T_emerg", PILHA_TAREFA, nullptr,
                          prioridadeEmergencia, nullptr, NUCLEO_TAREFAS);
  xTaskCreatePinnedToCore(tarefaAquisicao, cfg.nome, PILHA_TAREFA, nullptr,
                          cfg.prioridade, nullptr, NUCLEO_TAREFAS);

  // Interrupção só depois que o semáforo existe
  attachInterrupt(digitalPinToInterrupt(Pinos::botao), isrBotaoEmergencia, FALLING);
}
