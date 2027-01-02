#include "Settings.h"
#include <Preferences.h>

Settings settings;

static const char* SETTINGS_NAMESPACE = "settings";

void Settings::clamp() {
    obstacleThreshold = constrain((int)obstacleThreshold, OBSTACLE_CRITICAL_DISTANCE + 5, 100);
    cruiseSpeed = constrain((int)cruiseSpeed, MOTOR_SLOW_SPEED, MOTOR_MAX_SPEED);
    rowWidth = constrain((int)rowWidth, 10, 100);
    fieldLength = constrain((int)fieldLength, 100, FIELD_SIZE_MAX);
    fieldWidth = constrain((int)fieldWidth, 30, FIELD_SIZE_MAX);
    maxMinutes = constrain((int)maxMinutes, 5, 240);
    float speed = cruiseCmPerSec;
    cruiseCmPerSec = (speed >= 5.0f && speed <= 100.0f) ? speed : ESTIMATED_CRUISE_SPEED;
    float pulse = cmPerPulse;
    cmPerPulse = (pulse > 0.0f && pulse <= WHEEL_MAX_CM_PER_PULSE) ? pulse : 0.0f;
}

void Settings::load() {
    Preferences prefs;
    if (!prefs.begin(SETTINGS_NAMESPACE, true)) {
        return; // Intet gemt endnu
    }
    obstacleThreshold = prefs.getInt("obstacle", obstacleThreshold);
    cruiseSpeed = prefs.getInt("cruise", cruiseSpeed);
    rowWidth = prefs.getInt("rowWidth", rowWidth);
    fieldLength = prefs.getInt("fieldLen", fieldLength);
    fieldWidth = prefs.getInt("fieldWid", fieldWidth);
    fieldLeft = prefs.getBool("fieldLeft", fieldLeft);
    crossPass = prefs.getBool("crossPass", crossPass);
    maxMinutes = prefs.getInt("maxMin", maxMinutes);
    cruiseCmPerSec = prefs.getFloat("cmPerSec", cruiseCmPerSec);
    stopButton = prefs.getBool("stopBtn", stopButton);
    liftSensor = prefs.getBool("lift", liftSensor);
    bumper = prefs.getBool("bumper", bumper);
    motorBattery = prefs.getBool("motorBatt", motorBattery);
    wheelSensors = prefs.getBool("wheels", wheelSensors);
    cmPerPulse = prefs.getFloat("cmPerPulse", cmPerPulse);
    prefs.end();
    clamp();
}

void Settings::save() {
    clamp();

    Preferences prefs;
    if (prefs.begin(SETTINGS_NAMESPACE, false)) {
        prefs.putInt("obstacle", obstacleThreshold);
        prefs.putInt("cruise", cruiseSpeed);
        prefs.putInt("rowWidth", rowWidth);
        prefs.putInt("fieldLen", fieldLength);
        prefs.putInt("fieldWid", fieldWidth);
        prefs.putBool("fieldLeft", fieldLeft);
        prefs.putBool("crossPass", crossPass);
        prefs.putInt("maxMin", maxMinutes);
        prefs.putFloat("cmPerSec", cruiseCmPerSec);
        prefs.putBool("stopBtn", stopButton);
        prefs.putBool("lift", liftSensor);
        prefs.putBool("bumper", bumper);
        prefs.putBool("motorBatt", motorBattery);
        prefs.putBool("wheels", wheelSensors);
        prefs.putFloat("cmPerPulse", cmPerPulse);
        prefs.end();
    }
}
