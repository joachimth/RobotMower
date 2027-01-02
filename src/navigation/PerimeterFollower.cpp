#include "PerimeterFollower.h"

static const int MAX_STEER = MOTOR_SLOW_SPEED - MOTOR_MIN_SPEED;
static const int MIN_STEER = 10;
static const float STEER_TIME = 1000.0;         // Tid fra svagt til fuldt udslag (ms)
static const unsigned long LOST_TIME = 30000;   // To fulde cirkler uden at finde kablet (ms)

void PerimeterFollower::begin(Motors* motors) {
    motorsPtr = motors;
    reset();
}

void PerimeterFollower::reset() {
    wireFound = false;
    wasOutside = false;
}

bool PerimeterFollower::update(bool outside) {
    unsigned long now = millis();

    if (!wireFound) {
        if (!outside) {
            motorsPtr->setSpeed(MOTOR_SLOW_SPEED, MOTOR_SLOW_SPEED);
            return true;
        }
        wireFound = true;
        wasOutside = true;
        sideSince = now;
    }

    if (outside != wasOutside) {
        wasOutside = outside;
        sideSince = now;
    }

    unsigned long timeOnSide = now - sideSince;
    if (timeOnSide > (outside ? PERIMETER_RECOVERY_TIMEOUT : LOST_TIME)) {
        motorsPtr->stop();
        return false;
    }

    // Styr hårdere jo længere der går, før kablet krydses igen. På lige
    // strækninger er det næsten ligeud, og i hjørner drejes der skarpt.
    float amount = min(1.0f, timeOnSide / STEER_TIME);
    int steer = MIN_STEER + (int)(amount * (MAX_STEER - MIN_STEER));

    if (outside && amount >= 1.0f) {
        motorsPtr->turnRight(MOTOR_SLOW_SPEED); // Ud over et hjørne: drej næsten på stedet
    } else if (outside) {
        motorsPtr->setSpeed(MOTOR_SLOW_SPEED + steer, MOTOR_SLOW_SPEED - steer);
    } else {
        motorsPtr->setSpeed(MOTOR_SLOW_SPEED - steer, MOTOR_SLOW_SPEED + steer);
    }
    return true;
}
