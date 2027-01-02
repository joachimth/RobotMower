#include "Odometry.h"
#include "../hardware/WheelSensors.h"
#include "../system/Settings.h"

static const unsigned long COAST_TIME = 500; // Motorerne er slukket, men robotten ruller måske (ms)

void Odometry::update(Motors& motors, IMU& imu) {
    unsigned long now = millis();
    unsigned long elapsed = now - lastUpdate;
    lastUpdate = now;

    int leftSpeed = motors.getLeftSpeed();
    int rightSpeed = motors.getRightSpeed();
    wheelSensors.update(leftSpeed, rightSpeed, elapsed);
    int leftStep = wheelSensors.getLeftStep();
    int rightStep = wheelSensors.getRightStep();

    bool powered = motors.isMoving();
    if (powered) {
        poweredTime = now;
    }
    if (powered || leftStep != 0 || rightStep != 0) {
        movedTime = now;
    }
    imu.setStationary(now - movedTime > COAST_TIME);

    // Skubbes robotten med hånden, kendes retningen ikke
    if (now - poweredTime > COAST_TIME) {
        return;
    }

    float estimate = 0;
    if (powered && elapsed <= 1000) {
        float cmPerSecPerPwm = settings.cruiseCmPerSec / MOTOR_CRUISE_SPEED;
        estimate = (leftSpeed + rightSpeed) / 2.0f * cmPerSecPerPwm * elapsed / 1000.0f;
    }
    estimatedTrip = estimatedTrip + estimate;
    leftPulses = leftPulses + leftStep;
    rightPulses = rightPulses + rightStep;

    float step = wheelSensors.isInUse() ? (leftStep + rightStep) / 2.0f * settings.cmPerPulse : estimate;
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

void Odometry::resetTrip() {
    trip = 0;
    estimatedTrip = 0;
    leftPulses = 0;
    rightPulses = 0;
}
