#ifndef MOVEMENT_H
#define MOVEMENT_H

#include <Arduino.h>
#include "../config/Config.h"
#include "../hardware/Motors.h"
#include "../hardware/IMU.h"
#include "../system/Logger.h"
#include "../utils/Math.h"

/**
 * Movement klasse - Eksekverer bevægelseskommandoer
 *
 * Denne klasse håndterer højniveau bevægelser som at køre lige,
 * dreje til specifik heading, osv.
 */
class Movement {
public:
    /**
     * Constructor
     */
    Movement();

    /**
     * Initialiserer movement controller
     * @param motors Pointer til Motors objekt
     * @param imu Pointer til IMU objekt
     * @return true hvis succesfuld, false ved fejl
     */
    bool begin(Motors* motors, IMU* imu);

    /**
     * Kører lige med automatisk kurs korrektion. Skal kaldes løbende.
     * @param speed Hastighed (-255 til 255, negativ = baglæns)
     */
    void driveStraight(int speed);

    /**
     * Drejer til specifik heading
     * @param targetHeading Mål heading i grader (0-360)
     * @return true hvis heading er nået
     */
    bool turnToHeading(float targetHeading);

    /**
     * Vælger om drejninger kryber lidt baglæns i stedet for lidt frem
     * @param backward true når fronten er uden for kablet
     */
    void setPivotBackward(bool backward) { pivotBackward = backward; }

    /**
     * Stopper al bevægelse
     */
    void stop();

    /**
     * Drej på stedet
     * @param direction LEFT eller RIGHT
     * @param speed Drejnings hastighed
     */
    void turnInPlace(Direction direction, int speed);

    /**
     * Tjek om robotten bevæger sig
     * @return true hvis bevæger sig
     */
    bool isMoving();

    /**
     * Tjek om robotten drejer
     * @return true hvis drejer
     */
    bool isTurning();

    /**
     * Sæt target heading for lige kørsel
     * @param heading Target heading (0-360)
     */
    void setTargetHeading(float heading);

    /**
     * Flyt målet løbende under kørsel uden at nulstille kursstyringen
     * @param heading Ny heading (grader)
     */
    void steerToHeading(float heading);

    /**
     * Hent nuværende kursfejl, positiv = målet er til højre (grader)
     */
    float getHeadingError();

    /**
     * Brug nuværende retning som target heading og nulstil kursstyringen
     */
    void holdCurrentHeading();

    /**
     * Hent nuværende target heading
     * @return Target heading
     */
    float getTargetHeading();

private:
    /**
     * Korrigerer kurs for at holde target heading
     * @param baseSpeed Grundhastighed (negativ = baglæns)
     */
    void correctDrift(int baseSpeed);

    /**
     * Nulstiller PID controlleren
     */
    void resetPID();

    /**
     * Simpel PID controller til heading korrektion
     * @param error Heading fejl i grader (positiv = mål er til højre)
     * @param dt Tid siden sidste beregning i sekunder
     * @return Korrektions værdi (positiv = drej til højre)
     */
    int calculatePIDCorrection(float error, float dt);

    // Hardware pointere
    Motors* motorsPtr;
    IMU* imuPtr;

    // Movement state
    float targetHeading;
    bool turningActive;
    bool pivotBackward = false;
    bool movingForward;
    bool movingBackward;

    // PID kontrol variabler
    float lastError;
    float integralTerm;
    unsigned long lastPIDTime;
    bool pidActive;

    // State
    bool initialized;
};

#endif // MOVEMENT_H
