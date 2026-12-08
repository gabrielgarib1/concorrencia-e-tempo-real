#pragma once

#include <Arduino.h>

namespace Pinos {
constexpr uint8_t geracao = 33;
constexpr uint8_t demanda = 35;
constexpr uint8_t ntc = 32;
constexpr uint8_t botao = 23;
constexpr uint8_t carregando = 27;
constexpr uint8_t descarregando = 14;
constexpr uint8_t cargaLigada = 25;
constexpr uint8_t alarme = 26;
constexpr uint8_t sda = 21;
constexpr uint8_t scl = 22;
}

struct TarefaPeriodica {
  const char *nome;
  uint32_t periodoMs;
  UBaseType_t prioridade;
};

enum class Tarefa : uint8_t { Aquisicao, Controle, Display, Log, Quantidade };

constexpr size_t NUM_TAREFAS_PERIODICAS = static_cast<size_t>(Tarefa::Quantidade);
constexpr TarefaPeriodica TAREFAS_PERIODICAS[NUM_TAREFAS_PERIODICAS] = {
    {"T_aquis", 50, 4},
    {"T_ctrl", 100, 3},
    {"T_disp", 500, 2},
    {"T_log", 1000, 1},
};
constexpr UBaseType_t PRIORIDADE_EMERGENCIA = 5;
constexpr BaseType_t NUCLEO_TAREFAS = 1;

struct AmostraSensores {
  uint32_t seq;
  int64_t capturadaUs;
  float geracaoW;
  float demandaW;
  float temperaturaC;
  bool temperaturaValida;
};

enum class ModoOperacao : uint8_t {
  Espera,
  Carregando,
  Descarregando,
  ProtecaoTermica,
  Emergencia,
};

struct EstadoSistema {
  uint32_t ultimaSeq;
  float socPct;
  float geracaoW;
  float demandaW;
  float potenciaBateriaW;
  float temperaturaC;
  bool temperaturaValida;
  ModoOperacao modo;
  bool cargaLigada;
  bool alarme;
};

void registrarTempo(Tarefa tarefa, int64_t liberacaoUs, int64_t inicioUs, int64_t fimUs);
