#include "MowingJournal.h"
#include "Settings.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <time.h>

MowingJournal journal;

static const char* JOURNAL_NAMESPACE = "journal";
static const char* MAP_FILE = "/map.bin";
static const uint32_t CLOCK_VALID = 1700000000;     // Før det er uret ikke stillet
static const uint32_t SHORTEST_ENTRY = 60000;       // Korte forsøg skal ikke fylde i historikken (ms)
static const uint32_t BLADE_SAVE_STEP = 60000;      // (ms)

static uint32_t clockNow() {
    time_t now = time(nullptr);
    return now > (time_t)CLOCK_VALID ? (uint32_t)now : 0;
}

// Afkort uden at dele et dansk bogstav i to
static void copyText(char* target, const String& text) {
    size_t length = min((size_t)text.length(), (size_t)MowingJournal::REASON_SIZE - 1);
    if (length < text.length()) {
        while (length > 0 && (text[length] & 0xC0) == 0x80) {
            length--;
        }
    }
    memcpy(target, text.c_str(), length);
    target[length] = 0;
}

// Gemte data fra en anden version har en anden størrelse og bliver ignoreret
template <class T>
static bool loadBlob(Preferences& prefs, const char* key, T& value) {
    return prefs.getBytesLength(key) == sizeof(T) && prefs.getBytes(key, &value, sizeof(T)) == sizeof(T);
}

void MowingJournal::begin(PathPlanner* p, CoverageMap* m, MowingNavigator* n) {
    planner = p;
    map = m;
    navigator = n;

    Preferences prefs;
    if (!prefs.begin(JOURNAL_NAMESPACE, true)) {
        return; // Intet gemt endnu
    }
    loadBlob(prefs, "history", history);
    history.count = constrain(history.count, 0, HISTORY_SIZE);
    bladeTime = savedBladeTime = prefs.getUInt("blade", 0);
    Job saved;
    bool found = loadBlob(prefs, "job", saved);
    prefs.end();
    if (!found) {
        return;
    }

    job = saved;
    job.reason[REASON_SIZE - 1] = 0;
    map->begin(job.fieldLength, job.fieldWidth, job.fieldLeft);
    File file = LittleFS.open(MAP_FILE, "r");
    if (file) {
        if (file.read(map->data(), CoverageMap::BYTES) != CoverageMap::BYTES) {
            map->begin(job.fieldLength, job.fieldWidth, job.fieldLeft);
        }
        file.close();
        map->recount();
    }
    jobValid = true;
    Logger::info("Found an unfinished mowing - it can be resumed from the web interface");
}

void MowingJournal::update(bool bladeRunning, bool mowing) {
    unsigned long now = millis();
    unsigned long elapsed = now - lastUpdate;
    lastUpdate = now;

    if (bladeRunning) {
        bladeTime = bladeTime + elapsed;
        job.bladeUsed = job.bladeUsed || mowing;
    } else if (bladeResetRequested) {
        bladeResetRequested = false;
        bladeTime = 0;
        saveBladeTime();
    } else if (bladeTime - savedBladeTime > BLADE_SAVE_STEP && !planner->isActive()) {
        saveBladeTime(); // Kørt manuelt. Under klipning sker det for enden af rækkerne.
    }
}

void MowingJournal::saveBladeTime() {
    Preferences prefs;
    if (prefs.begin(JOURNAL_NAMESPACE, false)) {
        prefs.putUInt("blade", bladeTime);
        prefs.end();
    }
    savedBladeTime = bladeTime;
}

void MowingJournal::started() {
    if (jobValid) {
        archive(false);
    }

    Job next = {};
    next.fieldLength = settings.fieldLength;
    next.fieldWidth = settings.fieldWidth;
    next.fieldLeft = settings.fieldLeft;
    next.startedAt = clockNow();
    store(next);
    save();
}

void MowingJournal::capture(Job& next) {
    next = job;
    next.pattern = planner->getState();
    next.percent = planner->getPercent();
    next.mowedTime = navigator->getTotalTime();
    next.area = lroundf(map->getCutArea());
}

void MowingJournal::store(const Job& next) {
    portENTER_CRITICAL(&mux);
    job = next;
    jobValid = true;
    portEXIT_CRITICAL(&mux);
}

static void writeJob(const void* data, size_t size) {
    Preferences prefs;
    if (prefs.begin(JOURNAL_NAMESPACE, false)) {
        prefs.putBytes("job", data, size);
        prefs.end();
    }
}

void MowingJournal::save() {
    if (!planner->isActive()) {
        return;
    }

    // Bliver strømmen afbrudt herefter, er det denne årsag der står tilbage
    Job next;
    capture(next);
    copyText(next.reason, "Robotten blev slukket eller genstartet");
    store(next);
    writeJob(&job, sizeof(job));
    saveBladeTime();

    File file = LittleFS.open(MAP_FILE, "w");
    if (file) {
        file.write(map->data(), CoverageMap::BYTES);
        file.close();
    }
}

void MowingJournal::interrupted(const String& reason) {
    // Kortet gemmes ikke her: en opdatering kan være i gang med at skrive filsystemet
    Job next;
    capture(next);
    copyText(next.reason, reason);
    store(next);
    writeJob(&job, sizeof(job));
    saveBladeTime();
}

void MowingJournal::finished() {
    if (!jobValid) {
        return;
    }
    job.mowedTime = navigator->getTotalTime();
    job.area = lroundf(map->getCutArea());
    job.percent = 100;
    job.reason[0] = 0;
    archive(true);
    saveBladeTime();
}

void MowingJournal::archive(bool isFinished) {
    bool keep = isFinished || job.mowedTime >= SHORTEST_ENTRY;
    Entry entry = {};
    entry.startedAt = job.startedAt;
    entry.minutes = job.mowedTime / 60000;
    entry.area = job.area;
    entry.percent = job.percent;
    entry.finished = isFinished;
    entry.bladeUsed = job.bladeUsed;
    memcpy(entry.reason, job.reason, REASON_SIZE);

    portENTER_CRITICAL(&mux);
    jobValid = false;
    if (keep) {
        memmove(&history.entries[1], &history.entries[0], sizeof(Entry) * (HISTORY_SIZE - 1));
        history.entries[0] = entry;
        history.count = min((int)history.count + 1, (int)HISTORY_SIZE);
    }
    portEXIT_CRITICAL(&mux);

    Preferences prefs;
    if (prefs.begin(JOURNAL_NAMESPACE, false)) {
        if (keep) {
            prefs.putBytes("history", &history, sizeof(history));
        }
        prefs.remove("job");
        prefs.end();
    }
}

bool MowingJournal::resumePlaced() {
    if (!jobValid) {
        return false;
    }
    navigator->resume(job.pattern, job.mowedTime);
    save();
    return true;
}

MowingJournal::JobInfo MowingJournal::getJobInfo() {
    portENTER_CRITICAL(&mux);
    Job copy = job;
    portEXIT_CRITICAL(&mux);

    JobInfo info = {};
    info.row = copy.pattern.row + 1;
    info.totalRows = copy.pattern.totalRows;
    info.pass = copy.pattern.pass;
    info.totalPasses = copy.pattern.totalPasses;
    info.percent = copy.percent;
    info.seconds = copy.mowedTime / 1000;
    info.place = PathPlanner::getPlacement(copy.pattern);
    memcpy(info.reason, copy.reason, REASON_SIZE);
    return info;
}

static String quoted(const char* text) {
    String json = "\"";
    for (const char* c = text; *c; c++) {
        if (*c == '"' || *c == '\\') {
            json += '\\';
        }
        if ((uint8_t)*c >= 0x20) {
            json += *c;
        }
    }
    json += '"';
    return json;
}

String MowingJournal::historyJSON() {
    static History copy; // Kun web task'en kalder, og dens stak er lille
    portENTER_CRITICAL(&mux);
    copy = history;
    portEXIT_CRITICAL(&mux);

    String json = "{\"bladeMinutes\":" + String((int)(bladeTime / 60000)) + ",\"entries\":[";
    for (int i = 0; i < copy.count; i++) {
        const Entry& entry = copy.entries[i];
        if (i > 0) {
            json += ",";
        }
        json += "{\"startedAt\":" + String((int)entry.startedAt);
        json += ",\"minutes\":" + String((int)entry.minutes);
        json += ",\"areaM2\":" + String((int)entry.area);
        json += ",\"percent\":" + String((int)entry.percent);
        json += entry.finished ? ",\"finished\":true" : ",\"finished\":false";
        json += entry.bladeUsed ? ",\"blade\":true" : ",\"blade\":false";
        json += ",\"reason\":" + quoted(entry.reason) + "}";
    }
    json += "]}";
    return json;
}
