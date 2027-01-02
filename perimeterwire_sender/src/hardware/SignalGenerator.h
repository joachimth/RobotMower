#ifndef SIGNAL_GENERATOR_H
#define SIGNAL_GENERATOR_H

#include <Arduino.h>
#include "../config/Config.h"

/**
 * SignalGenerator - Sender mønsteret fra PerimeterSignal.h ud i kablet
 *
 * En timer vender strømmen direkte i et interrupt, så mønsteret er præcist,
 * også mens web serveren har travlt.
 */
class SignalGenerator {
public:
    SignalGenerator();

    /**
     * Initialiserer signal generatoren
     * @return true hvis initialisering lykkedes
     */
    bool begin();

    /** Starter signal udsendelse */
    void start();

    /** Stopper signal udsendelse */
    void stop();

    /** Måler strøm og genstarter efter overstrøm (kaldes i loop) */
    void update();

    /** Nulstiller fejl og starter signalet igen */
    void reset();

    bool isRunning() const { return _running; }
    SenderState getState() const { return _state; }
    String getStateString() const;

    /** Er der en strømsensor? Uden den er strømmen ukendt (0). */
    bool hasCurrentSensor() const { return _mvPerAmp > 0; }

    /** Strøm i kablet i mA */
    float getCurrentMA() const { return _currentMA; }

    bool isOvercurrent() const { return _currentMA > CURRENT_MAX_MA; }

    /** false hvis strømmen er så lav, at kablet nok er brudt */
    bool isWireOk() const;

    unsigned long getRuntime() const;
    unsigned long getCycleCount() const { return _cycleCount; }

private:
    volatile bool _running;
    bool _initialized;
    volatile SenderState _state;

    // Bruges af interruptet
    hw_timer_t* _timer;
    portMUX_TYPE _mux;
    int8_t _levels[PERIMETER_CODE_TICKS];
    volatile int _tick;
    volatile unsigned long _cycleCount;
    volatile unsigned long _startTime;

    // Strømmåling
    float _mvPerAmp;        // 0 = ingen sensor
    float _restMv;          // Spænding uden strøm
    float _restVariance;    // Målestøj uden strøm
    float _currentMA;
    double _sumSquares;
    int _sampleCount;
    unsigned long _lastCurrentCheck;

    // Genstart efter overstrøm
    unsigned long _overcurrentTime;
    int _restartCount;

    static void onTimer(void* arg);
    void startOutput();
    void detectCurrentSensor();
    void checkCurrent();
};

#endif // SIGNAL_GENERATOR_H
