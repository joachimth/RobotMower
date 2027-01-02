#ifndef ODOMETRY_H
#define ODOMETRY_H

#include <Arduino.h>
#include "../config/Config.h"
#include "../hardware/Motors.h"
#include "../hardware/IMU.h"

/**
 * Odometry klasse - Beregner robottens position
 *
 * Retningen kommer fra IMU'en. Med hjulsensorer måles afstanden. Uden dem
 * anslås den ud fra motorernes hastighed (kalibreret fart), og så kan modstand
 * i græsset ikke ses. Hjulspin kan ikke ses i nogen af tilfældene.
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
    void resetTrip();
    float getTrip() const { return trip; }

    /** Samme strækning, anslået uden hjulsensorer (cm) og som pulser pr. hjul */
    float getEstimatedTrip() const { return estimatedTrip; }
    int getLeftPulses() const { return leftPulses; }
    int getRightPulses() const { return rightPulses; }

private:
    volatile float x = 0, y = 0;
    volatile float distance = 0;
    volatile float trip = 0;
    unsigned long lastUpdate = 0;
    volatile float estimatedTrip = 0;
    volatile int leftPulses = 0, rightPulses = 0;
    unsigned long poweredTime = 0;    // Sidst der var strøm på motorerne
    unsigned long movedTime = 0;      // Sidst robotten bevægede sig
};

#endif // ODOMETRY_H
