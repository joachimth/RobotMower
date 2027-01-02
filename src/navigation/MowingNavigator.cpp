#include "MowingNavigator.h"
#include "../hardware/WheelSensors.h"
#include "../system/Settings.h"
#include "../utils/Math.h"

void MowingNavigator::begin(Motors* m, IMU* i, Movement* mv, Sensors* s, ObstacleAvoidance* o,
                            Odometry* od, PathPlanner* p, CoverageMap* c) {
    motors = m;
    imu = i;
    movement = mv;
    sensors = s;
    obstacles = o;
    odometry = od;
    planner = p;
    map = c;
}

void MowingNavigator::start() {
    odometry->resetPosition();
    planner->startNewPattern(imu->getHeading());
    map->begin(settings.fieldLength, settings.fieldWidth, settings.fieldLeft);
    resetProgress(0);
}

void MowingNavigator::resume(const PatternState& state, unsigned long mowedTime) {
    float x, y;
    planner->resume(state, imu->getHeading(), x, y);
    odometry->setPosition(x, y);
    resetProgress(mowedTime);
}

void MowingNavigator::resetProgress(unsigned long mowedTime) {
    totalTime = mowedTime;
    sessionTime = 0;
    lastGyroRest = millis();
    attempts = 0;
    stuckCount = 0;
}

void MowingNavigator::track(bool mowing, bool bladeOn) {
    unsigned long now = millis();
    unsigned long elapsed = now - lastTrack;
    lastTrack = now;

    odometry->update(*motors, *imu);

    if (!mowing) {
        return;
    }
    if (elapsed < 1000) {
        totalTime = totalTime + elapsed;
        sessionTime = sessionTime + elapsed;
    }
    planner->update(odometry->getX(), odometry->getY());
    map->mark(planner->getMapForward(), planner->getMapRight(), settings.rowWidth / 2.0f,
              bladeOn ? CoverageMap::CUT : CoverageMap::DRIVEN);
}

bool MowingNavigator::lookAhead() {
    obstacles->update(sensors);
    bool blocked = obstacles->hasObstacle() || boundary;
    boundary = false;
    return blocked;
}

// ============================================================================
// RÆKKE
// ============================================================================

NavResult MowingNavigator::driveRow(bool entered) {
    if (entered) {
        pivoting = false;
        skewedSince = 0;
        boundary = false; // main.cpp håndterer selv kablet i rækkerne
    }

    if (planner->shouldTurn()) {
        movement->stop();
        return NAV_TURN;
    }
    if (lookAhead()) {
        movement->stop();
        return NAV_OBSTACLE;
    }
    if (wheelSensors.isBlocked()) {
        Logger::warning("Wheel not turning - backing off");
        movement->stop();
        return NAV_OBSTACLE;
    }

    float heading = planner->getSteerHeading();

    // Peger robotten helt forkert, f.eks. efter en pause, så drej på stedet
    float error = MowerMath::angleDifference(imu->getHeading(), heading);
    if (!pivoting && fabsf(error) > PIVOT_ERROR) {
        pivoting = true;
        startTurnTo();
    }
    if (pivoting) {
        NavResult result = turnTo(heading);
        if (result == NAV_ROW) {
            pivoting = false;
            return NAV_RUNNING;
        }
        return result;
    }

    movement->steerToHeading(heading);
    movement->driveStraight(obstacles->getRecommendedSpeed(settings.cruiseSpeed));

    // Kan kursen ikke rettes op, sidder et hjul fast eller noget skubber
    if (fabsf(error) < STUCK_DRIVE_DEGREES) {
        skewedSince = 0;
    } else if (skewedSince == 0) {
        skewedSince = millis();
    } else if (millis() - skewedSince > STUCK_DRIVE_TIME) {
        Logger::warning("Cannot hold course - backing off");
        movement->stop();
        return NAV_OBSTACLE;
    }

    return NAV_RUNNING;
}

// ============================================================================
// DREJNING
// ============================================================================

void MowingNavigator::startTurnTo() {
    turnBestError = 360;
    turnProgressTime = millis();
    freeingUntil = 0;
}

NavResult MowingNavigator::turnTo(float heading) {
    unsigned long now = millis();

    if (freeingUntil != 0) {
        if (now < freeingUntil) {
            return NAV_RUNNING; // Bakker sig fri
        }
        movement->stop();
        startTurnTo();
    }

    if (movement->turnToHeading(heading)) {
        stuckCount = 0;
        return NAV_ROW;
    }

    float error = fabsf(MowerMath::angleDifference(imu->getHeading(), heading));
    bool bumped = obstacles->isBumperPressed(); // Bak fri, før der drejes videre
    if (!bumped && error < turnBestError - STUCK_TURN_DEGREES) {
        turnBestError = error;
        turnProgressTime = now;
    } else if (bumped || now - turnProgressTime > STUCK_TURN_TIME) {
        if (++stuckCount > STUCK_ATTEMPTS) {
            movement->stop();
            stuckCount = 0;
            return NAV_STUCK;
        }
        Logger::warning(bumped ? "Bumper hit while turning - backing off" : "Cannot turn - trying to get free");
        movement->stop();
        motors->backward(MOTOR_BACKUP_SPEED);
        freeingUntil = now + 1000;
    }
    return NAV_RUNNING;
}

NavResult MowingNavigator::turn(bool entered) {
    if (entered) {
        bool rest = !(imu->hasMagnetometer() && imu->isMagCalibrated()) &&
                    millis() - lastGyroRest > GYRO_REST_INTERVAL;
        resting = rest;
        turnPhase = rest ? TURN_REST : TURN_OUT;
        phaseStart = millis();
        startTurnTo();
        movement->stop();
    }

    switch (turnPhase) {
        case TURN_REST:
            // Odometry ser at motorerne står stille, og IMU'en nulstiller gyroen
            if (millis() - phaseStart < GYRO_REST_TIME) {
                return NAV_RUNNING;
            }
            lastGyroRest = millis();
            resting = false;
            startTurnTo();
            turnPhase = TURN_OUT;
            return NAV_RUNNING;

        case TURN_OUT: {
            if (planner->isLastRow()) {
                planner->nextRow(); // Ingen række ved siden af: færdig, eller på tværs
                if (planner->isPatternComplete()) {
                    return NAV_FINISHED;
                }
                turnPhase = TURN_IN;
                return NAV_RUNNING;
            }
            NavResult result = turnTo(planner->getSideHeading());
            if (result == NAV_ROW) {
                movement->setTargetHeading(planner->getSideHeading());
                phaseDistance = odometry->getDistance();
                turnPhase = TURN_SHIFT;
                return NAV_RUNNING;
            }
            return result;
        }

        case TURN_SHIFT: {
            bool blocked = lookAhead();
            float moved = odometry->getDistance() - phaseDistance;
            if (!blocked && planner->getDistanceToNextRow() > 0 && moved < settings.rowWidth * 3) {
                movement->driveStraight(MOTOR_SLOW_SPEED);
                return NAV_RUNNING;
            }
            movement->stop();

            // Mangler der kun lidt, retter linjefølgningen resten op
            planner->nextRow(blocked && planner->getDistanceToNextRow() > settings.rowWidth / 2);
            if (planner->isPatternComplete()) {
                return NAV_FINISHED;
            }
            startTurnTo();
            turnPhase = TURN_IN;
            return NAV_RUNNING;
        }

        case TURN_IN:
        default:
            return turnTo(planner->getTargetHeading());
    }
}

// ============================================================================
// UNDVIGELSE
// ============================================================================

bool MowingNavigator::hasRoom(float sign) {
    return planner->getRoomToSide(sign > 0) >= BYPASS_SIDE - settings.rowWidth / 2;
}

float MowingNavigator::pickSide() {
    bool rightOk = hasRoom(1);
    bool leftOk = hasRoom(-1);
    if (!rightOk && !leftOk) {
        return 0;
    }
    if (rightOk != leftOk) {
        return rightOk ? 1 : -1;
    }

    // Plads til begge sider: væk fra den side der ramte
    if (obstacles->getBumperSide() != 0) {
        return -obstacles->getBumperSide();
    }

    // Ellers vælg den frie, ellers den der allerede er klippet
    float difference = sensors->getRightDistance() - sensors->getLeftDistance();
    if (fabsf(difference) > 20) {
        return difference > 0 ? 1 : -1;
    }
    return planner->isMownSide(true) ? 1 : -1;
}

void MowingNavigator::startBackup() {
    if (obstacles->hasObstacle()) {
        float ahead = ROBOT_FRONT + obstacles->getSafeDistance();
        float heading = (imu->getHeading() - planner->getMapHeading()) * PI / 180.0f;
        map->mark(planner->getMapForward() + ahead * cosf(heading),
                  planner->getMapRight() + ahead * sinf(heading), 15, CoverageMap::OBSTACLE);
    }

    obstacleProgress = planner->getProgress();
    movement->stop();
    movement->setTargetHeading(planner->getTargetHeading());
    phaseDistance = odometry->getDistance();
    avoidPhase = AVOID_BACKUP;
}

NavResult MowingNavigator::endRowAtEdge() {
    planner->edgeFound();
    movement->stop();
    return NAV_TURN;
}

NavResult MowingNavigator::avoid(bool entered) {
    if (entered) {
        lookAhead();

        // Forsøg tæller kun sammen, hvis robotten ikke er kommet videre siden
        float progress = planner->getProgress();
        if (attempts == 0 || fabsf(progress - attemptProgress) > BYPASS_PASS * 2) {
            attempts = 0;
            attemptProgress = progress;
            sideSign = pickSide();
        }
        attempts++;
        blockedSides = 0;
        giveUpRow = sideSign == 0 || attempts > BYPASS_ATTEMPTS || obstacles->isWide() ||
                    planner->isNearKnownEdge() || planner->getRemaining() < EDGE_MARGIN;
        startBackup();
    }

    float moved = odometry->getDistance() - phaseDistance;

    switch (avoidPhase) {
        case AVOID_BACKUP:
            if (moved < BYPASS_BACKUP) {
                movement->driveStraight(-MOTOR_BACKUP_SPEED);
                return NAV_RUNNING;
            }
            movement->stop();
            if (giveUpRow) {
                attempts = 0;
                return endRowAtEdge();
            }
            startTurnTo();
            avoidPhase = AVOID_TURN_OUT;
            return NAV_RUNNING;

        case AVOID_TURN_OUT: {
            float heading = MowerMath::normalizeAngle(planner->getTargetHeading() + 90 * sideSign);
            NavResult result = turnTo(heading);
            if (result == NAV_ROW) {
                movement->setTargetHeading(heading);
                phaseDistance = odometry->getDistance();
                avoidPhase = AVOID_SIDE;
                return NAV_RUNNING;
            }
            return result;
        }

        case AVOID_SIDE: {
            bool blocked = lookAhead();
            if (blocked && moved < BYPASS_SIDE / 2) {
                movement->stop();
                if (++blockedSides >= 2 || !hasRoom(-sideSign)) {
                    attempts = 0;
                    return endRowAtEdge(); // Spærret til begge sider
                }
                sideSign = -sideSign;
                startTurnTo();
                avoidPhase = AVOID_TURN_OUT;
                return NAV_RUNNING;
            }
            if (!blocked && moved < BYPASS_SIDE) {
                movement->driveStraight(MOTOR_SLOW_SPEED);
                return NAV_RUNNING;
            }
            movement->stop();
            startTurnTo();
            avoidPhase = AVOID_TURN_BACK;
            return NAV_RUNNING;
        }

        case AVOID_TURN_BACK: {
            NavResult result = turnTo(planner->getTargetHeading());
            if (result == NAV_ROW) {
                movement->setTargetHeading(planner->getTargetHeading());
                avoidPhase = AVOID_PASS;
                return NAV_RUNNING;
            }
            return result;
        }

        case AVOID_PASS:
        default:
            if (planner->getRemaining() <= 0) {
                movement->stop();
                attempts = 0;
                return NAV_TURN;
            }
            if (lookAhead()) {
                // Forhindringen er bredere: samme side igen, længere ud
                attempts++;
                giveUpRow = attempts > BYPASS_ATTEMPTS || obstacles->isWide();
                startBackup();
                return NAV_RUNNING;
            }
            if (planner->getProgress() - obstacleProgress < BYPASS_PASS) {
                movement->driveStraight(MOTOR_SLOW_SPEED);
                return NAV_RUNNING;
            }
            return NAV_ROW; // Forbi. Linjefølgningen kører tilbage til rækken.
    }
}
