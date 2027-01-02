#include "ObstacleAvoidance.h"
#include "../system/Settings.h"

ObstacleAvoidance::ObstacleAvoidance() {
    obstacleDetected = false;
    criticalObstacle = false;
    wideObstacle = false;
    avoidanceDirection = AVOID_LEFT;
    closestObstacleDistance = ULTRASONIC_MAX_DISTANCE;
    sensorsPtr = nullptr;
    lastDetectionTime = 0;
    initialized = false;
}

bool ObstacleAvoidance::begin() {
    reset();
    initialized = true;

    Logger::info("ObstacleAvoidance initialized");

    return true;
}

void ObstacleAvoidance::update(Sensors* sensors) {
    if (!initialized || sensors == nullptr) {
        return;
    }

    sensorsPtr = sensors;

    // Hent sensor data
    float leftDist = sensors->getLeftDistance();
    float middleDist = sensors->getMiddleDistance();
    float rightDist = sensors->getRightDistance();

    // Analyser forhindringer
    analyzeObstacle(leftDist, middleDist, rightDist);

    if (obstacleDetected) {
        lastDetectionTime = millis();

        #if DEBUG_NAVIGATION
        Logger::warning("Obstacle detected - Direction: " +
                       String(avoidanceDirection == AVOID_LEFT ? "LEFT" :
                              avoidanceDirection == AVOID_RIGHT ? "RIGHT" : "BACK") +
                       " | Distance: " + String(closestObstacleDistance) + " cm");
        #endif
    }
}

void ObstacleAvoidance::setBumper(bool left, bool right) {
    bumperLeft = left;
    bumperRight = right;
}

bool ObstacleAvoidance::hasObstacle() {
    return obstacleDetected;
}

AvoidanceDirection ObstacleAvoidance::getAvoidanceDirection() {
    return avoidanceDirection;
}

float ObstacleAvoidance::getSafeDistance() {
    return closestObstacleDistance;
}

bool ObstacleAvoidance::isCriticalObstacle() {
    return criticalObstacle;
}

void ObstacleAvoidance::reset() {
    obstacleDetected = false;
    criticalObstacle = false;
    wideObstacle = false;
    avoidanceDirection = AVOID_LEFT;
    closestObstacleDistance = ULTRASONIC_MAX_DISTANCE;
}

int ObstacleAvoidance::getRecommendedSpeed(int normalSpeed) {
    // Sænk farten i god tid, så robotten kan nå at standse
    if (closestObstacleDistance < settings.obstacleThreshold * 2) {
        return min(normalSpeed, MOTOR_SLOW_SPEED);
    }
    return normalSpeed;
}

bool ObstacleAvoidance::isWide() {
    return wideObstacle;
}

void ObstacleAvoidance::analyzeObstacle(float left, float middle, float right) {
    // Find minimum afstand
    closestObstacleDistance = min(min(left, middle), right);

    // Tjek for forhindringer
    bool leftObstacle = (left < settings.obstacleThreshold && left > 0);
    bool middleObstacle = (middle < settings.obstacleThreshold && middle > 0);
    bool rightObstacle = (right < settings.obstacleThreshold && right > 0);

    obstacleDetected = leftObstacle || middleObstacle || rightObstacle;

    // Tjek for kritisk forhindring
    criticalObstacle = (closestObstacleDistance < OBSTACLE_CRITICAL_DISTANCE && closestObstacleDistance > 0);

    // Ser alle tre sensorer noget, er det en væg, hæk eller et hegn
    float wideLimit = settings.obstacleThreshold * 1.7f;
    wideObstacle = obstacleDetected && left < wideLimit && middle < wideLimit && right < wideLimit;

    // Kofangeren rammer det, som ultralyden ikke så: lave og bløde ting
    if (isBumperPressed()) {
        closestObstacleDistance = 0;
        obstacleDetected = true;
        criticalObstacle = true;
        if (bumperLeft) left = 1;
        if (bumperRight) right = 1;
        middle = 1;
    }

    if (!obstacleDetected) {
        return;
    }

    // Bestem bedste undgåelses retning
    avoidanceDirection = findBestDirection(left, middle, right);
}

AvoidanceDirection ObstacleAvoidance::findBestDirection(float left, float middle, float right) {
    // Hvis forhindring direkte foran
    if (middle < settings.obstacleThreshold && middle > 0) {
        // Vælg side med mest plads
        if (left > right) {
            return AVOID_LEFT;
        } else {
            return AVOID_RIGHT;
        }
    }

    // Hvis forhindring til venstre
    if (left < settings.obstacleThreshold && left > 0) {
        // Er højre fri?
        if (right > settings.obstacleThreshold) {
            return AVOID_RIGHT;
        } else {
            return AVOID_BACK; // Begge sider blokeret
        }
    }

    // Hvis forhindring til højre
    if (right < settings.obstacleThreshold && right > 0) {
        // Er venstre fri?
        if (left > settings.obstacleThreshold) {
            return AVOID_LEFT;
        } else {
            return AVOID_BACK; // Begge sider blokeret
        }
    }

    // Hvis alle sensorer ser forhindringer, bak
    if (left < settings.obstacleThreshold && middle < settings.obstacleThreshold && right < settings.obstacleThreshold) {
        return AVOID_BACK;
    }

    // Default: drej venstre
    return AVOID_LEFT;
}
