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

    // Feltet der klippes, set fra startpunktet i startretningen
    volatile int fieldLength = FIELD_LENGTH_DEFAULT;      // cm frem
    volatile int fieldWidth = FIELD_WIDTH_DEFAULT;        // cm til siden
    volatile bool fieldLeft = false;                      // true = feltet ligger til venstre
    volatile bool crossPass = true;                       // Klip på tværs bagefter
    volatile int maxMinutes = MOWING_MAX_MINUTES;         // Pause efter så mange minutter

    // Målt fart ved MOTOR_CRUISE_SPEED (cm/s). Al positionsberegning bygger på den.
    volatile float cruiseCmPerSec = ESTIMATED_CRUISE_SPEED;

    // Ekstra hardware. Slået fra kører robotten som uden.
    volatile bool stopButton = false;
    volatile bool liftSensor = false;
    volatile bool bumper = false;
    volatile bool motorBattery = false;                   // INA260 modul
    volatile bool wheelSensors = false;                   // Virker efter genstart
    volatile float cmPerPulse = 0;                        // Måles i web, 0 = ikke målt

    /** Indlæs fra flash */
    void load();

    /** Begræns til gyldige værdier og gem i flash */
    void save();

private:
    void clamp();
};

extern Settings settings;

#endif // SETTINGS_H
