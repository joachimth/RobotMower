// Tester koden til web interfacet
#include "../../src/web/AccessCode.h"
#include <Preferences.h>

unsigned long simMicros = 0;
bool simMagCalibrated = false;
void simAdvance(unsigned long us) { simMicros += us; }

static int failures = 0;
static void check(bool ok, const char* name) {
    printf("%s  %s\n", ok ? "OK  " : "FEJL", name);
    if (!ok) failures++;
}

static String cookieFrom(const AccessCode& access) {
    String header = access.getCookie();
    return "andet=1; " + header.substring(0, header.indexOf(";"));
}

int main() {
    printf("--- Kode ---\n");
    AccessCode access;
    access.begin();
    check(access.isAllowed(true, "/api/start", ""), "Uden kode er alt aabent");
    check(!access.isKnown("robot="), "En tom noegle godkendes ikke");
    check(access.login("") != nullptr, "Man kan ikke logge ind uden en valgt kode");
    check(access.change("12345") != nullptr && !access.isSet(), "For kort kode afvises");
    check(access.change("haven42") == nullptr, "Koden vaelges");

    String cookie = cookieFrom(access);
    for (const char* url : {"/api/start", "/api/cutting/unlock", "/api/cutting/start", "/api/manual/forward", "/api/settings",
                            "/api/code", "/api/return-to-base", "/api/reset-error", "/api/perimeter/disable", "/wifi/reset", "/api/stop/x"}) {
        check(!access.isAllowed(true, url, "") && !access.isAllowed(true, url, "robot=forkert") && access.isAllowed(true, url, cookie), url);
    }
    for (const char* url : {"/api/stop", "/api/pause", "/api/manual/stop", "/api/cutting/stop", "/api/cutting/lock", "/api/login"}) {
        check(access.isAllowed(true, url, ""), url);
    }
    check(access.isAllowed(false, "/api/status", ""), "Status kan altid ses");

    AccessCode restarted;
    restarted.begin();
    check(restarted.isSet() && restarted.isKnown(cookie), "Kode og telefon huskes efter genstart");

    simMicros = 10000000;
    for (int i = 0; i < 5; i++) restarted.login("forkert");
    check(restarted.login("haven42") != nullptr, "Laast efter 5 forkerte forsoeg");
    check(restarted.isKnown(cookie), "  En godkendt telefon virker stadig");
    simMicros += 61000000;
    check(restarted.login("haven42") == nullptr, "  Aaben igen efter et minut");

    check(restarted.change("nykode99") == nullptr && !restarted.isKnown(cookie), "Ny kode: gamle telefoner skal skrive den");
    restarted.clear();
    check(!restarted.isSet() && restarted.isAllowed(true, "/api/start", ""), "Koden kan slettes over USB");
    printf(failures ? "\n%d FEJLEDE\n" : "\nAlle bestod\n", failures);
    return failures != 0;
}
