#ifndef PERIMETER_SIGNAL_H
#define PERIMETER_SIGNAL_H

#include <stdint.h>

// ============================================================================
// PERIMETER SIGNAL
// ============================================================================
// Bruges af BÅDE robotten og perimeterwire_sender. Ændres koden eller tiden her,
// skal begge ESP32'ere opdateres, ellers kan robotten ikke genkende kablet.
//
// Hver bit er en positiv og en negativ halvperiode. Halvperioden varer ét tick
// for et 1-tal og to ticks for et 0. Mønsteret gentages uden pause.

#define PERIMETER_TICK_US       208     // Varighed af ét tick (us)
#define PERIMETER_CODE_LENGTH   24
#define PERIMETER_CODE_TICKS    74      // Ticks i hele mønsteret (11 x 2 + 13 x 4)
#define PERIMETER_PERIOD_US     (PERIMETER_CODE_TICKS * PERIMETER_TICK_US)

static const uint8_t PERIMETER_CODE[PERIMETER_CODE_LENGTH] = {
    1, 1, 0, 0, 0, 1, 0, 0,
    0, 0, 1, 1, 1, 0, 1, 0,
    1, 0, 1, 0, 0, 1, 1, 0
};

// Udfylder levels med kablets polaritet (1 eller -1) i hvert tick
inline void perimeterBuildLevels(int8_t (&levels)[PERIMETER_CODE_TICKS]) {
    int tick = 0;
    for (int bit = 0; bit < PERIMETER_CODE_LENGTH; bit++) {
        int halfPeriod = PERIMETER_CODE[bit] ? 1 : 2;
        for (int i = 0; i < 2 * halfPeriod; i++) {
            levels[tick++] = (i < halfPeriod) ? 1 : -1;
        }
    }
}

#endif // PERIMETER_SIGNAL_H
