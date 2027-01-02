// Tester måleren på motorbatteriet mod et simuleret INA260 modul.
// Kør med test/host/run.sh
#include "../../src/hardware/MotorBattery.h"
#include "../../src/system/Settings.h"
#include <Wire.h>

unsigned long simMicros = 0;
int simPwm[40] = {};
void (*simInterrupt[40])() = {};
bool simMagCalibrated = false;
SerialStub Serial;
WireStub Wire;
void simAdvance(unsigned long us) { simMicros += us; }

static bool present = true;
static uint16_t config = 0x6127, dieId = 0x2270;
static double volts = 20, amps = 0;
static uint8_t data[3];

void WireStub::write(uint8_t v) { if (written < 3) data[written] = v; if (written++ == 0) reg = v; }
uint8_t WireStub::endTransmission(bool) {
    if (!present || addr != 0x40) return 2;
    if (written == 3 && reg == 0) config = data[1] << 8 | data[2];
    return 0;
}
void WireStub::requestFrom(uint8_t, uint8_t n) {
    uint16_t v = reg == 0 ? config : reg == 1 ? (uint16_t)(int16_t)lround(amps / 0.00125)
               : reg == 2 ? (uint16_t)lround(volts / 0.00125) : reg == 0xFF ? dieId : 0;
    pos = 0; count = present ? n : 0; buf[0] = v >> 8; buf[1] = v & 0xFF;
}

static int failures = 0;
static void check(bool ok, const char* name) {
    printf("%s  %s\n", ok ? "OK  " : "FEJL", name);
    if (!ok) failures++;
}
static void run(MotorBattery& b, unsigned long ms) {
    for (unsigned long end = millis() + ms; millis() < end; simAdvance(1000)) b.update();
}
static bool says(MotorBattery& b, const char* text) { return b.getProblem() && strstr(b.getProblem(), text); }

int main() {
    simAdvance(1000000);
    printf("--- Motorbatteri ---\n");
    { MotorBattery b; present = false; b.begin(); run(b, 2000); check(!b.getProblem() && !b.isLow(), "Ikke monteret: koerer som foer"); }
    settings.motorBattery = true;
    { MotorBattery b; b.begin(); run(b, 1000); check(says(b, "Ingen kontakt"), "Slaaet til uden modul: koerer ikke"); }
    present = true;
    { MotorBattery b; volts = 20; amps = -3.2; b.begin();
      check(!b.getProblem() && fabs(b.getVoltage() - 20) < 0.01 && fabs(b.getBladeCurrent() - 3.2) < 0.01, "Spaending og stroem, ogsaa med vendt modul");
      volts = 16; run(b, 1000); volts = 19; run(b, 5000); check(!b.isLow() && !b.getProblem(), "Kort dyk ved motorstart ignoreres");
      volts = 17.3; run(b, 4000); check(!b.isLow(), "Lav spaending skal vare 5 s"); run(b, 1500); check(b.isLow() && !b.getProblem(), "  Derefter pause, ikke fejl");
      volts = 18.8; run(b, 10000); check(b.isLow(), "  Huskes, naar spaendingen stiger i hvile");
      volts = 20.8; run(b, 300); check(!b.isLow(), "  Glemmes med opladet batteri");
      volts = 16.2; run(b, 2300); check(says(b, "fladt"), "Kritisk spaending giver fejl"); volts = 21; run(b, 300);
      amps = 12; run(b, 1500); check(!b.getProblem(), "Knivens startstroem tillades"); run(b, 800); check(says(b, "Kniven"), "  Overbelastet kniv giver fejl");
      amps = 1; run(b, 300); check(!b.getProblem(), "  Fri igen bagefter");
      config = 0x6127; run(b, 300); check(config == 0x6527 && !b.getProblem(), "Genstartet modul saettes op igen");
      present = false; run(b, 500); check(says(b, "Ingen kontakt") && b.getVoltage() == 0, "Modulet falder ud: koerer ikke"); present = true;
      run(b, 1000); check(!b.getProblem(), "  Virker igen bagefter");
      volts = 0; run(b, 300); check(says(b, "ikke tilsluttet"), "Maaleledning af: koerer ikke"); }
    { MotorBattery b; dieId = 0x2260; volts = 20; b.begin(); run(b, 2000); check(says(b, "Ingen kontakt"), "Forkert modul (INA226) afvises"); }
    printf(failures ? "\n%d FEJLEDE\n" : "\nAlle bestod\n", failures);
    return failures != 0;
}
