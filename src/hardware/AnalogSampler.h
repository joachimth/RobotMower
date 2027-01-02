#ifndef ANALOG_SAMPLER_H
#define ANALOG_SAMPLER_H

#include <Arduino.h>
#include "../config/Config.h"

class PerimeterReceiver;

/**
 * AnalogSampler - Alle analoge målinger på ADC1
 *
 * Perimetersignalet kræver ca. 19.000 målinger i sekundet med helt ens afstand.
 * Det klarer ESP32's ADC selv i baggrunden (DMA), men så kan analogRead() ikke
 * bruges på ADC1 samtidig. Derfor går motorstrøm og batteri også gennem her:
 * hver anden måling er spolen, og resten deles mellem de øvrige ben.
 */
class AnalogSampler {
public:
    /**
     * Start målingerne. Kaldes før nogen læser fra ADC1.
     * @param receiver Får målingerne fra PERIMETER_SIGNAL_PIN
     * @return false hvis det ikke lykkes. readMilliVolts() virker stadig.
     */
    bool begin(PerimeterReceiver* receiver);

    /** Gennemsnitlig spænding på et ben (mV) */
    float readMilliVolts(int pin);
};

extern AnalogSampler analogSampler;

#endif // ANALOG_SAMPLER_H
