/**
 * ============================================================================
 * ROBOT PLÆNEKLIPPER - ESP32-WROOM-32U
 * ============================================================================
 * Autonome plæneklipper med systematisk klipningsmønster
 *
 * Hardware:
 * - ESP32-WROOM-32U Development Board (38-Pin)
 * - Double BTS7960 43A H-bridge Motor Driver (2x for begge motorer)
 * - 3x HC-SR04 Ultralyd Sensorer
 * - MPU-6050/9250 IMU
 * - Relay til klippermotor
 * - 18V (5S LiPo) for motorer og klippemotor
 * - 12V (3S LiPo) for styringsdel (ESP32)
 *
 * Features:
 * - Systematisk parallelt klipningsmønster
 * - Ultralyd baseret forhindring undgåelse
 * - IMU baseret retningsbestemmelse
 * - Web interface til kontrol med manuel kontrol
 * - Real-time telemetri via WebSocket
 * - Ekstern I2C OLED display support (valgfrit)
 * - Strømovervågning for motordriver (BTS7960 current sense)
 *
 * Author: Robot Mower Project
 * Version: 1.0
 * ============================================================================
 */

// ============================================================================
// INCLUDES
// ============================================================================

// Config
#include "config/Config.h"
#include "config/Credentials.h"

// System
#include "system/Logger.h"
#include "system/Settings.h"
#include "system/StateManager.h"
#include "system/WiFiManager.h"
#include "system/UpdateManager.h"

// Hardware
#include "hardware/Motors.h"
#include "hardware/Sensors.h"
#include "hardware/IMU.h"
// Display deaktiveret for ESP32-WROOM-32U (ingen indbygget display)
// #include "hardware/Display.h"
#include "hardware/CuttingMechanism.h"
#include "hardware/Battery.h"
#include "hardware/AnalogSampler.h"
#if ENABLE_PERIMETER
#include "hardware/PerimeterReceiver.h"
#include "system/PerimeterClient.h"
#include "navigation/PerimeterFollower.h"
#include "navigation/PerimeterGuard.h"
#endif

// Navigation
#include "navigation/PathPlanner.h"
#include "navigation/ObstacleAvoidance.h"
#include "navigation/Movement.h"

// Web
#include "web/WebServer.h"
#include "web/WebAPI.h"
#include "web/WebSocket.h"

// Utils
#include "utils/Timer.h"
#include "utils/Math.h"

#include <esp_task_wdt.h>

// ============================================================================
// GLOBAL OBJECTS
// ============================================================================

// System
StateManager stateManager;
WiFiManager wifiManager;
UpdateManager updateManager;

// Hardware
Motors motors;
Sensors sensors;
IMU imu;
// Display deaktiveret for ESP32-WROOM-32U (ENABLE_DISPLAY = false)
// Display display;
CuttingMechanism cuttingMech;
Battery battery;
#if ENABLE_PERIMETER
PerimeterReceiver perimeterReceiver;
PerimeterClient perimeterClient;
PerimeterGuard perimeterGuard;
PerimeterFollower perimeterFollower;
#endif

// Navigation
PathPlanner pathPlanner;
ObstacleAvoidance obstacleAvoid;
Movement movement;

// Web
MowerWebServer webServer;
WebAPI webAPI;
WebSocketHandler webSocket;

// Timers
Timer sensorUpdateTimer(SENSOR_UPDATE_INTERVAL / 3, true); // Én sensor ad gangen
Timer imuUpdateTimer(IMU_UPDATE_INTERVAL, true);
Timer displayUpdateTimer(DISPLAY_UPDATE_INTERVAL, true);
Timer batteryCheckTimer(BATTERY_CHECK_INTERVAL, true);
Timer statusUpdateTimer(STATUS_UPDATE_INTERVAL, true);
Timer websocketUpdateTimer(WEBSOCKET_UPDATE_INTERVAL, true);
Timer currentUpdateTimer(100, true); // Strømovervågning hver 100ms
#if ENABLE_PERIMETER
Timer perimeterUpdateTimer(50, true);  // Gem kalibrering og log status
Timer perimeterSenderTimer(5000, true); // Sender status check hver 5 sek
#endif

// Kalibrerings type enum
enum CalibrationType {
    CAL_NONE = 0,
    CAL_GYRO,           // Standard gyro kalibrering
    CAL_MAGNETOMETER    // Magnetometer kalibrering (kræver rotation)
};

// Kalibrerings state
volatile CalibrationType pendingCalibration = CAL_NONE;

// true i første gennemløb efter et state skift
bool stateJustEntered = false;

// Den state der blev håndteret i forrige gennemløb
RobotState lastHandledState = STATE_IDLE;

// Manuel kommando. Skrives af web task'en og udføres af loop(), så kun loop()
// starter motorerne og kan holde kursen under kørslen.
struct ManualCommand {
    int left;
    int right;
    bool holdHeading;   // Kør lige med kursstyring (left bruges som hastighed)
    uint32_t sequence;  // Tæller op for hver ny kommando
    unsigned long time; // millis() da kommandoen kom
};
ManualCommand manualCommand = {0, 0, false, 0, 0};

// Sættes af web task, udføres af loop()
volatile bool errorResetRequested = false;
portMUX_TYPE manualCommandMux = portMUX_INITIALIZER_UNLOCKED;

// ============================================================================
// FORWARD DECLARATIONS
// ============================================================================

void initializeHardware();
void initializeNavigation();
void initializeWeb();
void runStateMachine();
void handleIdleState();
void handleManualState();
void handleCalibratingState();
void handleMowingState();
void handleTurningState();
void handleAvoidingState();
void handleErrorState();
void updateSensors();
void updateIMU();
void updateDisplay();
void updateBattery();
void updateWebStatus();
void updateMotorCurrent();
void checkSafetyConditions();
bool waitInState(unsigned long durationMs);
bool backUp(int distanceCm);
bool requestManualDrive(int speed);
#if ENABLE_PERIMETER
void updatePerimeter();
bool runPerimeterGuard();
void handlePerimeterBoundary();
bool takePerimeterHit();
void handleReturningState();
#endif

// ============================================================================
// SETUP
// ============================================================================

void setup() {
    // Initialize Serial
    Serial.begin(SERIAL_BAUD_RATE);
    delay(1000);

    Serial.println("\n\n");
    Serial.println("============================================");
    Serial.println("   ROBOT PLÆNEKLIPPER - ESP32-WROOM-32U");
    Serial.println("============================================");

    // Initialize Logger
    Logger::begin();
    Logger::info("System starting...");

    settings.load();

    // Initialize State Manager
    if (!stateManager.begin()) {
        Logger::error("Failed to initialize State Manager");
        while(1) delay(1000);
    }

    // Initialize Hardware
    initializeHardware();

    // Initialize Navigation
    initializeNavigation();

    // Initialize Web Server
    initializeWeb();

    // Display startup complete (deaktiveret - ingen display på ESP32-WROOM-32U)
    // #if ENABLE_DISPLAY
    // display.showSplash();
    // delay(2000);
    // #endif

    // Genstart (og dermed stop motorerne) hvis loop() hænger
    esp_task_wdt_config_t watchdogConfig = {};
    watchdogConfig.timeout_ms = WATCHDOG_TIMEOUT * 1000;
    watchdogConfig.idle_core_mask = 1 << 0;
    watchdogConfig.trigger_panic = true;
    esp_task_wdt_reconfigure(&watchdogConfig);
    enableLoopWDT();

    Logger::info("System initialization complete!");
    Logger::info("Ready to mow!");

    Serial.println("============================================");
    Serial.println();
}

// ============================================================================
// MAIN LOOP
// ============================================================================

void loop() {
    // Update timers
    if (sensorUpdateTimer.isExpired()) {
        updateSensors();
        sensorUpdateTimer.reset();
    }

    if (imuUpdateTimer.isExpired()) {
        updateIMU();
        imuUpdateTimer.reset();
    }

    if (displayUpdateTimer.isExpired()) {
        updateDisplay();
        displayUpdateTimer.reset();
    }

    if (batteryCheckTimer.isExpired()) {
        updateBattery();
        batteryCheckTimer.reset();
    }

    if (statusUpdateTimer.isExpired()) {
        updateWebStatus();
        statusUpdateTimer.reset();
    }

    if (currentUpdateTimer.isExpired()) {
        updateMotorCurrent();
        currentUpdateTimer.reset();
    }

    #if ENABLE_PERIMETER
    if (perimeterUpdateTimer.isExpired()) {
        updatePerimeter();
        perimeterUpdateTimer.reset();
    }

    if (perimeterSenderTimer.isExpired()) {
        // HTTP kaldet blokerer loop(), så spørg kun når robotten holder stille,
        // og sjældnere når senderen ikke svarer
        static unsigned long lastAttempt = 0;
        bool due = perimeterClient.isConnected() || lastAttempt == 0 || millis() - lastAttempt >= 30000;
        if (due && !stateManager.isActive() && !motors.isMoving()) {
            lastAttempt = millis();
            perimeterClient.updateStatus();
        }
        perimeterSenderTimer.reset();
    }
    #endif

    // Update WiFi Manager (reconnect handling)
    #if ENABLE_WIFI_MANAGER
    wifiManager.update();
    #endif

    // Nulstil fejl fra web
    if (errorResetRequested) {
        errorResetRequested = false;
        if (stateManager.hasError()) {
            motors.clearEmergencyStop();
            stateManager.recoverFromError();
        }
    }

    cuttingMech.update();

    // Update state manager
    stateManager.update();

    // Run state machine
    runStateMachine();

    // Update web server
    webServer.update();
    webSocket.update();

    // Check safety conditions
    checkSafetyConditions();

    // Small delay to prevent watchdog issues
    delay(1);
}

// ============================================================================
// INITIALIZATION FUNCTIONS
// ============================================================================

void initializeHardware() {
    Logger::info("Initializing hardware...");

    // Cutting Mechanism først: relæets pin svæver indtil den sættes LOW, og
    // kalibreringen af gyroen længere nede tager flere sekunder
    if (!cuttingMech.begin()) {
        Logger::error("Failed to initialize Cutting Mechanism");
        stateManager.handleError("Cutting mechanism initialization failed");
        return;
    }

    // Motors
    if (!motors.begin()) {
        Logger::error("Failed to initialize Motors");
        stateManager.handleError("Motor initialization failed");
        return;
    }

    // Sensors
    if (!sensors.begin()) {
        Logger::error("Failed to initialize Sensors");
        stateManager.handleError("Sensor initialization failed");
        return;
    }

    // IMU
    #if ENABLE_IMU
    if (!imu.begin()) {
        Logger::warning("Failed to initialize IMU - continuing without");
        // Not critical, continue
    } else {
        // Uden kalibrering driver gyroen, og robotten kører i en bue
        Logger::info("Calibrating gyro - keep robot still!");
        if (!imu.calibrateGyro()) {
            Logger::warning("Gyro calibration failed - run it again from the web interface");
        }
    }
    #endif

    // Display (deaktiveret for ESP32-WROOM-32U)
    // #if ENABLE_DISPLAY
    // if (!display.begin()) {
    //     Logger::warning("Failed to initialize Display - continuing without");
    //     // Not critical, continue
    // }
    // #endif

    // Perimeterkabel. Startes før batteriet: herefter går alle analoge
    // målinger gennem analogSampler
    #if ENABLE_PERIMETER
    perimeterReceiver.begin();
    if (!analogSampler.begin(&perimeterReceiver)) {
        Logger::warning("Perimeter wire disabled - continuing without");
    }
    perimeterClient.begin();
    #endif

    // Battery
    if (!battery.begin()) {
        Logger::error("Failed to initialize Battery monitor");
        stateManager.handleError("Battery monitor initialization failed");
        return;
    }

    Logger::info("Hardware initialized successfully");
}

void initializeNavigation() {
    Logger::info("Initializing navigation...");

    // Path Planner
    if (!pathPlanner.begin()) {
        Logger::error("Failed to initialize Path Planner");
        return;
    }

    // Obstacle Avoidance
    if (!obstacleAvoid.begin()) {
        Logger::error("Failed to initialize Obstacle Avoidance");
        return;
    }

    // Movement
    if (!movement.begin(&motors, &imu)) {
        Logger::error("Failed to initialize Movement controller");
        return;
    }

    #if ENABLE_PERIMETER
    perimeterGuard.begin(&motors, &movement, &imu);
    perimeterFollower.begin(&motors);
    #endif

    Logger::info("Navigation initialized successfully");
}

void initializeWeb() {
    Logger::info("Initializing web server...");

    // WiFi Manager - Håndterer WiFi forbindelse med captive portal
    #if ENABLE_WIFI_MANAGER
    Logger::info("Initializing WiFi Manager...");
    if (!wifiManager.begin()) {
        Logger::warning("WiFi Manager failed - robot vil køre i AP mode");
    }
    #endif

    // Update Manager - Håndterer auto-update fra GitHub
    #if ENABLE_AUTO_UPDATE
    Logger::info("Initializing Update Manager...");
    if (!updateManager.begin()) {
        Logger::warning("Update Manager failed");
    }
    #endif

    // Web Server
    #if ENABLE_WIFI_MANAGER
    webServer.setWiFiManager(&wifiManager);
    #endif
    #if ENABLE_AUTO_UPDATE
    webServer.setUpdateManager(&updateManager);
    #endif

    if (!webServer.begin()) {
        Logger::error("Failed to initialize Web Server");
        return;
    }

    // Web API
    if (!webAPI.begin(&webServer)) {
        Logger::error("Failed to initialize Web API");
        return;
    }

    // Set hardware references for API
    webAPI.setHardwareReferences(&stateManager, &battery, &sensors, &imu, &motors, &cuttingMech);

    #if ENABLE_PERIMETER
    // Set perimeter references for API
    webAPI.setPerimeterReferences(&perimeterReceiver, &perimeterClient);
    #endif

    // Setup API routes
    webAPI.setupRoutes();

    // WebSocket
    #if ENABLE_WEBSOCKET
    if (!webSocket.begin(&webServer)) {
        Logger::error("Failed to initialize WebSocket");
        return;
    }

    // Set hardware references for WebSocket
    webSocket.setHardwareReferences(&stateManager, &motors, &cuttingMech);
    #endif

    Logger::info("Web server initialized successfully");

    // Log access info
    String accessInfo = wifiManager.isAPMode() ?
        "Captive Portal: Connect to '" + String(CAPTIVE_PORTAL_SSID) + "' and open http://" + wifiManager.getIPAddress() :
        "Web Interface: http://robot-mower.local or http://" + wifiManager.getIPAddress();
    Logger::info(accessInfo);
}

// ============================================================================
// STATE MACHINE
// ============================================================================

void runStateMachine() {
    static uint32_t handledChangeCount = 0;

    uint32_t changeCount = stateManager.getChangeCount();
    RobotState currentState = stateManager.getState();

    // Uden retning kan robotten hverken køre lige eller dreje korrekt
    if (stateManager.isActive() && !imu.isHealthy()) {
        Logger::error("No data from IMU - stopping. Check the I2C connection");
        stateManager.transition(currentState, STATE_IDLE);
        return; // Håndteres i næste gennemløb
    }

    // Kabelvagten kommer før alt andet og styrer selv motorerne imens
    #if ENABLE_PERIMETER
    if (!runPerimeterGuard()) {
        return;
    }
    #endif

    stateJustEntered = (changeCount != handledChangeCount);
    handledChangeCount = changeCount;

    switch (currentState) {
        case STATE_IDLE:
            handleIdleState();
            break;

        case STATE_MANUAL:
            handleManualState();
            break;

        case STATE_CALIBRATING:
            handleCalibratingState();
            break;

        case STATE_MOWING:
            handleMowingState();
            break;

        case STATE_TURNING:
            handleTurningState();
            break;

        case STATE_AVOIDING:
            handleAvoidingState();
            break;

        #if ENABLE_PERIMETER
        case STATE_RETURNING:
            handleReturningState();
            break;
        #endif

        case STATE_ERROR:
            handleErrorState();
            break;

        default:
            break;
    }

    lastHandledState = currentState;
}

/**
 * Vent mens motorerne kører, uden at miste retningen (IMU opdateres løbende).
 * @return false hvis state blev skiftet undervejs, f.eks. af Stop knappen.
 *         Motorerne er da stoppet, og kalderen skal returnere uden at skifte state.
 */
bool waitInState(unsigned long durationMs) {
    RobotState startState = stateManager.getState();
    unsigned long startTime = millis();

    while (millis() - startTime < durationMs) {
        feedLoopWDT();
        if (imuUpdateTimer.isExpired()) {
            updateIMU();
            imuUpdateTimer.reset();
        }
        #if ENABLE_PERIMETER
        perimeterGuard.observe(perimeterReceiver.getState());
        #endif
        if (stateManager.getState() != startState) {
            movement.stop();
            return false;
        }
        delay(2);
    }

    return stateManager.getState() == startState;
}

/**
 * Bak en cirka-afstand, men stop ved kablet.
 * Returnerer false hvis bevægelsen blev afbrudt.
 */
bool backUp(int distanceCm) {
    const float BACKUP_SPEED_CM_PER_SEC = 15.0; // Anslået ved MOTOR_BACKUP_SPEED

    unsigned long duration = distanceCm / BACKUP_SPEED_CM_PER_SEC * 1000;
    unsigned long startTime = millis();
    bool completed = true;

    motors.backward(MOTOR_BACKUP_SPEED);
    while (completed && millis() - startTime < duration) {
        completed = waitInState(20);
        #if ENABLE_PERIMETER
        if (perimeterReceiver.isGuardEnabled() && !perimeterReceiver.isInside()) {
            break; // Kabelvagten tager over i næste gennemløb
        }
        #endif
    }
    movement.stop();
    return completed;
}

void handleIdleState() {
    // Lås kniven hver gang robotten stopper
    if (stateJustEntered) {
        cuttingMech.setSafetyLock(true);
    }

    // Robot er idle - venter på kommando
    motors.stop();
    cuttingMech.stop();
}

void handleManualState() {
    static uint32_t handledSequence = 0;
    static int heldDirection = 0; // 1 = frem, -1 = tilbage, 0 = ingen kursstyring

    portENTER_CRITICAL(&manualCommandMux);
    ManualCommand command = manualCommand;
    portEXIT_CRITICAL(&manualCommandMux);

    if (stateJustEntered) {
        heldDirection = 0;
    }

    // Mistes forbindelsen mens der køres, kommer der ikke flere kommandoer
    bool expired = (command.left != 0 || command.right != 0) &&
                   millis() - command.time > MANUAL_COMMAND_TIMEOUT;
    if (expired) {
        if (motors.isMoving()) {
            Logger::warning("No manual command received - stopping");
        }
        movement.stop();
        heldDirection = 0;
    } else if (command.holdHeading) {
        // Lås kursen når kørslen starter, og hold den mens der køres
        int direction = (command.left >= 0) ? 1 : -1;
        if (direction != heldDirection) {
            movement.holdCurrentHeading();
            heldDirection = direction;
        }
        movement.driveStraight(command.left);
    } else if (command.sequence != handledSequence) {
        motors.setSpeed(command.left, command.right);
        heldDirection = 0;
    }

    handledSequence = command.sequence;

    if (cuttingMech.isRunning() && cuttingMech.getTimeSinceStart() > MANUAL_CUTTING_TIMEOUT) {
        Logger::warning("No cutting command received - stopping blade");
        cuttingMech.stop();
    }
}

/**
 * Start klippemotoren manuelt (kaldes fra web). Skal gentages mens den kører.
 * @return nullptr hvis den kører, ellers en fejltekst
 */
const char* requestCuttingStart() {
    if (stateManager.hasError()) {
        return "Robotten er i fejltilstand";
    }
    if (cuttingMech.isSafetyLocked()) {
        return "Kniven er låst";
    }
    if (stateManager.getState() == STATE_IDLE && !requestManualDrive(0)) {
        return "Robotten er ikke klar";
    }
    if (stateManager.getState() != STATE_MANUAL) {
        return "Kniven styres automatisk under klipning";
    }
    return cuttingMech.start() ? nullptr : "Kniven er låst";
}

// Lås kniven op eller i (kaldes fra web). Kan ikke låses op i fejltilstand.
bool requestCuttingLock(bool locked) {
    if (!locked && stateManager.hasError()) {
        return false;
    }
    if (cuttingMech.isSafetyLocked() != locked) {
        Logger::info(locked ? "Blade locked" : "Blade UNLOCKED - keep clear!");
    }
    cuttingMech.setSafetyLock(locked);
    return true;
}

// Gemmer en manuel kommando til loop(). Afvises i fejltilstand.
static bool queueManualCommand(int left, int right, bool holdHeading) {
    if (stateManager.hasError()) {
        Logger::warning("Manual control rejected - robot in ERROR state");
        return false;
    }

    portENTER_CRITICAL(&manualCommandMux);
    // Web interfacet gentager kommandoen mens knappen holdes, så log kun ændringer
    bool changed = manualCommand.left != left || manualCommand.right != right ||
                   manualCommand.holdHeading != holdHeading;
    manualCommand.left = left;
    manualCommand.right = right;
    manualCommand.holdHeading = holdHeading;
    manualCommand.sequence++;
    manualCommand.time = millis();
    portEXIT_CRITICAL(&manualCommandMux);

    if (changed) {
        Logger::info("Manual drive - left: " + String(left) + ", right: " + String(right));
    }

    return stateManager.setState(STATE_MANUAL);
}

// Kør lige med kursstyring, negativ hastighed = baglæns (kaldes fra web)
bool requestManualDrive(int speed) {
    return speed == 0 ? queueManualCommand(0, 0, false)
                      : queueManualCommand(speed, speed, true);
}

// Sæt hver motor direkte uden kursstyring (kaldes fra web)
bool requestManualSpeeds(int leftSpeed, int rightSpeed) {
    return queueManualCommand(leftSpeed, rightSpeed, false);
}

void handleCalibratingState() {
    // Håndterer forskellige typer kalibrering
    static bool calibrationStarted = false;
    static CalibrationType currentCalType = CAL_NONE;

    if (!calibrationStarted) {
        // Kalibreringen blokerer loop(), så alt skal stå stille først
        motors.stop();
        cuttingMech.stop();

        // Bestem kalibrerings type
        currentCalType = pendingCalibration;
        if (currentCalType == CAL_NONE) {
            currentCalType = CAL_GYRO; // Default til gyro
        }
        pendingCalibration = CAL_NONE;
        calibrationStarted = true;

        if (currentCalType == CAL_GYRO) {
            Logger::info("Starting gyro calibration - keep robot still!");
            if (imu.calibrateGyro()) {
                Logger::info("Gyro calibration complete");
            } else {
                Logger::error("Gyro calibration failed - robot must stand still");
            }
            stateManager.transition(STATE_CALIBRATING, STATE_IDLE);
            calibrationStarted = false;
        }
        else if (currentCalType == CAL_MAGNETOMETER) {
            if (!imu.hasMagnetometer()) {
                Logger::error("Magnetometer not available!");
                stateManager.transition(STATE_CALIBRATING, STATE_IDLE);
                calibrationStarted = false;
                return;
            }
            Logger::info("Starting magnetometer calibration - ROTATE robot slowly!");
            // calibrateMag() blokerer i den angivne tid (30 sek default)
            bool success = imu.calibrateMag(30);
            if (success) {
                Logger::info("Magnetometer calibration complete and saved!");
            } else {
                Logger::error("Magnetometer calibration failed!");
            }
            stateManager.transition(STATE_CALIBRATING, STATE_IDLE);
            calibrationStarted = false;
        }
    }
}

// Funktion til at starte magnetometer kalibrering (kan kaldes fra WebAPI)
bool requestMagCalibration() {
    if (stateManager.hasError()) {
        return false;
    }
    pendingCalibration = CAL_MAGNETOMETER;
    return stateManager.setState(STATE_CALIBRATING);
}

// Funktion til at starte gyro kalibrering (kan kaldes fra WebAPI)
bool requestGyroCalibration() {
    if (stateManager.hasError()) {
        return false;
    }
    pendingCalibration = CAL_GYRO;
    return stateManager.setState(STATE_CALIBRATING);
}

// Nulstil fejltilstand (kaldes fra web)
void requestErrorReset() {
    errorResetRequested = true;
}

// Stop alt før firmware opdatering eller genstart
void prepareForUpdate() {
    stateManager.setState(STATE_IDLE);
    motors.stop();
    cuttingMech.stop();
}

void handleMowingState() {
    // Nyt mønster når klipning startes (men ikke efter drejning eller undvigelse).
    // Rækkerne lægges langs den retning robotten peger ved start.
    if (stateJustEntered && (lastHandledState == STATE_IDLE ||
                             lastHandledState == STATE_MANUAL ||
                             lastHandledState == STATE_CALIBRATING)) {
        movement.stop();
        if (stateManager.takeResume() && pathPlanner.isActive()) {
            Logger::info("Resuming mowing pattern");
            if (pathPlanner.isTurning()) {
                stateManager.transition(STATE_MOWING, STATE_TURNING);
                return;
            }
        } else {
            pathPlanner.startNewPattern(imu.getHeading());
        }
        if (cuttingMech.isSafetyLocked()) {
            Logger::warning("Blade is locked - driving without cutting");
        }
    }

    // Opdater path planner
    pathPlanner.update();

    // Tjek for forhindringer
    obstacleAvoid.update(&sensors);

    if (obstacleAvoid.hasObstacle()) {
        // Forhindring detekteret - skift til AVOIDING state
        stateManager.transition(STATE_MOWING, STATE_AVOIDING);
        return;
    }

    // Tjek om vi skal dreje
    if (pathPlanner.shouldTurn()) {
        if (stateManager.transition(STATE_MOWING, STATE_TURNING)) {
            pathPlanner.startTurn();
        }
        return;
    }

    // Kør lige fremad
    float targetHeading = pathPlanner.getTargetHeading();
    movement.setTargetHeading(targetHeading);
    movement.driveStraight(settings.cruiseSpeed);

    // Start klippermotor hvis ikke allerede kører
    if (!cuttingMech.isRunning() && !cuttingMech.isSafetyLocked()) {
        cuttingMech.start();
    }
}

void handleTurningState() {
    // Skift til næste række: drej 90 grader, kør én rækkebredde, drej 90 grader
    enum TurnPhase { TURN_OUT, SHIFT_ROW, TURN_IN };
    static TurnPhase phase = TURN_OUT;
    static float sideHeading = 0;
    static unsigned long shiftStartTime = 0;

    if (stateJustEntered) {
        cuttingMech.stop();
        phase = TURN_OUT;
        float turn = (pathPlanner.getTurnDirection() == RIGHT) ? TURN_ANGLE : -TURN_ANGLE;
        sideHeading = MowerMath::normalizeAngle(pathPlanner.getTargetHeading() + turn);
    }

    if (stateManager.getTimeInState() > TURN_TIMEOUT) {
        stateManager.handleError("Turn timeout - robot stuck?");
        return;
    }

    switch (phase) {
        case TURN_OUT:
            if (movement.turnToHeading(sideHeading)) {
                movement.setTargetHeading(sideHeading);
                shiftStartTime = millis();
                phase = SHIFT_ROW;
            }
            break;

        case SHIFT_ROW: {
            unsigned long shiftTime = pathPlanner.getRowWidth() / ESTIMATED_SLOW_SPEED * 1000;
            obstacleAvoid.update(&sensors);
            bool blocked = obstacleAvoid.hasObstacle();
            #if ENABLE_PERIMETER
            blocked = takePerimeterHit() || blocked;
            #endif

            if (millis() - shiftStartTime < shiftTime && !blocked) {
                movement.driveStraight(MOTOR_SLOW_SPEED);
                break;
            }

            movement.stop();
            pathPlanner.completeTurn();
            pathPlanner.nextRow(); // Vender target heading 180 grader

            if (pathPlanner.isPatternComplete()) {
                Logger::info("Mowing pattern complete!");
                stateManager.transition(STATE_TURNING, STATE_IDLE);
            } else {
                phase = TURN_IN;
            }
            break;
        }

        case TURN_IN:
            if (movement.turnToHeading(pathPlanner.getTargetHeading())) {
                stateManager.transition(STATE_TURNING, STATE_MOWING);
            }
            break;
    }
}

void handleAvoidingState() {
    // Stop klippermotor
    cuttingMech.stop();

    int backupDistance = BACKUP_DISTANCE;
    Direction turnDirection = RIGHT;
    unsigned long turnTime = 1000;

    switch (obstacleAvoid.getAvoidanceDirection()) {
        case AVOID_LEFT:
            Logger::info("Avoiding - turning left");
            turnDirection = LEFT;
            break;

        case AVOID_RIGHT:
            Logger::info("Avoiding - turning right");
            break;

        case AVOID_BACK:
            Logger::info("Avoiding - backing up");
            backupDistance = BACKUP_DISTANCE * 2;
            turnTime = 1500;
            break;
    }

    if (!backUp(backupDistance)) {
        return; // Afbrudt
    }

    movement.turnInPlace(turnDirection, MOTOR_TURN_SPEED);
    if (!waitInState(turnTime)) {
        return; // Afbrudt
    }
    movement.stop();

    // Tjek om vejen er fri. Hvis ikke, prøves igen i næste loop.
    sensors.updateAll();
    obstacleAvoid.update(&sensors);

    if (!obstacleAvoid.hasObstacle()) {
        stateManager.transition(STATE_AVOIDING, STATE_MOWING);
    }
}

void handleErrorState() {
    // Kun ved indgang, ellers fyldes loggen i hvert loop
    if (!stateJustEntered) {
        return;
    }

    // Stop alt
    motors.emergencyStop();
    cuttingMech.emergencyStop();

    // Vis fejl på display (deaktiveret - brug Serial Monitor i stedet)
    // #if ENABLE_DISPLAY
    // display.showError(stateManager.getErrorMessage());
    // #endif

    // Log fejl til Serial
    Logger::error("ERROR STATE: " + stateManager.getErrorMessage());

    // Forlades med "Nulstil fejl" i web interfacet eller genstart
}

// ============================================================================
// UPDATE FUNCTIONS
// ============================================================================

void updateSensors() {
    sensors.update();

    // Log sensor data periodisk
    #if DEBUG_SENSORS
    static int sensorLogCounter = 0;
    if (++sensorLogCounter >= 50) { // Ca. hver 5 sekund
        Logger::logSensorData(sensors.getLeftDistance(),
                             sensors.getMiddleDistance(),
                             sensors.getRightDistance());
        sensorLogCounter = 0;
    }
    #endif
}

void updateIMU() {
    #if ENABLE_IMU
    imu.update();

    // Tjek for væltet robot, også hvis klipperen kører i manuel tilstand
    if (imu.isTilted() && (stateManager.isActive() || cuttingMech.isRunning())) {
        Logger::error("Robot tilted - emergency stop!");
        stateManager.handleError("Robot tilted");
    }
    #endif
}

void updateDisplay() {
    // Display deaktiveret for ESP32-WROOM-32U (ENABLE_DISPLAY = false)
    // #if ENABLE_DISPLAY
    // display.update();
    //
    // // Vis status
    // display.showStatus(
    //     stateManager.getStateName(),
    //     battery.getVoltage(),
    //     imu.getHeading()
    // );
    // #endif
}

void updateBattery() {
    battery.update();

    // Tjek batteri niveau
    RobotState state = stateManager.getState();
    if (battery.isCritical()) {
        Logger::error("Critical battery level!");
        stateManager.handleError("Critical battery");
    } else if (battery.isLow() && stateManager.isActive()) {
        #if ENABLE_PERIMETER
        if (perimeterReceiver.hasSignal()) {
            if (state != STATE_RETURNING) {
                Logger::warning("Low battery - returning to base");
                stateManager.transition(state, STATE_RETURNING);
            }
            return;
        }
        #endif
        // Uden perimeter signal er der intet at følge hjem
        Logger::warning("Low battery - stopping");
        stateManager.transition(state, STATE_IDLE);
    }
}

void updateWebStatus() {
    // Broadcast status via WebSocket
    #if ENABLE_WEBSOCKET
    // Status JSON kommer fra WebAPI
    String statusJSON = webAPI.createStatusJSON();
    webSocket.broadcastStatus(statusJSON);

    // Broadcast sensor data
    webSocket.broadcastSensorData(
        sensors.getLeftDistance(),
        sensors.getMiddleDistance(),
        sensors.getRightDistance()
    );
    #endif
}

void updateMotorCurrent() {
    // Opdater strømmålinger fra BTS7960 current sense pins
    motors.updateCurrentReadings();

    // Tjek for strøm advarsel
    static unsigned long lastWarning = 0;
    if (motors.isCurrentWarning() && stateManager.isActive() && millis() - lastWarning >= 5000) {
        lastWarning = millis();
        Logger::warning("Motor current warning! Left: " +
                       String(motors.getLeftCurrent(), 2) + "A, Right: " +
                       String(motors.getRightCurrent(), 2) + "A");
    }
}

void checkSafetyConditions() {
    // Kritiske sikkerhedstjek

    // 1. Batteri kritisk
    if (battery.isCritical() && !stateManager.hasError()) {
        stateManager.handleError("Critical battery voltage");
        return;
    }

    // 2. Robot væltet
    #if ENABLE_IMU && AUTO_STOP_ON_TILT
    if (imu.isTilted() && stateManager.isActive()) {
        stateManager.handleError("Robot tilted/flipped");
        return;
    }
    #endif

    // 3. Kritisk forhindring direkte foran
    obstacleAvoid.update(&sensors);
    // Kun ved fremadkørsel - ellers blokeres den drejning der skal føre os væk
    bool drivingForward = motors.getLeftSpeed() > 0 && motors.getRightSpeed() > 0;
    if (obstacleAvoid.isCriticalObstacle() && drivingForward && stateManager.isActive()) {
        motors.stop();
        Logger::warning("Critical obstacle - stopped");
    }
}

// ============================================================================
// PERIMETER FUNCTIONS
// ============================================================================

#if ENABLE_PERIMETER
// Sand når kablet er ramt under en vending eller undvigelse
static bool perimeterHit = false;

void updatePerimeter() {
    perimeterReceiver.update();

    // Debug log
    #if DEBUG_MODE
    static unsigned long lastDebug = 0;
    if (perimeterReceiver.isCalibrated() && millis() - lastDebug >= 2000) {
        Serial.printf("[Perimeter] %s | Quality: %d%% | Magnitude: %d | Dist: %dcm\n",
                     perimeterReceiver.getStateString().c_str(),
                     perimeterReceiver.getSignalStrength(),
                     perimeterReceiver.getSignalMagnitude(),
                     perimeterReceiver.getDistanceToCable());
        lastDebug = millis();
    }
    #endif
}

/**
 * Hold robotten inden for kablet, uanset hvad den er i gang med.
 * @return false hvis vagten styrer motorerne, og tilstanden ikke må håndteres
 */
bool runPerimeterGuard() {
    static bool wasActive = false;

    bool active = stateManager.isActive() && perimeterReceiver.isGuardEnabled();
    if (!active) {
        wasActive = false;
        return true;
    }
    if (!wasActive) {
        perimeterGuard.reset();
        perimeterHit = false;
        wasActive = true;
    }

    PerimeterState perimeter = perimeterReceiver.getState();
    RobotState state = stateManager.getState();
    if (state == STATE_MOWING) {
        perimeterHit = false; // Hører til en vending der er færdig
    }

    // Når kablet følges, krydses det hele tiden med vilje
    if (state == STATE_RETURNING && perimeter == PERIMETER_OUTSIDE) {
        perimeter = PERIMETER_INSIDE;
    }

    obstacleAvoid.update(&sensors);
    switch (perimeterGuard.update(perimeter, obstacleAvoid.isCriticalObstacle())) {
        case GUARD_PASS:
            return true;

        case GUARD_HOLD:
            cuttingMech.stop();
            return false;

        case GUARD_RECOVERED:
            if (state == STATE_MOWING) {
                handlePerimeterBoundary();
            } else {
                perimeterHit = true;
            }
            return false;

        case GUARD_FAILED:
            cuttingMech.stop();
            // Er robotten lige blevet stoppet af brugeren, er det ikke en fejl
            if (stateManager.isActive()) {
                stateManager.handleError(perimeterGuard.getFailure());
            }
            return false;
    }
    return true;
}

// Er kablet ramt siden sidst? Så kan der ikke køres længere i den retning.
bool takePerimeterHit() {
    bool hit = perimeterHit;
    perimeterHit = false;
    return hit;
}

// Kablet er nået under klipning, og robotten er kørt ind igen: skift række
void handlePerimeterBoundary() {
    pathPlanner.perimeterReached();
    if (stateManager.transition(STATE_MOWING, STATE_TURNING)) {
        pathPlanner.startTurn();
    }
    pathPlanner.clearPerimeterTrigger();
}

// ============================================================================
// RETURNING TO BASE - Følger perimeter wire hjem
// ============================================================================

void handleReturningState() {
    if (stateJustEntered) {
        Logger::info("Starting return to base sequence");
        cuttingMech.stop();
        movement.stop();
        perimeterFollower.reset();
    }

    if (!perimeterReceiver.hasSignal()) {
        // Er kabelvagten slået fra, er der ikke andre til at stoppe robotten
        stateManager.handleError("Intet signal fra kablet");
        return;
    }

    // Kablet kan ikke følges gennem en forhindring
    obstacleAvoid.update(&sensors);
    if (obstacleAvoid.hasObstacle()) {
        motors.stop();
        return;
    }

    if (!perimeterFollower.update(perimeterReceiver.isOutside())) {
        stateManager.handleError("Kan ikke finde kablet");
    }

    // TODO: Tjek om vi er nået frem til ladestationen
    // Dette kræver en sensor eller et stærkere signal ved stationen
    // For nu kører vi bare indtil brugeren stopper
}
#endif

// ============================================================================
// END OF FILE
// ============================================================================
