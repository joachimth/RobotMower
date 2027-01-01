// Simulerer robottens kørsel på en PC med den rigtige IMU, Motors, Movement og
// PathPlanner kode. Kør med test/host/run.sh
#include "../../src/hardware/AnalogSampler.h"
#include "../../src/hardware/IMU.h"
#include "../../src/hardware/Motors.h"
#include "../../src/navigation/Movement.h"
#include "../../src/navigation/PathPlanner.h"

unsigned long simMicros = 0;
int simPwm[40] = {};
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
static const double WHEEL_BASE = 30.0, CM_PER_S_PER_PWM = 20.0 / 133.0;

void simAdvance(unsigned long us) {
    while (us > 0) {
        unsigned long step = std::min(us, 1000UL);
        double dt = step * 1e-6;
        double left = (simPwm[MOTOR_LEFT_RPWM] - simPwm[MOTOR_LEFT_LPWM]) * CM_PER_S_PER_PWM;
        double right = (simPwm[MOTOR_RIGHT_RPWM] - simPwm[MOTOR_RIGHT_LPWM]) * CM_PER_S_PER_PWM * rightMotorGain;
        yawRate = (left - right) / WHEEL_BASE * 180.0 / M_PI; // venstre hurtigst = drej til højre
        trueHeading += yawRate * dt;
        double speed = (left + right) / 2.0, rad = trueHeading * M_PI / 180.0;
        posX += speed * sin(rad) * dt;
        posY += speed * cos(rad) * dt;
        simMicros += step;
        us -= step;
    }
}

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

int main() {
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
    printf(failures ? "\n%d FEJLEDE\n" : "\nAlle bestod\n", failures);
    return failures != 0;
}
