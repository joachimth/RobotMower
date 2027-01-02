#ifndef PERIMETER_RECEIVER_H
#define PERIMETER_RECEIVER_H

#include <Arduino.h>
#include "../config/Config.h"
#include "PerimeterDecoder.h"

/**
 * PerimeterReceiver - Ved hvilken side af kablet robotten er på
 *
 * Får målinger fra spolen (100-150 mH + LM386 forstærker) fra AnalogSampler,
 * der kører i sin egen task. Tilstanden er derfor altid frisk, også mens
 * loop() venter på noget andet.
 *
 * Hvilket fortegn der betyder "inde" afhænger af hvordan spole og kabel er
 * vendt. Det lærer robotten ved kalibrering, og indtil da bruges kablet ikke.
 */

enum PerimeterState {
    PERIMETER_INSIDE,       // Inden for kablet
    PERIMETER_OUTSIDE,      // Uden for kablet
    PERIMETER_NO_SIGNAL     // Sender slukket, kabel brudt eller for langt væk
};

enum PerimeterCalibration {
    PERIMETER_CAL_NONE,
    PERIMETER_CAL_RUNNING,
    PERIMETER_CAL_OK,
    PERIMETER_CAL_FAILED
};

class PerimeterReceiver {
public:
    PerimeterReceiver();

    /** Indlæs kalibrering fra flash */
    void begin();

    /** Nye målinger fra spolen (kaldes fra AnalogSampler's task) */
    void addSamples(const int16_t* samples, int count, float sampleRate);

    /** Målinger er gået tabt, så de gamle passer ikke med de næste */
    void samplesLost();

    /** Gemmer en færdig kalibrering (kaldes fra loop) */
    void update();

    PerimeterState getState() const;
    String getStateString() const;
    bool hasSignal() const { return getState() != PERIMETER_NO_SIGNAL; }
    bool isInside() const { return getState() == PERIMETER_INSIDE; }
    bool isOutside() const { return getState() == PERIMETER_OUTSIDE; }

    /** Hvor sikkert signalet genkendes (0-100%) */
    int getSignalStrength() const { return _quality; }

    /** Signalets størrelse i ADC trin */
    int getSignalMagnitude() const { return (int)_amplitude; }

    /** Anslået afstand til kablet (cm), 999 hvis ukendt */
    int getDistanceToCable() const;

    /** Har modtageren fået målinger for nylig? */
    bool isReceiving() const;

    /**
     * Start kalibrering. Robotten skal stå INDEN FOR kablet, med spolen
     * PERIMETER_CALIBRATION_DISTANCE fra det. Tager ca. 2 sekunder.
     */
    bool startCalibration();
    PerimeterCalibration getCalibrationStatus() const { return _calibration; }
    String getCalibrationString() const;
    bool isCalibrated() const { return _calibrated; }

    /**
     * Skal robotten holde sig inden for kablet? Slås til af kalibreringen.
     * @return false hvis der ikke er kalibreret endnu
     */
    bool setGuardEnabled(bool enabled);
    bool isGuardEnabled() const { return _calibrated && _guardEnabled; }

private:
    static const int CALIBRATION_RESULTS = 130;     // 15,4 ms pr. resultat

    PerimeterDecoder _decoder;

    // Skrives af samplerens task
    volatile PerimeterState _side;
    volatile unsigned long _lastSignalTime;
    volatile unsigned long _lastSampleTime;
    volatile bool _hasSamples;
    volatile int _quality;
    volatile float _amplitude;
    int _newSideCount;

    // Kalibrering (gemmes i flash)
    volatile bool _calibrated;
    volatile bool _guardEnabled;
    volatile int _polarity;             // Fortegnet for "inde"
    volatile int _template;
    volatile float _referenceAmplitude; // Størrelse ved kalibreringsafstanden

    volatile PerimeterCalibration _calibration;
    volatile bool _savePending;
    unsigned long _calibrationStart;
    int _calibrationCount;
    float _correlationSum[PerimeterDecoder::TEMPLATE_COUNT];
    float _amplitudeSum[PerimeterDecoder::TEMPLATE_COUNT];

    void handleResult(const PerimeterDecoder::Result& result);
    void addCalibrationResult();
};

#endif // PERIMETER_RECEIVER_H
