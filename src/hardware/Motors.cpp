#include "Motors.h"
#include "AnalogSampler.h"
#include "../system/Settings.h"

Motors::Motors() {
    currentLeftSpeed = 0;
    currentRightSpeed = 0;
    leftMotorCurrent = 0.0;
    rightMotorCurrent = 0.0;
    lastCurrentUpdate = 0;
    emergencyStopped = false;
    rightEnableShared = false;
}

bool Motors::begin() {
    // Konfigurer venstre motor pins
    pinMode(MOTOR_LEFT_RPWM, OUTPUT);
    pinMode(MOTOR_LEFT_LPWM, OUTPUT);
    pinMode(MOTOR_LEFT_R_EN, OUTPUT);
    pinMode(MOTOR_LEFT_L_EN, OUTPUT);
    pinMode(MOTOR_LEFT_IS, INPUT);

    // Konfigurer højre motor pins
    pinMode(MOTOR_RIGHT_RPWM, OUTPUT);
    pinMode(MOTOR_RIGHT_LPWM, OUTPUT);
    pinMode(MOTOR_RIGHT_R_EN, OUTPUT);

    // Med hjulsensorer bruges benet til højre hjul, og L_EN er forbundet til R_EN
    rightEnableShared = settings.wheelSensors;
    if (!rightEnableShared) {
        pinMode(MOTOR_RIGHT_L_EN, OUTPUT);
    }
    pinMode(MOTOR_RIGHT_IS, INPUT);

    // Enable begge sider af BTS7960 drivere
    enableDrivers(true);

    // Konfigurer PWM kanaler (ESP32 Arduino Core 3.x API)
    // BTS7960 bruger separate PWM kanaler for fremad/baglæns
    ledcAttach(MOTOR_LEFT_RPWM, MOTOR_PWM_FREQUENCY, MOTOR_PWM_RESOLUTION);
    ledcAttach(MOTOR_LEFT_LPWM, MOTOR_PWM_FREQUENCY, MOTOR_PWM_RESOLUTION);
    ledcAttach(MOTOR_RIGHT_RPWM, MOTOR_PWM_FREQUENCY, MOTOR_PWM_RESOLUTION);
    ledcAttach(MOTOR_RIGHT_LPWM, MOTOR_PWM_FREQUENCY, MOTOR_PWM_RESOLUTION);

    // Initialiser motorer til stop
    stop();

    #if DEBUG_MOTORS
    Serial.println("[Motors] BTS7960 Driver initialized successfully");
    Serial.println("[Motors] Current monitoring enabled");
    #endif

    return true;
}

void Motors::setSpeed(int leftSpeed, int rightSpeed) {
    // Tjek for emergency stop
    if (emergencyStopped) {
        #if DEBUG_MOTORS
        Serial.println("[Motors] Emergency stop active - ignoring command");
        #endif
        return;
    }

    // Begrænse hastigheder
    leftSpeed = constrainSpeed(leftSpeed);
    rightSpeed = constrainSpeed(rightSpeed);

    // Anvend minimum hastighed threshold for at overvinde friktion
    if (abs(leftSpeed) > 0 && abs(leftSpeed) < MOTOR_MIN_SPEED) {
        leftSpeed = (leftSpeed > 0) ? MOTOR_MIN_SPEED : -MOTOR_MIN_SPEED;
    }
    if (abs(rightSpeed) > 0 && abs(rightSpeed) < MOTOR_MIN_SPEED) {
        rightSpeed = (rightSpeed > 0) ? MOTOR_MIN_SPEED : -MOTOR_MIN_SPEED;
    }

    // Sæt motor hastigheder
    setLeftMotor(leftSpeed);
    setRightMotor(rightSpeed);

    currentLeftSpeed = leftSpeed;
    currentRightSpeed = rightSpeed;

    #if DEBUG_MOTORS
    // Log kun ændringer, og højst 2 gange i sekundet. Kaldes i hvert loop, og
    // Serial blokerer, så konstant logning ville forsinke kursstyringen.
    static int loggedLeft = 0, loggedRight = 0;
    static unsigned long lastLog = 0;
    bool changed = (leftSpeed != loggedLeft || rightSpeed != loggedRight);
    bool stopped = (leftSpeed == 0 && rightSpeed == 0);
    if (changed && (stopped || millis() - lastLog >= 500)) {
        Serial.printf("[Motors] Set speed - Left: %d, Right: %d\n", leftSpeed, rightSpeed);
        loggedLeft = leftSpeed;
        loggedRight = rightSpeed;
        lastLog = millis();
    }
    #endif
}

void Motors::forward(int speed) {
    speed = abs(speed); // Sikrer positiv værdi
    setSpeed(speed, speed);
}

void Motors::backward(int speed) {
    speed = abs(speed); // Sikrer positiv værdi
    setSpeed(-speed, -speed);
}

void Motors::turnLeft(int speed) {
    speed = abs(speed);
    // Venstre motor bakker/stopper, højre motor fremad
    setSpeed(-speed/2, speed);
}

void Motors::turnRight(int speed) {
    speed = abs(speed);
    // Højre motor bakker/stopper, venstre motor fremad
    setSpeed(speed, -speed/2);
}

void Motors::stop() {
    setSpeed(0, 0);
}

void Motors::emergencyStop() {
    // Øjeblikkelig stop - stop alle PWM signaler
    ledcWrite(MOTOR_LEFT_RPWM, 0);
    ledcWrite(MOTOR_LEFT_LPWM, 0);
    ledcWrite(MOTOR_RIGHT_RPWM, 0);
    ledcWrite(MOTOR_RIGHT_LPWM, 0);

    // Disable drivers (optional - for ekstra sikkerhed)
    enableDrivers(false);

    currentLeftSpeed = 0;
    currentRightSpeed = 0;
    emergencyStopped = true;

    Serial.println("[Motors] !!! EMERGENCY STOP ACTIVATED !!!");
}

void Motors::clearEmergencyStop() {
    if (!emergencyStopped) {
        return;
    }

    emergencyStopped = false;
    stop();

    enableDrivers(true);
}

void Motors::enableDrivers(bool enabled) {
    int level = enabled ? HIGH : LOW;
    digitalWrite(MOTOR_LEFT_R_EN, level);
    digitalWrite(MOTOR_LEFT_L_EN, level);
    digitalWrite(MOTOR_RIGHT_R_EN, level);
    if (!rightEnableShared) {
        digitalWrite(MOTOR_RIGHT_L_EN, level);
    }
}

bool Motors::isMoving() {
    return (currentLeftSpeed != 0 || currentRightSpeed != 0);
}

int Motors::getLeftSpeed() {
    return currentLeftSpeed;
}

int Motors::getRightSpeed() {
    return currentRightSpeed;
}

float Motors::getLeftCurrent() {
    return leftMotorCurrent;
}

float Motors::getRightCurrent() {
    return rightMotorCurrent;
}

float Motors::getTotalCurrent() {
    return leftMotorCurrent + rightMotorCurrent;
}

void Motors::updateCurrentReadings() {
    // Opdater kun hver 100ms for at undgå for mange ADC læsninger
    unsigned long currentTime = millis();
    if (currentTime - lastCurrentUpdate < 100) {
        return;
    }
    lastCurrentUpdate = currentTime;

    // R_IS måler fremad. Baglæns måles kun hvis L_IS er samlet med R_IS.
    leftMotorCurrent = readCurrent(MOTOR_LEFT_IS);
    rightMotorCurrent = readCurrent(MOTOR_RIGHT_IS);

    #if DEBUG_MOTORS
    static int currentLogCounter = 0;
    if (++currentLogCounter >= 50) { // Log hver 5 sekund
        Serial.printf("[Motors] Current - Left: %.2fA, Right: %.2fA, Total: %.2fA\n",
                     leftMotorCurrent, rightMotorCurrent, getTotalCurrent());
        currentLogCounter = 0;
    }
    #endif
}

bool Motors::isCurrentWarning() {
    return (leftMotorCurrent > MOTOR_CURRENT_WARNING ||
            rightMotorCurrent > MOTOR_CURRENT_WARNING);
}

void Motors::setLeftMotor(int speed) {
    speed = constrainSpeed(speed);

    if (speed > 0) {
        // Fremad - brug RPWM (Right PWM)
        ledcWrite(MOTOR_LEFT_RPWM, speed);
        ledcWrite(MOTOR_LEFT_LPWM, 0);
    } else if (speed < 0) {
        // Baglæns - brug LPWM (Left PWM)
        ledcWrite(MOTOR_LEFT_RPWM, 0);
        ledcWrite(MOTOR_LEFT_LPWM, abs(speed));
    } else {
        // Stop - begge PWM til 0
        ledcWrite(MOTOR_LEFT_RPWM, 0);
        ledcWrite(MOTOR_LEFT_LPWM, 0);
    }
}

void Motors::setRightMotor(int speed) {
    speed = constrainSpeed(speed);

    if (speed > 0) {
        // Fremad - brug RPWM (Right PWM)
        ledcWrite(MOTOR_RIGHT_RPWM, speed);
        ledcWrite(MOTOR_RIGHT_LPWM, 0);
    } else if (speed < 0) {
        // Baglæns - brug LPWM (Left PWM)
        ledcWrite(MOTOR_RIGHT_RPWM, 0);
        ledcWrite(MOTOR_RIGHT_LPWM, abs(speed));
    } else {
        // Stop - begge PWM til 0
        ledcWrite(MOTOR_RIGHT_RPWM, 0);
        ledcWrite(MOTOR_RIGHT_LPWM, 0);
    }
}

int Motors::constrainSpeed(int speed) {
    return constrain(speed, -MOTOR_MAX_SPEED, MOTOR_MAX_SPEED);
}

float Motors::readCurrent(int pin) {
    // BTS7960 current sense: 10mV/A (0.01V/A)
    return analogSampler.readMilliVolts(pin) / 1000.0 / CURRENT_SENSE_RATIO;
}
