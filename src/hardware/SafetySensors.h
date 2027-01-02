#ifndef SAFETY_SENSORS_H
#define SAFETY_SENSORS_H

#include <Arduino.h>
#include "../config/Config.h"

/** Hvad en kontakt melder */
enum ContactState {
    CONTACT_OFF,        // Ikke slået til i indstillingerne
    CONTACT_OK,         // Alt i orden
    CONTACT_ACTIVE,     // Udløst, eller ledningen er af
    CONTACT_UNKNOWN     // Kan ikke aflæses
};

/**
 * SafetySensors - Stopknap, løftekontakt og kofanger
 *
 * Kontakterne sidder på et MCP23017 modul på I2C bussen. Alle er sluttet, når
 * alt er i orden, så en afbrudt ledning ser ud som en udløst kontakt. Svarer
 * modulet ikke, regnes alt der er slået til for udløst.
 *
 * Stopknap og løftekontakt sidder i serie i relæets 5V, så kniven stopper uden
 * hjælp herfra. Firmwaren måler på kæden og sørger for, at kniven ikke starter
 * igen af sig selv, når kæden sluttes.
 */
class SafetySensors {
public:
    /** Find modulet og læs kontakterne. Kaldes efter imu.begin(), som starter I2C. */
    void begin();

    /**
     * Læs kontakterne. Kaldes i hvert loop().
     * @param driving Robotten kører selv. Bruges til at opdage en fastklemt kofanger.
     */
    void update(bool driving);

    /** Er mindst én kontakt slået til? */
    bool isEnabled() const;

    /** Blev modulet fundet ved seneste forsøg? */
    bool isFound() const { return contact; }

    /** Hvorfor robotten ikke må køre. nullptr når alt er i orden. */
    const char* getProblem() const { return problem; }

    /** Kofangeren er trykket ind eller kan ikke aflæses */
    bool isBumperLeft() const;
    bool isBumperRight() const;

    ContactState getStop() const;
    ContactState getLift() const;
    ContactState getBumperLeft() const;
    ContactState getBumperRight() const;

    static const char* stateName(ContactState state);

private:
    /** Filtrerer prel: udløses hurtigt, frigives langsomt */
    struct Contact {
        volatile bool ok = false;
        uint8_t count = 0;
        void add(bool reading);
    };

    bool configure();
    bool read(uint8_t& pins);
    bool writeRegister(uint8_t reg, uint8_t value);
    ContactState state(bool enabled, const Contact& c) const;
    const char* findProblem() const;

    Contact stop, lift, bumperLeft, bumperRight;
    volatile bool contact = false;
    bool configured = false;
    uint8_t failures = 0;
    unsigned long lastPoll = 0;
    unsigned long bumperFreeTime = 0;
    bool bumperStuck = false;
    const char* volatile problem = nullptr;
};

#endif // SAFETY_SENSORS_H
