#include "Odometry.h"
#include "../system/Settings.h"

static const unsigned long COAST_TIME = 500; // Motorerne er slukket, men robotten ruller måske (ms)

void Odometry::update(Motors& motors, IMU& imu) {
    unsigned long now = millis();
    float dt = (now - lastUpdate) / 1000.0f;
    lastUpdate = now;

    if (motors.isMoving()) {
        stopped = false;
    } else if (!stopped) {
        stopped = true;
        stoppedSince = now;
    }
    imu.setStationary(stopped && now - stoppedSince > COAST_TIME);

    if (stopped || dt > 1.0f) {
        return;
    }

    float cmPerSecPerPwm = settings.cruiseCmPerSec / MOTOR_CRUISE_SPEED;
    float step = (motors.getLeftSpeed() + motors.getRightSpeed()) / 2.0f * cmPerSecPerPwm * dt;
    float heading = imu.getHeading() * PI / 180.0f;

    x = x + step * sinf(heading);
    y = y + step * cosf(heading);
    distance = distance + fabsf(step);
    trip = trip + step;
}

void Odometry::resetPosition() {
    x = 0;
    y = 0;
}
