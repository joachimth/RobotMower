#include "CuttingMechanism.h"

CuttingMechanism::CuttingMechanism() {
    running = false;
    safetyLocked = true; // Start med safety lock aktiveret
    initialized = false;
    lastStartTime = 0;
    lastUseTime = 0;
}

bool CuttingMechanism::begin() {
    // Konfigurer relay pin som output
    pinMode(CUTTING_RELAY, OUTPUT);

    // Sikre at relay er OFF ved opstart
    digitalWrite(CUTTING_RELAY, LOW);

    initialized = true;

    Serial.println("[CuttingMechanism] Initialized successfully");
    Serial.println("[CuttingMechanism] Safety lock is ACTIVE - unlock before starting");

    return true;
}

void CuttingMechanism::update() {
    if (!safetyLocked && !running && millis() - lastUseTime > CUTTING_AUTO_LOCK_TIME) {
        setSafetyLock(true);
    }
}

bool CuttingMechanism::start() {
    if (!initialized) {
        return false;
    }

    portENTER_CRITICAL(&mux);
    bool wasRunning = running;
    if (!safetyLocked) {
        digitalWrite(CUTTING_RELAY, HIGH);
        running = true;
        lastStartTime = millis();
    }
    bool isOn = running;
    portEXIT_CRITICAL(&mux);

    if (isOn && !wasRunning) {
        Serial.println("[CuttingMechanism] Started");
    }
    return isOn;
}

unsigned long CuttingMechanism::getTimeSinceStart() {
    return millis() - lastStartTime;
}

void CuttingMechanism::stop() {
    if (!initialized) {
        return;
    }

    portENTER_CRITICAL(&mux);
    bool wasRunning = running;
    digitalWrite(CUTTING_RELAY, LOW);
    running = false;
    if (wasRunning) {
        lastUseTime = millis();
    }
    portEXIT_CRITICAL(&mux);

    if (wasRunning) {
        Serial.println("[CuttingMechanism] Stopped");
    }
}

bool CuttingMechanism::isRunning() {
    return running;
}

void CuttingMechanism::emergencyStop() {
    // Øjeblikkelig stop - ignorer safety lock
    portENTER_CRITICAL(&mux);
    digitalWrite(CUTTING_RELAY, LOW);
    running = false;
    safetyLocked = true; // Aktiver safety lock
    portEXIT_CRITICAL(&mux);

    Serial.println("[CuttingMechanism] !!! EMERGENCY STOP ACTIVATED !!!");
}

void CuttingMechanism::setSafetyLock(bool locked) {
    portENTER_CRITICAL(&mux);
    bool changed = safetyLocked != locked;
    safetyLocked = locked;
    lastUseTime = millis();
    if (locked) {
        // Hvis vi låser, stop automatisk
        digitalWrite(CUTTING_RELAY, LOW);
        running = false;
    }
    portEXIT_CRITICAL(&mux);

    if (!changed) {
        return;
    }
    if (locked) {
        Serial.println("[CuttingMechanism] Safety lock ACTIVATED");
    } else {
        Serial.println("[CuttingMechanism] Safety lock DEACTIVATED");
    }
}

bool CuttingMechanism::isSafetyLocked() {
    return safetyLocked;
}
