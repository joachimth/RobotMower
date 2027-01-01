#ifndef PERIMETER_GUARD_H
#define PERIMETER_GUARD_H

#include <Arduino.h>
#include "../config/Config.h"
#include "../hardware/IMU.h"
#include "../hardware/Motors.h"
#include "../hardware/PerimeterReceiver.h"
#include "Movement.h"

/** Hvad kalderen skal gøre efter PerimeterGuard::update() */
enum PerimeterGuardAction {
    GUARD_PASS,         // Kør som normalt
    GUARD_HOLD,         // Vagten styrer motorerne. Kniven skal være stoppet.
    GUARD_RECOVERED,    // Robotten er lige kommet ind igen. Skift retning.
    GUARD_FAILED        // Robotten er stoppet og skal have hjælp
};

/**
 * PerimeterGuard - Holder robotten inden for kablet
 *
 * Spolen sidder foran, så robotten opdager kablet når fronten krydser det.
 * Vagten husker hvilken vej der er ud, og kører modsat indtil robotten er godt
 * inde igen. Mistes signalet, holder robotten stille.
 */
class PerimeterGuard {
public:
    bool begin(Motors* motors, Movement* movement, IMU* imu);

    /** Glem alt (når robotten startes) */
    void reset();

    /**
     * Registrér side og bevægelse. Kaldes så ofte som muligt, også mens en
     * manøvre venter, så vagten ved hvordan kablet blev krydset.
     */
    void observe(PerimeterState state);

    /**
     * Kør vagten. Blokerer ikke.
     * @param obstacleAhead Der kan ikke køres fremad
     */
    PerimeterGuardAction update(PerimeterState state, bool obstacleAhead);

    /** Forklaring efter GUARD_FAILED */
    const char* getFailure() const { return failure; }

private:
    enum Motion { MOTION_NONE, MOTION_FORWARD, MOTION_BACKWARD, MOTION_LEFT, MOTION_RIGHT };

    Motion currentMotion() const;
    bool headingInward() const;
    void startRecovery();
    PerimeterGuardAction recover(PerimeterState state, bool obstacleAhead);
    PerimeterGuardAction fail(const char* reason);

    Motors* motorsPtr = nullptr;
    Movement* movementPtr = nullptr;
    IMU* imuPtr = nullptr;

    PerimeterState lastState = PERIMETER_NO_SIGNAL;
    Motion lastMotion = MOTION_NONE;
    bool outwardKnown = false;
    float outwardHeading = 0;           // Retningen ud over kablet
    unsigned long outsideSince = 0;

    bool signalLost = false;
    unsigned long lostSince = 0;

    bool recovering = false;
    bool recoverForward = false;
    bool recoverInside = false;         // Kablet er krydset på vej ind
    unsigned long recoverStart = 0;
    unsigned long recoverInsideSince = 0;

    const char* failure = "";
};

#endif // PERIMETER_GUARD_H
