#include "WheelSensors.h"
#include "../system/Settings.h"

WheelSensors wheelSensors;

struct PulseCounter {
    volatile uint32_t count;
    volatile uint32_t lastTime;
};
static PulseCounter leftCounter, rightCounter;

static void IRAM_ATTR countPulse(PulseCounter* counter) {
    uint32_t now = micros();
    if (now - counter->lastTime >= WHEEL_MIN_PULSE_US) { // Støj fra motorerne
        counter->lastTime = now;
        counter->count = counter->count + 1;
    }
}

static void IRAM_ATTR onLeftPulse() { countPulse(&leftCounter); }
static void IRAM_ATTR onRightPulse() { countPulse(&rightCounter); }

void WheelSensors::begin() {
    if (!settings.wheelSensors) {
        return;
    }
    pinMode(WHEEL_LEFT_PIN, INPUT_PULLUP);
    pinMode(WHEEL_RIGHT_PIN, INPUT_PULLUP);
    left.lastCount = leftCounter.count;
    right.lastCount = rightCounter.count;
    attachInterrupt(digitalPinToInterrupt(WHEEL_LEFT_PIN), onLeftPulse, FALLING);
    attachInterrupt(digitalPinToInterrupt(WHEEL_RIGHT_PIN), onRightPulse, FALLING);
    clearProblem();
    active = true;
    Serial.println("[Wheels] Wheel sensors enabled");
}

void WheelSensors::Wheel::update(uint32_t count, int speed, unsigned long elapsed) {
    if (speed != 0) {
        direction = speed > 0 ? 1 : -1; // Ruller hjulet efter stop, er retningen den samme
    }
    int pulses = (int)(count - lastCount);
    lastCount = count;
    step = pulses * direction;

    // Ved lav fart (inderste hjul i en drejning) må hjulet gerne stå stille
    if (pulses > 0) {
        silentTime = 0;
    } else if (abs(speed) >= MOTOR_SLOW_SPEED && elapsed < 1000) {
        silentTime = silentTime + elapsed;
    }
}

void WheelSensors::update(int leftSpeed, int rightSpeed, unsigned long elapsed) {
    if (!active) {
        return;
    }
    left.update(leftCounter.count, leftSpeed, elapsed);
    right.update(rightCounter.count, rightSpeed, elapsed);
}

bool WheelSensors::isInUse() const {
    return active && settings.cmPerPulse > 0;
}

bool WheelSensors::isBlocked() const {
    return active && (left.silentTime > WHEEL_BLOCKED_TIME || right.silentTime > WHEEL_BLOCKED_TIME);
}

const char* WheelSensors::getProblem() const {
    if (!active) {
        return nullptr;
    }
    bool leftSilent = left.silentTime > WHEEL_SILENT_TIME;
    bool rightSilent = right.silentTime > WHEEL_SILENT_TIME;
    if (leftSilent && rightSilent) {
        return "Hjulene drejer ikke, eller hjulsensorerne er af";
    }
    if (leftSilent) {
        return "Venstre hjul drejer ikke, eller dets sensor er af";
    }
    if (rightSilent) {
        return "Højre hjul drejer ikke, eller dets sensor er af";
    }
    return nullptr;
}

void WheelSensors::clearProblem() {
    left.silentTime = 0;
    right.silentTime = 0;
}
