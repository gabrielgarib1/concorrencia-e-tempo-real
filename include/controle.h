// Parte B (Felipe): tarefa de controle e estado compartilhado protegido por mutex
#pragma once

#include <Arduino.h>
#include "comum.h"

// Tipo da trava que protege o EstadoSistema.
// Mutex é o normal (tem herança de prioridade). SemaforoBinario só deve ser
// usado no experimento E2, versão 1, para mostrar a inversão de prioridade.
enum class TipoTrava : uint8_t { Mutex, SemaforoBinario };

// EXPERIMENTO E2 (opcional): se apontar para uma função, a T_ctrl a chama a cada
// período com o tempo que ficou esperando a trava e o tempo de resposta
// (liberação -> fim da execução). nullptr = desligado.
extern void (*ganchoExperimentoE2)(int64_t esperaTravaUs, int64_t respostaUs);

// Cria a trava, inicializa o estado e cria a T_ctrl.
// Chamar no setup() DEPOIS de iniciarAquisicaoEmergencia() (a fila precisa existir).
void iniciarControle(TipoTrava trava = TipoTrava::Mutex);

// Cópia consistente do estado compartilhado (para T_disp e T_log).
// Pode ser chamada antes de iniciarControle(): devolve o estado inicial.
EstadoSistema lerEstado();

// Acesso direto à trava. Use lerEstado() no código normal; estas duas existem
// para o experimento E2 simular um leitor lento segurando o recurso.
// A referência devolvida só vale até chamar liberarEstado().
const EstadoSistema &travarEstado();
void liberarEstado();
