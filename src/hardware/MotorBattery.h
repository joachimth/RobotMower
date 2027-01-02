#ifndef MOTOR_BATTERY_H
#define MOTOR_BATTERY_H

#include <Arduino.h>
#include "../config/Config.h"

/**
 * MotorBattery - Måler motorbatteriets spænding og knivens strøm
 *
 * Et INA260 modul på I2C bussen sidder mellem batteriets plus og knivens relæ.
 * Et LiPo batteri bliver farligt af at blive kørt fladt, så robotten holder
 * pause ved lav spænding og går i fejl ved kritisk. Svarer modulet ikke, mens
 * det er slået til, kører robotten ikke.
 */
class MotorBattery {
public:
    /** Kaldes efter imu.begin(), som starter I2C */
    void begin();

    /** Mål. Kaldes i hvert loop(). */
    void update();

    /** Hvorfor robotten ikke må køre. nullptr når alt er i orden. */
    const char* getProblem() const { return problem; }

    /** Batteriet skal oplades. Huskes, til der er sat et opladet batteri i. */
    bool isLow() const { return low; }

    float getVoltage() const { return voltage; }
    float getBladeCurrent() const { return current; }
    int getPercentage() const;

private:
    /** Sand når en tilstand har varet uafbrudt i et stykke tid */
    struct Sustained {
        unsigned long since = 0;
        bool active = false;
        bool check(bool condition, unsigned long duration);
    };

    bool configure();
    bool measure();
    bool readRegister(uint8_t reg, uint16_t& value);
    void clear();

    Sustained lowFor, criticalFor, currentFor;
    volatile float voltage = 0;
    volatile float current = 0;
    volatile bool low = false;
    bool critical = false;
    bool contact = false;
    bool configured = false;
    uint8_t failures = 0;
    unsigned long lastPoll = 0;
    const char* volatile problem = nullptr;
};

#endif // MOTOR_BATTERY_H
