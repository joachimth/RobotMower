// Simulerer robottens kørsel på en PC med den rigtige IMU, Motors, Movement og
// PathPlanner kode. Kør med test/host/run.sh
#include "../../src/hardware/AnalogSampler.h"
#include "../../src/hardware/IMU.h"
#include "../../src/hardware/Motors.h"
#include "../../src/hardware/WheelSensors.h"
#include "../../src/navigation/Movement.h"
#include "../../src/navigation/MowingNavigator.h"
#include "../../src/navigation/PathPlanner.h"
#include "../../src/system/MowingJournal.h"
#include "../../src/system/Settings.h"
#include <LittleFS.h>
#include <memory>
#include <vector>

unsigned long simMicros = 0;
int simPwm[40] = {};
void (*simInterrupt[40])() = {};
SerialStub Serial;
WireStub Wire;
AnalogSampler analogSampler;
float AnalogSampler::readMilliVolts(int) { return 0; }

void Logger::begin() {}
void Logger::debug(String) {}
void Logger::info(String) {}
void Logger::warning(String) {}
void Logger::error(String) {}

// ---- Robot: heading i grader med uret fra nord, position i cm ----
static double trueHeading, posX, posY, yawRate, rightMotorGain, gyroBiasDps;
static bool magPresent, imuAlive;
bool simMagCalibrated = false; // gemt kalibrering i NVS
static double speedFactor = 1, biasDriftPerHour = 0; // Virkelig fart ift. indstillet, gyroens drift
static bool wheelsSlip = false; // Hjulene spinner: motorerne koerer, robotten staar stille
static double pulseCm = 0;                       // cm pr. puls fra hjulsensorerne, 0 = ikke monteret
static bool leftWireOff = false;                 // Ledningen til venstre hjulsensor er af
static double wheelTravel[2];
static const double WHEEL_BASE = 30.0, CM_PER_S_PER_PWM = 20.0 / 133.0;

void simAdvance(unsigned long us) {
    while (us > 0) {
        unsigned long step = std::min(us, 1000UL);
        double dt = step * 1e-6;
        double left = (simPwm[MOTOR_LEFT_RPWM] - simPwm[MOTOR_LEFT_LPWM]) * CM_PER_S_PER_PWM;
        double right = (simPwm[MOTOR_RIGHT_RPWM] - simPwm[MOTOR_RIGHT_LPWM]) * CM_PER_S_PER_PWM * rightMotorGain;
        left *= speedFactor; right *= speedFactor;
        if (wheelsSlip) left = right = 0;
        for (int i = 0; i < 2 && pulseCm > 0; i++) {
            double before = wheelTravel[i];
            wheelTravel[i] += (i ? right : left) * dt;
            bool pulse = floor(before / pulseCm) != floor(wheelTravel[i] / pulseCm);
            if (pulse && !(i == 0 && leftWireOff)) simInterrupt[i ? WHEEL_RIGHT_PIN : WHEEL_LEFT_PIN]();
        }
        gyroBiasDps += biasDriftPerHour * dt / 3600;
        yawRate = (left - right) / WHEEL_BASE * 180.0 / M_PI; // venstre hurtigst = drej til højre
        trueHeading += yawRate * dt;
        double speed = (left + right) / 2.0, rad = trueHeading * M_PI / 180.0;
        posX += speed * sin(rad) * dt;
        posY += speed * cos(rad) * dt;
        simMicros += step;
        us -= step;
    }
}

// ---- Omgivelser: cirkler (traeer) og linjestykker (vaegge), set af ultralyd ----
struct Circle { double x, y, r; };
struct Wall { double x1, y1, x2, y2; };
static std::vector<Circle> lowThings; // Ses ikke af ultralyd, kun af kofangeren
static std::vector<Circle> trees;
static std::vector<Wall> walls;
static double minClearance; // Mindste afstand fra robottens midte til noget

unsigned long pulseIn(int pin, int, unsigned long timeout) {
    double angle = trueHeading + (pin == SENSOR_LEFT_ECHO ? -30 : pin == SENSOR_RIGHT_ECHO ? 30 : 0);
    double best = 1e9;
    for (double a = angle - 12; a <= angle + 12; a += 4) { // Ca. 25 graders lydkegle
        double dx = sin(a * M_PI / 180), dy = cos(a * M_PI / 180);
        double ox = posX + 15 * sin(trueHeading * M_PI / 180), oy = posY + 15 * cos(trueHeading * M_PI / 180);
        for (auto& t : trees) {
            double cx = t.x - ox, cy = t.y - oy, along = cx * dx + cy * dy, d2 = cx * cx + cy * cy - along * along;
            if (along > 0 && d2 < t.r * t.r) best = std::min(best, along - sqrt(t.r * t.r - d2));
        }
        for (auto& w : walls) {
            double ex = w.x2 - w.x1, ey = w.y2 - w.y1, det = ex * dy - ey * dx;
            if (fabs(det) < 1e-9) continue;
            double s = (ex * (w.y1 - oy) - ey * (w.x1 - ox)) / det;
            double u = (dx * (w.y1 - oy) - dy * (w.x1 - ox)) / det;
            if (s > 0 && u >= 0 && u <= 1) best = std::min(best, s);
        }
    }
    unsigned long us = best < 400 ? (unsigned long)(best * 2 / 0.0343) : timeout;
    simAdvance(std::min(us, timeout));
    return us >= timeout ? 0 : us;
}

// Kofangeren sidder 20 cm foran midten og er 30 cm bred
static bool bumperHit(int side) {
    double h = trueHeading * M_PI / 180;
    for (double across = 0; across <= 15; across += 3) {
        double x = posX + 20 * sin(h) + side * across * cos(h), y = posY + 20 * cos(h) - side * across * sin(h);
        for (auto& t : lowThings) if (hypot(x - t.x, y - t.y) < t.r) return true;
    }
    return false;
}

static double clearance() {
    double best = 1e9;
    for (auto& t : trees) best = std::min(best, hypot(posX - t.x, posY - t.y) - t.r);
    for (auto& w : walls) {
        double ex = w.x2 - w.x1, ey = w.y2 - w.y1;
        double u = std::clamp(((posX - w.x1) * ex + (posY - w.y1) * ey) / (ex * ex + ey * ey), 0.0, 1.0);
        best = std::min(best, hypot(posX - w.x1 - u * ex, posY - w.y1 - u * ey));
    }
    return best;
}

void WireStub::write(uint8_t v) { if (written++ == 0) reg = v; }
uint8_t WireStub::endTransmission(bool) {
    if (addr == 0x68) return imuAlive ? 0 : 2;
    return (addr == 0x0C && magPresent) ? 0 : 2;
}

void WireStub::requestFrom(uint8_t a, uint8_t n) {
    memset(buf, 0, sizeof(buf));
    count = n; pos = 0;
    auto be = [&](int i, double v) { int16_t r = (int16_t)lround(v); buf[i] = r >> 8; buf[i + 1] = r & 0xFF; };
    auto le = [&](int i, double v) { int16_t r = (int16_t)lround(v); buf[i + 1] = r >> 8; buf[i] = r & 0xFF; };
    if (a == 0x68 && reg == 0x75) buf[0] = 0x71;
    if (a == 0x68 && reg == 0x3B) {
        be(4, 16384);                               // tyngdekraft på Z
        be(12, (-yawRate + gyroBiasDps) * 131.0);   // Z-gyro er positiv MOD uret
    }
    if (a == 0x0C && reg == 0x00) buf[0] = 0x48;
    if (a == 0x0C && reg == 0x02) buf[0] = 0x01;
    if (a == 0x0C && reg == 0x03) {
        // Jordfelt i accelerometerets akser (X frem, Y venstre, Z op).
        // Magnetometeret er drejet: X = accel Y, Y = accel X, Z = -accel Z.
        double h = trueHeading * M_PI / 180.0, bx = 17 * cos(h), by = 17 * sin(h), bz = -47;
        le(0, by / 0.15); le(2, bx / 0.15); le(4, -bz / 0.15);
    }
}

static int failures = 0;
static void check(bool ok, const char* name, double value) {
    printf("%s  %-52s %.1f\n", ok ? "OK  " : "FEJL", name, value);
    if (!ok) failures++;
}

struct Rig {
    Motors motors; IMU imu; Movement movement;
    unsigned long lastImu = 0;
    Rig(double heading, bool mag, double gain, double bias = 2.0) {
        trueHeading = heading; posX = posY = yawRate = 0;
        magPresent = mag; rightMotorGain = gain; gyroBiasDps = bias; imuAlive = true;
        memset(simPwm, 0, sizeof(simPwm));
        speedFactor = 1; biasDriftPerHour = 0; wheelsSlip = false;
        simMagCalibrated = mag;
        motors.begin(); imu.begin();
        if (mag) { imu.setDeclination(0); }
        imu.calibrateGyro();
        movement.begin(&motors, &imu);
        tick();
    }
    void tick() {
        if (millis() - lastImu >= IMU_UPDATE_INTERVAL) { imu.update(); lastImu = millis(); }
        simAdvance(2000);
    }
    // Kør lige og returnér største sideværts afvigelse i cm
    double drive(int speed, double seconds) {
        double x0 = posX, y0 = posY, h = trueHeading * M_PI / 180.0, worst = 0;
        movement.holdCurrentHeading();
        for (unsigned long end = millis() + seconds * 1000; millis() < end;) {
            movement.driveStraight(speed); tick();
            worst = std::max(worst, fabs((posX - x0) * cos(h) - (posY - y0) * sin(h)));
        }
        movement.stop();
        return worst;
    }
    bool turn(float heading) {
        for (unsigned long end = millis() + 10000; millis() < end; tick())
            if (movement.turnToHeading(heading)) return true;
        return false;
    }
};

// Samme tilstande som main.cpp, med kniven altid taendt under MOWING og TURNING
struct Lawn : Rig {
    Sensors sensors; ObstacleAvoidance obstacles; Odometry odometry; PathPlanner planner;
    CoverageMap map; MowingNavigator nav;
    enum State { MOWING, TURNING, AVOIDING, DONE, STUCK } state = MOWING;
    bool entered = true;
    unsigned long lastSensor = 0;
    double length, width, minutes = 0;
    std::vector<unsigned char> cut; // 5 cm celler
    std::vector<std::pair<double, double>> path;

    Lawn(double l, double w, bool mag, double gain, double heading = 0) : Rig(heading, mag, gain), length(l), width(w) {
        settings.fieldLength = l; settings.fieldWidth = w; settings.rowWidth = 30;
        settings.crossPass = true; settings.fieldLeft = false;
        settings.cruiseCmPerSec = 20 * (1 + gain) / 2; // Farten er maalt med "Maal farten"
        cut.assign((int)(l / 5) * (int)(w / 5), 0);
        minClearance = 1e9;
        sensors.begin(); obstacles.begin(); planner.begin();
        nav.begin(&motors, &imu, &movement, &sensors, &obstacles, &odometry, &planner, &map);
    }
    bool bumper = false; // Monteret
    void step(bool mowing) {
        if (bumper) obstacles.setBumper(bumperHit(-1), bumperHit(1));
        if (millis() - lastSensor >= SENSOR_UPDATE_INTERVAL / 3) { lastSensor = millis(); sensors.update(); }
        if (millis() - lastImu >= IMU_UPDATE_INTERVAL) {
            imu.update(); lastImu = millis();
            nav.track(mowing, state == MOWING || state == TURNING);
        }
        simAdvance(2000);
    }
    void go(State next) { state = next; entered = true; }
    // Koer til moenstret er faerdigt. Feltet ligger med hjoernet 15 cm bag/venstre for start.
    // Med journal gemmes moenstret som i main.cpp, og det kan stoppes midt i det hele.
    void run(double maxMinutes, MowingJournal* journal = nullptr, bool begin_ = true) {
        if (begin_) { nav.start(); if (journal) journal->started(); }
        unsigned long begin = millis();
        while (state < DONE && millis() - begin < maxMinutes * 60000) {
            bool e = entered; entered = false;
            NavResult r = state == MOWING ? nav.driveRow(e) : state == TURNING ? nav.turn(e) : nav.avoid(e);
            if (r == NAV_ROW) go(MOWING);
            else if (r == NAV_TURN) { go(TURNING); planner.startTurn(); if (journal) journal->save(); }
            else if (r == NAV_OBSTACLE) go(AVOIDING);
            else if (r == NAV_FINISHED) go(DONE);
            else if (r == NAV_STUCK) go(STUCK);
            if (journal) journal->update(state == MOWING || state == TURNING, true);
            step(true);
            minClearance = std::min(minClearance, clearance());
            if (state == MOWING || state == TURNING) markCut();
            if (path.empty() || hypot(posX - path.back().first, posY - path.back().second) > 5) path.push_back({posX, posY});
        }
        minutes = (millis() - begin) / 60000.0;
        motors.stop();
    }
    void markCut() {
        int rows = length / 5, cols = width / 5;
        for (int r = (posY - 15) / 5; r <= (posY + 15) / 5; r++) for (int c = posX / 5; c <= (posX + 30) / 5; c++) {
            if (r < 0 || c < 0 || r >= rows || c >= cols) continue;
            if (hypot(r * 5 + 2.5 - posY, c * 5 + 2.5 - 15 - posX) < 15) cut[r * cols + c] = 1;
        }
    }
    double coverage() {
        int cols = width / 5, free = 0, done = 0;
        for (size_t i = 0; i < cut.size(); i++) {
            double y = (i / cols) * 5 + 2.5, x = (i % cols) * 5 + 2.5 - 15;
            bool blocked = false; // Robotten kan ikke komme taettere paa end 35 cm
            for (auto& t : trees) blocked |= hypot(x - t.x, y - t.y) < t.r + 35;
            if (!blocked) { free++; done += cut[i]; }
        }
        return 100.0 * done / free;
    }
    void saveMap(const char* name) {
        FILE* f = fopen(name, "w");
        fputs(map.toJSON(planner.getMapForward(), planner.getMapRight()).c_str(), f);
        fclose(f);
    }
    void svg(const char* name) {
        FILE* f = fopen(name, "w");
        fprintf(f, "<svg xmlns='http://www.w3.org/2000/svg' viewBox='-100 %g %g %g'><rect x='-100' y='%g' width='2000' height='2000' fill='#fff'/><rect x='-15' y='%g' width='%g' height='%g' fill='#cfe8c5'/><polyline fill='none' stroke='#264' stroke-width='2' points='",
                -length - 100, width + 200, length + 200, -length - 100, -length, width, length);
        for (auto& p : path) fprintf(f, "%.0f,%.0f ", p.first, -p.second);
        fprintf(f, "'/>");
        for (auto& t : trees) fprintf(f, "<circle cx='%g' cy='%g' r='%g' fill='#a52'/>", t.x, -t.y, t.r);
        for (auto& w : walls) fprintf(f, "<line x1='%g' y1='%g' x2='%g' y2='%g' stroke='#a52' stroke-width='6'/>", w.x1, -w.y1, w.x2, -w.y2);
        fprintf(f, "</svg>"); fclose(f);
    }
};

// Som ved opstart og "Maal farten" med sensorerne slaaet til
static void mountWheels(double cm) {
    settings.wheelSensors = true; settings.cmPerPulse = cm; pulseCm = cm; leftWireOff = false;
    if (!wheelSensors.isActive()) wheelSensors.begin();
    wheelSensors.clearProblem();
}

static void sensorTests(bool draw) {
    printf("--- Kofanger ---\n");
    trees.clear(); walls.clear();
    lowThings = {{150, 300, 15}};
    { Lawn l(600, 400, false, 0.95); l.bumper = true; double deepest = 1e9;
      l.run(60); for (auto& p : l.path) deepest = std::min(deepest, hypot(p.first - 150, p.second - 300) - 15);
      if (draw) l.svg("/tmp/kofanger.svg");
      check(l.state == Lawn::DONE, "Lav ting ultralyden ikke ser: faerdig (min)", l.minutes);
      check(deepest > 10, "  Robottens midte kom hoejst saa taet paa (cm)", deepest);
      trees = lowThings; double c = l.coverage(); trees.clear();
      check(c > 88, "  Klippet udenom (%)", c); }
    { Lawn l(600, 400, false, 1.0); l.bumper = true; l.nav.start(); // Ledningen er af: altid trykket
      lowThings = {{0, 0, 1000}}; l.run(5);
      check(l.state == Lawn::STUCK, "Kofanger der haenger: giver op efter (min)", l.minutes);
      double far = 0; for (auto& p : l.path) far = std::max(far, hypot(p.first, p.second));
      check(far < 200, "  Hoejst kommet saa langt foer fejl (cm)", far); }
    lowThings.clear();

    printf("--- Hjulsensorer ---\n");
    for (int wheels = 0; wheels <= 1; wheels++) {
        Lawn l(600, 400, false, 1.0); if (wheels) mountWheels(1.5);
        l.nav.start(); speedFactor = 0.7; // Hoejt graes: langsommere end da farten blev maalt
        for (unsigned long end = millis() + 30000; millis() < end; l.step(false)) { l.movement.steerToHeading(0); l.movement.driveStraight(133); }
        l.movement.stop();
        double error = fabs(l.odometry.getY() - posY) / posY * 100;
        check(wheels ? error < 3 : error > 20, wheels ? "Positionsfejl i hoejt graes, hjulsensorer (%)" : "Positionsfejl i hoejt graes, anslaaet (%)", error);
    }
    { Lawn l(600, 400, false, 0.9); mountWheels(1.5); speedFactor = 0.7; l.run(60); if (draw) l.svg("/tmp/hjul.svg");
      check(l.state == Lawn::DONE && l.coverage() > 95, "Hel klipning i hoejt graes (%)", l.coverage());
      check(!wheelSensors.getProblem(), "  Ingen falsk fejl fra hjulene", 0); }
    { Lawn l(600, 400, false, 1.0); mountWheels(1.5); leftWireOff = true; l.nav.start(); double t0 = millis();
      while (!wheelSensors.getProblem() && millis() - t0 < 20000) { l.movement.driveStraight(133); l.step(true); }
      check(wheelSensors.getProblem() && strstr(wheelSensors.getProblem(), "Venstre"), "Afbrudt sensor paa venstre hjul opdages (sek)", (millis() - t0) / 1000); }
    { Lawn l(600, 400, false, 1.0); mountWheels(1.5); wheelsSlip = true; l.nav.start(); double t0 = millis();
      while (l.nav.driveRow(false) == NAV_RUNNING && millis() - t0 < 20000) l.step(true);
      check(millis() - t0 < 2500, "Begge hjul blokeret: bakker fri efter (sek)", (millis() - t0) / 1000); }
}

static void lawnTests(bool draw) {
    printf("--- Hele klipninger ---\n");
    trees.clear(); walls.clear();
    for (int mag = 0; mag <= 1; mag++) {
        Lawn l(600, 400, mag, 0.85); l.run(60);
        if (draw) l.svg(mag ? "/tmp/aaben-mag.svg" : "/tmp/aaben.svg");
        check(l.state == Lawn::DONE, mag ? "Aabent felt 6x4 m med kompas faerdigt (min)" : "Aabent felt 6x4 m kun gyro faerdigt (min)", l.minutes);
        check(l.coverage() > 95, "  Klippet (%)", l.coverage());
        check(fabs(l.map.getCutArea() - 24) < 5, "  Areal paa kortet, rigtigt er 24 (m2)", l.map.getCutArea());
    }
    { trees = {{150, 300, 20}}; Lawn l(600, 400, false, 0.9); l.run(60); if (draw) l.svg("/tmp/trae.svg");
      check(l.state == Lawn::DONE && l.coverage() > 90, "Trae midt paa plaenen: klippet udenom (%)", l.coverage());
      check(minClearance > 18, "  Mindste afstand til traeet (cm)", minClearance); }
    { trees = {{100, 200, 15}, {250, 420, 25}, {330, 100, 10}}; Lawn l(600, 400, true, 1.1); l.run(90); if (draw) { l.svg("/tmp/traeer.svg"); l.saveMap("/tmp/map.json"); }
      check(l.state == Lawn::DONE && l.coverage() > 85, "Tre forhindringer (%)", l.coverage());
      check(minClearance > 18, "  Mindste afstand (cm)", minClearance); }
    trees.clear();
    { walls = {{-45, -60, -45, 560}, {-45, 560, 450, 560}, {450, 560, 450, -60}, {450, -60, -45, -60}};
      Lawn l(1500, 1500, false, 0.9); l.length = 520; l.width = 435; l.cut.assign(104 * 87, 0);
      l.run(90); if (draw) l.svg("/tmp/hegn.svg");
      check(l.state == Lawn::DONE, "Indhegnet have, feltet sat for stort, faerdig (min)", l.minutes);
      check(l.coverage() > 85, "  Klippet (%)", l.coverage());
      check(minClearance > 18, "  Mindste afstand til hegnet (cm)", minClearance); }
    walls.clear();
    { Lawn l(1000, 1000, false, 1.0); biasDriftPerHour = 0.4; l.run(120); if (draw) l.svg("/tmp/drift.svg");
      check(l.state == Lawn::DONE && l.coverage() > 92, "10x10 m mens gyroen driver (%)", l.coverage()); }
    { Lawn l(600, 400, false, 1.0); settings.fieldLeft = true; l.run(60);
      check(l.state == Lawn::DONE && posX < 50, "Felt til venstre (slutter ved x cm)", posX); }
    { Lawn l(600, 400, false, 1.0); wheelsSlip = true; l.nav.start(); l.planner.startTurn(); l.state = Lawn::TURNING;
      bool stuck = false; double t0 = millis();
      for (; millis() - t0 < 60000 && !stuck; l.entered = false) { stuck = l.nav.turn(l.entered) == NAV_STUCK; l.step(true); }
      check(stuck, "Sidder fast i en vending opdages (sek)", (millis() - t0) / 1000); }
    { Lawn l(600, 400, false, 1.0); speedFactor = 1.3; l.odometry.resetTrip(); double y0 = posY;
      l.movement.holdCurrentHeading();
      for (unsigned long end = millis() + 10000; millis() < end; l.step(false)) l.movement.driveStraight(133);
      l.movement.stop();
      double speed = settings.cruiseCmPerSec * (posY - y0) / l.odometry.getTrip();
      check(fabs(speed - 26) < 1, "Maaling af farten, rigtig er 26 (cm/s)", speed); }
}

// Afbryd en klipning, stil robotten paa plads og koer resten
static void resumeTest(const char* name, double stopAfter, bool left, bool restart, double heading) {
    trees.clear(); walls.clear(); simFlash.clear(); LittleFS.files.clear();
    auto lawn = std::make_unique<Lawn>(600, 400, false, 0.95);
    settings.fieldLeft = left;
    auto journal = std::make_unique<MowingJournal>();
    journal->begin(&lawn->planner, &lawn->map, &lawn->nav);
    lawn->run(stopAfter, journal.get());
    double before = lawn->map.getCutArea(), mowed = lawn->nav.getTotalTime() / 60000.0;
    int pass = lawn->planner.getPass();

    if (restart) { // Alt i hukommelsen er vaek, og robotten peger et nyt sted hen
        auto cut = lawn->cut;
        lawn = std::make_unique<Lawn>(600, 400, false, 0.95, heading);
        settings.fieldLeft = left;
        lawn->cut = cut;
        journal = std::make_unique<MowingJournal>();
        journal->begin(&lawn->planner, &lawn->map, &lawn->nav);
        check(journal->hasJob() && !journal->canContinueHere(), "Genstart: klipningen huskes, robotten skal stilles paa plads", 0);
        check(fabs(lawn->map.getCutArea() - before) < 1, "  Kortet huskes (m2)", lawn->map.getCutArea());
    } else {
        journal->interrupted("Robotten sidder fast");
        check(journal->canContinueHere(), "Fejl: kan fortsaette, hvor den staar", 0);
    }
    MowingJournal::JobInfo info = journal->getJobInfo();
    trueHeading = info.place.heading + 2; // Stillet lidt skaevt og 8 cm ved siden af
    posX = info.place.right + 8; posY = info.place.forward - 8;
    for (int i = 0; i < 50; i++) lawn->tick();
    check(journal->resumePlaced(), name, info.row);
    check(lawn->planner.getPass() == pass, "  Samme omgang", pass);
    lawn->state = Lawn::MOWING; lawn->entered = true;
    lawn->run(60, journal.get(), false);
    journal->finished();
    if (!left) check(lawn->coverage() > 93, "  Klippet i alt (%)", lawn->coverage());
    check(lawn->state == Lawn::DONE && fabs(lawn->map.getCutArea() - 24) < 5, "  Faerdig, areal paa kortet, rigtigt er 24 (m2)", lawn->map.getCutArea());
    double total = lawn->nav.getTotalTime() / 60000.0;
    check(total > mowed && total < 23, "  Samlet tid, uafbrudt er ca. 17 (min)", total);
    String history = journal->historyJSON();
    check(!journal->hasJob() && history.find("\"finished\":true") != std::string::npos, "  Staar som faerdig i historikken", 0);
}

static void resumeTests() {
    printf("--- Fortsaet en afbrudt klipning ---\n");
    resumeTest("Genstart i foerste omgang, fortsaetter fra raekke", 4.5, false, true, 0);
    resumeTest("Genstart i anden omgang, fortsaetter fra raekke", 12.5, false, true, 130);
    resumeTest("Loeftet og stillet paa plads, fortsaetter fra raekke", 6, false, false, 0);
    resumeTest("Genstart, felt til venstre, fortsaetter fra raekke", 12.5, true, true, 250);

    { // Koert manuelt vaek fra det, den sad fast i, og fortsat derfra
      simFlash.clear();
      Lawn l(600, 400, false, 1.0); MowingJournal j; j.begin(&l.planner, &l.map, &l.nav);
      l.run(5, &j); j.interrupted("Robotten sidder fast");
      l.movement.holdCurrentHeading();
      for (unsigned long end = millis() + 4000; millis() < end; l.step(false)) l.movement.driveStraight(-133);
      l.movement.stop();
      check(j.canContinueHere(), "Koert manuelt fri, fortsaetter derfra", 0);
      l.go(Lawn::MOWING); l.run(60, &j, false);
      check(l.state == Lawn::DONE && l.coverage() > 93, "  Klippet i alt (%)", l.coverage()); }

    { // Et nyt moenster skubber det gamle over i historikken, og korte forsoeg springes over
      simFlash.clear();
      Lawn l(600, 400, false, 1.0); MowingJournal j; j.begin(&l.planner, &l.map, &l.nav);
      l.run(3, &j); j.interrupted("Aarsag med \"citat\" og et meget langt forklarende afsnit, der skal kortes af");
      l.go(Lawn::MOWING); l.run(0.3, &j); j.interrupted("");
      l.nav.start(); j.started();
      String history = j.historyJSON();
      size_t entries = 0;
      for (size_t at = 0; (at = history.find("startedAt", at)) != std::string::npos; at++) entries++;
      check(entries == 1, "Ufaerdige klipninger i historikken", entries);
      check(history.find("med \\\"citat\\\" og") != std::string::npos, "  Teksten er gyldig JSON", 0);
      check(l.planner.isActive() && j.hasJob(), "  Den nye er i gang", 0); }
}

int main(int argc, char** argv) {
    for (int mag = 0; mag <= 1; mag++) {
        printf("--- %s ---\n", mag ? "MPU-9250 med magnetometer" : "MPU-6050, kun gyro");
        { Rig r(70, mag, 0.8); double d = r.drive(MOTOR_CRUISE_SPEED, 20); check(d < 25, "Lige frem 4 m, hojre motor 20% svagere (cm)", d); }
        { Rig r(70, mag, 0.8); double d = r.drive(-MOTOR_CRUISE_SPEED, 10); check(d < 25, "Lige baglaens 2 m (cm afvigelse)", d); }
        { Rig r(200, mag, 1.0); float h0 = r.imu.getHeading(); bool ok = r.turn(MowerMath::normalizeAngle(h0 + 90));
          check(ok && fabs(trueHeading - 290) < 8, "Drej 90 grader til hojre (ender paa)", trueHeading - 200); }
        { Rig r(200, mag, 1.0); float h0 = r.imu.getHeading(); bool ok = r.turn(MowerMath::normalizeAngle(h0 - 90));
          check(ok && fabs(trueHeading - 110) < 8, "Drej 90 grader til venstre (ender paa)", trueHeading - 200); }
        if (mag) { Rig r(123, true, 1.0); check(fabs(r.imu.getHeading() - 123) < 3, "Kompasretning ved 123 grader", r.imu.getHeading()); }
    }
    printf("--- Moenster og fejl ---\n");
    { PathPlanner p; p.begin(); p.startNewPattern(300);
      check(p.getTargetHeading() == 300 && p.getTurnDirection() == RIGHT, "Raekke 0 foelger startretningen", p.getTargetHeading());
      p.nextRow(); check(p.getTargetHeading() == 120 && p.getTurnDirection() == LEFT, "Raekke 1 koerer modsat", p.getTargetHeading());
      p.nextRow(); check(p.getTargetHeading() == 300, "Raekke 2 koerer som raekke 0", p.getTargetHeading()); }
    { Rig r(0, false, 1.0); imuAlive = false; for (int i = 0; i < 700; i++) r.tick();
      check(!r.imu.isHealthy(), "Mistet IMU opdages", 0); }
    lawnTests(argc > 1 && strcmp(argv[1], "draw") == 0);
    resumeTests();
    sensorTests(argc > 1 && strcmp(argv[1], "draw") == 0);
    printf(failures ? "\n%d FEJLEDE\n" : "\nAlle bestod\n", failures);
    return failures != 0;
}
