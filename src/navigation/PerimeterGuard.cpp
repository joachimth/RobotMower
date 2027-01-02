#include "PerimeterGuard.h"
#include "../system/Settings.h"
#include "../utils/Math.h"

// Spolen skal kun lige ind, når robotten kører fremad ind: resten er allerede inde
static const float FORWARD_MARGIN_CM = 10.0;

bool PerimeterGuard::begin(Motors* motors, Movement* movement, IMU* imu) {
    motorsPtr = motors;
    movementPtr = movement;
    imuPtr = imu;
    reset();
    return motors != nullptr && movement != nullptr && imu != nullptr;
}

void PerimeterGuard::reset() {
    lastState = PERIMETER_NO_SIGNAL;
    lastMotion = MOTION_NONE;
    outwardKnown = false;
    signalLost = false;
    recovering = false;
    if (movementPtr != nullptr) movementPtr->setPivotBackward(false);
    failure = "";
}

PerimeterGuard::Motion PerimeterGuard::currentMotion() const {
    int left = motorsPtr->getLeftSpeed();
    int right = motorsPtr->getRightSpeed();
    if (left == 0 && right == 0) return MOTION_NONE;
    if (left >= 0 && right >= 0) return MOTION_FORWARD;
    if (left <= 0 && right <= 0) return MOTION_BACKWARD;
    return left > right ? MOTION_RIGHT : MOTION_LEFT;
}

void PerimeterGuard::observe(PerimeterState state) {
    Motion motion = currentMotion();
    if (motion != MOTION_NONE) {
        lastMotion = motion;
    }

    if (state == PERIMETER_OUTSIDE && lastState != PERIMETER_OUTSIDE) {
        outsideSince = millis();

        // Spolen bevægede sig ud over kablet, så dens bevægelse viser vejen ud.
        // Kun hvis den var inde lige før, ikke efter et mistet signal.
        if (lastState == PERIMETER_INSIDE && !recovering) {
            float offset = 0;
            if (lastMotion == MOTION_BACKWARD) offset = 180;
            if (lastMotion == MOTION_RIGHT) offset = 90;
            if (lastMotion == MOTION_LEFT) offset = -90;
            outwardHeading = MowerMath::normalizeAngle(imuPtr->getHeading() + offset);
            outwardKnown = true;
        }
    }
    lastState = state;
}

bool PerimeterGuard::headingInward() const {
    return fabsf(MowerMath::angleDifference(imuPtr->getHeading(), outwardHeading)) > 90;
}

PerimeterGuardAction PerimeterGuard::update(PerimeterState state, bool obstacleAhead) {
    observe(state);

    // En drejning kryber lidt frem. Er fronten ude, skal den krybe tilbage i stedet,
    // så hjulene ikke følger med ud over kablet.
    movementPtr->setPivotBackward(state == PERIMETER_OUTSIDE);

    if (state == PERIMETER_NO_SIGNAL) {
        if (!signalLost) {
            signalLost = true;
            lostSince = millis();
        }
        movementPtr->stop();
        if (millis() - lostSince > PERIMETER_SIGNAL_WAIT) {
            return fail("Intet signal fra kablet");
        }
        return GUARD_HOLD;
    }
    if (signalLost) {
        signalLost = false;
        recoverStart += millis() - lostSince; // Ventetiden tæller ikke med
    }

    if (recovering) {
        return recover(state, obstacleAhead);
    }
    if (state == PERIMETER_INSIDE) {
        return GUARD_PASS;
    }

    if (!outwardKnown) {
        return fail("Robotten er uden for kablet");
    }

    // I en drejning svinger spolen kort ud, mens hjulene bliver inde. Og kører
    // robotten allerede indad, skal den bare have lov at fortsætte.
    Motion motion = currentMotion();
    bool harmless = motion == MOTION_NONE || motion == MOTION_LEFT || motion == MOTION_RIGHT ||
                    (motion == MOTION_FORWARD && headingInward()) ||
                    (motion == MOTION_BACKWARD && !headingInward());
    if (harmless && millis() - outsideSince < PERIMETER_TURN_OUTSIDE_TIME) {
        return GUARD_PASS;
    }

    startRecovery();
    return GUARD_HOLD;
}

void PerimeterGuard::startRecovery() {
    recovering = true;
    recoverForward = headingInward();
    recoverInside = false;
    recoverStart = millis();
    movementPtr->stop();
    movementPtr->holdCurrentHeading();
    Logger::info(recoverForward ? "Outside perimeter - driving forward to get inside"
                                : "Outside perimeter - backing up to get inside");
}

PerimeterGuardAction PerimeterGuard::recover(PerimeterState state, bool obstacleAhead) {
    unsigned long now = millis();

    if (state == PERIMETER_OUTSIDE) {
        recoverInside = false;
    } else if (!recoverInside) {
        recoverInside = true;
        recoverInsideSince = now;
    }

    bool blocked = recoverForward && obstacleAhead;
    float margin = recoverForward ? FORWARD_MARGIN_CM : PERIMETER_BACKUP_DISTANCE;
    float speed = settings.cruiseCmPerSec * MOTOR_SLOW_SPEED / MOTOR_CRUISE_SPEED;
    unsigned long marginTime = margin / speed * 1000;
    if (recoverInside && (blocked || now - recoverInsideSince >= marginTime)) {
        movementPtr->stop();
        recovering = false;
        return GUARD_RECOVERED;
    }

    if (blocked || now - recoverStart > PERIMETER_RECOVERY_TIMEOUT) {
        return fail("Kan ikke komme ind over kablet igen");
    }

    movementPtr->driveStraight(recoverForward ? MOTOR_SLOW_SPEED : -MOTOR_SLOW_SPEED);
    return GUARD_HOLD;
}

PerimeterGuardAction PerimeterGuard::fail(const char* reason) {
    movementPtr->stop();
    reset();
    failure = reason;
    return GUARD_FAILED;
}
