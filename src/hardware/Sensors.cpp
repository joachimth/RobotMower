#include "Sensors.h"
#include "../system/Settings.h"

Sensors::Sensors() {
    leftDistance = 0.0;
    middleDistance = 0.0;
    rightDistance = 0.0;
    lastUpdate = 0;
    nextSensor = 0;
    for (int i = 0; i < 3; i++) {
        historyIndex[i] = 0;
        for (int j = 0; j < 3; j++) {
            history[i][j] = ULTRASONIC_MAX_DISTANCE;
        }
    }
    sensorsInitialized = false;
}

bool Sensors::begin() {
    // Konfigurer sensor pins
    pinMode(SENSOR_LEFT_TRIG, OUTPUT);
    pinMode(SENSOR_LEFT_ECHO, INPUT);

    pinMode(SENSOR_MIDDLE_TRIG, OUTPUT);
    pinMode(SENSOR_MIDDLE_ECHO, INPUT);

    pinMode(SENSOR_RIGHT_TRIG, OUTPUT);
    pinMode(SENSOR_RIGHT_ECHO, INPUT);

    // Sikre at trigger pins er LOW
    digitalWrite(SENSOR_LEFT_TRIG, LOW);
    digitalWrite(SENSOR_MIDDLE_TRIG, LOW);
    digitalWrite(SENSOR_RIGHT_TRIG, LOW);

    // Første måling
    delay(50); // Kort delay for at stabilisere sensorer
    updateAll();

    sensorsInitialized = true;

    #if DEBUG_SENSORS
    Serial.println("[Sensors] Initialized successfully");
    printValues();
    #endif

    return true;
}

void Sensors::update() {
    // En fuld runde fordeles over SENSOR_UPDATE_INTERVAL
    unsigned long currentTime = millis();
    if (currentTime - lastUpdate < SENSOR_UPDATE_INTERVAL / 3) {
        return; // Ikke tid endnu
    }
    lastUpdate = currentTime;

    switch (nextSensor) {
        case 0:
            leftDistance = filtered(0, measureDistance(SENSOR_LEFT_TRIG, SENSOR_LEFT_ECHO));
            break;
        case 1:
            middleDistance = filtered(1, measureDistance(SENSOR_MIDDLE_TRIG, SENSOR_MIDDLE_ECHO));
            break;
        default:
            rightDistance = filtered(2, measureDistance(SENSOR_RIGHT_TRIG, SENSOR_RIGHT_ECHO));
            break;
    }
    nextSensor = (nextSensor + 1) % 3;

    #if DEBUG_SENSORS
    // Ca. 1 gang per sekund
    static int updateCount = 0;
    if (++updateCount >= 30) {
        printValues();
        updateCount = 0;
    }
    #endif
}

float Sensors::filtered(uint8_t sensor, float distance) {
    float* h = history[sensor];
    h[historyIndex[sensor]] = distance;
    historyIndex[sensor] = (historyIndex[sensor] + 1) % 3;
    return max(min(h[0], h[1]), min(max(h[0], h[1]), h[2]));
}

void Sensors::updateAll() {
    leftDistance = measureDistance(SENSOR_LEFT_TRIG, SENSOR_LEFT_ECHO);
    delay(10); // Kort pause så ekkoer dør ud
    middleDistance = measureDistance(SENSOR_MIDDLE_TRIG, SENSOR_MIDDLE_ECHO);
    delay(10);
    rightDistance = measureDistance(SENSOR_RIGHT_TRIG, SENSOR_RIGHT_ECHO);
    lastUpdate = millis();
}

float Sensors::getLeftDistance() {
    return leftDistance;
}

float Sensors::getMiddleDistance() {
    return middleDistance;
}

float Sensors::getRightDistance() {
    return rightDistance;
}

bool Sensors::isObstacleLeft() {
    return isValidDistance(leftDistance) && (leftDistance < settings.obstacleThreshold);
}

bool Sensors::isObstacleMiddle() {
    return isValidDistance(middleDistance) && (middleDistance < settings.obstacleThreshold);
}

bool Sensors::isObstacleRight() {
    return isValidDistance(rightDistance) && (rightDistance < settings.obstacleThreshold);
}

bool Sensors::isAnyObstacle() {
    return isObstacleLeft() || isObstacleMiddle() || isObstacleRight();
}

float Sensors::getMinDistance() {
    float minDist = ULTRASONIC_MAX_DISTANCE;

    if (isValidDistance(leftDistance) && leftDistance < minDist) {
        minDist = leftDistance;
    }
    if (isValidDistance(middleDistance) && middleDistance < minDist) {
        minDist = middleDistance;
    }
    if (isValidDistance(rightDistance) && rightDistance < minDist) {
        minDist = rightDistance;
    }

    return minDist;
}

void Sensors::printValues() {
    Serial.printf("[Sensors] L: %.1f cm, M: %.1f cm, R: %.1f cm | Obstacles: ",
                  leftDistance, middleDistance, rightDistance);

    if (isObstacleLeft()) Serial.print("L ");
    if (isObstacleMiddle()) Serial.print("M ");
    if (isObstacleRight()) Serial.print("R ");
    if (!isAnyObstacle()) Serial.print("None");

    Serial.println();
}

float Sensors::measureDistance(int trigPin, int echoPin) {
    // Sikre trigger er LOW
    digitalWrite(trigPin, LOW);
    delayMicroseconds(2);

    // Send 10us puls
    digitalWrite(trigPin, HIGH);
    delayMicroseconds(10);
    digitalWrite(trigPin, LOW);

    // Læs echo pin med timeout
    long duration = pulseIn(echoPin, HIGH, SENSOR_TIMEOUT);

    // Hvis timeout (duration = 0), returner max distance
    if (duration == 0) {
        return ULTRASONIC_MAX_DISTANCE;
    }

    // Beregn afstand i cm
    // Lydens hastighed: 343 m/s = 0.0343 cm/us
    // Distance = (duration / 2) * 0.0343
    float distance = (duration / 2.0) * 0.0343;

    // Begræns til max range
    if (distance > ULTRASONIC_MAX_DISTANCE) {
        distance = ULTRASONIC_MAX_DISTANCE;
    }

    return distance;
}

bool Sensors::isValidDistance(float distance) {
    // Afstand er gyldig hvis den er > 0 og < max distance
    return (distance > 0.0 && distance <= ULTRASONIC_MAX_DISTANCE);
}
