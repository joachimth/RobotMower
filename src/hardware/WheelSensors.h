#ifndef WHEEL_SENSORS_H
#define WHEEL_SENSORS_H

#include <Arduino.h>
#include "../config/Config.h"

/**
 * WheelSensors - Tæller pulser fra en Hall-sensor på hvert drivhjul
 *
 * Én kanal pr. hjul. Retningen kendes fra motorernes fortegn. Højre sensor
 * sidder på GPIO 13, så ben og motordriver sættes op ved opstart: ændres
 * indstillingen, skal robotten genstartes.
 */
class WheelSensors {
public:
    /** Start tællingen, hvis sensorerne er slået til */
    void begin();

    /**
     * Hent nye pulser. Kaldes fra Odometry ved hver IMU opdatering.
     * @param leftSpeed, rightSpeed Motorernes hastighed med fortegn (PWM)
     * @param elapsed Tid siden sidste kald (ms)
     */
    void update(int leftSpeed, int rightSpeed, unsigned long elapsed);

    /** Slået til siden opstart */
    bool isActive() const { return active; }

    /** Slået til og målt op, så positionen bygger på dem */
    bool isInUse() const;

    /** Pulser med fortegn siden forrige update() */
    int getLeftStep() const { return left.step; }
    int getRightStep() const { return right.step; }

    /** Et hjul har fået strøm uden at dreje i kort tid: prøv at komme fri */
    bool isBlocked() const;

    /** Et hjul drejer slet ikke, eller sensoren er af. nullptr når alt er i orden. */
    const char* getProblem() const;

    /** Prøv igen efter en fejl */
    void clearProblem();

private:
    struct Wheel {
        uint32_t lastCount = 0;
        int step = 0;
        int direction = 1;
        volatile unsigned long silentTime = 0; // Tid med strøm på motoren uden pulser (ms)
        void update(uint32_t count, int speed, unsigned long elapsed);
    };

    volatile bool active = false;
    Wheel left, right;
};

extern WheelSensors wheelSensors;

#endif // WHEEL_SENSORS_H
