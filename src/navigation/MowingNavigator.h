#ifndef MOWING_NAVIGATOR_H
#define MOWING_NAVIGATOR_H

#include <Arduino.h>
#include "../config/Config.h"
#include "../hardware/IMU.h"
#include "../hardware/Motors.h"
#include "../hardware/Sensors.h"
#include "CoverageMap.h"
#include "Movement.h"
#include "ObstacleAvoidance.h"
#include "Odometry.h"
#include "PathPlanner.h"

/** Hvad state machinen skal gøre efter et kald */
enum NavResult {
    NAV_RUNNING,   // Bliv i tilstanden
    NAV_ROW,       // Kør videre i rækken
    NAV_TURN,      // Rækken er slut, vend
    NAV_OBSTACLE,  // Noget i vejen, kør udenom
    NAV_FINISHED,  // Hele mønsteret er færdigt
    NAV_STUCK      // Kan ikke komme fri
};

/**
 * MowingNavigator klasse - Kører robotten gennem mønsteret
 *
 * Styrer de tre tilstande under klipning: følg rækken, vend, og kør uden om
 * forhindringer. Hvert kald returnerer med det samme, så kniv, sikkerhed og
 * web altid bliver passet imens. Kniven styres i main.cpp.
 */
class MowingNavigator {
public:
    void begin(Motors* motors, IMU* imu, Movement* movement, Sensors* sensors,
               ObstacleAvoidance* obstacles, Odometry* odometry, PathPlanner* planner,
               CoverageMap* map);

    /** Start et nyt mønster her, i den retning robotten peger */
    void start();

    /** Fortsæt et gemt mønster. Robotten står på PathPlanner::getPlacement(). */
    void resume(const PatternState& state, unsigned long mowedTime);

    /**
     * Opdatér position, kort og tid. Kaldes ved hver IMU opdatering.
     * @param mowing true når robotten klipper, vender eller undviger
     * @param bladeOn true når kniven kører
     */
    void track(bool mowing, bool bladeOn);

    NavResult driveRow(bool entered);
    NavResult turn(bool entered);
    NavResult avoid(bool entered);

    /** Perimeterkablet blev ramt under en vending eller undvigelse */
    void boundaryHit() { boundary = true; }

    /** Står stille for at nulstille gyroen */
    bool isResting() const { return resting; }

    /** Klippetid for hele mønsteret og siden sidste start (ms) */
    unsigned long getTotalTime() const { return totalTime; }
    unsigned long getSessionTime() const { return sessionTime; }
    void resetSessionTime() { sessionTime = 0; }

private:
    void resetProgress(unsigned long mowedTime);

    enum TurnPhase { TURN_REST, TURN_OUT, TURN_SHIFT, TURN_IN };
    enum AvoidPhase { AVOID_BACKUP, AVOID_TURN_OUT, AVOID_SIDE, AVOID_TURN_BACK, AVOID_PASS };

    /** Drej til en retning. NAV_RUNNING, NAV_ROW (nået) eller NAV_STUCK. */
    NavResult turnTo(float heading);
    void startTurnTo();

    bool lookAhead();                 // Opdatér sensorer, true = noget i vejen
    bool hasRoom(float sign);         // Plads i feltet til at køre udenom den vej
    float pickSide();                 // +1 højre, -1 venstre, 0 = ingen plads
    void startBackup();
    NavResult endRowAtEdge();

    Motors* motors = nullptr;
    IMU* imu = nullptr;
    Movement* movement = nullptr;
    Sensors* sensors = nullptr;
    ObstacleAvoidance* obstacles = nullptr;
    Odometry* odometry = nullptr;
    PathPlanner* planner = nullptr;
    CoverageMap* map = nullptr;

    unsigned long lastTrack = 0;
    volatile unsigned long totalTime = 0;
    volatile unsigned long sessionTime = 0;
    unsigned long lastGyroRest = 0;

    bool boundary = false;
    bool resting = false;

    // Række
    bool pivoting = false;
    unsigned long skewedSince = 0;    // Kursen har været skæv siden, 0 = lige

    // Vending
    TurnPhase turnPhase = TURN_OUT;
    unsigned long phaseStart = 0;

    // Undvigelse
    AvoidPhase avoidPhase = AVOID_BACKUP;
    bool giveUpRow = false;           // Det er en kant: bak fri og vend
    int attempts = 0;
    float attemptProgress = 0;        // Hvor i rækken forsøgene startede
    float obstacleProgress = 0;       // Hvor i rækken forhindringen blev set
    float sideSign = 1;
    int blockedSides = 0;
    float phaseDistance = 0;

    // Fremgang i drejning
    float turnBestError = 0;
    unsigned long turnProgressTime = 0;
    unsigned long freeingUntil = 0;   // Rokker sig fri indtil
    int stuckCount = 0;
};

#endif // MOWING_NAVIGATOR_H
