#include "SignalGenerator.h"
#include <soc/gpio_reg.h>

static const uint32_t MASK_A = 1UL << DRIVER_PIN_A;
static const uint32_t MASK_B = 1UL << DRIVER_PIN_B;

SignalGenerator::SignalGenerator()
    : _running(false)
    , _initialized(false)
    , _state(SENDER_OFF)
    , _timer(nullptr)
    , _mux(portMUX_INITIALIZER_UNLOCKED)
    , _tick(0)
    , _cycleCount(0)
    , _startTime(0)
    , _mvPerAmp(0)
    , _restMv(0)
    , _restVariance(0)
    , _currentMA(0)
    , _sumSquares(0)
    , _sampleCount(0)
    , _lastCurrentCheck(0)
    , _overcurrentTime(0)
    , _restartCount(0)
{
    perimeterBuildLevels(_levels);
}

// ============================================================================
// PUBLIC METHODS
// ============================================================================

bool SignalGenerator::begin() {
    if (_initialized) return true;

    Serial.println("[SignalGen] Initializing signal generator...");

    pinMode(DRIVER_PIN_A, OUTPUT);
    pinMode(DRIVER_PIN_B, OUTPUT);
    pinMode(DRIVER_ENABLE, OUTPUT);
    digitalWrite(DRIVER_PIN_A, LOW);
    digitalWrite(DRIVER_PIN_B, LOW);
    digitalWrite(DRIVER_ENABLE, LOW);

    pinMode(STATUS_LED_PIN, OUTPUT);
    digitalWrite(STATUS_LED_PIN, LOW);

    detectCurrentSensor();

    _timer = timerBegin(1000000); // 1 MHz = 1 us pr. tick
    if (_timer == nullptr) {
        Serial.println("[SignalGen] ERROR: Could not start timer");
        return false;
    }
    timerAttachInterruptArg(_timer, &SignalGenerator::onTimer, this);
    timerAlarm(_timer, PERIMETER_TICK_US, true, 0);

    _initialized = true;
    Serial.println("[SignalGen] Initialization complete");
    return true;
}

void SignalGenerator::start() {
    _restartCount = 0;
    startOutput();
}

void SignalGenerator::startOutput() {
    if (!_initialized || _running) return;

    digitalWrite(DRIVER_ENABLE, HIGH);
    digitalWrite(STATUS_LED_PIN, HIGH);

    portENTER_CRITICAL(&_mux);
    _tick = 0;
    _cycleCount = 0;
    _startTime = millis();
    _state = SENDER_RUNNING;
    _running = true;
    portEXIT_CRITICAL(&_mux);

    Serial.println("[SignalGen] Signal output started");
}

void SignalGenerator::stop() {
    // Låsen sikrer at interruptet ikke tænder udgangen igen bagefter
    portENTER_CRITICAL(&_mux);
    _running = false;
    _state = SENDER_OFF;
    REG_WRITE(GPIO_OUT_W1TC_REG, MASK_A | MASK_B);
    portEXIT_CRITICAL(&_mux);

    digitalWrite(DRIVER_ENABLE, LOW);
    digitalWrite(STATUS_LED_PIN, LOW);
    _currentMA = 0;

    Serial.println("[SignalGen] Signal output stopped");
}

void SignalGenerator::reset() {
    Serial.println("[SignalGen] Resetting...");
    stop();
    start();
}

void SignalGenerator::update() {
    if (!_initialized) return;

    checkCurrent();

    if (_state == SENDER_OVERCURRENT && _restartCount < AUTO_RESTART_MAX &&
        millis() - _overcurrentTime >= AUTO_RESTART_DELAY) {
        _restartCount++;
        Serial.printf("[SignalGen] Restart after overcurrent, attempt %d of %d\n", _restartCount, AUTO_RESTART_MAX);
        startOutput();
    }

    // Kører det stabilt igen, gælder forsøgene forfra
    if (_restartCount > 0 && _running && getRuntime() > 60000) {
        _restartCount = 0;
    }
}

String SignalGenerator::getStateString() const {
    switch (_state) {
        case SENDER_OFF:         return "OFF";
        case SENDER_RUNNING:     return "RUNNING";
        case SENDER_OVERCURRENT: return "OVERCURRENT";
        default:                 return "UNKNOWN";
    }
}

bool SignalGenerator::isWireOk() const {
    return !hasCurrentSensor() || !_running || getRuntime() < 2000 || _currentMA >= CURRENT_WIRE_MIN_MA;
}

unsigned long SignalGenerator::getRuntime() const {
    return _running ? millis() - _startTime : 0;
}

// ============================================================================
// PRIVATE METHODS
// ============================================================================

void ARDUINO_ISR_ATTR SignalGenerator::onTimer(void* arg) {
    SignalGenerator* self = static_cast<SignalGenerator*>(arg);

    portENTER_CRITICAL_ISR(&self->_mux);
    if (self->_running) {
        bool forward = self->_levels[self->_tick] > 0;
        REG_WRITE(GPIO_OUT_W1TC_REG, forward ? MASK_B : MASK_A);
        REG_WRITE(GPIO_OUT_W1TS_REG, forward ? MASK_A : MASK_B);

        self->_tick = self->_tick + 1;
        if (self->_tick >= PERIMETER_CODE_TICKS) {
            self->_tick = 0;
            self->_cycleCount = self->_cycleCount + 1;
        }
    }
    portEXIT_CRITICAL_ISR(&self->_mux);
}

// Kaldes før der er strøm i kablet
void SignalGenerator::detectCurrentSensor() {
    const int SAMPLES = 500;
    double sum = 0;
    double sumSquares = 0;
    for (int i = 0; i < SAMPLES; i++) {
        double value = analogReadMilliVolts(CURRENT_SENSE_PIN);
        sum += value;
        sumSquares += value * value;
        delayMicroseconds(200);
    }
    _restMv = sum / SAMPLES;
    _restVariance = max(0.0, sumSquares / SAMPLES - (double)_restMv * _restMv);

    if (CURRENT_SENSE_FB) {
        _mvPerAmp = CURRENT_FB_MV_PER_A;
    } else if (_restMv > CURRENT_ACS_MIN_MV && _restMv < CURRENT_ACS_MAX_MV) {
        _mvPerAmp = CURRENT_ACS_MV_PER_A;
    }

    if (hasCurrentSensor()) {
        Serial.printf("[SignalGen] Current sensor found, %.0f mV at rest\n", _restMv);
    } else {
        Serial.printf("[SignalGen] No current sensor (%.0f mV) - adjust max 1 A with a multimeter\n", _restMv);
    }
}

void SignalGenerator::checkCurrent() {
    if (!hasCurrentSensor()) return;

    // Strømmen skifter retning hele tiden, så der regnes effektivværdi (RMS)
    // over mange målinger fordelt på tilfældige steder i mønsteret
    for (int i = 0; i < 4; i++) {
        double value = analogReadMilliVolts(CURRENT_SENSE_PIN) - _restMv;
        _sumSquares += value * value;
        _sampleCount++;
    }
    if (millis() - _lastCurrentCheck < CURRENT_CHECK_INTERVAL) {
        return;
    }
    _lastCurrentCheck = millis();

    double meanSquare = max(0.0, _sumSquares / _sampleCount - _restVariance);
    float measured = sqrt(meanSquare) / _mvPerAmp * 1000.0;
    _sumSquares = 0;
    _sampleCount = 0;

    if (!_running) {
        _currentMA = 0;
        return;
    }
    _currentMA += 0.5 * (measured - _currentMA);

    if (_currentMA > CURRENT_MAX_MA) {
        #if OVERCURRENT_SHUTDOWN
        Serial.printf("[SignalGen] OVERCURRENT! %.0f mA > %d mA - stopping\n", _currentMA, CURRENT_MAX_MA);
        stop();
        _state = SENDER_OVERCURRENT;
        _overcurrentTime = millis();
        #endif
    }
}
