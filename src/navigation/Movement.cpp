#include "Movement.h"

Movement::Movement() {
    motorsPtr = nullptr;
    imuPtr = nullptr;
    targetHeading = 0.0;
    turningActive = false;
    movingForward = false;
    movingBackward = false;
    lastError = 0.0;
    integralTerm = 0.0;
    lastPIDTime = 0;
    pidActive = false;
    initialized = false;
}

bool Movement::begin(Motors* motors, IMU* imu) {
    if (motors == nullptr || imu == nullptr) {
        Logger::error("Movement: Invalid hardware pointers");
        return false;
    }

    motorsPtr = motors;
    imuPtr = imu;
    initialized = true;

    Logger::info("Movement controller initialized");

    return true;
}

void Movement::driveStraight(int speed) {
    if (!initialized) {
        return;
    }

    // Start forfra hvis vi kommer fra stilstand, drejning eller modsat retning
    if ((speed >= 0 && !movingForward) || (speed < 0 && !movingBackward)) {
        resetPID();
    }

    movingForward = (speed >= 0);
    movingBackward = (speed < 0);
    turningActive = false;

    // Korrigér kurs for at holde target heading
    correctDrift(speed);

    #if DEBUG_NAVIGATION
    static unsigned long lastDebug = 0;
    if (millis() - lastDebug > 1000) {
        Logger::debug("Driving straight - Target: " + String(targetHeading) +
                     "° | Current: " + String(imuPtr->getHeading()) + "°");
        lastDebug = millis();
    }
    #endif
}

bool Movement::turnToHeading(float targetHeading) {
    if (!initialized) {
        return false;
    }

    this->targetHeading = targetHeading;
    turningActive = true;
    movingForward = false;
    movingBackward = false;

    // Hent nuværende heading
    float currentHeading = imuPtr->getHeading();

    // Beregn heading difference
    float headingError = MowerMath::angleDifference(currentHeading, targetHeading);

    #if DEBUG_NAVIGATION
    static unsigned long lastDebug = 0;
    if (millis() - lastDebug > 500) {
        Logger::debug("Turning - Target: " + String(targetHeading) +
                     "° | Current: " + String(currentHeading) +
                     "° | Error: " + String(headingError) + "°");
        lastDebug = millis();
    }
    #endif

    // Tjek om vi har nået target heading
    if (abs(headingError) < HEADING_TOLERANCE) {
        motorsPtr->stop();
        turningActive = false;
        Logger::debug("Turn complete - Heading reached");
        return true; // Heading nået
    }

    // Drej i korrekt retning, langsommere tæt på målet for ikke at skyde over
    int turnSpeed = (abs(headingError) < 25.0) ? MOTOR_TURN_SPEED * 3 / 4 : MOTOR_TURN_SPEED;

    if (headingError > 0) {
        // Drej til højre (clockwise)
        if (pivotBackward) motorsPtr->setSpeed(turnSpeed / 2, -turnSpeed);
        else motorsPtr->turnRight(turnSpeed);
    } else {
        // Drej til venstre (counter-clockwise)
        if (pivotBackward) motorsPtr->setSpeed(-turnSpeed, turnSpeed / 2);
        else motorsPtr->turnLeft(turnSpeed);
    }

    return false; // Stadig drejer
}

void Movement::stop() {
    if (!initialized) {
        return;
    }

    motorsPtr->stop();
    movingForward = false;
    movingBackward = false;
    turningActive = false;

    resetPID();
}

void Movement::turnInPlace(Direction direction, int speed) {
    if (!initialized) {
        return;
    }

    turningActive = true;
    movingForward = false;
    movingBackward = false;

    if (direction == LEFT) {
        motorsPtr->turnLeft(speed);
    } else if (direction == RIGHT) {
        motorsPtr->turnRight(speed);
    }
}

bool Movement::isMoving() {
    return (movingForward || movingBackward || turningActive);
}

bool Movement::isTurning() {
    return turningActive;
}

void Movement::setTargetHeading(float heading) {
    float newHeading = MowerMath::normalizeAngle(heading);

    // Kaldes løbende - reagér kun når målet reelt ændrer sig
    if (abs(MowerMath::angleDifference(targetHeading, newHeading)) > 0.5) {
        resetPID();
        Logger::debug("Target heading set to: " + String(newHeading) + "°");
    }

    targetHeading = newHeading;
}

void Movement::steerToHeading(float heading) {
    targetHeading = MowerMath::normalizeAngle(heading);
}

float Movement::getHeadingError() {
    return initialized ? MowerMath::angleDifference(imuPtr->getHeading(), targetHeading) : 0.0;
}

void Movement::holdCurrentHeading() {
    if (!initialized) {
        return;
    }

    targetHeading = imuPtr->getHeading();
    resetPID();
}

float Movement::getTargetHeading() {
    return targetHeading;
}

void Movement::resetPID() {
    lastError = 0.0;
    integralTerm = 0.0;
    lastPIDTime = 0;
    pidActive = false;
}

void Movement::correctDrift(int baseSpeed) {
    unsigned long now = millis();

    // Fast takt, så integral og differentiale ikke afhænger af loop-hastigheden
    if (pidActive && now - lastPIDTime < MOTOR_PID_INTERVAL) {
        return;
    }

    int correction = 0;

    // Uden friske IMU data er en korrektion værre end ingen
    if (imuPtr->isHealthy()) {
        float error = MowerMath::angleDifference(imuPtr->getHeading(), targetHeading);
        float dt = pidActive ? (now - lastPIDTime) / 1000.0 : 0.0;
        correction = constrain(calculatePIDCorrection(error, dt), -100, 100);
    }

    lastPIDTime = now;
    pidActive = true;

    // Heading vokser med uret. Positiv fejl = målet er til højre, så venstre
    // hjul skal køre hurtigst. Gælder også baglæns, da farten har fortegn.
    int leftSpeed = baseSpeed + correction;
    int rightSpeed = baseSpeed - correction;

    // Begge hjul skal blive ved med at køre i samme retning
    if (baseSpeed >= 0) {
        leftSpeed = constrain(leftSpeed, MOTOR_MIN_SPEED, MOTOR_MAX_SPEED);
        rightSpeed = constrain(rightSpeed, MOTOR_MIN_SPEED, MOTOR_MAX_SPEED);
    } else {
        leftSpeed = constrain(leftSpeed, -MOTOR_MAX_SPEED, -MOTOR_MIN_SPEED);
        rightSpeed = constrain(rightSpeed, -MOTOR_MAX_SPEED, -MOTOR_MIN_SPEED);
    }

    motorsPtr->setSpeed(leftSpeed, rightSpeed);
}

int Movement::calculatePIDCorrection(float error, float dt) {
    float P = MOTOR_KP * error;
    float D = 0.0;

    if (dt > 0.0) {
        integralTerm += MOTOR_KI * error * dt;
        integralTerm = constrain(integralTerm, -MOTOR_PID_I_MAX, MOTOR_PID_I_MAX); // Anti-windup
        D = MOTOR_KD * MowerMath::angleDifference(lastError, error) / dt;
    }

    lastError = error;

    return (int)(P + integralTerm + D);
}
