#include "Settings.h"
#include <Preferences.h>

Settings settings;

static const char* SETTINGS_NAMESPACE = "settings";

void Settings::apply(int newObstacleThreshold, int newCruiseSpeed, int newRowWidth) {
    obstacleThreshold = constrain(newObstacleThreshold, OBSTACLE_CRITICAL_DISTANCE + 5, 100);
    cruiseSpeed = constrain(newCruiseSpeed, MOTOR_SLOW_SPEED, MOTOR_MAX_SPEED);
    rowWidth = constrain(newRowWidth, 10, 100);
}

void Settings::load() {
    Preferences prefs;
    if (!prefs.begin(SETTINGS_NAMESPACE, true)) {
        return; // Intet gemt endnu
    }
    apply(prefs.getInt("obstacle", obstacleThreshold),
          prefs.getInt("cruise", cruiseSpeed),
          prefs.getInt("rowWidth", rowWidth));
    prefs.end();
}

void Settings::update(int newObstacleThreshold, int newCruiseSpeed, int newRowWidth) {
    apply(newObstacleThreshold, newCruiseSpeed, newRowWidth);

    Preferences prefs;
    if (prefs.begin(SETTINGS_NAMESPACE, false)) {
        prefs.putInt("obstacle", obstacleThreshold);
        prefs.putInt("cruise", cruiseSpeed);
        prefs.putInt("rowWidth", rowWidth);
        prefs.end();
    }
}
