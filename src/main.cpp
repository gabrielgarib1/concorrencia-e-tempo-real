#include "comum.h"

#include <LiquidCrystal_I2C.h>
#include <Wire.h>
#include <esp_timer.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <math.h>
#include <string.h>

namespace {

constexpr bool USAR_ADC = false;
constexpr bool TESTAR_LED_DA_CARGA = true;
constexpr int ADC_MAX = 4095;
constexpr float POTENCIA_MAX_W = 1000.0f;
constexpr uint32_t PILHA_BYTES = 4096;

LiquidCrystal_I2C lcd(0x27, 16, 2);
QueueHandle_t filaAmostras = nullptr;
SemaphoreHandle_t mutexEstado = nullptr;
SemaphoreHandle_t semaforoEmergencia = nullptr;
EstadoSistema estado{};

portMUX_TYPE travaAtuacao = portMUX_INITIALIZER_UNLOCKED;
bool emergenciaAtiva = false;
int64_t pedidoEmergenciaUs = -1;
int64_t latenciaInicioUs = -1;
int64_t latenciaCorteUs = -1;

struct Estatisticas {
  uint32_t concluidas;
  uint32_t deadlinesPerdidos;
  int64_t inicioAnteriorUs;
  int64_t maiorJitterUs;
  int64_t maiorRespostaUs;
  int64_t maiorDuracaoUs;
};

portMUX_TYPE travaTempos = portMUX_INITIALIZER_UNLOCKED;
Estatisticas tempos[NUM_TAREFAS_PERIODICAS]{};

size_t indice(Tarefa tarefa) {
  return static_cast<size_t>(tarefa);
}

int64_t periodoEmUs(TickType_t ticks) {
  return static_cast<int64_t>(ticks) * 1000000 / configTICK_RATE_HZ;
}

void marcarEmergencia(EstadoSistema &atual) {
  atual.modo = ModoOperacao::Emergencia;
  atual.cargaLigada = false;
  atual.potenciaBateriaW = 0.0f;
  atual.alarme = true;
}

void aplicarSaidas(EstadoSistema &novoEstado) {
  // A checagem e as escritas precisam terminar juntas para que o
  // controle nunca religue uma saida depois do corte de emergencia.
  portENTER_CRITICAL(&travaAtuacao);
  if (emergenciaAtiva) {
    marcarEmergencia(novoEstado);
  }
  digitalWrite(Pinos::carregando, novoEstado.modo == ModoOperacao::Carregando);
  digitalWrite(Pinos::descarregando, novoEstado.modo == ModoOperacao::Descarregando);
  digitalWrite(Pinos::cargaLigada, novoEstado.cargaLigada);
  digitalWrite(Pinos::alarme, novoEstado.alarme);
  portEXIT_CRITICAL(&travaAtuacao);
}

EstadoSistema copiarEstado() {
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  EstadoSistema copia = estado;
  xSemaphoreGive(mutexEstado);

  portENTER_CRITICAL(&travaAtuacao);
  const bool emergencia = emergenciaAtiva;
  portEXIT_CRITICAL(&travaAtuacao);
  if (emergencia) {
    marcarEmergencia(copia);
  }
  return copia;
}

void ARDUINO_ISR_ATTR botaoPressionado() {
  const int64_t agoraUs = esp_timer_get_time();
  portENTER_CRITICAL_ISR(&travaAtuacao);
  const bool primeiroPedido = pedidoEmergenciaUs < 0;
  if (primeiroPedido) {
    pedidoEmergenciaUs = agoraUs;
  }
  portEXIT_CRITICAL_ISR(&travaAtuacao);

  if (primeiroPedido) {
    BaseType_t tarefaAcordou = pdFALSE;
    xSemaphoreGiveFromISR(semaforoEmergencia, &tarefaAcordou);
    if (tarefaAcordou == pdTRUE) {
      portYIELD_FROM_ISR();
    }
  }
}

void tarefaEmergencia(void *) {
  for (;;) {
    xSemaphoreTake(semaforoEmergencia, portMAX_DELAY);
    const int64_t inicioUs = esp_timer_get_time();

    portENTER_CRITICAL(&travaAtuacao);
    emergenciaAtiva = true;
    digitalWrite(Pinos::carregando, LOW);
    digitalWrite(Pinos::descarregando, LOW);
    digitalWrite(Pinos::cargaLigada, LOW);
    digitalWrite(Pinos::alarme, HIGH);
    latenciaInicioUs = inicioUs - pedidoEmergenciaUs;
    latenciaCorteUs = esp_timer_get_time() - pedidoEmergenciaUs;
    portEXIT_CRITICAL(&travaAtuacao);
  }
}

void adquirirAmostra() {
  static uint32_t seq = 0;
  AmostraSensores amostra{++seq, esp_timer_get_time(), 650.0f, 400.0f, 25.0f, true};
  if (USAR_ADC) {
    amostra.geracaoW = analogRead(Pinos::geracao) * POTENCIA_MAX_W / ADC_MAX;
    amostra.demandaW = analogRead(Pinos::demanda) * POTENCIA_MAX_W / ADC_MAX;

    const int leitura = analogRead(Pinos::ntc);
    amostra.temperaturaValida = leitura > 0 && leitura < ADC_MAX;
    amostra.temperaturaC = NAN;
    if (amostra.temperaturaValida) {
      constexpr float BETA = 3950.0f;
      const float razao = static_cast<float>(leitura) / (ADC_MAX - leitura);
      amostra.temperaturaC = 1.0f / (logf(razao) / BETA + 1.0f / 298.15f) - 273.15f;
    }
  }
  xQueueOverwrite(filaAmostras, &amostra);
}

void atualizarControle() {
  EstadoSistema novoEstado{};
  novoEstado.socPct = 50.0f;
  AmostraSensores amostra{};
  if (xQueueReceive(filaAmostras, &amostra, 0) == pdTRUE) {
    novoEstado.ultimaSeq = amostra.seq;
    novoEstado.geracaoW = amostra.geracaoW;
    novoEstado.demandaW = amostra.demandaW;
    novoEstado.temperaturaC = amostra.temperaturaC;
    novoEstado.temperaturaValida = amostra.temperaturaValida;
    // Acionamento provisório para testar o botão no Wokwi.
    novoEstado.cargaLigada = TESTAR_LED_DA_CARGA;
  }

  aplicarSaidas(novoEstado);
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  estado = novoEstado;
  xSemaphoreGive(mutexEstado);
}

void escreverLinhaLcd(uint8_t linha, const char *texto) {
  lcd.setCursor(0, linha);
  const size_t tamanho = strlen(texto);
  for (size_t coluna = 0; coluna < 16; ++coluna) {
    lcd.write(static_cast<uint8_t>(coluna < tamanho ? texto[coluna] : ' '));
  }
}

void atualizarDisplay() {
  const EstadoSistema atual = copiarEstado();
  char linha[17];

  const char *modo = "OCIOS";
  switch (atual.modo) {
    case ModoOperacao::Espera:
      modo = atual.cargaLigada ? "TESTE" : "OCIOS";
      break;
    case ModoOperacao::Carregando:
      modo = "CARGA";
      break;
    case ModoOperacao::Descarregando:
      modo = "DESC.";
      break;
    case ModoOperacao::ProtecaoTermica:
      modo = "TEMP.";
      break;
    case ModoOperacao::Emergencia:
      modo = "EMERG";
      break;
  }
  snprintf(linha, sizeof(linha), "%-5s %3.0f%% #%04u", modo, atual.socPct,
           static_cast<unsigned>(atual.ultimaSeq % 10000));
  escreverLinhaLcd(0, linha);
  snprintf(linha, sizeof(linha), "FV:%4.0f D:%4.0fW", atual.geracaoW, atual.demandaW);
  escreverLinhaLcd(1, linha);
}

void emitirTelemetria() {
  const EstadoSistema atual = copiarEstado();
  Estatisticas copia[NUM_TAREFAS_PERIODICAS];
  portENTER_CRITICAL(&travaTempos);
  memcpy(copia, tempos, sizeof(copia));
  portEXIT_CRITICAL(&travaTempos);

  portENTER_CRITICAL(&travaAtuacao);
  const int64_t inicioUs = latenciaInicioUs;
  const int64_t corteUs = latenciaCorteUs;
  portEXIT_CRITICAL(&travaAtuacao);

  Serial.printf("seq=%lu carga=%d alarme=%d",
                static_cast<unsigned long>(atual.ultimaSeq), atual.cargaLigada, atual.alarme);
  for (size_t i = 0; i < NUM_TAREFAS_PERIODICAS; ++i) {
    const Estatisticas &dados = copia[i];
    Serial.printf(" %s=%lu/%lu/%lld/%lld/%lld", TAREFAS_PERIODICAS[i].nome,
                  static_cast<unsigned long>(dados.concluidas),
                  static_cast<unsigned long>(dados.deadlinesPerdidos),
                  static_cast<long long>(dados.maiorRespostaUs),
                  static_cast<long long>(dados.maiorJitterUs),
                  static_cast<long long>(dados.maiorDuracaoUs));
  }
  if (inicioUs >= 0) {
    Serial.printf(" emergencia_inicio_us=%lld emergencia_corte_us=%lld",
                  static_cast<long long>(inicioUs), static_cast<long long>(corteUs));
  }
  Serial.println();
}

struct RotinaPeriodica {
  Tarefa tarefa;
  void (*executar)();
};

// Cria o controle por último para manter as saídas desligadas se a criação falhar.
RotinaPeriodica rotinas[] = {
    {Tarefa::Aquisicao, adquirirAmostra},
    {Tarefa::Display, atualizarDisplay},
    {Tarefa::Log, emitirTelemetria},
    {Tarefa::Controle, atualizarControle},
};

// Com a mesma referência de tick, as liberações de períodos múltiplos coincidem.
TickType_t tickInicial;
int64_t instanteInicialUs;

void tarefaPeriodica(void *parametro) {
  const auto &rotina = *static_cast<const RotinaPeriodica *>(parametro);
  const TickType_t periodo = pdMS_TO_TICKS(TAREFAS_PERIODICAS[indice(rotina.tarefa)].periodoMs);
  const int64_t periodoUs = periodoEmUs(periodo);
  TickType_t ultimaLiberacao = tickInicial;
  int64_t liberacaoUs = instanteInicialUs;

  for (;;) {
    vTaskDelayUntil(&ultimaLiberacao, periodo);
    liberacaoUs += periodoUs;
    const int64_t inicioUs = esp_timer_get_time();
    rotina.executar();
    registrarTempo(rotina.tarefa, liberacaoUs, inicioUs, esp_timer_get_time());
  }
}

[[noreturn]] void falhaInicializacao() {
  Serial.println("Falha ao inicializar recursos ou tarefas FreeRTOS.");
  for (;;) {
    vTaskDelay(portMAX_DELAY);
  }
}

}  // namespace

void registrarTempo(Tarefa tarefa, int64_t liberacaoUs, int64_t inicioUs, int64_t fimUs) {
  const TarefaPeriodica &config = TAREFAS_PERIODICAS[indice(tarefa)];
  const int64_t periodoUs = periodoEmUs(pdMS_TO_TICKS(config.periodoMs));
  const int64_t respostaUs = fimUs - liberacaoUs;
  const int64_t duracaoUs = fimUs - inicioUs;

  portENTER_CRITICAL(&travaTempos);
  Estatisticas &dados = tempos[indice(tarefa)];
  if (dados.concluidas > 0) {
    const int64_t desvioUs = inicioUs - dados.inicioAnteriorUs - periodoUs;
    const int64_t jitterUs = desvioUs < 0 ? -desvioUs : desvioUs;
    dados.maiorJitterUs = max(dados.maiorJitterUs, jitterUs);
  }
  dados.inicioAnteriorUs = inicioUs;
  dados.maiorRespostaUs = max(dados.maiorRespostaUs, respostaUs);
  dados.maiorDuracaoUs = max(dados.maiorDuracaoUs, duracaoUs);
  dados.deadlinesPerdidos += respostaUs > periodoUs;
  ++dados.concluidas;
  portEXIT_CRITICAL(&travaTempos);
}

void setup() {
  Serial.begin(115200);
  Serial.println("Tarefas: concluidas/perdas/resposta_max_us/jitter_max_us/duracao_max_us");

  pinMode(Pinos::carregando, OUTPUT);
  pinMode(Pinos::descarregando, OUTPUT);
  pinMode(Pinos::cargaLigada, OUTPUT);
  pinMode(Pinos::alarme, OUTPUT);
  aplicarSaidas(estado);
  pinMode(Pinos::botao, INPUT_PULLUP);
  analogReadResolution(12);

  Wire.begin(Pinos::sda, Pinos::scl);
  lcd.init();
  lcd.backlight();

  filaAmostras = xQueueCreate(1, sizeof(AmostraSensores));
  mutexEstado = xSemaphoreCreateMutex();
  semaforoEmergencia = xSemaphoreCreateBinary();
  if (!filaAmostras || !mutexEstado || !semaforoEmergencia) {
    falhaInicializacao();
  }
  if (xTaskCreatePinnedToCore(tarefaEmergencia, "T_emerg", PILHA_BYTES, nullptr,
                              PRIORIDADE_EMERGENCIA, nullptr, NUCLEO_TAREFAS) != pdPASS) {
    falhaInicializacao();
  }

  attachInterrupt(digitalPinToInterrupt(Pinos::botao), botaoPressionado, FALLING);
  // Uma pressão que já estava em curso durante o boot não produz uma nova borda.
  if (digitalRead(Pinos::botao) == LOW) {
    portENTER_CRITICAL(&travaAtuacao);
    const bool primeiroPedido = pedidoEmergenciaUs < 0;
    if (primeiroPedido) {
      pedidoEmergenciaUs = esp_timer_get_time();
    }
    portEXIT_CRITICAL(&travaAtuacao);
    if (primeiroPedido) {
      xSemaphoreGive(semaforoEmergencia);
    }
  }

  // Mede o instante de referência logo após uma borda do tick do escalonador.
  vTaskDelay(1);
  tickInicial = xTaskGetTickCount();
  instanteInicialUs = esp_timer_get_time();
  for (auto &rotina : rotinas) {
    const TarefaPeriodica &config = TAREFAS_PERIODICAS[indice(rotina.tarefa)];
    if (xTaskCreatePinnedToCore(tarefaPeriodica, config.nome, PILHA_BYTES, &rotina,
                                config.prioridade, nullptr, NUCLEO_TAREFAS) != pdPASS) {
      falhaInicializacao();
    }
  }
}

void loop() {
  vTaskDelay(portMAX_DELAY);
}
