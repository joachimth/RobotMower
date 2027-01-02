#ifndef PATH_PLANNER_H
#define PATH_PLANNER_H

#include <Arduino.h>
#include "../config/Config.h"
#include "../system/Logger.h"

/**
 * Et mønster der kan gemmes og fortsættes senere. Alt er målt fra startpunktet
 * i startretningen (frem og højre, cm), så det også passer efter en genstart.
 */
struct PatternState {
    float turned;                         // Rækkernes retning i forhold til startretningen (grader)
    float originForward, originRight;     // Omgangens hjørne
    float rowLength, rowWidth;
    float minAlong, maxAlong;
    int16_t row, totalRows;               // row er næste række der begynder ved hjørnets ende
    int8_t sideSign;
    uint8_t pass, totalPasses;
};

/** Hvor robotten skal stå for at fortsætte et gemt mønster */
struct Placement {
    float forward, right;   // cm fra startpunktet
    float heading;          // Grader i forhold til startretningen, positiv med uret
};

/**
 * PathPlanner klasse - Planlægger rækkerne i et rektangulært felt
 *
 * Robotten sættes i feltets ene hjørne med næsen langs rækkerne. Række 0 går
 * ligeud fra startpunktet, og de næste ligger på linjer med én rækkebreddes
 * afstand. Da hver række har en fast linje, lægger små fejl sig ikke sammen.
 *
 *   ^   |   ^
 *   |   v   |
 *   0   1   2      (feltet til højre)
 *
 * Med krydsklip køres feltet bagefter igennem på tværs fra slutpunktet.
 *
 * "Langs" (along) er afstand i række 0's retning, "side" er afstand mod de
 * næste rækker. Begge i cm fra hjørnet.
 */
class PathPlanner {
public:
    PathPlanner();

    bool begin();

    /**
     * Start et nyt mønster med startpunkt i position 0,0
     * @param startHeading Retning for første række (grader)
     */
    void startNewPattern(float startHeading);

    /** Mønsteret som det skal fortsættes, hvis robotten stilles på plads igen */
    PatternState getState() const;
    static Placement getPlacement(const PatternState& state);

    /**
     * Fortsæt et gemt mønster. Robotten står på getPlacement().
     * @param heading Robottens retning nu (grader)
     * @param x, y Får positionen som Odometry skal sættes til (cm)
     */
    void resume(const PatternState& state, float heading, float& x, float& y);

    /**
     * Opdatér med robottens anslåede position (cm, se Odometry).
     * Kaldes løbende i alle tilstande under klipning.
     */
    void update(float x, float y);

    /** Skal rækken slutte nu? */
    bool shouldTurn();

    /** Retning robotten skal styre for at ramme og følge rækkens linje (grader) */
    float getSteerHeading();

    /** Rækkens egen retning (grader) */
    float getTargetHeading();

    /** Retning mod de næste rækker (grader) */
    float getSideHeading();

    /** Hvilken vej drejes ved enden af rækken */
    Direction getTurnDirection();

    void startTurn();
    bool isTurning();

    /** Afstand til den næste rækkes linje, negativ når den er passeret (cm) */
    float getDistanceToNextRow();

    /**
     * Vendingen er nået til den næste række.
     * @param blocked true hvis robotten ikke kunne komme til siden
     */
    void nextRow(bool blocked = false);

    /** Fremgang i rækkens retning (cm). Kun forskelle har betydning. */
    float getProgress();

    /** Afstand til rækkens planlagte ende (cm) */
    float getRemaining();

    /** Rækken slutter her, fordi der er en kant (væg, hæk, hegn) */
    void edgeFound();

    /** Er robotten tæt på et sted, hvor der før blev fundet en kant? */
    bool isNearKnownEdge();

    /** Hvor langt er der til feltets grænse i den retning (cm)? right set i kørselsretningen */
    float getRoomToSide(bool right);

    /** Er den side af rækken (set i kørselsretningen) allerede klippet? */
    bool isMownSide(bool right);

    bool isPatternComplete();
    bool isActive() const { return patternActive; }

    bool isLastRow() const { return currentRow + 1 >= totalRows; }
    int getCurrentRow() const { return currentRow; }
    int getTotalRows() const { return totalRows; }
    int getPass() const { return pass; }
    int getTotalPasses() const { return totalPasses; }

    /** Samlet fremgang i mønsteret (0-100) */
    int getPercent();

    /** Position i forhold til startpunkt og startretning (cm) */
    float getMapForward() const { return mapForward; }
    float getMapRight() const { return mapRight; }
    float getMapHeading() const { return startHeading; }

    void reset();

    // Perimeter kabel
    void perimeterReached();
    bool wasPerimeterTriggered();
    void clearPerimeterTrigger();

private:
    bool startCrossPass();
    bool isForwardRow() const { return currentRow % 2 == 0; }

    // Feltet i denne omgang
    float baseHeading;        // Retning for række 0
    float originX, originY;   // Hjørnet
    int sideSign;             // 1 = næste række ligger til højre for baseHeading, -1 = venstre
    float rowLength;
    float rowWidth;
    float rowLine;            // Linjen robotten følger nu (side, cm)
    int totalRows;

    // Hvor er vi
    int pass, totalPasses;
    int currentRow;
    float posX, posY;
    float along, side;
    float mapForward, mapRight;
    float startHeading;
    float minAlong, maxAlong;       // Ender der faktisk er nået
    float knownEdge[2];             // Kanter fundet i rækkernes to retninger
    bool hasKnownEdge[2];
    int blockedShifts;              // Vendinger i træk uden plads til siden

    unsigned long rowTime;          // Tid i rækken (ms)
    unsigned long lastUpdateTime;
    bool turning;
    bool patternActive;
    bool initialized;
    bool perimeterTriggered;
};

#endif // PATH_PLANNER_H
