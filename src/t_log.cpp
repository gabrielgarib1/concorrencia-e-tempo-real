#include "common.h"

void task_log(void *parametro) {
    (void)parametro;

    const TickType_t periodo = pdMS_TO_TICKS(1000);
    const unsigned long periodoUs = 1000000;
    TickType_t ultimaLiberacao = xTaskGetTickCount();
    unsigned long liberacaoPrevistaUs = micros();
    unsigned long inicioAnteriorUs = 0;
    unsigned long perdasDeadline = 0;
    bool temInicioAnterior = false;

    // ===========================================================
    for (;;) {
        const unsigned long inicioUs = micros();
        Serial.printf("Inicio: %lu ms\r\n", millis());
        Serial.printf("Temperatura: %.1f °C\r\n", readNTC());
        Serial.printf("Demanda de potência: %d ADC\r\n", readdemand());
        Serial.printf("Potência gerada: %d ADC\r\n", readfv());
        const unsigned long fimUs = micros();

        Serial.printf("Duracao: %lu us\r\n", fimUs - inicioUs);
        if (temInicioAnterior) {
            const unsigned long intervaloUs = inicioUs - inicioAnteriorUs;
            const unsigned long jitterUs = intervaloUs > periodoUs
                ? intervaloUs - periodoUs : periodoUs - intervaloUs;
            Serial.printf("Jitter: %lu us\r\n", jitterUs);
        }
        inicioAnteriorUs = inicioUs;
        temInicioAnterior = true;

        const unsigned long prazoUs = liberacaoPrevistaUs + periodoUs;
        if (static_cast<int32_t>(fimUs - prazoUs) > 0) {
            ++perdasDeadline;
        }
        Serial.printf("Deadlines perdidos: %lu\r\n", perdasDeadline);

        liberacaoPrevistaUs += periodoUs;
        vTaskDelayUntil(&ultimaLiberacao, periodo);
    }
}
