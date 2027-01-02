#include "SafetySensors.h"
#include "../system/Settings.h"
#include <Wire.h>

// MCP23017 registre (IOCON.BANK = 0)
static const uint8_t REG_IODIRA = 0x00;
static const uint8_t REG_IODIRB = 0x01;
static const uint8_t REG_IPOLA = 0x02;
static const uint8_t REG_GPPUA = 0x0C;  // Herfra og 8 frem: GPPUA, GPPUB, INTF, INTCAP, GPIOA, GPIOB
static const uint8_t REG_GPPUB = 0x0D;
static const uint8_t REG_OLATA = 0x14;
static const uint8_t GPIOA_OFFSET = 6;

// De to målepunkter på kæden har modstand til GND udenfor. Resten har pull-up.
static const uint8_t CHAIN_PINS = (1 << EXPANDER_STOP) | (1 << EXPANDER_LIFT);
static const uint8_t PULLUP_A = (uint8_t)~CHAIN_PINS;
static const uint8_t PULLUP_B = 0xFF;

static const uint8_t TRIP_COUNT = 2;             // Så mange ens målinger udløser
static const uint8_t RELEASE_COUNT = 5;          // Så mange frigiver igen
static const uint8_t MAX_FAILURES = 3;           // Så mange mislykkede aflæsninger i træk
static const unsigned long RETRY_INTERVAL = 250; // Et forsøg kan vente på bussen, så skån loop() (ms)

void SafetySensors::Contact::add(bool reading) {
    if (reading == ok) {
        count = 0;
    } else if (++count >= (reading ? RELEASE_COUNT : TRIP_COUNT)) {
        ok = reading;
        count = 0;
    }
}

void SafetySensors::begin() {
    for (int i = 0; i < RELEASE_COUNT + MAX_FAILURES; i++) {
        lastPoll = millis() - RETRY_INTERVAL;
        update(false);
    }
    if (!contact) {
        // Uden modulet skal robotten køre som før, medmindre noget er slået til
        uint8_t pins;
        configured = configure();
        contact = configured && read(pins);
    }
    if (isEnabled() && !contact) {
        Serial.println("[Safety] MCP23017 NOT found - robot will not drive");
    } else {
        Serial.println(contact ? "[Safety] MCP23017 found" : "[Safety] No safety sensors");
    }
}

bool SafetySensors::isEnabled() const {
    return settings.stopButton || settings.liftSensor || settings.bumper;
}

void SafetySensors::update(bool driving) {
    unsigned long now = millis();

    if (!isEnabled()) {
        // Skal læses forfra, hvis der slås noget til
        stop.ok = lift.ok = bumperLeft.ok = bumperRight.ok = false;
        problem = nullptr;
        bumperFreeTime = now;
        return;
    }

    if (now - lastPoll >= (failures >= MAX_FAILURES ? RETRY_INTERVAL : SAFETY_POLL_INTERVAL)) {
        lastPoll = now;

        uint8_t pins;
        if (!configured) {
            configured = configure();
        }
        if (configured && read(pins)) {
            failures = 0;
            contact = true;
            stop.add(pins & (1 << EXPANDER_STOP));
            lift.add(pins & (1 << EXPANDER_LIFT));
            bumperLeft.add(!(pins & (1 << EXPANDER_BUMPER_LEFT)));
            bumperRight.add(!(pins & (1 << EXPANDER_BUMPER_RIGHT)));
        } else {
            // Modulet har måske været uden strøm og glemt sin opsætning
            configured = false;
            if (failures < MAX_FAILURES && ++failures == MAX_FAILURES) {
                contact = false;
                stop.ok = lift.ok = bumperLeft.ok = bumperRight.ok = false;
            }
        }
    }

    if (!driving || !(isBumperLeft() || isBumperRight())) {
        bumperFreeTime = now;
    }
    bumperStuck = now - bumperFreeTime > BUMPER_STUCK_TIME;
    problem = findProblem();
}

const char* SafetySensors::findProblem() const {
    if (!contact) {
        return "Ingen kontakt til sikkerhedssensorerne";
    }
    if (settings.stopButton && !stop.ok) {
        return "Stopknappen er trykket ind, eller en ledning er af";
    }
    if (settings.liftSensor && !lift.ok) {
        return "Robotten er løftet, eller en ledning til løftekontakten er af";
    }
    if (bumperStuck) {
        return "Kofangeren bliver ved med at være trykket ind. Tjek den og ledningen";
    }
    return nullptr;
}

bool SafetySensors::isBumperLeft() const {
    return settings.bumper && !bumperLeft.ok;
}

bool SafetySensors::isBumperRight() const {
    return settings.bumper && !bumperRight.ok;
}

ContactState SafetySensors::state(bool enabled, const Contact& c) const {
    if (!enabled) return CONTACT_OFF;
    if (!contact) return CONTACT_UNKNOWN;
    return c.ok ? CONTACT_OK : CONTACT_ACTIVE;
}

ContactState SafetySensors::getStop() const {
    return state(settings.stopButton, stop);
}

ContactState SafetySensors::getLift() const {
    // Løftekontakten sidder efter stopknappen, og er uden spænding når den er trykket
    ContactState result = state(settings.liftSensor, lift);
    return result == CONTACT_ACTIVE && getStop() == CONTACT_ACTIVE ? CONTACT_UNKNOWN : result;
}

ContactState SafetySensors::getBumperLeft() const {
    return state(settings.bumper, bumperLeft);
}

ContactState SafetySensors::getBumperRight() const {
    return state(settings.bumper, bumperRight);
}

const char* SafetySensors::stateName(ContactState state) {
    switch (state) {
        case CONTACT_OFF:    return "off";
        case CONTACT_OK:     return "ok";
        case CONTACT_ACTIVE: return "active";
        default:             return "unknown";
    }
}

bool SafetySensors::configure() {
    return writeRegister(REG_IODIRA, 0xFF) && writeRegister(REG_IODIRB, 0xFF) &&
           writeRegister(REG_IPOLA, 0) && writeRegister(REG_OLATA, 0) &&
           writeRegister(REG_GPPUA, PULLUP_A) && writeRegister(REG_GPPUB, PULLUP_B);
}

bool SafetySensors::read(uint8_t& pins) {
    // Træk målepunkterne kort til GND. Er der ingen ledning på, bliver de
    // hængende lavt og læses som udløst i stedet for tilfældigt.
    if (!writeRegister(REG_IODIRA, (uint8_t)~CHAIN_PINS) || !writeRegister(REG_IODIRA, 0xFF)) {
        return false;
    }

    uint8_t data[8];
    Wire.beginTransmission(EXPANDER_ADDR);
    Wire.write(REG_GPPUA);
    if (Wire.endTransmission(false) != 0) {
        return false;
    }
    Wire.requestFrom((uint8_t)EXPANDER_ADDR, (uint8_t)sizeof(data));
    for (uint8_t& value : data) {
        if (!Wire.available()) {
            return false;
        }
        value = Wire.read();
    }

    // Passer opsætningen ikke, er modulet genstartet eller bussen forstyrret
    if (data[0] != PULLUP_A || data[1] != PULLUP_B) {
        return false;
    }
    pins = data[GPIOA_OFFSET];
    return true;
}

bool SafetySensors::writeRegister(uint8_t reg, uint8_t value) {
    Wire.beginTransmission(EXPANDER_ADDR);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}
