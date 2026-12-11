# Controlador de Microrrede FV + Bateria com FreeRTOS

Trabalho de Concorrência e Tempo Real: ESP32 com FreeRTOS, simulado no Wokwi, que gerencia um painel fotovoltaico, uma bateria e uma carga.

Grupo: Giulia (Parte A), Felipe (Parte B), Gabriel (Parte C). A proposta completa está em `Proposta_Concorrencia_Tempo_Real.pdf`.

## Como rodar

1. No VS Code, instale as extensões PlatformIO IDE e Wokwi Simulator.
2. Compile com o botão de build do PlatformIO (ou `pio run` no terminal).
3. Abra o `diagram.json` e clique em play para iniciar a simulação. O monitor serial aparece embaixo do circuito.

Para escolher um experimento, edite `include/experimentos.h`, compile de novo e reinicie a simulação:

| `EXPERIMENTO` | O que roda | Cenários |
|---|---|---|
| 0 | Sistema normal | |
| 1 | E1, latência da emergência | `CENARIO_E1`: 1 sem carga, 2 com carga, 3 com carga e emergência rebaixada para prioridade 1 |
| 2 | E2, inversão de prioridade | `CENARIO_E2`: 1 semáforo binário, 2 mutex |
| 3 | E3, sobrecarga e políticas | `CENARIO_E3`: 1 referência, 2 carga na T_ctrl subindo até U > 1, 3 carga na T_log com RM, 4 mesma carga com prioridades invertidas |

## Circuito

| Componente | Pino | Função |
|---|---|---|
| Potenciômetro 1 | 33 | Geração do painel, de 0 a 3000 W |
| Potenciômetro 2 | 35 | Demanda da carga, de 0 a 2500 W |
| Sensor NTC | 32 | Temperatura da bateria |
| Botão vermelho | 23 | Parada de emergência |
| LED verde | 27 | Bateria carregando |
| LED laranja | 14 | Bateria descarregando |
| LED azul | 25 | Carga ligada |
| LED vermelho | 26 | Alarme (proteção térmica ou emergência) |
| LCD 16x2 I2C | 21 (SDA), 22 (SCL) | Estado do sistema |

## Como o sistema decide

- Sobra de geração carrega a bateria (até 1500 W). Falta de geração é coberta pela bateria (até 1500 W).
- A carga é desligada quando a bateria não consegue cobrir o déficit.
- Corte por SoC: abaixo de 20% a bateria para de descarregar e só volta acima de 30%. Acima de 95% ela para de carregar.
- Proteção térmica: em 45 °C ou mais (ou com o sensor inválido) a bateria para e o alarme acende. Volta ao normal em 40 °C.
- A bateria tem 50 Wh, um valor pequeno de propósito para o SoC mudar rápido na demonstração. Ela começa em 50%.
- Emergência: o botão desliga tudo e acende o alarme. O sistema fica travado até reiniciar a simulação.

## Tarefas

| Tarefa | Período | Prioridade | Função |
|---|---|---|---|
| T_emerg | esporádica | 5 | Atende o botão de emergência |
| T_aquis | 50 ms | 4 | Lê e filtra os sensores e envia pela fila |
| T_ctrl | 100 ms | 3 | Decide carga e descarga, estima o SoC e escreve o estado (com mutex) |
| T_disp | 500 ms | 2 | Atualiza o LCD |
| T_log | 1 s | 1 | Telemetria e relatório de tempos no serial |

As prioridades seguem o Rate Monotonic: menor período, maior prioridade. Todas as tarefas rodam no núcleo 1.

## Display LCD

```
CARREG  54%  31C
G1.5 D0.8 B+0.7
```

- Linha 1: modo, SoC da bateria e temperatura. `---C` indica sensor inválido.
- Modos: `ESPERA` (bateria parada), `CARREG` (carregando), `DESCAR` (descarregando), `TERMIC` (proteção térmica), `EMERG!` (emergência).
- Linha 2, em kW: `G` geração, `D` demanda, `B` bateria (positivo carregando, negativo descarregando).
- Na emergência, a linha 2 mostra `PARADA EMERG.`.

## Logs do monitor serial

`[LOG]` a cada 1 s, com o estado do sistema:

```
[LOG]    12.0 s | CARREGANDO       | SoC  54.2% | FV  1500 W | demanda   800 W | bateria   +700 W |  31.0 C | carga ON | alarme OFF | amostras perdidas 0
```

`amostras perdidas` conta as leituras descartadas porque a fila estava cheia. O normal é ficar em 0.

`[TEMPOS]` a cada 5 s, com uma linha por tarefa (valores em µs, acumulados desde o início):

- `n`: quantas execuções.
- `C max`: maior tempo de execução (fim menos início; inclui o tempo em que a tarefa foi preemptada).
- `R max`: maior tempo de resposta (fim menos liberação).
- `jitter`: variação do atraso entre a liberação e o início da execução.
- `perdidos`: deadlines perdidos nos últimos 5 s e no total. Deadline = período.

`[ESCALONABILIDADE]` a cada 5 s, junto com a tabela de tempos:

- `U`: utilização, a soma de C/T de todas as tarefas.
- `limite Liu & Layland`: limite suficiente do RM (0,757 para 4 tarefas).
- Uma linha por tarefa com o R teórico (análise de tempo de resposta), o R medido e `ok` ou `PERDE DEADLINE`.
- O teste assume prioridades RM, por isso fica desligado no E3 cenário 4.

Linhas dos experimentos:

- `[EMERG]`: a cada aperto do botão, a latência entre a interrupção e a T_emerg (atual, mínima, máxima e média). No E1 vem seguida de `-> carga OCUPADA` ou `-> carga LIVRE`.
- `[E2]`: a cada 1 s, a espera máxima da T_ctrl na trava, o tempo de resposta máximo e os deadlines perdidos.
- `[E3]`: no cenário 2, cada degrau da carga extra na T_ctrl e o ponto em que a rampa para.
