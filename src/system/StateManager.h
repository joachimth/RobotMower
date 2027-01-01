#ifndef STATE_MANAGER_H
#define STATE_MANAGER_H

#include <Arduino.h>
#include "../config/Config.h"
#include "Logger.h"

/**
 * RobotState enum - Definerer alle robot tilstande
 */
enum RobotState {
    STATE_IDLE,             // Inaktiv, venter på kommando
    STATE_MANUAL,           // Manuel kontrol
    STATE_CALIBRATING,      // Kalibrerer sensorer
    STATE_MOWING,           // Klipper aktivt
    STATE_TURNING,          // Drejer
    STATE_AVOIDING,         // Undgår forhindring
    STATE_RETURNING,        // Vender tilbage til base (følger perimeter)
    STATE_SEARCHING_SIGNAL, // Søger efter perimeter signal
    STATE_CHARGING,         // Lader batteri
    STATE_ERROR             // Fejltilstand
};

/**
 * StateManager klasse - Håndterer robot state machine
 *
 * Denne klasse kontrollerer robot tilstande og overgange mellem dem.
 */
class StateManager {
public:
    /**
     * Constructor
     */
    StateManager();

    /**
     * Initialiserer state manager
     * @return true hvis succesfuld, false ved fejl
     */
    bool begin();

    /**
     * Opdaterer state machine
     * Kalder denne regelmæssigt i loop()
     */
    void update();

    /**
     * Sætter ny robot tilstand
     * @param newState Ny tilstand
     * @return false i fejltilstand, som kun recoverFromError() kan forlade
     */
    bool setState(RobotState newState);

    /**
     * Skifter kun tilstand hvis robotten stadig er i den forventede.
     * Bruges af loop(), så et samtidigt Stop fra web ikke bliver overskrevet.
     * @return true hvis tilstanden blev skiftet
     */
    bool transition(RobotState expected, RobotState newState);

    /**
     * Var klipningen sat på pause? Nulstiller flaget.
     */
    bool takeResume();

    /** Er klipningen sat på pause, så Start fortsætter mønsteret? */
    bool isPaused() const { return paused; }

    /** Klipper, vender eller undviger */
    bool isMowing() const {
        return currentState == STATE_MOWING || currentState == STATE_TURNING || currentState == STATE_AVOIDING;
    }

    /**
     * Hent nuværende tilstand
     * @return Nuværende state
     */
    RobotState getState();

    /**
     * Hent forrige tilstand
     * @return Forrige state
     */
    RobotState getPreviousState();

    /**
     * Hent tilstands navn som string
     * @return String navn
     */
    String getStateName();

    /**
     * Hent tilstands navn for specifik state
     * @param state Tilstand
     * @return String navn
     */
    String getStateName(RobotState state);

    /**
     * Starter klipning, eller genoptager efter pause
     * @return false i fejltilstand
     */
    bool startMowing();

    /**
     * Pauser klipning
     */
    void pauseMowing();

    /**
     * Stopper klipning
     */
    void stopMowing();

    /**
     * Starter return til base (følger perimeter)
     */
    void returnToBase();

    /**
     * Starter signal søgning
     */
    void searchForSignal();

    /**
     * Håndterer fejl
     * @param errorMessage Fejlbesked
     */
    void handleError(String errorMessage);

    /**
     * Genoptager fra fejl tilstand
     */
    void recoverFromError();

    /**
     * Tjek om robotten er aktiv (mower, turning, avoiding)
     * @return true hvis aktiv
     */
    bool isActive();

    /**
     * Tjek om der er fejl
     * @return true hvis i fejltilstand
     */
    bool hasError();

    /**
     * Hent fejlbesked
     * @return Fejlbesked (tom hvis ingen fejl)
     */
    String getErrorMessage();

    /**
     * Hent tid i nuværende tilstand
     * @return Millisekunder i tilstand
     */
    unsigned long getTimeInState();

    /**
     * Hent antal state skift (ændres hver gang en ny state startes)
     */
    uint32_t getChangeCount() const { return changeCount; }

private:
    bool changeState(RobotState newState, bool checkExpected, RobotState expected, bool leaveError = false);

    /**
     * Kaldes når state ændres
     * @param oldState Gammel tilstand
     * @param newState Ny tilstand
     */
    void onStateEnter(RobotState oldState, RobotState newState);

    /**
     * Kaldes når state forlades
     * @param state Tilstand der forlades
     */
    void onStateExit(RobotState state);

    /**
     * Tjek for state timeout
     */
    void checkStateTimeout();

    // Tilstande
    volatile RobotState currentState;
    volatile RobotState previousState;

    // Timing
    unsigned long stateStartTime;
    volatile uint32_t changeCount;

    // Fejl info
    String lastError;

    // Pause
    volatile bool paused;

    // Tilstanden skiftes både fra loop() og web task
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

    // Initialization flag
    bool initialized;
};

#endif // STATE_MANAGER_H
