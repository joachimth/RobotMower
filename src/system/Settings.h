#ifndef SETTINGS_H
#define SETTINGS_H

#include <Arduino.h>
#include "../config/Config.h"

/**
 * Indstillinger der kan ændres fra web interfacet og gemmes i flash.
 * Standardværdierne kommer fra Config.h.
 */
struct Settings {
    volatile int obstacleThreshold = OBSTACLE_THRESHOLD;  // cm
    volatile int cruiseSpeed = MOTOR_CRUISE_SPEED;        // PWM
    volatile int rowWidth = MOWING_PATTERN_WIDTH;         // cm

    /** Indlæs fra flash */
    void load();

    /** Begræns til gyldige værdier og gem i flash */
    void update(int newObstacleThreshold, int newCruiseSpeed, int newRowWidth);

private:
    void apply(int newObstacleThreshold, int newCruiseSpeed, int newRowWidth);
};

extern Settings settings;

#endif // SETTINGS_H
