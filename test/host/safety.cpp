// Tester aflæsning af stopknap, løftekontakt og kofanger mod et simuleret
// MCP23017 modul. Kør med test/host/run.sh
#include "../../src/hardware/SafetySensors.h"
#include "../../src/system/Settings.h"
#include <Wire.h>

unsigned long simMicros = 0;
int simPwm[40] = {};
void (*simInterrupt[40])() = {};
bool simMagCalibrated = false;
SerialStub Serial;
WireStub Wire;
void simAdvance(unsigned long us) { simMicros += us; }

// ---- Modul og ledninger ----
static bool present = true;
static uint8_t regs[0x16];
static bool stopWire, liftWire;        // Målepunkternes ledning og modstand er på
static bool stopClosed, liftClosed, leftClosed, rightClosed;
static uint8_t floating = 0xFF;        // Ladning på ben uden ledning

static void powerOn() {
    memset(regs, 0, sizeof(regs));
    regs[0] = regs[1] = 0xFF;
}

static uint8_t readPortA() {
    bool levels[8], driven[8] = {};
    levels[0] = stopClosed;               driven[0] = stopWire;
    levels[1] = stopClosed && liftClosed; driven[1] = liftWire;
    levels[2] = false;                    driven[2] = leftClosed;
    levels[3] = false;                    driven[3] = rightClosed;
    uint8_t out = 0;
    for (int i = 0; i < 8; i++) {
        bool level = driven[i] ? levels[i] : (regs[0x0C] >> i & 1) ? true : (floating >> i & 1);
        out |= level << i;
    }
    return out;
}

static uint8_t written[4];
void WireStub::write(uint8_t v) { if (this->written < 4) ::written[this->written] = v; if (this->written++ == 0) reg = v; }
uint8_t WireStub::endTransmission(bool) {
    if (!present || addr != EXPANDER_ADDR) return 2;
    for (int i = 1; i < written; i++) regs[reg + i - 1] = ::written[i];
    floating &= regs[0x00]; // Ben sat som output trækkes til OLATA = 0
    return 0;
}
void WireStub::requestFrom(uint8_t, uint8_t n) {
    pos = 0; count = present ? n : 0;
    for (int i = 0; i < count; i++) buf[i] = reg + i == 0x12 ? readPortA() : regs[reg + i];
}

static int failures = 0;
static void check(bool ok, const char* name) {
    printf("%s  %s\n", ok ? "OK  " : "FEJL", name);
    if (!ok) failures++;
}

static void reset(bool stop, bool lift, bool bumper) {
    settings.stopButton = stop; settings.liftSensor = lift; settings.bumper = bumper;
    present = true; floating = 0xFF; powerOn();
    stopWire = liftWire = stopClosed = liftClosed = leftClosed = rightClosed = true;
}
static void run(SafetySensors& s, unsigned long ms, bool driving = false) {
    for (unsigned long end = millis() + ms; millis() < end; simAdvance(1000)) s.update(driving);
}
// Tid fra nu til robotten må stoppe (ms)
static unsigned long timeToProblem(SafetySensors& s) {
    unsigned long start = millis();
    while (!s.getProblem() && millis() - start < 2000) { s.update(true); simAdvance(1000); }
    return millis() - start;
}
static bool says(SafetySensors& s, const char* text) { return s.getProblem() && strstr(s.getProblem(), text); }

int main() {
    simAdvance(1000000);
    printf("--- Stopknap, loeft og kofanger ---\n");
    { reset(false, false, false); present = false; SafetySensors s; s.begin(); run(s, 500, true);
      check(!s.getProblem() && !s.isBumperLeft() && !s.isBumperRight(), "Intet monteret: koerer som foer"); }
    { reset(true, true, true); SafetySensors s; s.begin();
      check(!s.getProblem() && s.getStop() == CONTACT_OK && s.getLift() == CONTACT_OK, "Alt i orden lige efter opstart");
      stopClosed = false; unsigned long t = timeToProblem(s);
      check(t <= 40 && says(s, "Stopknappen"), "Stopknap stopper inden for 40 ms");
      check(s.getLift() == CONTACT_UNKNOWN, "  Loeft er ukendt imens");
      stopClosed = true; run(s, 200); check(!s.getProblem(), "  Fri igen, naar knappen traekkes ud");
      liftClosed = false; t = timeToProblem(s);
      check(t <= 40 && says(s, "løftet") && s.getStop() == CONTACT_OK, "Lige loeft opdages inden for 40 ms");
      liftClosed = true; run(s, 200);
      leftClosed = false; run(s, 50, true);
      check(s.isBumperLeft() && !s.isBumperRight() && !s.getProblem(), "Kofanger: kun venstre side");
      run(s, 11000, true); check(says(s, "Kofangeren"), "  Slipper den ikke, kommer der en fejl");
      run(s, 11000, false); check(!s.getProblem(), "  Men ikke naar robotten holder stille"); }
    { reset(true, true, true); SafetySensors s; s.begin(); present = false; unsigned long t = timeToProblem(s);
      check(t <= 50 && says(s, "Ingen kontakt"), "Modulet falder ud: stopper inden for 50 ms");
      check(s.isBumperLeft() && s.isBumperRight() && s.getStop() == CONTACT_UNKNOWN, "  Intet ser ud til at vaere i orden");
      present = true; powerOn(); run(s, 1000); check(!s.getProblem(), "  Virker igen, naar modulet er tilbage"); }
    { reset(true, false, false); present = false; SafetySensors s; s.begin(); check(s.getProblem(), "Slaaet til uden modul: koerer ikke"); }
    { reset(true, true, false); SafetySensors s; s.begin(); floating = 0xFF; powerOn(); stopClosed = liftClosed = false; run(s, 200);
      check(s.getProblem(), "Modulet genstarter: gamle maalinger bruges ikke"); }
    { reset(true, false, false); stopWire = false; SafetySensors s; s.begin(); check(says(s, "Stopknappen"), "Stopknap aldrig forbundet: udloest"); }
    { reset(false, true, false); liftWire = false; SafetySensors s; s.begin(); check(s.getProblem(), "Loeftekontakt aldrig forbundet: udloest"); }
    { reset(false, false, true); leftClosed = rightClosed = false; SafetySensors s; s.begin(); run(s, 50, true);
      check(s.isBumperLeft() && s.isBumperRight(), "Kofanger aldrig forbundet: trykket ind"); }
    printf(failures ? "\n%d FEJLEDE\n" : "\nAlle bestod\n", failures);
    return failures != 0;
}
