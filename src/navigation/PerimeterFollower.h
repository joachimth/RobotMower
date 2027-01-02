#ifndef PERIMETER_FOLLOWER_H
#define PERIMETER_FOLLOWER_H

#include <Arduino.h>
#include "../config/Config.h"
#include "../hardware/Motors.h"

/**
 * PerimeterFollower - Følger kablet med uret rundt i haven
 *
 * Kører først lige ud til kablet krydses. Derefter styres der hele tiden mod
 * kablet, så spolen foran krydser det frem og tilbage og robotten følger med.
 * Der bruges kun hvilken side spolen er på: signalets styrke kan ikke skelne
 * mellem lige over kablet og langt fra det, da den falder til nul begge steder.
 */
class PerimeterFollower {
public:
    void begin(Motors* motors);

    /** Start forfra */
    void reset();

    /**
     * Opdatér motorerne. Blokerer ikke.
     * @param outside Spolen er uden for kablet
     * @return false hvis kablet ikke findes igen. Motorerne er stoppet.
     */
    bool update(bool outside);

private:
    Motors* motorsPtr = nullptr;
    bool wireFound = false;
    bool wasOutside = false;
    unsigned long sideSince = 0;
};

#endif // PERIMETER_FOLLOWER_H
