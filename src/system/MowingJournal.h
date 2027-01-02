#ifndef MOWING_JOURNAL_H
#define MOWING_JOURNAL_H

#include <Arduino.h>
#include "../navigation/MowingNavigator.h"

/**
 * MowingJournal klasse - Husker den igangværende klipning og de tidligere
 *
 * Mønsteret gemmes i flash, hver gang robotten holder stille for enden af en
 * række. Derfor kan en klipning fortsættes efter en fejl, et batteriskift eller
 * en genstart. Intet her starter robotten: det gør kun et tryk på Start.
 *
 * Alle metoder kaldes fra loop(), undtagen dem der står under "Fra web".
 */
class MowingJournal {
public:
    static const int HISTORY_SIZE = 20;
    static const int REASON_SIZE = 64;

    /** Indlæs fra flash. LittleFS skal være startet. */
    void begin(PathPlanner* planner, CoverageMap* map, MowingNavigator* navigator);

    /** Kaldes i hvert loop: tæller knivens timer */
    void update(bool bladeRunning, bool mowing);

    /** Et nyt mønster er startet. En ufærdig klipning flyttes til historikken. */
    void started();

    /** Gem hvor langt robotten er. Blokerer kort, så den skal holde stille. */
    void save();

    /** Klipningen stoppede, før den var færdig. Tom årsag = stoppet af brugeren. */
    void interrupted(const String& reason);

    /** Hele mønsteret er klippet */
    void finished();

    /** Fortsæt den gemte klipning med robotten stillet på plads */
    bool resumePlaced();

    // ---- Fra web ----
    bool hasJob() const { return jobValid; }

    /** Kan den fortsætte, hvor robotten står nu? Ikke efter genstart eller kalibrering. */
    bool canContinueHere() const { return jobValid && planner->isActive(); }

    struct JobInfo {
        int row, totalRows, pass, totalPasses, percent;
        unsigned long seconds;
        Placement place;
        char reason[REASON_SIZE];
    };
    JobInfo getJobInfo();

    String historyJSON();
    void bladeReplaced() { bladeResetRequested = true; }

private:
    struct Job {
        PatternState pattern;
        int16_t fieldLength, fieldWidth;
        bool fieldLeft;
        bool bladeUsed;
        uint8_t percent;
        uint16_t area;          // m²
        uint32_t startedAt;     // Sekunder siden 1970, 0 = uret var ikke stillet
        uint32_t mowedTime;     // ms
        char reason[REASON_SIZE];
    };
    struct Entry {
        uint32_t startedAt;
        uint16_t minutes;
        uint16_t area;          // m²
        uint8_t percent;
        bool finished;
        bool bladeUsed;
        char reason[REASON_SIZE];
    };

    void capture(Job& next);
    void store(const Job& next);
    void archive(bool finished);
    void saveBladeTime();

    PathPlanner* planner = nullptr;
    CoverageMap* map = nullptr;
    MowingNavigator* navigator = nullptr;

    Job job = {};
    volatile bool jobValid = false;
    struct History {
        int32_t count;
        Entry entries[HISTORY_SIZE];    // Nyeste først
    };
    History history = {};

    volatile uint32_t bladeTime = 0;    // ms siden kniven blev skiftet
    uint32_t savedBladeTime = 0;
    unsigned long lastUpdate = 0;
    volatile bool bladeResetRequested = false;

    // Web task'en læser, mens loop() skriver
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
};

extern MowingJournal journal;

#endif // MOWING_JOURNAL_H
