#ifndef ODOMETRY_H
#define ODOMETRY_H

#include <Arduino.h>
#include "../config/Config.h"
#include "../hardware/Motors.h"
#include "../hardware/IMU.h"

/**
 * Odometry klasse - Anslår robottens position
 *
 * Robotten har ingen hjulsensorer. Positionen beregnes ud fra motorernes
 * hastighed (kalibreret fart) og IMU'ens retning. Hjulspin og modstand i
 * græsset kan ikke ses, så fejlen vokser med den kørte afstand.
 */
class Odometry {
public:
    /**
     * Opdatér positionen. Kaldes lige efter hver imu.update().
     */
    void update(Motors& motors, IMU& imu);

    /** Sæt den nuværende position til 0,0 */
    void resetPosition() { setPosition(0, 0); }
    void setPosition(float newX, float newY) { x = newX; y = newY; }

    /** Position i cm. Y er retning 0 grader, X er 90 grader med uret. */
    float getX() const { return x; }
    float getY() const { return y; }

    /** Samlet kørt afstand, også baglæns (cm) */
    float getDistance() const { return distance; }

    /** Måling af farten: nulstil, kør ligeud og sammenlign med et målebånd */
    void resetTrip() { trip = 0; }
    float getTrip() const { return trip; }

private:
    volatile float x = 0, y = 0;
    volatile float distance = 0;
    volatile float trip = 0;
    unsigned long lastUpdate = 0;
    unsigned long stoppedSince = 0;
    bool stopped = false;
};

#endif // ODOMETRY_H
