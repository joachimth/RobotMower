#include "PerimeterFollower.h"
#include "../utils/Math.h"

static const int MAX_STEER = MOTOR_SLOW_SPEED - MOTOR_MIN_SPEED;
static const int MIN_STEER = 10;
static const float STEER_TIME = 1000.0;         // Tid fra svagt til fuldt udslag (ms)
static const unsigned long LOST_TIME = 30000;   // To fulde cirkler uden at finde kablet (ms)
static const unsigned long PAUSE_TIME = 200;    // Så længe uden kald er et ophold (ms)

void PerimeterFollower::begin(Motors* motors) {
    motorsPtr = motors;
    reset();
}

void PerimeterFollower::reset() {
    wireFound = false;
    wasOutside = false;
    started = false;
    turned = 0;
    failure = "";
}

bool PerimeterFollower::update(bool outside, float heading) {
    unsigned long now = millis();

    if (!started) {
        started = true;
        startTime = lastUpdate = now;
        lastHeading = heading;
    }

    // Holdt robotten stille for en forhindring eller et mistet signal, tæller det ikke med
    unsigned long pause = now - lastUpdate;
    if (pause > PAUSE_TIME) {
        startTime += pause;
        sideSince += pause;
    }
    lastUpdate = now;

    if (now - startTime > RETURN_MAX_TIME) {
        return fail("Hjemkørslen tog for lang tid");
    }

    // En omgang rundt om haven er 360 grader, uanset havens form
    if (wireFound) {
        turned += MowerMath::angleDifference(lastHeading, heading);
    }
    lastHeading = heading;
    if (turned >= RETURN_MAX_LAPS * 360.0f) {
        return fail("Har fulgt kablet rundt uden at blive stoppet");
    }

    if (!wireFound) {
        if (!outside) {
            if (now - startTime > RETURN_SEARCH_TIMEOUT) {
                return fail("Kan ikke finde kablet");
            }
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
        return fail("Kan ikke finde kablet");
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

bool PerimeterFollower::fail(const char* reason) {
    motorsPtr->stop();
    failure = reason;
    return false;
}
