#include "SignalGenerator.h"

// ============================================================================
// CONSTRUCTOR
// ============================================================================

SignalGenerator::SignalGenerator()
    : _running(false)
    , _initialized(false)
    , _state(SENDER_OFF)
    , _ticksLeft(0)
    , _currentBitIndex(0)
    , _currentPolarity(true)
    , _currentMA(0)
    , _currentSampleIndex(0)
    , _lastCurrentCheck(0)
    , _startTime(0)
    , _cycleCount(0)
{
    memset(_currentSamples, 0, sizeof(_currentSamples));
}

// ============================================================================
// PUBLIC METHODS
// ============================================================================

bool SignalGenerator::begin() {
    if (_initialized) return true;

    Serial.println("[SignalGen] Initializing signal generator...");

    // Konfigurer PWM pins
    pinMode(DRIVER_PWM_A, OUTPUT);
    pinMode(DRIVER_PWM_B, OUTPUT);
    pinMode(DRIVER_ENABLE, OUTPUT);

    // Konfigurer strømmåling
    pinMode(CURRENT_SENSE_PIN, INPUT);

    // Konfigurer status LED
    pinMode(STATUS_LED_PIN, OUTPUT);
    digitalWrite(STATUS_LED_PIN, LOW);

    // PWM (ESP32 Arduino Core 3.x API)
    if (!ledcAttach(DRIVER_PWM_A, PWM_FREQUENCY, PWM_RESOLUTION) ||
        !ledcAttach(DRIVER_PWM_B, PWM_FREQUENCY, PWM_RESOLUTION)) {
        Serial.println("[SignalGen] ERROR: PWM setup failed");
        return false;
    }

    // Start med output off
    outputOff();

    // Disable driver
    digitalWrite(DRIVER_ENABLE, LOW);

    // Signalet skifter hvert 208 us, hvilket loop() ikke kan ramme. En timer
    // vækker derfor en task med høj prioritet, som sætter udgangen.
    _mutex = xSemaphoreCreateMutex();
    if (_mutex == nullptr ||
        xTaskCreatePinnedToCore(signalTask, "signal", 4096, this, configMAX_PRIORITIES - 2, &_task, 1) != pdPASS) {
        Serial.println("[SignalGen] ERROR: Could not start signal task");
        return false;
    }
    _timer = timerBegin(1000000); // 1 MHz = 1 us pr. tick
    if (_timer == nullptr) {
        Serial.println("[SignalGen] ERROR: Could not start timer");
        return false;
    }
    timerAttachInterruptArg(_timer, &SignalGenerator::onTimer, this);
    timerAlarm(_timer, SIGNAL_BIT_DURATION_US, true, 0);

    _initialized = true;
    _state = SENDER_OFF;

    Serial.println("[SignalGen] Initialization complete");
    return true;
}

void SignalGenerator::start() {
    if (!_initialized) {
        Serial.println("[SignalGen] ERROR: Not initialized!");
        return;
    }

    if (_running) {
        Serial.println("[SignalGen] Already running");
        return;
    }

    Serial.println("[SignalGen] Starting signal output...");

    _state = SENDER_STARTING;
    _currentBitIndex = 0;
    _currentPolarity = true;
    _cycleCount = 0;

    // Enable driver
    digitalWrite(DRIVER_ENABLE, HIGH);
    delay(10);  // Vent på driver stabilisering

    // Start signal
    xSemaphoreTake(_mutex, portMAX_DELAY);
    _startTime = millis();
    _ticksLeft = 0;
    _state = SENDER_RUNNING;
    _running = true;
    xSemaphoreGive(_mutex);

    // Tænd status LED
    digitalWrite(STATUS_LED_PIN, HIGH);

    Serial.println("[SignalGen] Signal output started");
}

void SignalGenerator::stop() {
    if (!_running) return;

    Serial.println("[SignalGen] Stopping signal output...");

    // Stop output. Mutex sikrer at signal task'en ikke tænder igen bagefter.
    xSemaphoreTake(_mutex, portMAX_DELAY);
    _running = false;
    _state = SENDER_OFF;
    outputOff();
    xSemaphoreGive(_mutex);

    // Disable driver
    digitalWrite(DRIVER_ENABLE, LOW);

    // Sluk status LED
    digitalWrite(STATUS_LED_PIN, LOW);

    Serial.println("[SignalGen] Signal output stopped");
}

void SignalGenerator::update() {
    if (!_initialized) return;

    // Opdater strømmåling
    unsigned long now = millis();
    if (now - _lastCurrentCheck >= CURRENT_CHECK_INTERVAL) {
        updateCurrentReading();
        _lastCurrentCheck = now;

        // Tjek for overstrøm
        if (_running) {
            checkOvercurrent();
        }
    }
}

String SignalGenerator::getStateString() const {
    switch (_state) {
        case SENDER_OFF:         return "OFF";
        case SENDER_STARTING:    return "STARTING";
        case SENDER_RUNNING:     return "RUNNING";
        case SENDER_ERROR:       return "ERROR";
        case SENDER_OVERCURRENT: return "OVERCURRENT";
        default:                 return "UNKNOWN";
    }
}

void SignalGenerator::reset() {
    Serial.println("[SignalGen] Resetting...");

    stop();
    _state = SENDER_OFF;
    _currentMA = 0;
    _cycleCount = 0;

    // Nulstil strømsamples
    memset(_currentSamples, 0, sizeof(_currentSamples));
    _currentSampleIndex = 0;
}

unsigned long SignalGenerator::getRuntime() const {
    if (!_running || _startTime == 0) return 0;
    return millis() - _startTime;
}

// ============================================================================
// PRIVATE METHODS
// ============================================================================

void ARDUINO_ISR_ATTR SignalGenerator::onTimer(void* arg) {
    BaseType_t higherPriorityTaskWoken = pdFALSE;
    vTaskNotifyGiveFromISR(static_cast<SignalGenerator*>(arg)->_task, &higherPriorityTaskWoken);
    portYIELD_FROM_ISR(higherPriorityTaskWoken);
}

void SignalGenerator::signalTask(void* arg) {
    SignalGenerator* self = static_cast<SignalGenerator*>(arg);
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (!self->_running) {
            continue;
        }
        xSemaphoreTake(self->_mutex, portMAX_DELAY);
        if (self->_running) {
            self->generateNextBit();
        }
        xSemaphoreGive(self->_mutex);
    }
}

// Kaldes hvert SIGNAL_BIT_DURATION_US (208 us)
void SignalGenerator::generateNextBit() {
    if (_ticksLeft > 0) {
        _ticksLeft--;
        return;
    }

    // Halvperioden er 208 us for et 1-tal og 416 us for et 0
    _ticksLeft = (SIGNAL_CODE[_currentBitIndex] == 1) ? 0 : 1;

    if (_currentPolarity) {
        // Positiv halvperiode: B lav, A høj
        ledcWrite(DRIVER_PWM_B, 0);
        ledcWrite(DRIVER_PWM_A, SIGNAL_DUTY_CYCLE);
    } else {
        // Negativ halvperiode: A lav, B høj
        ledcWrite(DRIVER_PWM_A, 0);
        ledcWrite(DRIVER_PWM_B, SIGNAL_DUTY_CYCLE);

        // Gå til næste bit efter fuld periode
        _currentBitIndex++;
        if (_currentBitIndex >= SIGNAL_CODE_LENGTH) {
            _currentBitIndex = 0;
            _cycleCount = _cycleCount + 1;
        }
    }

    _currentPolarity = !_currentPolarity;
}

void SignalGenerator::outputOff() {
    ledcWrite(DRIVER_PWM_A, 0);
    ledcWrite(DRIVER_PWM_B, 0);
}

void SignalGenerator::updateCurrentReading() {
    // Læs ADC værdi
    int adcValue = analogRead(CURRENT_SENSE_PIN);

    // Konverter til spænding (mV)
    float voltage_mV = (adcValue / 4095.0) * 3300.0;

    // Konverter til strøm (mA) - baseret på ACS712-5A sensor
    // Output er 2.5V ved 0A, 185mV per A
    float current_mA = (voltage_mV - CURRENT_SENSE_OFFSET) / (CURRENT_SENSE_MV_PER_A / 1000.0);

    // Gem i samples array
    _currentSamples[_currentSampleIndex] = abs(current_mA);
    _currentSampleIndex = (_currentSampleIndex + 1) % CURRENT_SAMPLES;

    // Beregn gennemsnit
    float sum = 0;
    for (int i = 0; i < CURRENT_SAMPLES; i++) {
        sum += _currentSamples[i];
    }
    _currentMA = sum / CURRENT_SAMPLES;

    #if DEBUG_CURRENT
    static unsigned long lastDebug = 0;
    if (millis() - lastDebug >= 5000) {
        Serial.printf("[SignalGen] Current: %.1f mA (ADC: %d, V: %.1f mV)\n",
                     _currentMA, adcValue, voltage_mV);
        lastDebug = millis();
    }
    #endif
}

void SignalGenerator::checkOvercurrent() {
    if (_currentMA > CURRENT_MAX_MA) {
        Serial.printf("[SignalGen] OVERCURRENT! %.1f mA > %d mA\n",
                     _currentMA, CURRENT_MAX_MA);

        #if OVERCURRENT_SHUTDOWN
        stop();
        _state = SENDER_OVERCURRENT;
        Serial.println("[SignalGen] Emergency shutdown due to overcurrent!");
        #endif
    } else if (_currentMA > CURRENT_WARNING_MA) {
        Serial.printf("[SignalGen] Current warning: %.1f mA\n", _currentMA);
    }
}
