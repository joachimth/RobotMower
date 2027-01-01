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
#if ENABLE_PERIMETER
#include "hardware/PerimeterReceiver.h"
#include "system/PerimeterClient.h"
#endif

// Navigation
#include "navigation/PathPlanner.h"
#include "navigation/ObstacleAvoidance.h"
#include "navigation/Movement.h"
#include "navigation/Odometry.h"
#include "navigation/CoverageMap.h"
#include "navigation/MowingNavigator.h"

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
#endif

// Navigation
PathPlanner pathPlanner;
ObstacleAvoidance obstacleAvoid;
Movement movement;
Odometry odometry;
CoverageMap coverageMap;
MowingNavigator navigator;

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
Timer perimeterUpdateTimer(50, true);  // Perimeter opdatering 20Hz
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

// Mønsteret er i gang (sat efter nedtællingen ved start)
volatile bool patternRunning = false;

// Hvorfor klipningen sluttede, vises i web interfacet
const char* volatile mowingNote = "";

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
void checkMowingTime();
void checkSafetyConditions();
bool waitInState(unsigned long durationMs);
bool backUp(int distanceCm);
bool requestManualDrive(int speed);
#if ENABLE_PERIMETER
void updatePerimeter();
void handlePerimeterBoundary();
void handleReturningState();
void handleSearchingSignalState();
void followPerimeterWire();
void searchForPerimeterSignal();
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
        // HTTP kaldet blokerer loop(), så spørg kun når robotten holder stille
        if (!stateManager.isActive() && !motors.isMoving()) {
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
    checkMowingTime();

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

    // Battery
    if (!battery.begin()) {
        Logger::error("Failed to initialize Battery monitor");
        stateManager.handleError("Battery monitor initialization failed");
        return;
    }

    // Perimeter Wire Receiver
    #if ENABLE_PERIMETER
    Logger::info("Initializing perimeter wire receiver...");
    if (!perimeterReceiver.begin()) {
        Logger::warning("Failed to initialize Perimeter Receiver - continuing without");
    }

    Logger::info("Initializing perimeter wire client...");
    if (!perimeterClient.begin()) {
        Logger::warning("Failed to initialize Perimeter Client");
    }
    #endif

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

    navigator.begin(&motors, &imu, &movement, &sensors, &obstacleAvoid, &odometry,
                    &pathPlanner, &coverageMap);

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

    webAPI.setMowingReferences(&navigator, &pathPlanner, &coverageMap, &odometry);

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

        case STATE_SEARCHING_SIGNAL:
            handleSearchingSignalState();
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
        if (stateManager.getState() != startState) {
            movement.stop();
            return false;
        }
        delay(2);
    }

    return stateManager.getState() == startState;
}

/**
 * Bak en cirka-afstand. Returnerer false hvis bevægelsen blev afbrudt.
 */
bool backUp(int distanceCm) {
    const float BACKUP_SPEED_CM_PER_SEC = 15.0; // Anslået ved MOTOR_BACKUP_SPEED

    motors.backward(MOTOR_BACKUP_SPEED);
    bool completed = waitInState((unsigned long)(distanceCm / BACKUP_SPEED_CM_PER_SEC * 1000));
    movement.stop();
    return completed;
}

void handleIdleState() {
    // Lås kniven hver gang robotten stopper
    if (stateJustEntered) {
        cuttingMech.setSafetyLock(true);
        patternRunning = false;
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

// Sekunder til robotten går i gang efter Start, 0 = er i gang (kaldes fra web)
int getStartCountdown() {
    if (stateManager.getState() != STATE_MOWING || patternRunning) {
        return 0;
    }
    unsigned long waited = stateManager.getTimeInState();
    return waited < MOWING_START_DELAY ? (MOWING_START_DELAY - waited) / 1000 + 1 : 0;
}

void handleMowingState() {
    static bool starting = false;
    static bool rowEntered = false; // Huskes mens der ventes på nedtælling og kniv

    if (stateJustEntered) {
        rowEntered = true;
    }

    // Startet af brugeren, og ikke bare tilbage fra vending eller undvigelse
    if (stateJustEntered && (lastHandledState == STATE_IDLE ||
                             lastHandledState == STATE_MANUAL ||
                             lastHandledState == STATE_CALIBRATING)) {
        starting = true;
        patternRunning = false;
        mowingNote = "";
        if (!stateManager.isPaused()) {
            pathPlanner.reset(); // Et stoppet mønster må ikke kunne genoptages
        }
        Logger::info("Starting in " + String(MOWING_START_DELAY / 1000) + " seconds - keep clear!");
    }

    if (starting) {
        movement.stop();
        if (stateManager.getTimeInState() < MOWING_START_DELAY) {
            return;
        }
        starting = false;

        bool resume = stateManager.takeResume() && pathPlanner.isActive();
        if (resume) {
            Logger::info("Resuming mowing pattern");
            navigator.resetSessionTime();
        } else {
            // Rækkerne lægges langs den retning robotten peger nu
            navigator.start();
        }
        patternRunning = true;

        if (cuttingMech.isSafetyLocked()) {
            Logger::warning("Blade is locked - driving without cutting");
        }
        if (resume && pathPlanner.isTurning()) {
            stateManager.transition(STATE_MOWING, STATE_TURNING);
            return;
        }
    }

    // Tjek for perimeter grænse
    #if ENABLE_PERIMETER
    if (perimeterReceiver.hasSignal()) {
        if (perimeterReceiver.isOutside() || perimeterReceiver.getState() == PERIMETER_ON_WIRE) {
            Logger::info("Perimeter boundary detected!");
            handlePerimeterBoundary();
            return;
        }
    }
    #endif

    // Start kniven, og lad den nå op i fart før der køres
    obstacleAvoid.update(&sensors);
    if (!cuttingMech.isSafetyLocked() && !obstacleAvoid.hasObstacle()) {
        if (!cuttingMech.isRunning()) {
            cuttingMech.start();
        }
        if (cuttingMech.getTimeSinceStart() < BLADE_SPINUP_TIME) {
            movement.stop();
            return;
        }
    }

    NavResult result = navigator.driveRow(rowEntered);
    rowEntered = false;

    switch (result) {
        case NAV_TURN:
            if (stateManager.transition(STATE_MOWING, STATE_TURNING)) {
                pathPlanner.startTurn();
            }
            break;
        case NAV_OBSTACLE:
            cuttingMech.stop();
            stateManager.transition(STATE_MOWING, STATE_AVOIDING);
            break;
        case NAV_STUCK:
            stateManager.handleError("Robotten sidder fast");
            break;
        default:
            break;
    }
}

void handleTurningState() {
    if (stateManager.getTimeInState() > TURN_TIMEOUT) {
        stateManager.handleError("Turn timeout - robot stuck?");
        return;
    }

    NavResult result = navigator.turn(stateJustEntered);

    // Kniven kører videre i vendingen, så enderne også bliver klippet. Den
    // stoppes hvis noget er tæt på, eller mens gyroen skal have ro.
    if (obstacleAvoid.hasObstacle() || navigator.isResting()) {
        cuttingMech.stop();
    }

    switch (result) {
        case NAV_ROW:
            stateManager.transition(STATE_TURNING, STATE_MOWING);
            break;
        case NAV_FINISHED:
            Logger::info("Mowing complete! " + String(coverageMap.getCutArea(), 0) + " m2");
            mowingNote = "Feltet er færdigt";
            stateManager.transition(STATE_TURNING, STATE_IDLE);
            break;
        case NAV_STUCK:
            stateManager.handleError("Robotten sidder fast");
            break;
        default:
            break;
    }
}

void handleAvoidingState() {
    // Noget er tæt på: kniven står stille indtil vi er forbi
    cuttingMech.stop();

    switch (navigator.avoid(stateJustEntered)) {
        case NAV_ROW:
            stateManager.transition(STATE_AVOIDING, STATE_MOWING);
            break;
        case NAV_TURN:
            if (stateManager.transition(STATE_AVOIDING, STATE_TURNING)) {
                pathPlanner.startTurn();
            }
            break;
        case NAV_STUCK:
            stateManager.handleError("Robotten sidder fast");
            break;
        default:
            break;
    }
}

// Hold pause når klippetiden er brugt. Batteriet til motorerne måles ikke, og
// et LiPo batteri tager skade af at blive kørt helt fladt.
void checkMowingTime() {
    if (stateManager.isMowing() && patternRunning &&
        navigator.getSessionTime() > settings.maxMinutes * 60000UL) {
        Logger::warning("Maximum mowing time reached - pausing");
        mowingNote = "Maks klippetid nået. Skift eller oplad batteriet, og tryk Start for at fortsætte";
        stateManager.pauseMowing();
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
    navigator.track(stateManager.isMowing() && patternRunning, cuttingMech.isRunning());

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
            Logger::warning("Low battery - returning to base");
            if (state != STATE_SEARCHING_SIGNAL) {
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

    // 2. Kritisk forhindring direkte foran
    obstacleAvoid.update(&sensors);
    // Kun ved fremadkørsel - ellers blokeres den drejning der skal føre os væk
    bool drivingForward = motors.getLeftSpeed() > 0 && motors.getRightSpeed() > 0;
    if (obstacleAvoid.isCriticalObstacle() && drivingForward && stateManager.isActive()) {
        motors.stop();
        Logger::warning("Critical obstacle - stopped");
    }

    // 3. Perimeter grænse
    #if ENABLE_PERIMETER
    if (perimeterReceiver.hasSignal() && stateManager.isActive()) {
        if (perimeterReceiver.isOutside()) {
            motors.stop();
            Logger::warning("Outside perimeter - stopped!");
        }
    }
    #endif
}

// ============================================================================
// PERIMETER FUNCTIONS
// ============================================================================

#if ENABLE_PERIMETER
void updatePerimeter() {
    // Opdater perimeter modtager
    perimeterReceiver.update();

    // Debug log
    #if DEBUG_MODE
    static unsigned long lastDebug = 0;
    if (millis() - lastDebug >= 2000) {
        if (perimeterReceiver.hasSignal()) {
            Serial.printf("[Perimeter] %s | Strength: %d%% | Dir: %s | Dist: %dcm\n",
                         perimeterReceiver.getStateString().c_str(),
                         perimeterReceiver.getSignalStrength(),
                         perimeterReceiver.getDirectionString().c_str(),
                         perimeterReceiver.getDistanceToCable());
        } else {
            Serial.println("[Perimeter] No signal");
        }
        lastDebug = millis();
    }
    #endif
}

void handlePerimeterBoundary() {
    // Stop klippermotor
    cuttingMech.stop();

    // Bak væk fra grænsen
    Logger::info("Backing up from perimeter...");
    if (!backUp(PERIMETER_BACKUP_DISTANCE)) {
        return; // Afbrudt
    }

    // Tjek om vi er i et aktivt klipningsmønster
    if (stateManager.getState() == STATE_MOWING && !pathPlanner.isPatternComplete()) {
        // Mønster er aktivt - brug PathPlanner til intelligent drejning
        pathPlanner.perimeterReached();

        // Hent drejningsretning fra PathPlanner
        Direction turnDir = pathPlanner.getTurnDirection();
        Logger::info("Pattern-aware turn: " + String(turnDir == RIGHT ? "RIGHT" : "LEFT"));

        // Start drejning via state machine
        if (stateManager.transition(STATE_MOWING, STATE_TURNING)) {
            pathPlanner.startTurn();
        }

        // Clear perimeter trigger efter vi har håndteret det
        pathPlanner.clearPerimeterTrigger();
        return;
    }

    // Ikke i mønster - brug standard drejning baseret på kabel-retning
    PerimeterDirection dir = perimeterReceiver.getDirection();
    if (dir == PERIMETER_LEFT) {
        Logger::info("Perimeter on left - turning right");
        movement.turnInPlace(RIGHT, MOTOR_TURN_SPEED);
    } else if (dir == PERIMETER_RIGHT) {
        Logger::info("Perimeter on right - turning left");
        movement.turnInPlace(LEFT, MOTOR_TURN_SPEED);
    } else {
        // Ukendt retning - drej tilfældigt
        Logger::info("Perimeter direction unknown - turning right");
        movement.turnInPlace(RIGHT, MOTOR_TURN_SPEED);
    }

    // Drej i ca. 135 grader
    if (!waitInState(1500)) {
        return; // Afbrudt
    }
    movement.stop();

    // Vent til vi er sikkert inden for perimeteren
    unsigned long startTime = millis();
    while (millis() - startTime < 2000) {
        perimeterReceiver.update();
        if (perimeterReceiver.isInside()) {
            break;
        }
        if (!waitInState(50)) {
            return; // Afbrudt
        }
    }
}

// ============================================================================
// RETURNING TO BASE - Følger perimeter wire hjem
// ============================================================================

void handleReturningState() {
    if (stateJustEntered) {
        Logger::info("Starting return to base sequence");
        cuttingMech.stop();
    }

    // Opdater perimeter ved hver iteration
    perimeterReceiver.update();

    // Tjek om vi har mistet signalet
    if (!perimeterReceiver.hasSignal()) {
        Logger::warning("Lost perimeter signal during return!");
        stateManager.searchForSignal();
        return;
    }

    // Følg perimeter wire
    followPerimeterWire();

    // TODO: Tjek om vi er nået frem til ladestationen
    // Dette kræver en sensor eller et stærkere signal ved stationen
    // For nu kører vi bare indtil brugeren stopper
}

void followPerimeterWire() {
    // Følg kablet ved at holde det på venstre side
    // Kør fremad og juster retning baseret på signalstyrke

    PerimeterState state = perimeterReceiver.getState();
    int signalStrength = perimeterReceiver.getSignalStrength();

    // Målsætning: Hold kablet til venstre, kør langs det
    const int TARGET_STRENGTH = 30;  // Ca. 30cm fra kablet
    const int TOLERANCE = 10;

    if (state == PERIMETER_OUTSIDE) {
        // Vi er udenfor - drej til venstre for at komme ind igen
        movement.turnInPlace(LEFT, MOTOR_SLOW_SPEED);
        waitInState(200);
    } else if (state == PERIMETER_ON_WIRE) {
        // Vi er på kablet - drej lidt til højre
        movement.turnInPlace(RIGHT, MOTOR_SLOW_SPEED);
        waitInState(100);
    } else if (state == PERIMETER_INSIDE) {
        // Vi er inden for - juster baseret på signalstyrke
        if (signalStrength > TARGET_STRENGTH + TOLERANCE) {
            // For tæt på kablet - drej lidt væk (højre)
            motors.setSpeed(MOTOR_SLOW_SPEED, MOTOR_SLOW_SPEED - 30);
        } else if (signalStrength < TARGET_STRENGTH - TOLERANCE) {
            // For langt fra kablet - drej mod det (venstre)
            motors.setSpeed(MOTOR_SLOW_SPEED - 30, MOTOR_SLOW_SPEED);
        } else {
            // God afstand - kør lige frem
            motors.setSpeed(MOTOR_SLOW_SPEED, MOTOR_SLOW_SPEED);
        }
    } else {
        // Intet signal - stop og søg
        motors.stop();
        Logger::warning("No signal in followPerimeterWire");
    }
}

// ============================================================================
// SIGNAL SEARCH - Søger efter mistet perimeter signal
// ============================================================================

void handleSearchingSignalState() {
    if (stateJustEntered) {
        Logger::info("Starting perimeter signal search");
        cuttingMech.stop();
    }

    // Opdater perimeter
    perimeterReceiver.update();

    // Tjek om vi har fundet signalet
    if (perimeterReceiver.hasSignal()) {
        Logger::info("Perimeter signal found!");

        // Gå tilbage til forrige state eller idle
        RobotState prevState = stateManager.getPreviousState();
        if (prevState == STATE_RETURNING) {
            stateManager.transition(STATE_SEARCHING_SIGNAL, STATE_RETURNING);
        } else if (prevState == STATE_MOWING) {
            stateManager.transition(STATE_SEARCHING_SIGNAL, STATE_MOWING);
        } else {
            stateManager.transition(STATE_SEARCHING_SIGNAL, STATE_IDLE);
        }
        return;
    }

    // Udfør søgemønster
    searchForPerimeterSignal();

    // Timeout efter 2 minutter
    if (stateManager.getState() == STATE_SEARCHING_SIGNAL && stateManager.getTimeInState() > 120000) {
        Logger::error("Signal search timeout - could not find perimeter!");
        stateManager.handleError("Perimeter signal lost");
    }
}

void searchForPerimeterSignal() {
    // Spiral søgemønster
    // Kør i stadigt større cirkler indtil signal findes

    static int searchStep = 0;
    static unsigned long stepStartTime = 0;

    if (stateJustEntered) {
        searchStep = 0;
    }

    unsigned long now = millis();

    // Hver søge-iteration
    if (now - stepStartTime > 500) {
        stepStartTime = now;
        searchStep++;

        // Spiral ud: kør lidt fremad, drej lidt
        int forwardTime = 200 + (searchStep * 10);  // Længere og længere strækninger
        int turnTime = 300;

        // Kør fremad
        movement.holdCurrentHeading();
        movement.driveStraight(MOTOR_SLOW_SPEED);
        if (!waitInState(min(forwardTime, 2000))) {
            return; // Afbrudt
        }

        // Drej til højre (med uret spiral)
        movement.turnInPlace(RIGHT, MOTOR_TURN_SPEED);
        if (!waitInState(turnTime)) {
            return; // Afbrudt
        }

        movement.stop();

        // Log progress
        if (searchStep % 10 == 0) {
            Serial.printf("[Search] Step %d - still searching...\n", searchStep);
        }
    }
}
#endif

// ============================================================================
// END OF FILE
// ============================================================================
