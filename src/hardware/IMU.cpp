#include "IMU.h"
#include <math.h>
#include <algorithm>

// NVS namespace for IMU kalibrering
static const char* NVS_NAMESPACE = "imu_cal";

IMU::IMU()
    : _ax(0), _ay(0), _az(0),
      _gx(0), _gy(0), _gz(0),
      _mx(0), _my(0), _mz(0),
      _axLPF(0), _ayLPF(0), _azLPF(1.0f),
      _accAlpha(0.1f),
      _gyroBiasX(0), _gyroBiasY(0), _gyroBiasZ(0),
      _magBiasX(0), _magBiasY(0), _magBiasZ(0),
      _magScaleX(1.0f), _magScaleY(1.0f), _magScaleZ(1.0f),
      _declination(0.0f),
      _heading(0), _pitch(0), _roll(0),
      _headingValid(false), _lastGoodUpdate(0),
      _alpha(0.98f),
      _lastMicros(0),
      _initialized(false),
      _gyroCalibrated(false),
      _magnetometerAvailable(false),
      _magCalibrated(false),
      _headingOffset(0),
      _stationary(false),
      _restTime(0),
      _sinceRest(0),
      _driftTime(0),
      _magCalibrating(false),
      _magCalStartTime(0),
      _magCalDuration(0),
      _magMinX(9999), _magMaxX(-9999),
      _magMinY(9999), _magMaxY(-9999),
      _magMinZ(9999), _magMaxZ(-9999),
      _encoderFusionEnabled(false),
      _encoderHeading(0),
      _encoderConfidence(0)
{
}

bool IMU::begin() {
    // Initialiser I2C
    Wire.begin(IMU_SDA, IMU_SCL);
    Wire.setClock(400000); // 400kHz I2C hastighed

    delay(100); // Lad IMU stabilisere

    // Initialiser MPU-9250/6050
    if (!initMPU()) {
        Serial.println("[IMU] Failed to initialize MPU");
        return false;
    }

    // Forsøg at initialisere magnetometer (AK8963)
    _magnetometerAvailable = initMagnetometer();

    if (_magnetometerAvailable) {
        Serial.println("[IMU] Magnetometer (AK8963) detected and initialized");
        Serial.println("[IMU] Heading will use magnetometer + gyro fusion");
    } else {
        Serial.println("[IMU] WARNING: No magnetometer detected!");
        Serial.println("[IMU] Heading will use gyro-only (will drift over time)");
        Serial.println("[IMU] Consider using encoder fusion for better stability");
    }

    _lastMicros = micros();
    _initialized = true;

    Serial.println("[IMU] Initialized successfully");

    // Sæt default magnetisk deklination for Danmark (~3 grader øst)
    setDeclination(3.0f);

    // Forsøg at indlæse gemt kalibrering
    if (loadCalibration()) {
        Serial.println("[IMU] Loaded saved calibration from NVS");
    } else {
        Serial.println("[IMU] No saved calibration found");
        if (_magnetometerAvailable) {
            Serial.println("[IMU] !!! Run calibrateMag() for best heading accuracy !!!");
        }
    }

    return true;
}

bool IMU::initMPU() {
    // Wake up device og vælg clock source (PLL med X gyro reference)
    if (!writeRegister(MPU_ADDR, PWR_MGMT_1, 0x01)) {
        Serial.println("[IMU] Failed to wake up MPU");
        return false;
    }
    delay(100);

    // Verificer kommunikation ved at læse WHO_AM_I register
    uint8_t whoami;
    if (!readRegisters(MPU_ADDR, 0x75, 1, &whoami)) {
        Serial.println("[IMU] Failed to read WHO_AM_I");
        return false;
    }

    Serial.printf("[IMU] WHO_AM_I: 0x%02X\n", whoami);

    // MPU6050 returnerer 0x68, MPU9250 returnerer 0x71
    if (whoami != 0x68 && whoami != 0x71) {
        Serial.println("[IMU] Warning: Unexpected WHO_AM_I value");
    }

    // Sample rate divider: 1kHz / (1 + 9) = 100Hz
    if (!writeRegister(MPU_ADDR, SMPLRT_DIV, 9)) {
        Serial.println("[IMU] Warning: Failed to set sample rate");
    }
    delay(10);

    // DLPF config: ~42Hz bandwidth (reducerer højfrekvent støj)
    if (!writeRegister(MPU_ADDR, CONFIG_REG, 0x03)) {
        Serial.println("[IMU] Warning: Failed to set DLPF");
    }
    delay(10);

    // Gyroscope: ±250°/s (mest følsom, mindst støj)
    if (!writeRegister(MPU_ADDR, GYRO_CONFIG, 0x00)) {
        Serial.println("[IMU] Warning: Failed to set gyro range");
    }
    delay(10);

    // Accelerometer: ±2g (mest følsom)
    if (!writeRegister(MPU_ADDR, ACCEL_CONFIG, 0x00)) {
        Serial.println("[IMU] Warning: Failed to set accel range");
    }
    delay(10);

    // Accelerometer DLPF
    if (!writeRegister(MPU_ADDR, ACCEL_CONFIG2, 0x03)) {
        Serial.println("[IMU] Warning: Failed to set accel DLPF");
    }
    delay(10);

    // Enable I2C bypass for at tilgå magnetometer direkte
    if (!writeRegister(MPU_ADDR, INT_PIN_CFG, 0x02)) {
        Serial.println("[IMU] Warning: Failed to enable I2C bypass");
    }
    delay(10);

    Serial.println("[IMU] MPU configured: DLPF=42Hz, Gyro=±250°/s, Accel=±2g, Rate=100Hz");
    return true;
}

bool IMU::initMagnetometer() {
    // Tjek om magnetometer er tilgængelig
    if (!detectMagnetometer()) {
        return false;
    }

    // Power down magnetometer først
    if (!writeRegister(MAG_ADDR, AK8963_CNTL1, 0x00)) {
        return false;
    }
    delay(10);

    // Soft reset
    if (!writeRegister(MAG_ADDR, AK8963_CNTL2, 0x01)) {
        Serial.println("[IMU] Warning: Mag soft reset failed");
    }
    delay(10);

    // 16-bit output, continuous measurement mode 2 (100Hz)
    // Mode 2: 0x16 = 0001 0110 = 16-bit (bit4=1), mode 2 (bits 3:0 = 0110)
    if (!writeRegister(MAG_ADDR, AK8963_CNTL1, 0x16)) {
        Serial.println("[IMU] Failed to configure magnetometer");
        return false;
    }
    delay(10);

    return true;
}

bool IMU::detectMagnetometer() {
    // Forsøg at læse WIA (Who I Am) register fra AK8963
    // AK8963 WIA register er 0x00 og skal returnere 0x48
    uint8_t wia;

    Wire.beginTransmission(MAG_ADDR);
    Wire.write(0x00); // WIA register
    if (Wire.endTransmission(false) != 0) {
        return false;
    }

    Wire.requestFrom(MAG_ADDR, (uint8_t)1);
    if (Wire.available()) {
        wia = Wire.read();
        if (wia == 0x48) {
            Serial.printf("[IMU] AK8963 detected (WIA: 0x%02X)\n", wia);
            return true;
        }
    }

    return false;
}

bool IMU::calibrateGyro(uint16_t samples) {
    if (!_initialized) {
        Serial.println("[IMU] Error: Not initialized");
        return false;
    }

    Serial.println("[IMU] Starting gyro calibration...");
    Serial.println("[IMU] Keep robot STILL!");

    delay(1000); // Giv bruger tid til at stoppe bevægelse

    float sumX = 0, sumY = 0, sumZ = 0;
    uint16_t validSamples = 0;
    float minZ = 9999.0f, maxZ = -9999.0f;

    for (uint16_t i = 0; i < samples; i++) {
        if (readAccelGyro()) {
            sumX += _gx;
            sumY += _gy;
            sumZ += _gz;
            if (_gz < minZ) minZ = _gz;
            if (_gz > maxZ) maxZ = _gz;
            validSamples++;
        }
        delay(2);

        // Progress indicator
        if (i % 50 == 0) {
            Serial.print(".");
        }
    }
    Serial.println();

    // Pausen må ikke tælle med som rotation ved næste update()
    _lastMicros = micros();

    // Blev robotten drejet, ville bevægelsen blive gemt som fejlagtig bias
    const float MAX_STILL_RANGE = 0.1f; // rad/s (ca. 6 grader/s)
    if (validSamples > 0 && maxZ - minZ > MAX_STILL_RANGE) {
        Serial.println("[IMU] Calibration rejected - robot was moving");
        return false;
    }

    if (validSamples > 0) {
        _gyroBiasX = sumX / validSamples;
        _gyroBiasY = sumY / validSamples;
        _gyroBiasZ = sumZ / validSamples;

        Serial.printf("[IMU] Gyro calibration complete - Bias: X=%.4f, Y=%.4f, Z=%.4f rad/s\n",
                      _gyroBiasX, _gyroBiasY, _gyroBiasZ);

        _gyroCalibrated = true;
        _heading = 0;
        _headingOffset = 0;
        _headingValid = false;
        _sinceRest = 0;
        _driftTime = 0;
        return true;
    }

    Serial.println("[IMU] Calibration failed - no valid samples");
    return false;
}

void IMU::setMagCalibration(float biasX, float biasY, float biasZ,
                            float scaleX, float scaleY, float scaleZ) {
    _magBiasX = biasX;
    _magBiasY = biasY;
    _magBiasZ = biasZ;
    _magScaleX = scaleX;
    _magScaleY = scaleY;
    _magScaleZ = scaleZ;

    Serial.printf("[IMU] Mag calibration set - Bias: (%.1f, %.1f, %.1f), Scale: (%.2f, %.2f, %.2f)\n",
                  biasX, biasY, biasZ, scaleX, scaleY, scaleZ);
}

void IMU::setDeclination(float declDeg) {
    _declination = declDeg * PI / 180.0f;
    Serial.printf("[IMU] Magnetic declination set: %.1f degrees\n", declDeg);
}

void IMU::setStationary(bool stationary) {
    _stationary = stationary;
}

void IMU::setAlpha(float alpha) {
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    _alpha = alpha;
    Serial.printf("[IMU] Complementary filter alpha set: %.2f\n", alpha);
}

bool IMU::update() {
    if (!_initialized) {
        return false;
    }

    // Beregn delta time
    unsigned long now = micros();
    float dt = (now - _lastMicros) * 1e-6f;

    // Validér deltaTime
    if (dt <= 0.0f || dt > 1.0f) {
        dt = 0.01f; // Fallback til 100Hz
    }
    _lastMicros = now;

    // Læs sensorer
    if (!readAccelGyro()) {
        return false;
    }

    // Læs magnetometer hvis tilgængelig
    // Et ukalibreret magnetometer forstyrres af motorerne og trækker kursen
    // skævt, så det bruges først når det er kalibreret
    bool useMag = false;
    if (_magnetometerAvailable && _magCalibrated) {
        useMag = readMagnetometer(); // Fejl her er ikke kritisk
    }

    // Anvend gyro bias korrektion
    float gz = _gz - _gyroBiasZ;

    // I ro er al rotation fejl i nulpunktet: mål den, og hold retningen fast
    if (_stationary && _gyroCalibrated && fabsf(gz) < REST_MAX_RATE) {
        _restTime += dt;
        if (_restTime > REST_SETTLE) {
            if (_sinceRest > 0) {
                _driftTime = _sinceRest;
                _sinceRest = 0;
            }
            float change = gz * std::min(dt / REST_TIME_CONST, 1.0f);
            _gyroBiasZ += change;
            // Nulpunktet flyttede sig jævnt siden sidst, så retningen har i
            // gennemsnit drevet med den halve ændring. Ret det med tilbagevirkende kraft.
            if (!(_magnetometerAvailable && _magCalibrated)) {
                _heading = wrapAngle(_heading + change * _driftTime / 2.0f);
            }
            gz = 0;
        }
    } else {
        _restTime = 0;
        _sinceRest += dt;
    }

    // Low-pass filter på accelerometer
    _axLPF = _axLPF + _accAlpha * (_ax - _axLPF);
    _ayLPF = _ayLPF + _accAlpha * (_ay - _ayLPF);
    _azLPF = _azLPF + _accAlpha * (_az - _azLPF);

    // Beregn roll og pitch fra accelerometer
    _roll = atan2f(_ayLPF, _azLPF);
    _pitch = atan2f(-_axLPF, sqrtf(_ayLPF * _ayLPF + _azLPF * _azLPF));

    // Beregn heading. Gyroens Z-akse er positiv mod uret, mens heading vokser
    // med uret (som et kompas), derfor minus.
    float yawGyro = _heading - gz * dt;
    yawGyro = wrapAngle(yawGyro);

    if (useMag) {
        // Kalibreret magnetometer. AK8963 sidder drejet i forhold til
        // accelerometer/gyro: X og Y er byttet om, og Z peger modsat.
        float mx = (_my - _magBiasY) * _magScaleY;
        float my = (_mx - _magBiasX) * _magScaleX;
        float mz = -(_mz - _magBiasZ) * _magScaleZ;

        // Tilt-kompenseret magnetometer heading
        float cosPitch = cosf(_pitch);
        float sinPitch = sinf(_pitch);
        float cosRoll = cosf(_roll);
        float sinRoll = sinf(_roll);

        float mx2 = mx * cosPitch + (my * sinRoll + mz * cosRoll) * sinPitch;
        float my2 = my * cosRoll - mz * sinRoll;

        // Med uret fra nord (magnetometerets Y peger mod venstre)
        float yawMag = atan2f(my2, mx2) + _declination;
        yawMag = wrapAngle(yawMag);

        if (!_headingValid) {
            // Første måling: start på den rigtige retning
            yawGyro = yawMag;
        }

        // Complementary filter: fuser gyro og magnetometer
        // _alpha gælder for 50 ms og omregnes til den faktiske tid
        // Håndter wrap-around ved ±PI
        float diff = yawMag - yawGyro;
        if (diff > PI) diff -= 2.0f * PI;
        if (diff < -PI) diff += 2.0f * PI;

        _heading = wrapAngle(yawGyro + (1.0f - powf(_alpha, dt / 0.05f)) * diff);
    } else {
        // Ingen magnetometer - brug kun gyro (vil drifte!)
        _heading = yawGyro;
    }

    // Encoder fusion (hvis aktiveret)
    if (_encoderFusionEnabled && _encoderConfidence > 0) {
        float encoderRad = _encoderHeading * PI / 180.0f;
        float diff = encoderRad - _heading;
        if (diff > PI) diff -= 2.0f * PI;
        if (diff < -PI) diff += 2.0f * PI;

        // Fuser baseret på confidence (0-1)
        // Lav confidence = lille korrektion
        float encoderAlpha = 0.1f * _encoderConfidence;
        _heading = wrapAngle(_heading + encoderAlpha * diff);
    }

    _headingValid = true;
    _lastGoodUpdate = millis();
    return true;
}

bool IMU::readAccelGyro() {
    uint8_t buf[14];
    if (!readRegisters(MPU_ADDR, ACCEL_XOUT_H, 14, buf)) {
        return false;
    }

    int16_t ax_raw = (int16_t)((buf[0] << 8) | buf[1]);
    int16_t ay_raw = (int16_t)((buf[2] << 8) | buf[3]);
    int16_t az_raw = (int16_t)((buf[4] << 8) | buf[5]);
    // buf[6], buf[7] er temperatur - ikke brugt
    int16_t gx_raw = (int16_t)((buf[8] << 8) | buf[9]);
    int16_t gy_raw = (int16_t)((buf[10] << 8) | buf[11]);
    int16_t gz_raw = (int16_t)((buf[12] << 8) | buf[13]);

    // Konverter til fysiske enheder
    // ±2g: 16384 LSB/g
    _ax = (float)ax_raw / 16384.0f;
    _ay = (float)ay_raw / 16384.0f;
    _az = (float)az_raw / 16384.0f;

    // ±250°/s: 131 LSB/(°/s) -> konverter til rad/s
    const float deg2rad = PI / 180.0f;
    _gx = ((float)gx_raw / 131.0f) * deg2rad;
    _gy = ((float)gy_raw / 131.0f) * deg2rad;
    _gz = ((float)gz_raw / 131.0f) * deg2rad;

    return true;
}

bool IMU::readMagnetometer() {
    // Tjek om data er klar (ST1 register bit 0)
    uint8_t st1;
    if (!readRegisters(MAG_ADDR, AK8963_ST1, 1, &st1)) {
        return false;
    }

    if (!(st1 & 0x01)) {
        // Ingen ny data - behold gamle værdier
        return true;
    }

    // Læs magnetometer data (6 bytes) + ST2 (1 byte for at rydde DRDY)
    uint8_t buf[7];
    if (!readRegisters(MAG_ADDR, AK8963_HXL, 7, buf)) {
        return false;
    }

    // AK8963 er little-endian
    int16_t mx_raw = (int16_t)((buf[1] << 8) | buf[0]);
    int16_t my_raw = (int16_t)((buf[3] << 8) | buf[2]);
    int16_t mz_raw = (int16_t)((buf[5] << 8) | buf[4]);
    // buf[6] er ST2 - kan bruges til overflow check

    // Tjek for overflow (ST2 bit 3)
    if (buf[6] & 0x08) {
        // Overflow - data er ikke valid
        return false;
    }

    // Konverter til µT (16-bit mode: 0.15 µT/LSB)
    const float scale = 0.15f;
    _mx = (float)mx_raw * scale;
    _my = (float)my_raw * scale;
    _mz = (float)mz_raw * scale;

    return true;
}

bool IMU::writeRegister(uint8_t addr, uint8_t reg, uint8_t value) {
    Wire.beginTransmission(addr);
    Wire.write(reg);
    Wire.write(value);
    return (Wire.endTransmission() == 0);
}

bool IMU::readRegisters(uint8_t addr, uint8_t reg, uint8_t count, uint8_t* dest) {
    Wire.beginTransmission(addr);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) {
        return false;
    }

    uint8_t i = 0;
    Wire.requestFrom(addr, count);
    while (Wire.available() && i < count) {
        dest[i++] = Wire.read();
    }
    return (i == count);
}

float IMU::wrapAngle(float angle) {
    while (angle > PI) angle -= 2.0f * PI;
    while (angle < -PI) angle += 2.0f * PI;
    return angle;
}

float IMU::normalizeAngle(float angle) {
    while (angle < 0.0f) angle += 360.0f;
    while (angle >= 360.0f) angle -= 360.0f;
    return angle;
}

float IMU::getHeading() {
    float deg = (_heading - _headingOffset) * 180.0f / PI;
    return normalizeAngle(deg);
}

float IMU::getHeadingRad() {
    return wrapAngle(_heading - _headingOffset);
}

float IMU::getPitch() {
    return _pitch * 180.0f / PI;
}

float IMU::getRoll() {
    return _roll * 180.0f / PI;
}

void IMU::resetHeading() {
    _headingOffset = _heading;
    Serial.printf("[IMU] Heading reset - offset: %.2f rad\n", _headingOffset);
}

bool IMU::isCalibrated() {
    return _gyroCalibrated;
}

bool IMU::hasMagnetometer() {
    return _magnetometerAvailable;
}

bool IMU::isTilted() {
    float pitchDeg = fabsf(_pitch * 180.0f / PI);
    float rollDeg = fabsf(_roll * 180.0f / PI);
    return (pitchDeg > TILT_THRESHOLD || rollDeg > TILT_THRESHOLD);
}

bool IMU::isHealthy() {
    return _initialized && (millis() - _lastGoodUpdate < 1000);
}

void IMU::printValues() {
    Serial.printf("[IMU] Heading: %.1f° | Pitch: %.1f° | Roll: %.1f° | Mag: %s\n",
                  getHeading(), getPitch(), getRoll(),
                  _magnetometerAvailable ? "OK" : "N/A");
}

void IMU::getRawAccel(float &ax, float &ay, float &az) {
    ax = _ax;
    ay = _ay;
    az = _az;
}

void IMU::getRawGyro(float &gx, float &gy, float &gz) {
    gx = _gx;
    gy = _gy;
    gz = _gz;
}

void IMU::getRawMag(float &mx, float &my, float &mz) {
    mx = _mx;
    my = _my;
    mz = _mz;
}

// ========== Encoder Fusion Interface ==========

void IMU::fuseEncoderHeading(float encoderHeadingDeg, float confidence) {
    _encoderHeading = encoderHeadingDeg;
    _encoderConfidence = constrain(confidence, 0.0f, 1.0f);
}

void IMU::setEncoderFusionEnabled(bool enabled) {
    _encoderFusionEnabled = enabled;
    if (enabled) {
        Serial.println("[IMU] Encoder fusion enabled");
    } else {
        Serial.println("[IMU] Encoder fusion disabled");
        _encoderConfidence = 0;
    }
}

// ========== Magnetometer Kalibrering ==========

bool IMU::calibrateMag(uint16_t durationSec) {
    if (!_initialized) {
        Serial.println("[IMU] Error: Not initialized");
        return false;
    }

    if (!_magnetometerAvailable) {
        Serial.println("[IMU] Error: No magnetometer available");
        return false;
    }

    Serial.println("[IMU] ========================================");
    Serial.println("[IMU] Starting magnetometer calibration");
    Serial.printf("[IMU] Duration: %d seconds\n", durationSec);
    Serial.println("[IMU] ----------------------------------------");
    Serial.println("[IMU] ROTATE the robot SLOWLY in ALL directions!");
    Serial.println("[IMU] Try to cover all orientations (360° + tilt)");
    Serial.println("[IMU] ========================================");

    // Reset min/max værdier
    _magMinX = 9999.0f;  _magMaxX = -9999.0f;
    _magMinY = 9999.0f;  _magMaxY = -9999.0f;
    _magMinZ = 9999.0f;  _magMaxZ = -9999.0f;

    _magCalStartTime = millis();
    _magCalDuration = durationSec;
    _magCalibrating = true;

    unsigned long endTime = _magCalStartTime + (durationSec * 1000UL);
    uint8_t lastProgress = 0;

    while (millis() < endTime) {
        feedLoopWDT();

        // Læs magnetometer
        if (readMagnetometer()) {
            // Opdater min/max
            if (_mx < _magMinX) _magMinX = _mx;
            if (_mx > _magMaxX) _magMaxX = _mx;
            if (_my < _magMinY) _magMinY = _my;
            if (_my > _magMaxY) _magMaxY = _my;
            if (_mz < _magMinZ) _magMinZ = _mz;
            if (_mz > _magMaxZ) _magMaxZ = _mz;
        }

        // Vis progress hver 10%
        uint8_t progress = getMagCalibrationProgress();
        if (progress >= lastProgress + 10) {
            Serial.printf("[IMU] Calibration progress: %d%%\n", progress);
            Serial.printf("[IMU]   X: %.1f to %.1f\n", _magMinX, _magMaxX);
            Serial.printf("[IMU]   Y: %.1f to %.1f\n", _magMinY, _magMaxY);
            Serial.printf("[IMU]   Z: %.1f to %.1f\n", _magMinZ, _magMaxZ);
            lastProgress = progress;
        }

        delay(10); // ~100Hz sampling

        // Tjek om kalibrering er afbrudt
        if (!_magCalibrating) {
            Serial.println("[IMU] Calibration cancelled");
            return false;
        }
    }

    _magCalibrating = false;

    // Beregn hard iron offset (bias) = centrum af min/max
    _magBiasX = (_magMinX + _magMaxX) / 2.0f;
    _magBiasY = (_magMinY + _magMaxY) / 2.0f;
    _magBiasZ = (_magMinZ + _magMaxZ) / 2.0f;

    // Beregn soft iron scale faktorer
    // Normaliserer så alle akser har samme range
    float rangeX = (_magMaxX - _magMinX) / 2.0f;
    float rangeY = (_magMaxY - _magMinY) / 2.0f;
    float rangeZ = (_magMaxZ - _magMinZ) / 2.0f;

    // Tjek for gyldige ranges (forhindrer division med 0)
    if (rangeX < 1.0f || rangeY < 1.0f || rangeZ < 1.0f) {
        Serial.println("[IMU] Error: Insufficient rotation during calibration!");
        Serial.println("[IMU] Please rotate more and try again.");
        return false;
    }

    float avgRange = (rangeX + rangeY + rangeZ) / 3.0f;
    _magScaleX = avgRange / rangeX;
    _magScaleY = avgRange / rangeY;
    _magScaleZ = avgRange / rangeZ;

    _magCalibrated = true;
    _headingValid = false;

    Serial.println("[IMU] ========================================");
    Serial.println("[IMU] Magnetometer calibration complete!");
    Serial.printf("[IMU] Hard iron (bias): X=%.2f, Y=%.2f, Z=%.2f\n",
                  _magBiasX, _magBiasY, _magBiasZ);
    Serial.printf("[IMU] Soft iron (scale): X=%.3f, Y=%.3f, Z=%.3f\n",
                  _magScaleX, _magScaleY, _magScaleZ);
    Serial.println("[IMU] ========================================");

    // Gem automatisk til NVS
    if (saveCalibration()) {
        Serial.println("[IMU] Calibration saved to NVS");
    }

    return true;
}

bool IMU::isMagCalibrating() {
    return _magCalibrating;
}

void IMU::cancelMagCalibration() {
    if (_magCalibrating) {
        _magCalibrating = false;
        Serial.println("[IMU] Magnetometer calibration cancelled");
    }
}

uint8_t IMU::getMagCalibrationProgress() {
    if (!_magCalibrating || _magCalDuration == 0) {
        return 0;
    }

    unsigned long elapsed = millis() - _magCalStartTime;
    unsigned long total = _magCalDuration * 1000UL;

    if (elapsed >= total) {
        return 100;
    }

    return (uint8_t)((elapsed * 100) / total);
}

bool IMU::isMagCalibrated() {
    return _magCalibrated;
}

// ========== NVS Kalibrerings Storage ==========

bool IMU::saveCalibration() {
    Preferences prefs;

    if (!prefs.begin(NVS_NAMESPACE, false)) {
        Serial.println("[IMU] Error: Failed to open NVS");
        return false;
    }

    // Gem magnetometer kalibrering
    prefs.putFloat("magBiasX", _magBiasX);
    prefs.putFloat("magBiasY", _magBiasY);
    prefs.putFloat("magBiasZ", _magBiasZ);
    prefs.putFloat("magScaleX", _magScaleX);
    prefs.putFloat("magScaleY", _magScaleY);
    prefs.putFloat("magScaleZ", _magScaleZ);

    // Gem gyro kalibrering
    prefs.putFloat("gyroBiasX", _gyroBiasX);
    prefs.putFloat("gyroBiasY", _gyroBiasY);
    prefs.putFloat("gyroBiasZ", _gyroBiasZ);

    // Gem flag
    prefs.putBool("magCal", _magCalibrated);
    prefs.putBool("gyroCal", _gyroCalibrated);

    // Gem deklination
    prefs.putFloat("declination", _declination);

    prefs.end();

    Serial.println("[IMU] Calibration saved to NVS");
    return true;
}

bool IMU::loadCalibration() {
    Preferences prefs;

    if (!prefs.begin(NVS_NAMESPACE, true)) { // true = read-only
        return false;
    }

    // Tjek om der er gemt kalibrering
    bool hasMagCal = prefs.getBool("magCal", false);
    bool hasGyroCal = prefs.getBool("gyroCal", false);

    if (!hasMagCal && !hasGyroCal) {
        prefs.end();
        return false;
    }

    // Indlæs magnetometer kalibrering
    if (hasMagCal) {
        _magBiasX = prefs.getFloat("magBiasX", 0);
        _magBiasY = prefs.getFloat("magBiasY", 0);
        _magBiasZ = prefs.getFloat("magBiasZ", 0);
        _magScaleX = prefs.getFloat("magScaleX", 1.0f);
        _magScaleY = prefs.getFloat("magScaleY", 1.0f);
        _magScaleZ = prefs.getFloat("magScaleZ", 1.0f);
        _magCalibrated = true;

        Serial.printf("[IMU] Loaded mag cal - Bias: (%.1f, %.1f, %.1f), Scale: (%.2f, %.2f, %.2f)\n",
                      _magBiasX, _magBiasY, _magBiasZ,
                      _magScaleX, _magScaleY, _magScaleZ);
    }

    // Indlæs gyro kalibrering (bruges som startværdi, bør re-kalibreres)
    if (hasGyroCal) {
        _gyroBiasX = prefs.getFloat("gyroBiasX", 0);
        _gyroBiasY = prefs.getFloat("gyroBiasY", 0);
        _gyroBiasZ = prefs.getFloat("gyroBiasZ", 0);
        // Bemærk: Vi sætter IKKE _gyroCalibrated = true her
        // Gyro bør re-kalibreres ved hver opstart

        Serial.printf("[IMU] Loaded gyro bias (as initial values): (%.4f, %.4f, %.4f)\n",
                      _gyroBiasX, _gyroBiasY, _gyroBiasZ);
    }

    // Indlæs deklination
    _declination = prefs.getFloat("declination", 3.0f * PI / 180.0f);

    prefs.end();
    return true;
}
