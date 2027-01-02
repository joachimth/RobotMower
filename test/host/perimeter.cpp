// Simulerer perimeterkablet på en PC: senderens signal, feltet fra kablet,
// spolen med støj og robottens bevægelse. Den rigtige modtager og kabelvagt
// styrer robotten. Kør med test/host/run.sh
#include "../../src/hardware/IMU.h"
#include "../../src/hardware/Motors.h"
#include "../../src/hardware/PerimeterReceiver.h"
#include "../../src/hardware/AnalogSampler.h"
#include "../../src/navigation/Movement.h"
#include "../../src/navigation/MowingNavigator.h"
#include "../../src/navigation/PerimeterFollower.h"
#include "../../src/navigation/PerimeterGuard.h"
#include "../../src/system/Settings.h"
#include "../../src/system/StateManager.h"
#include "../../src/utils/Math.h"
#include <memory>
#include <random>
#include <vector>

unsigned long simMicros = 0;
int simPwm[40] = {};
void (*simInterrupt[40])() = {};
bool simMagCalibrated = false;
SerialStub Serial;
WireStub Wire;
AnalogSampler analogSampler;
float AnalogSampler::readMilliVolts(int) { return 0; }
unsigned long pulseIn(int, int, unsigned long) { return 0; } // Ingen forhindringer

void Logger::begin() {}
void Logger::debug(String) {}
void Logger::info(String) {}
void Logger::warning(String) {}
void Logger::error(String) {}

static int failures = 0;
static void check(bool ok, const char* name, double value) {
    printf("%s  %-58s %.1f\n", ok ? "OK  " : "FEJL", name, value);
    if (!ok) failures++;
}

static std::mt19937 rng(1);
static double noise(double rms) { return std::normal_distribution<double>(0, rms)(rng); }

// ---- Haven: kablet i cm, spolen kører 8 cm over det ----
struct Point { double x, y; };
static const std::vector<Point> GARDEN = {{0, 0}, {1200, 0}, {1200, 600}, {700, 600}, {700, 1000}, {0, 1000}};
static const double COIL_HEIGHT = 8, COIL_AHEAD = 25;

static bool insideGarden(Point p) {
    bool inside = false;
    for (size_t i = 0, j = GARDEN.size() - 1; i < GARDEN.size(); j = i++) {
        Point a = GARDEN[i], b = GARDEN[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
    }
    return inside;
}

static double distanceToWire(Point p) {
    double best = 1e9;
    for (size_t i = 0; i < GARDEN.size(); i++) {
        Point a = GARDEN[i], b = GARDEN[(i + 1) % GARDEN.size()];
        double dx = b.x - a.x, dy = b.y - a.y;
        double t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
        best = std::min(best, hypot(p.x - a.x - t * dx, p.y - a.y - t * dy));
    }
    return best;
}

// Feltets lodrette del, positiv inde. 1 m fra et langt kabel giver det ca. 0,02.
static double fieldAt(Point p) {
    double sum = 0;
    for (size_t i = 0; i < GARDEN.size(); i++) {
        Point a = GARDEN[i], b = GARDEN[(i + 1) % GARDEN.size()];
        double length = hypot(b.x - a.x, b.y - a.y), ux = (b.x - a.x) / length, uy = (b.y - a.y) / length;
        double along = (p.x - a.x) * ux + (p.y - a.y) * uy;
        double side = ux * (p.y - a.y) - uy * (p.x - a.x);
        double rho2 = side * side + COIL_HEIGHT * COIL_HEIGHT;
        double ends = along / sqrt(along * along + rho2) + (length - along) / sqrt((length - along) * (length - along) + rho2);
        sum += side / rho2 * ends;
    }
    return sum;
}

// ---- Verden: robot, sender og ADC ----
static double trueHeading, yawRate;
static double yawSum, yawTime; // Gyroens eget filter udjævner drejningen mellem to læsninger
static Point robot;
static const double WHEEL_BASE = 30.0, CM_PER_S_PER_PWM = 20.0 / 133.0;
static bool senderOn = true;
static double coilSign = 1, gain = 3000, noiseRms = 30, humRms = 20, sampleRate = 19200, cableTau = 60e-6;
static PerimeterReceiver* receiver = nullptr;

static Point coil() {
    double rad = trueHeading * M_PI / 180.0;
    return {robot.x + COIL_AHEAD * sin(rad), robot.y + COIL_AHEAD * cos(rad)};
}

static void sampleAdc(double dt) {
    static int8_t levels[PERIMETER_CODE_TICKS];
    static bool ready = false;
    static double next = 0, now = 0, current = 0, field = 0, phase = 0;
    static std::vector<int16_t> block;
    if (!ready) { perimeterBuildLevels(levels); ready = true; }

    field = fieldAt(coil());
    for (double end = now + dt; now < end; now += 8e-6) {
        double period = fmod(now * 1.00002 + 0.0031, PERIMETER_PERIOD_US * 1e-6); // Ur uden synkronisering
        double level = senderOn ? levels[(int)(period * 1e6 / PERIMETER_TICK_US) % PERIMETER_CODE_TICKS] : 0;
        double change = (level - current) * (1 - exp(-8e-6 / cableTau));
        current += change;
        if (now < next) continue;
        next += 1 / sampleRate;
        phase += 2 * M_PI * 50 / sampleRate;
        double hum = humRms * 1.2 * (sin(phase) + sin(3 * phase) / 3 + sin(5 * phase) / 5);
        double value = 1900 + coilSign * gain * field * change * 10 + hum + noise(noiseRms);
        block.push_back((int16_t)std::clamp(value, 0.0, 4095.0));
        if (block.size() == 128) {
            if (receiver) receiver->addSamples(block.data(), block.size(), sampleRate);
            block.clear();
        }
    }
}

void simAdvance(unsigned long us) {
    while (us > 0) {
        unsigned long step = std::min(us, 1000UL);
        double dt = step * 1e-6;
        double left = (simPwm[MOTOR_LEFT_RPWM] - simPwm[MOTOR_LEFT_LPWM]) * CM_PER_S_PER_PWM;
        double right = (simPwm[MOTOR_RIGHT_RPWM] - simPwm[MOTOR_RIGHT_LPWM]) * CM_PER_S_PER_PWM * 0.95;
        yawRate = (left - right) / WHEEL_BASE * 180.0 / M_PI;
        trueHeading += yawRate * dt;
        yawSum += yawRate * dt; yawTime += dt;
        double speed = (left + right) / 2.0, rad = trueHeading * M_PI / 180.0;
        robot.x += speed * sin(rad) * dt;
        robot.y += speed * cos(rad) * dt;
        simMicros += step;
        us -= step;
        if (receiver) sampleAdc(dt);
    }
}

void WireStub::write(uint8_t v) { if (written++ == 0) reg = v; }
uint8_t WireStub::endTransmission(bool) { return addr == 0x68 ? 0 : 2; }
void WireStub::requestFrom(uint8_t a, uint8_t n) {
    memset(buf, 0, sizeof(buf));
    count = n; pos = 0;
    auto be = [&](int i, double v) { int16_t r = (int16_t)lround(v); buf[i] = r >> 8; buf[i + 1] = r & 0xFF; };
    if (a == 0x68 && reg == 0x75) buf[0] = 0x71;
    if (a == 0x68 && reg == 0x3B) {
        if (yawTime > 0) { be(12, -yawSum / yawTime * 131.0); yawSum = yawTime = 0; }
        be(4, 16384);
    }
}

struct Rig {
    Motors motors; IMU imu; Movement movement; PerimeterReceiver perimeter; PerimeterGuard guard;
    unsigned long lastImu = 0;
    double worstWheels = 0, worstCoil = 0; // Længst uden for kablet (cm)

    Rig(Point start, double heading) {
        memset(simPwm, 0, sizeof(simPwm));
        robot = start; trueHeading = heading; yawRate = 0; senderOn = true;
        receiver = nullptr;
        motors.begin(); imu.begin(); imu.calibrateGyro();
        movement.begin(&motors, &imu);
        perimeter.begin();
        guard.begin(&motors, &movement, &imu);
        receiver = &perimeter;
    }
    ~Rig() { receiver = nullptr; }

    void tick() {
        if (millis() - lastImu >= IMU_UPDATE_INTERVAL) { imu.update(); lastImu = millis(); }
        perimeter.update();
        simAdvance(2000);
        if (!insideGarden(robot)) worstWheels = std::max(worstWheels, distanceToWire(robot));
        if (!insideGarden(coil())) worstCoil = std::max(worstCoil, distanceToWire(coil()));
    }
    void wait(double seconds) { for (unsigned long end = millis() + seconds * 1000; millis() < end;) tick(); }

    bool calibrate(Point start, double heading) {
        Point oldRobot = robot; double oldHeading = trueHeading;
        robot = start; trueHeading = heading;
        wait(0.5);
        bool started = perimeter.startCalibration();
        wait(3);
        robot = oldRobot; trueHeading = oldHeading;
        wait(1.5);
        return started && perimeter.getCalibrationStatus() == PERIMETER_CAL_OK;
    }
    bool calibrate() { return calibrate({600, 125}, 180); } // Spolen 1 m inde
};

static void testReceiver() {
    printf("--- Modtager ---\n");
    for (int sign : {1, -1}) {
        coilSign = sign;
        for (double rate : {15500.0, 19200.0, 23000.0}) {
            sampleRate = rate;
            Rig r({600, 300}, 0);
            bool ok = r.calibrate();
            int wrong = 0, total = 0;
            for (double distance : {-300, -100, -30, -10, 10, 30, 100, 300}) {
                robot = {600, distance + COIL_AHEAD}; trueHeading = 180;
                r.wait(0.5);
                for (int i = 0; i < 100; i++) {
                    r.wait(0.02);
                    total++;
                    if (r.perimeter.getState() != (distance > 0 ? PERIMETER_INSIDE : PERIMETER_OUTSIDE)) wrong++;
                }
            }
            char name[80];
            snprintf(name, sizeof(name), "Forkert side, spole %s, %.0f Hz (%%)", sign > 0 ? "normal" : "vendt", rate);
            check(ok && wrong == 0, name, 100.0 * wrong / total);
        }
    }
    coilSign = 1; sampleRate = 19200;

    for (double tau : {20e-6, 400e-6}) {
        cableTau = tau;
        Rig r({600, 300}, 0);
        bool ok = r.calibrate() && r.perimeter.isInside();
        check(ok, tau < 1e-4 ? "Kort kabel genkendes (%)" : "Langt kabel genkendes (%)",
              r.perimeter.getSignalStrength());
    }
    cableTau = 60e-6;

    { Rig r({350, 500}, 0); r.calibrate(); r.wait(2);
      check(r.perimeter.isInside(), "Signal midt i haven (lighed i %)", r.perimeter.getSignalStrength()); }
    { Rig r({600, 200}, 180); r.calibrate(); robot = {600, 200}; r.wait(1);
      double d = r.perimeter.getDistanceToCable();
      check(d > 120 && d < 240, "Anslaaet afstand, 175 cm fra kablet", d); }
    { Rig r({600, 300}, 0); r.calibrate(); senderOn = false; r.wait(1.5);
      int seen = 0;
      for (int i = 0; i < 3000; i++) { r.wait(0.02); if (r.perimeter.hasSignal()) seen++; }
      check(seen == 0, "Stoej forveksles med signal, 60 s", seen);
      r.perimeter.startCalibration(); r.wait(3);
      check(r.perimeter.getCalibrationStatus() == PERIMETER_CAL_FAILED, "Kalibrering uden signal afvises", 0); }
    { Rig r({600, 300}, 0); r.wait(2);
      check(r.perimeter.getState() == PERIMETER_NO_SIGNAL && !r.perimeter.isGuardEnabled(), "Ignoreres foer kalibrering", 0); }
}

static void testGuard() {
    printf("--- Kabelvagt ---\n");
    { // Kør på må og få i 15 minutter med tilfældige drejninger, som afbryder midt i en vending
        Rig r({600, 300}, 0);
        r.calibrate();
        r.worstCoil = r.worstWheels = 0;
        std::uniform_real_distribution<double> turn(100, 260);
        bool failed = false, turning = false;
        int crossings = 0;
        float target = r.imu.getHeading();
        r.movement.holdCurrentHeading();
        for (unsigned long end = millis() + 900000; millis() < end && !failed; r.tick()) {
            PerimeterGuardAction action = r.guard.update(r.perimeter.getState(), false);
            if (action == GUARD_FAILED) failed = true;
            if (action == GUARD_RECOVERED) {
                crossings++;
                target = MowerMath::normalizeAngle(r.imu.getHeading() + turn(rng));
                turning = true;
            }
            if (action != GUARD_PASS) continue;
            if (turning) {
                if (r.movement.turnToHeading(target)) turning = false;
            } else {
                r.movement.setTargetHeading(target);
                r.movement.driveStraight(MOTOR_MAX_SPEED);
            }
        }
        check(!failed && crossings > 20, "15 min ved fuld fart, antal kabelkryds", crossings);
        check(r.worstCoil < COIL_AHEAD, "  Fronten laengst uden for kablet (cm)", r.worstCoil);
        check(r.worstWheels == 0, "  Hjulene laengst uden for kablet (cm)", r.worstWheels);
    }
    for (double heading : {0.0, 180.0, 135.0}) { // Baglæns og forlæns ud, også skråt
        bool backwards = heading == 0.0;
        Rig r({600, backwards ? 15.0 : 60.0}, heading);
        r.calibrate();
        r.worstCoil = 0;
        PerimeterGuardAction action = GUARD_PASS;
        for (unsigned long end = millis() + 20000; millis() < end; r.tick()) {
            action = r.guard.update(r.perimeter.getState(), false);
            if (action == GUARD_RECOVERED || action == GUARD_FAILED) break;
            if (action == GUARD_PASS) r.motors.setSpeed(backwards ? -113 : 133, backwards ? -113 : 133);
        }
        check(action == GUARD_RECOVERED && insideGarden(coil()) && r.worstCoil < 15,
              backwards ? "Bakker ud over kablet, kommer ind igen (cm ude)" : "Koerer ud over kablet, kommer ind igen (cm ude)", r.worstCoil);
    }
    { // Drejning lige ved kablet må ikke afbrydes
        Rig r({600, 15}, 90);
        r.calibrate();
        r.worstCoil = 0;
        bool passed = true;
        float target = MowerMath::normalizeAngle(r.imu.getHeading() + 170); // Mod højre, hen over kablet
        bool done = false;
        for (unsigned long end = millis() + 15000; millis() < end && !done; r.tick()) {
            if (r.guard.update(r.perimeter.getState(), false) != GUARD_PASS) passed = false;
            else done = r.movement.turnToHeading(target);
        }
        check(passed && done && r.worstCoil > 5, "Spolen maa svinge ud i en drejning (cm)", r.worstCoil);
    }
    for (double turn : {170.0, -170.0}) { // Næsten langs kablet, og så en vending hen over det
        Rig r({1197, 300}, 3);
        r.calibrate();
        r.worstWheels = r.worstCoil = 0;
        bool recovered = false, done = false;
        float target = 0;
        for (unsigned long end = millis() + 40000; millis() < end && !done; r.tick()) {
            PerimeterGuardAction action = r.guard.update(r.perimeter.getState(), false);
            if (action == GUARD_RECOVERED) { recovered = true; target = MowerMath::normalizeAngle(r.imu.getHeading() + turn); }
            if (action != GUARD_PASS) continue;
            if (recovered) done = r.movement.turnToHeading(target);
            else r.motors.setSpeed(133, 140);
        }
        check(done && r.worstWheels == 0, "Vender langs kablet, hjulene ude (cm)", r.worstWheels);
    }
    { // Kabelbrud under kørsel
        Rig r({600, 300}, 0);
        r.calibrate();
        auto drive = [&](double seconds) {
            PerimeterGuardAction action = GUARD_PASS;
            for (unsigned long end = millis() + seconds * 1000; millis() < end && action != GUARD_FAILED; r.tick()) {
                action = r.guard.update(r.perimeter.getState(), false);
                if (action == GUARD_PASS) r.motors.setSpeed(133, 133);
            }
            return action;
        };
        drive(2);
        senderOn = false;
        Point before = robot;
        PerimeterGuardAction lost = drive(5);
        double travelled = hypot(robot.x - before.x, robot.y - before.y);
        check(lost == GUARD_HOLD && travelled < 30, "Kabelbrud: stopper efter (cm)", travelled);
        senderOn = true;
        check(drive(3) == GUARD_PASS, "Signalet kommer igen: fortsaetter", 0);
        senderOn = false;
        check(drive(15) == GUARD_FAILED, "Signalet bliver vaek: fejl", 0);
    }
    { Rig r({600, -100}, 180); r.calibrate();
      check(r.guard.update(r.perimeter.getState(), false) == GUARD_FAILED, "Starter ikke uden for kablet", 0); }
}

// Klip hele haven med den rigtige navigation. Feltet er sat større end haven,
// så det kun er kablet der sætter grænsen. Samme forløb som i main.cpp.
static void testMowing() {
    printf("--- Klipning inden for kablet ---\n");
    Rig r({40, 40}, 0);
    Sensors sensors; ObstacleAvoidance obstacles; Odometry odometry; PathPlanner planner;
    CoverageMap map; MowingNavigator nav;
    settings.fieldLength = 1300; settings.fieldWidth = 1300; settings.crossPass = false;
    settings.cruiseCmPerSec = 19.5;
    sensors.begin(); obstacles.begin(); planner.begin();
    nav.begin(&r.motors, &r.imu, &r.movement, &sensors, &obstacles, &odometry, &planner, &map);
    r.calibrate();
    r.worstWheels = r.worstCoil = 0;
    nav.start();

    enum { MOWING, TURNING, AVOIDING } state = MOWING;
    bool entered = true, done = false, failed = false;
    unsigned long begin = millis(), lastTrack = 0;
    std::vector<char> cut(240 * 200, 0);
    while (!done && !failed && millis() - begin < 7200000) {
        PerimeterGuardAction action = r.guard.update(r.perimeter.getState(), false);
        if (action == GUARD_FAILED) { failed = true; printf("      %s\n", r.guard.getFailure()); }
        if (action == GUARD_RECOVERED) {
            if (state == MOWING) { state = TURNING; entered = true; planner.startTurn(); }
            else nav.boundaryHit();
        }
        if (action == GUARD_PASS) {
            bool e = entered; entered = false;
            NavResult result = state == MOWING ? nav.driveRow(e) : state == TURNING ? nav.turn(e) : nav.avoid(e);
            if (result == NAV_ROW) { state = MOWING; entered = true; }
            if (result == NAV_TURN) { state = TURNING; entered = true; planner.startTurn(); }
            if (result == NAV_OBSTACLE) { state = AVOIDING; entered = true; }
            if (result == NAV_FINISHED) done = true;
            if (result == NAV_STUCK) { failed = true; printf("      Sidder fast\n"); }
        }
        r.tick();
        if (millis() - lastTrack >= IMU_UPDATE_INTERVAL) { lastTrack = millis(); nav.track(true, true); }
        for (int y = (robot.y - 15) / 5; y <= (robot.y + 15) / 5; y++)
            for (int x = (robot.x - 15) / 5; x <= (robot.x + 15) / 5; x++)
                if (x >= 0 && y >= 0 && x < 240 && y < 200 && hypot(x * 5 + 2.5 - robot.x, y * 5 + 2.5 - robot.y) < 15) cut[y * 240 + x] = 1;
    }
    int reachable = 0, mown = 0;
    for (int y = 0; y < 200; y++) for (int x = 0; x < 240; x++) {
        Point p = {x * 5 + 2.5, y * 5 + 2.5};
        if (!insideGarden(p) || distanceToWire(p) < 40) continue; // Fronten naar kablet foerst
        reachable++; mown += cut[y * 240 + x];
    }
    check(done && !failed, "Klipper L-formet have faerdig (min)", (millis() - begin) / 60000.0);
    check(mown > 0.8 * reachable, "  Klippet af det der ligger over 40 cm fra kablet (%)", 100.0 * mown / reachable);
    check(r.worstCoil < COIL_AHEAD, "  Fronten laengst uden for kablet (cm)", r.worstCoil);
    check(r.worstWheels == 0, "  Hjulene laengst uden for kablet (cm)", r.worstWheels);
}

static void testFollower() {
    printf("--- Foelg kablet ---\n");
    Rig r({300, 500}, 200);
    r.calibrate();
    PerimeterFollower follower;
    follower.begin(&r.motors);
    bool ok = true, arrived = false, paused = false;
    double farthest = 0, along = 0;
    int lost = 0;
    Point last = robot;
    unsigned long begin = millis();
    for (; millis() - begin < 1500000 && ok; r.tick()) {
        ok = follower.update(r.perimeter.isOutside(), r.imu.getHeading());
        double distance = distanceToWire(coil());
        if (!insideGarden(coil())) arrived = true;
        if (!r.perimeter.hasSignal()) lost++;
        if (arrived) {
            farthest = std::max(farthest, distance);
            along += hypot(robot.x - last.x, robot.y - last.y);
        }
        last = robot;
        if (!paused && along > 2000) { // En forhindring holder robotten stille i et minut
            paused = true;
            r.motors.stop();
            r.wait(60);
        }
    }
    double minutes = (millis() - begin) / 60000.0;
    check(along > 4400 && minutes > 5, "Foelger kablet, en omgang er 44 m (cm)", along);
    check(!ok && along < 2.6 * 4400, "  Stopper efter hoejst 2,5 omgang (min)", minutes);
    check(strstr(follower.getFailure(), "rundt") != nullptr, "  Aarsagen er antal omgange", 0);
    check(lost == 0, "  Gange signalet blev mistet over kablet", lost);
    check(farthest < 90, "  Fronten laengst fra kablet, ogsaa i hjoerner (cm)", farthest);
    check(r.worstWheels < 15, "  Hjulene laengst uden for kablet (cm)", r.worstWheels);

    // Uden kabelkryds: robotten sidder fast, eller kredser uden at finde kablet
    auto secondsToFail = [&](bool firstOutside, bool thenOutside) {
        follower.reset();
        follower.update(firstOutside, 0);
        unsigned long start = millis();
        while (follower.update(thenOutside, 0) && millis() - start < 3600000) simMicros += 50000;
        return (millis() - start) / 1000.0;
    };
    double inside = secondsToFail(true, false), outside = secondsToFail(true, true), search = secondsToFail(false, false);
    check(inside < 31, "Sidder fast inden for kablet: fejl efter (s)", inside);
    check(outside < 11, "Sidder fast uden for kablet: fejl efter (s)", outside);
    check(search < 301, "Finder aldrig kablet: fejl efter (s)", search);

    // Hjulene spinder lige over kablet, saa siden skifter hele tiden uden fremdrift
    follower.reset();
    unsigned long start = millis();
    for (int i = 0; follower.update(i / 10 % 2 == 0, 0) && millis() - start < 7200000; i++) simMicros += 50000;
    check(millis() - start < 2401000, "Spinder over kablet: fejl efter (min)", (millis() - start) / 60000.0);
}

static void testStateTimeout() {
    printf("--- Tidsgraenser ---\n");
    for (RobotState state : {STATE_RETURNING, STATE_MOWING}) {
        StateManager manager;
        manager.begin();
        manager.setState(state);
        simMicros += 600000000UL;
        manager.update();
        bool home = state == STATE_RETURNING;
        check(manager.hasError() != home, home ? "10 minutter paa vej hjem er tilladt" : "10 minutter i en raekke giver fejl", 0);
    }
}

int main() {
    testReceiver();
    testGuard();
    testMowing();
    testFollower();
    testStateTimeout();
    printf(failures ? "\n%d FEJLEDE\n" : "\nAlle bestod\n", failures);
    return failures != 0;
}
