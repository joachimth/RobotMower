#include "AccessCode.h"
#include <Preferences.h>

AccessCode accessCode;

static const char* ACCESS_NAMESPACE = "access";
static const char* COOKIE_NAME = "robot=";

// Disse gør kun robotten mere sikker, eller er nødvendige for at komme ind
static const char* const OPEN_URLS[] = {
    "/api/stop", "/api/pause", "/api/manual/stop", "/api/cutting/stop", "/api/cutting/lock",
    "/api/login", "/api/time",
    "/update" // Har sit eget kodeord
};

void AccessCode::begin() {
    Preferences prefs;
    if (prefs.begin(ACCESS_NAMESPACE, true)) {
        code = prefs.getString("code", "");
        key = prefs.getString("key", "");
        prefs.end();
    }
}

// Bruger lige lang tid, uanset hvor mange tegn der passer
static bool sameText(const String& a, const String& b) {
    if (a.length() != b.length()) {
        return false;
    }
    uint8_t difference = 0;
    for (size_t i = 0; i < a.length(); i++) {
        difference |= a[i] ^ b[i];
    }
    return difference == 0;
}

bool AccessCode::isKnown(const String& cookie) const {
    if (key.length() == 0) {
        return false;
    }
    int start = cookie.indexOf(COOKIE_NAME);
    if (start < 0) {
        return false;
    }
    start += strlen(COOKIE_NAME);
    return sameText(cookie.substring(start, start + key.length()), key);
}

bool AccessCode::isAllowed(bool isPost, const String& url, const String& cookie) const {
    if (!isSet() || !isPost) {
        return true;
    }
    for (const char* open : OPEN_URLS) {
        if (url == open) {
            return true;
        }
    }
    return isKnown(cookie);
}

const char* AccessCode::login(const String& attempt) {
    if (failures >= MAX_ATTEMPTS) {
        if (millis() - lockedSince < LOCK_TIME) {
            return "For mange forkerte forsøg. Vent et minut";
        }
        failures = 0;
    }
    if (!isSet() || !sameText(attempt, code)) {
        if (++failures >= MAX_ATTEMPTS) {
            lockedSince = millis();
        }
        return "Forkert kode";
    }
    failures = 0;
    return nullptr;
}

const char* AccessCode::change(const String& newCode) {
    if (newCode.length() < (size_t)MIN_LENGTH || newCode.length() > (size_t)MAX_LENGTH) {
        return "Koden skal være på mindst 6 tegn og højst 32";
    }

    String newKey;
    for (int i = 0; i < 4; i++) {
        char part[9];
        snprintf(part, sizeof(part), "%08x", (unsigned int)esp_random());
        newKey += part;
    }

    Preferences prefs;
    bool saved = false;
    if (prefs.begin(ACCESS_NAMESPACE, false)) {
        saved = prefs.putString("code", newCode) > 0 && prefs.putString("key", newKey) > 0;
        prefs.end();
    }
    if (!saved) {
        return "Koden kunne ikke gemmes";
    }
    code = newCode;
    key = newKey;
    failures = 0;
    return nullptr;
}

void AccessCode::clear() {
    Preferences prefs;
    if (prefs.begin(ACCESS_NAMESPACE, false)) {
        prefs.clear();
        prefs.end();
    }
    code = "";
    key = "";
    failures = 0;
}

String AccessCode::getCookie() const {
    // SameSite: andre hjemmesider kan ikke sende kommandoer gennem telefonen
    return String(COOKIE_NAME) + key + "; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict";
}
