#ifndef PERIMETER_DECODER_H
#define PERIMETER_DECODER_H

#include <stdint.h>
#include "../config/PerimeterSignal.h"

/**
 * PerimeterDecoder - Finder perimetersignalet i målingerne fra spolen
 *
 * Spolen måler ændringen i kablets strøm. Flere perioder af signalet lægges
 * oven i hinanden, så støj fra motorer og lysnet udjævnes, og resultatet
 * sammenlignes med det kendte mønster i alle faser. Feltet vender, når spolen
 * krydser kablet, så mønsteret passer enten direkte eller med omvendt fortegn.
 *
 * Ingen Arduino kald, så den kan testes på en PC.
 */
class PerimeterDecoder {
public:
    // Kablets modstand og induktans afgør hvor brede pulserne fra spolen er.
    // Kalibreringen vælger den skabelon der passer bedst.
    static const int TEMPLATE_COUNT = 4;

    struct Result {
        float correlation;  // -1 til 1. Fortegnet er feltets retning
        float amplitude;    // Signalets størrelse uden støj (ADC trin, RMS)
        bool clear;         // Fortegnet er entydigt
    };

    PerimeterDecoder();

    /**
     * Tilføj målinger
     * @param sampleRate Målinger pr. sekund, den faktiske hastighed
     * @return true når der er en ny periode at afkode med decode()
     */
    bool push(int16_t sample, float sampleRate);

    Result decode(int templateIndex);

    /** Glem gamle målinger, f.eks. hvis nogle er gået tabt */
    void clear();

private:
    static const int FOLD_PERIODS = 3;                      // Ca. 46 ms
    static const int BINS = PERIMETER_CODE_TICKS * 4;       // Punkter pr. periode
    static const int BUFFER_SIZE = 1200;                    // Nok til 25 kHz

    int16_t _buffer[BUFFER_SIZE];
    int _count;
    float _folded[BINS];
    float _foldedEnergy;
    float _templates[TEMPLATE_COUNT][BINS];     // Middelværdi 0, energi 1

    void fold(float samplesPerPeriod);
};

#endif // PERIMETER_DECODER_H
