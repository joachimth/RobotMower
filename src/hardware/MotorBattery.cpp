#include "MotorBattery.h"
#include "../system/Settings.h"
#include <Wire.h>

// INA260 registre, 16 bit med højeste byte først
static const uint8_t REG_CONFIG = 0x00;
static const uint8_t REG_CURRENT = 0x01;         // 1,25 mA pr. trin, med fortegn
static const uint8_t REG_VOLTAGE = 0x02;         // 1,25 mV pr. trin
static const uint8_t REG_DIE_ID = 0xFF;
static const uint16_t CONFIG = 0x6527;           // Løbende måling, gennemsnit af 16
static const uint16_t DIE_ID = 0x2270;           // De nederste 4 bit er revisionen
static const float UNITS_PER_STEP = 0.00125;

static const uint8_t MAX_FAILURES = 3;           // Så mange mislykkede aflæsninger i træk
static const unsigned long RETRY_INTERVAL = 500; // Et forsøg kan vente på bussen, så skån loop() (ms)

bool MotorBattery::Sustained::check(bool condition, unsigned long duration) {
    unsigned long now = millis();
    if (!condition) {
        active = false;
        return false;
    }
    if (!active) {
        active = true;
        since = now;
    }
    return now - since >= duration;
}

void MotorBattery::clear() {
    lowFor = criticalFor = currentFor = Sustained();
    low = critical = contact = false;
    voltage = current = 0;
}

void MotorBattery::begin() {
    clear();
    if (!settings.motorBattery) {
        return;
    }
    configured = configure();
    delay(50); // Den første måling er klar efter 35 ms
    lastPoll = millis() - MOTOR_BATTERY_POLL_INTERVAL;
    update();
    Serial.println(contact ? "[MotorBattery] INA260 found" : "[MotorBattery] INA260 NOT found - robot will not drive");
}

void MotorBattery::update() {
    unsigned long now = millis();

    if (!settings.motorBattery) {
        if (contact || problem != nullptr) {
            clear();
        }
        problem = nullptr;
        return;
    }
    if (now - lastPoll < (failures >= MAX_FAILURES ? RETRY_INTERVAL : MOTOR_BATTERY_POLL_INTERVAL)) {
        return;
    }
    lastPoll = now;

    if (!configured) {
        configured = configure();
    }
    if (configured && measure()) {
        failures = 0;
        contact = true;
    } else {
        configured = false;
        if (failures < MAX_FAILURES && ++failures == MAX_FAILURES) {
            contact = false;
            voltage = current = 0;
        }
        if (contact) {
            return; // Et enkelt udfald: behold seneste måling
        }
    }

    if (!contact) {
        problem = "Ingen kontakt til måleren på motorbatteriet";
        return;
    }
    if (voltage < MOTOR_BATTERY_PRESENT) {
        problem = "Motorbatteriet er ikke tilsluttet, eller måleledningen er af";
        return;
    }

    // Spændingen stiger igen, når motorerne stopper, så et fladt batteri huskes
    if (voltage >= MOTOR_BATTERY_RECHARGED) {
        low = critical = false;
    }
    if (lowFor.check(voltage < MOTOR_BATTERY_LOW, MOTOR_BATTERY_LOW_TIME)) low = true;
    if (criticalFor.check(voltage < MOTOR_BATTERY_CRITICAL, MOTOR_BATTERY_CRITICAL_TIME)) low = critical = true;

    if (critical) {
        problem = "Motorbatteriet er fladt. Tag det af, og oplad det";
    } else if (currentFor.check(current > BLADE_CURRENT_MAX, BLADE_CURRENT_TIME)) {
        problem = "Kniven trækker for meget strøm. Se efter, om noget sidder fast";
    } else {
        problem = nullptr;
    }
}

int MotorBattery::getPercentage() const {
    float range = MOTOR_BATTERY_MAX_VOLTAGE - MOTOR_BATTERY_LOW;
    return constrain((int)((voltage - MOTOR_BATTERY_LOW) / range * 100), 0, 100);
}

bool MotorBattery::configure() {
    uint16_t id;
    if (!readRegister(REG_DIE_ID, id) || (id & 0xFFF0) != DIE_ID) {
        return false;
    }
    Wire.beginTransmission(MOTOR_BATTERY_ADDR);
    Wire.write(REG_CONFIG);
    Wire.write((uint8_t)(CONFIG >> 8));
    Wire.write((uint8_t)(CONFIG & 0xFF));
    return Wire.endTransmission() == 0;
}

bool MotorBattery::measure() {
    // Har modulet glemt opsætningen, er det genstartet eller bussen forstyrret
    uint16_t config, volts, amps;
    if (!readRegister(REG_CONFIG, config) || config != CONFIG ||
        !readRegister(REG_VOLTAGE, volts) || !readRegister(REG_CURRENT, amps)) {
        return false;
    }
    voltage = volts * UNITS_PER_STEP;
    current = fabsf((int16_t)amps * UNITS_PER_STEP); // Retningen afhænger af ledningerne
    return true;
}

bool MotorBattery::readRegister(uint8_t reg, uint16_t& value) {
    Wire.beginTransmission(MOTOR_BATTERY_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) {
        return false;
    }
    Wire.requestFrom((uint8_t)MOTOR_BATTERY_ADDR, (uint8_t)2);
    if (Wire.available() < 2) {
        return false;
    }
    value = (uint16_t)Wire.read() << 8;
    value |= Wire.read();
    return true;
}
