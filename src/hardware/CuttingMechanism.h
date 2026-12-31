#ifndef CUTTING_MECHANISM_H
#define CUTTING_MECHANISM_H

#include <Arduino.h>
#include "../config/Config.h"

/**
 * CuttingMechanism klasse - Kontrollerer klippermotor via relay
 *
 * Denne klasse håndterer tænd/sluk af klippemekanismen via et relay.
 * Vigtige sikkerhedsfunktioner inkluderet.
 */
class CuttingMechanism {
public:
    /**
     * Constructor
     */
    CuttingMechanism();

    /**
     * Initialiserer cutting mechanism
     * @return true hvis succesfuld, false ved fejl
     */
    bool begin();

    /**
     * Låser automatisk hvis låsen har været åben længe uden brug.
     * Kaldes i loop().
     */
    void update();

    /**
     * Starter klippermotor. Kan kaldes igen mens den kører, se getTimeSinceStart().
     * @return true hvis motoren kører
     */
    bool start();

    /**
     * Tid siden seneste start() kald (ms)
     */
    unsigned long getTimeSinceStart();

    /**
     * Stopper klippermotor
     */
    void stop();

    /**
     * Tjek om klippermotor kører
     * @return true hvis kører
     */
    bool isRunning();

    /**
     * Nødstop af klippermotor
     */
    void emergencyStop();

    /**
     * Aktiver/deaktiver sikkerhedslock
     * Når locked, kan motor ikke startes
     * @param locked true = locked, false = unlocked
     */
    void setSafetyLock(bool locked);

    /**
     * Tjek om safety lock er aktiv
     * @return true hvis locked
     */
    bool isSafetyLocked();

private:
    volatile bool running;
    volatile bool safetyLocked;
    bool initialized;
    volatile unsigned long lastStartTime;
    volatile unsigned long lastUseTime;

    // Web task og loop() må ikke ændre relæ og lås samtidig
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
};

#endif // CUTTING_MECHANISM_H
