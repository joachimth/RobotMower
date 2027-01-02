#include "WebAPI.h"
#include "../system/StateManager.h"
#include "../hardware/Battery.h"
#include "../hardware/Sensors.h"
#include "../hardware/IMU.h"
#include "../hardware/Motors.h"
#include "../hardware/CuttingMechanism.h"
#include "../hardware/SafetySensors.h"
#include "../hardware/MotorBattery.h"
#include "../hardware/WheelSensors.h"
#include "../navigation/MowingNavigator.h"
#include "../system/Settings.h"
#include "../system/MowingJournal.h"
#include <sys/time.h>
#if ENABLE_PERIMETER
#include "../hardware/PerimeterReceiver.h"
#include "../system/PerimeterClient.h"
#endif

// External kalibrerings funktioner fra main.cpp
extern bool requestGyroCalibration();
extern bool requestMagCalibration();
extern void requestErrorReset();

// Kniven
extern const char* requestCuttingStart();
extern bool requestCuttingLock(bool locked);

// Manuel kørsel - udføres af loop() i main.cpp. Returnerer false i fejltilstand.
extern bool requestManualDrive(int speed);
extern bool requestManualSpeeds(int leftSpeed, int rightSpeed);

// Versionen sættes af GitHub Actions, så den svarer til filnavnet i udgivelsen
#ifndef BUILD_VERSION
#define BUILD_VERSION lokal
#endif
#define VERSION_TEXT(x) #x
#define VERSION_STRING(x) VERSION_TEXT(x)

// Klipningens status
extern const char* requestMowingStart(const String& mode, bool blade);
extern int getStartCountdown();
extern const char* volatile mowingNote;

static void sendErrorState(AsyncWebServerRequest *request) {
    request->send(409, "application/json", "{\"error\":\"Robot in ERROR state - reset the error first\"}");
}

WebAPI::WebAPI() {
    webServerPtr = nullptr;
    stateManagerPtr = nullptr;
    batteryPtr = nullptr;
    sensorsPtr = nullptr;
    imuPtr = nullptr;
    motorsPtr = nullptr;
    cuttingMechPtr = nullptr;
    #if ENABLE_PERIMETER
    perimeterReceiverPtr = nullptr;
    perimeterClientPtr = nullptr;
    #endif
    initialized = false;
}

bool WebAPI::begin(MowerWebServer* webServer) {
    if (webServer == nullptr) {
        Logger::error("WebAPI: Invalid MowerWebServer pointer");
        return false;
    }

    webServerPtr = webServer;
    initialized = true;

    Logger::info("WebAPI initialized");

    return true;
}

void WebAPI::setHardwareReferences(StateManager* state, Battery* batt,
                                   Sensors* sens, IMU* imuSensor, Motors* mot,
                                   CuttingMechanism* cut) {
    stateManagerPtr = state;
    batteryPtr = batt;
    sensorsPtr = sens;
    imuPtr = imuSensor;
    motorsPtr = mot;
    cuttingMechPtr = cut;

    Logger::info("WebAPI hardware references set");
}

void WebAPI::setupRoutes() {
    if (!initialized || webServerPtr == nullptr) {
        return;
    }

    AsyncWebServer* server = webServerPtr->getServer();
    if (server == nullptr) {
        return;
    }

    // GET /api/status
    server->on("/api/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
        handleGetStatus(request);
    });

    // POST /api/start
    server->on("/api/start", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleStart(request);
    });

    // GET /api/history (tidligere klipninger og knivens timer)
    server->on("/api/history", HTTP_GET, [](AsyncWebServerRequest *request) {
        request->send(200, "application/json", journal.historyJSON());
    });

    // POST /api/blade/replaced
    server->on("/api/blade/replaced", HTTP_POST, [](AsyncWebServerRequest *request) {
        Logger::info("API: Blade replaced");
        journal.bladeReplaced();
        request->send(200, "application/json", "{\"status\":\"reset\"}");
    });

    // POST /api/time (epoch = sekunder siden 1970). Telefonen stiller uret,
    // så historikken har datoer uden at robotten skal på internettet.
    server->on("/api/time", HTTP_POST, [](AsyncWebServerRequest *request) {
        long epoch = request->hasParam("epoch", true) ? request->getParam("epoch", true)->value().toInt() : 0;
        if (epoch < 1700000000L) {
            request->send(400, "application/json", "{\"error\":\"Invalid time\"}");
            return;
        }
        timeval now = {};
        now.tv_sec = epoch;
        settimeofday(&now, nullptr);
        request->send(200, "application/json", "{\"status\":\"set\"}");
    });

    // POST /api/stop
    server->on("/api/stop", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleStop(request);
    });

    // POST /api/pause
    server->on("/api/pause", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handlePause(request);
    });

    // POST /api/calibrate/mag (magnetometer kalibrering)
    server->on("/api/calibrate/mag", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleCalibrateMag(request);
    });

    // GET /api/logs
    server->on("/api/logs", HTTP_GET, [this](AsyncWebServerRequest *request) {
        handleGetLogs(request);
    });

    // GET /api/settings
    server->on("/api/settings", HTTP_GET, [this](AsyncWebServerRequest *request) {
        handleGetSettings(request);
    });

    // POST /api/settings
    server->on("/api/settings", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleUpdateSettings(request);
    }, nullptr, [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
        // Saml body. Serveren frigiver selv _tempObject.
        if (total > 1024) {
            return;
        }
        if (index == 0 && request->_tempObject == nullptr) {
            request->_tempObject = calloc(total + 1, 1);
        }
        if (request->_tempObject != nullptr) {
            memcpy((char*)request->_tempObject + index, data, len);
        }
    });

    // GET /api/map (kort over klippet område)
    server->on("/api/map", HTTP_GET, [this](AsyncWebServerRequest *request) {
        request->send(200, "application/json",
                      mapPtr->toJSON(plannerPtr->getMapForward(), plannerPtr->getMapRight()));
    });

    // POST /api/calibrate/speed/start (nulstil den målte strækning)
    server->on("/api/calibrate/speed/start", HTTP_POST, [this](AsyncWebServerRequest *request) {
        odometryPtr->resetTrip();
        request->send(200, "application/json", "{\"status\":\"measuring\"}");
    });

    // POST /api/calibrate/speed/finish (measured = cm målt med målebånd)
    server->on("/api/calibrate/speed/finish", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleCalibrateSpeed(request);
    });

    // POST /api/calibrate (gyro kalibrering)
    // Skal stå efter /api/calibrate/..., fordi serveren også matcher på starten af adressen
    server->on("/api/calibrate", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleCalibrate(request);
    });

    // POST /api/reset-error
    server->on("/api/reset-error", HTTP_POST, [](AsyncWebServerRequest *request) {
        Logger::info("API: Error reset requested");
        requestErrorReset();
        request->send(200, "application/json", "{\"status\":\"reset\"}");
    });

    // Manuel kontrol endpoints
    // POST /api/manual/forward
    server->on("/api/manual/forward", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleManualForward(request);
    });

    // POST /api/manual/backward
    server->on("/api/manual/backward", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleManualBackward(request);
    });

    // POST /api/manual/left
    server->on("/api/manual/left", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleManualLeft(request);
    });

    // POST /api/manual/right
    server->on("/api/manual/right", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleManualRight(request);
    });

    // POST /api/manual/stop
    server->on("/api/manual/stop", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleManualStop(request);
    });

    // POST /api/manual/speed
    server->on("/api/manual/speed", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleManualSetSpeed(request);
    });

    // POST /api/cutting/start
    server->on("/api/cutting/start", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleCuttingStart(request);
    });

    // POST /api/cutting/unlock
    server->on("/api/cutting/unlock", HTTP_POST, [this](AsyncWebServerRequest *request) {
        if (!requestCuttingLock(false)) {
            const char* problem = safetyPtr != nullptr ? safetyPtr->getProblem() : nullptr;
            if (problem != nullptr) {
                request->send(409, "application/json", "{\"error\":\"" + String(problem) + "\"}");
                return;
            }
            sendErrorState(request);
            return;
        }
        request->send(200, "application/json", "{\"status\":\"unlocked\"}");
    });

    // POST /api/cutting/lock
    server->on("/api/cutting/lock", HTTP_POST, [](AsyncWebServerRequest *request) {
        requestCuttingLock(true);
        request->send(200, "application/json", "{\"status\":\"locked\"}");
    });

    // POST /api/cutting/stop
    server->on("/api/cutting/stop", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleCuttingStop(request);
    });

    // GET /api/current
    server->on("/api/current", HTTP_GET, [this](AsyncWebServerRequest *request) {
        handleGetCurrent(request);
    });

    #if ENABLE_PERIMETER
    // Perimeter endpoints
    server->on("/api/perimeter/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
        handlePerimeterStatus(request);
    });

    server->on("/api/perimeter/start", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handlePerimeterStart(request);
    });

    server->on("/api/perimeter/stop", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handlePerimeterStop(request);
    });

    server->on("/api/perimeter/calibrate", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handlePerimeterCalibrate(request);
    });

    server->on("/api/perimeter/enable", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handlePerimeterGuard(request, true);
    });

    server->on("/api/perimeter/disable", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handlePerimeterGuard(request, false);
    });

    server->on("/api/return-to-base", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleReturnToBase(request);
    });
    #endif

    Logger::info("API routes configured (including manual control)");
}

void WebAPI::handleGetStatus(AsyncWebServerRequest *request) {
    String json = createStatusJSON();
    request->send(200, "application/json", json);
}

void WebAPI::handleStart(AsyncWebServerRequest *request) {
    String mode = request->hasParam("mode", true) ? request->getParam("mode", true)->value() : String("");
    bool blade = request->hasParam("blade", true) && request->getParam("blade", true)->value() == "1";

    const char* error = requestMowingStart(mode, blade);
    if (error != nullptr) {
        request->send(409, "application/json", "{\"error\":\"" + String(error) + "\"}");
        return;
    }
    request->send(200, "application/json", "{\"status\":\"started\"}");
    Logger::info("API: Start mowing requested");
}

void WebAPI::handleStop(AsyncWebServerRequest *request) {
    if (stateManagerPtr != nullptr) {
        stateManagerPtr->stopMowing();
        requestCuttingLock(true);
        request->send(200, "application/json", "{\"status\":\"stopped\"}");
        Logger::info("API: Stop mowing requested");
    } else {
        request->send(500, "application/json", "{\"error\":\"System not ready\"}");
    }
}

void WebAPI::handlePause(AsyncWebServerRequest *request) {
    if (stateManagerPtr != nullptr) {
        stateManagerPtr->pauseMowing();
        request->send(200, "application/json", "{\"status\":\"paused\"}");
        Logger::info("API: Pause mowing requested");
    } else {
        request->send(500, "application/json", "{\"error\":\"System not ready\"}");
    }
}

void WebAPI::handleCalibrate(AsyncWebServerRequest *request) {
    Logger::info("API: Gyro calibration requested");
    if (!requestGyroCalibration()) {
        sendErrorState(request);
        return;
    }
    request->send(200, "application/json", "{\"status\":\"calibrating\",\"type\":\"gyro\"}");
}

void WebAPI::handleCalibrateMag(AsyncWebServerRequest *request) {
    if (imuPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"IMU not available\"}");
        return;
    }

    if (!imuPtr->hasMagnetometer()) {
        Logger::error("API: Magnetometer calibration requested but no magnetometer available");
        request->send(400, "application/json", "{\"error\":\"No magnetometer detected\"}");
        return;
    }

    Logger::info("API: Magnetometer calibration requested");
    if (!requestMagCalibration()) {
        sendErrorState(request);
        return;
    }
    request->send(200, "application/json",
        "{\"status\":\"calibrating\",\"type\":\"magnetometer\",\"duration\":30,\"instructions\":\"Rotate robot slowly in all directions\"}");
}

void WebAPI::handleGetLogs(AsyncWebServerRequest *request) {
    int count = 50; // Default

    if (request->hasParam("count")) {
        count = request->getParam("count")->value().toInt();
    }

    String json = createLogsJSON(count);
    request->send(200, "application/json", json);
}

void WebAPI::handleGetSettings(AsyncWebServerRequest *request) {
    String json = createSettingsJSON();
    request->send(200, "application/json", json);
}

void WebAPI::handleUpdateSettings(AsyncWebServerRequest *request) {
    JsonDocument doc;
    const char* body = (const char*)request->_tempObject;
    if (body == nullptr || deserializeJson(doc, body) || !doc.is<JsonObject>()) {
        request->send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
        return;
    }

    // Felter der ikke er med beholder deres værdi
    Settings next = settings;
    next.obstacleThreshold = doc["obstacleThreshold"] | (int)settings.obstacleThreshold;
    next.cruiseSpeed = doc["motorCruiseSpeed"] | (int)settings.cruiseSpeed;
    next.rowWidth = doc["rowWidth"] | (int)settings.rowWidth;
    next.fieldLength = doc["fieldLength"] | (int)settings.fieldLength;
    next.fieldWidth = doc["fieldWidth"] | (int)settings.fieldWidth;
    next.fieldLeft = doc["fieldLeft"] | (bool)settings.fieldLeft;
    next.crossPass = doc["crossPass"] | (bool)settings.crossPass;
    next.maxMinutes = doc["maxMinutes"] | (int)settings.maxMinutes;
    next.stopButton = doc["stopButton"] | (bool)settings.stopButton;
    next.liftSensor = doc["liftSensor"] | (bool)settings.liftSensor;
    next.bumper = doc["bumper"] | (bool)settings.bumper;
    next.motorBattery = doc["motorBattery"] | (bool)settings.motorBattery;
    next.wheelSensors = doc["wheelSensors"] | (bool)settings.wheelSensors;
    next.save(); // Begrænser også værdierne
    settings = next;

    Logger::info("API: Settings updated");
    request->send(200, "application/json", createSettingsJSON()); // De faktiske værdier
}

String WebAPI::createStatusJSON() {
    // Opret JSON status objekt - øget størrelse for strømdata
    JsonDocument doc;

    // State
    if (stateManagerPtr != nullptr) {
        doc["state"] = stateManagerPtr->getStateName();
        doc["error"] = stateManagerPtr->hasError() ? stateManagerPtr->getErrorMessage() : String("");
        doc["timeInState"] = stateManagerPtr->getTimeInState();
    } else {
        doc["state"] = "UNKNOWN";
    }

    // Battery
    if (batteryPtr != nullptr) {
        JsonObject battery = doc["battery"].to<JsonObject>();
        battery["available"] = batteryPtr->isAvailable();
        battery["voltage"] = batteryPtr->getVoltage();
        battery["percentage"] = batteryPtr->getPercentage();
        battery["isLow"] = batteryPtr->isLow();
        battery["isCritical"] = batteryPtr->isCritical();
    }

    // IMU
    if (imuPtr != nullptr) {
        JsonObject imu = doc["imu"].to<JsonObject>();
        imu["heading"] = imuPtr->getHeading();
        imu["pitch"] = imuPtr->getPitch();
        imu["roll"] = imuPtr->getRoll();
        imu["hasMagnetometer"] = imuPtr->hasMagnetometer();
        imu["magCalibrated"] = imuPtr->isMagCalibrated();
        imu["gyroCalibrated"] = imuPtr->isCalibrated();

        // Legacy felter for bagudkompatibilitet
        doc["heading"] = imuPtr->getHeading();
        doc["pitch"] = imuPtr->getPitch();
        doc["roll"] = imuPtr->getRoll();
    }

    // Sensors
    if (sensorsPtr != nullptr) {
        JsonObject sensors = doc["sensors"].to<JsonObject>();
        sensors["left"] = sensorsPtr->getLeftDistance();
        sensors["middle"] = sensorsPtr->getMiddleDistance();
        sensors["right"] = sensorsPtr->getRightDistance();
    }

    // Motors
    if (motorsPtr != nullptr) {
        JsonObject motors = doc["motors"].to<JsonObject>();
        motors["left"] = motorsPtr->getLeftSpeed();
        motors["right"] = motorsPtr->getRightSpeed();
        motors["isMoving"] = motorsPtr->isMoving();

        // Strømdata
        JsonObject current = motors["current"].to<JsonObject>();
        current["left"] = motorsPtr->getLeftCurrent();
        current["right"] = motorsPtr->getRightCurrent();
        current["total"] = motorsPtr->getTotalCurrent();
        current["warning"] = motorsPtr->isCurrentWarning();
    }

    // Cutting mechanism
    if (cuttingMechPtr != nullptr) {
        JsonObject cutting = doc["cutting"].to<JsonObject>();
        cutting["running"] = cuttingMechPtr->isRunning();
        cutting["safetyLocked"] = cuttingMechPtr->isSafetyLocked();
    }

    // Stopknap, løftekontakt og kofanger
    if (safetyPtr != nullptr) {
        const char* problem = safetyPtr->getProblem();
        JsonObject safety = doc["safety"].to<JsonObject>();
        safety["enabled"] = safetyPtr->isEnabled();
        safety["ok"] = safetyPtr->isEnabled() && problem == nullptr;
        safety["problem"] = problem != nullptr ? problem : "";
        safety["stop"] = SafetySensors::stateName(safetyPtr->getStop());
        safety["lift"] = SafetySensors::stateName(safetyPtr->getLift());
        safety["bumperLeft"] = SafetySensors::stateName(safetyPtr->getBumperLeft());
        safety["bumperRight"] = SafetySensors::stateName(safetyPtr->getBumperRight());
    }

    // Motorbatteri og knivens strøm
    if (motorBatteryPtr != nullptr) {
        const char* problem = motorBatteryPtr->getProblem();
        JsonObject motorBattery = doc["motorBattery"].to<JsonObject>();
        motorBattery["enabled"] = (bool)settings.motorBattery;
        motorBattery["voltage"] = motorBatteryPtr->getVoltage();
        motorBattery["percentage"] = motorBatteryPtr->getPercentage();
        motorBattery["isLow"] = motorBatteryPtr->isLow();
        motorBattery["bladeCurrent"] = motorBatteryPtr->getBladeCurrent();
        motorBattery["problem"] = problem != nullptr ? problem : "";
    }

    // Hjulsensorer
    const char* wheelProblem = wheelSensors.getProblem();
    JsonObject wheels = doc["wheels"].to<JsonObject>();
    wheels["enabled"] = (bool)settings.wheelSensors;
    wheels["restartNeeded"] = (bool)settings.wheelSensors != wheelSensors.isActive();
    wheels["calibrated"] = settings.cmPerPulse > 0;
    wheels["inUse"] = wheelSensors.isInUse();
    wheels["problem"] = wheelProblem != nullptr ? wheelProblem : "";

    // Klipning
    if (navigatorPtr != nullptr) {
        JsonObject mowing = doc["mowing"].to<JsonObject>();
        mowing["active"] = plannerPtr->isActive();
        mowing["paused"] = stateManagerPtr->isPaused() && plannerPtr->isActive();
        mowing["startsIn"] = getStartCountdown();
        mowing["percent"] = plannerPtr->getPercent();
        mowing["row"] = plannerPtr->getCurrentRow() + 1;
        mowing["rows"] = plannerPtr->getTotalRows();
        mowing["pass"] = plannerPtr->getPass();
        mowing["passes"] = plannerPtr->getTotalPasses();
        mowing["areaM2"] = mapPtr->getCutArea();
        mowing["seconds"] = navigatorPtr->getTotalTime() / 1000;
        mowing["note"] = (const char*)mowingNote;

        // En klipning der ikke blev færdig, og som kan fortsættes
        if (journal.hasJob() && !stateManagerPtr->isActive()) {
            MowingJournal::JobInfo info = journal.getJobInfo();
            JsonObject job = mowing["job"].to<JsonObject>();
            job["canContinueHere"] = journal.canContinueHere();
            job["row"] = info.row;
            job["rows"] = info.totalRows;
            job["pass"] = info.pass;
            job["passes"] = info.totalPasses;
            job["percent"] = info.percent;
            job["seconds"] = info.seconds;
            job["reason"] = String(info.reason);
            job["placeForward"] = lroundf(info.place.forward);
            job["placeRight"] = lroundf(info.place.right);
            job["placeHeading"] = lroundf(info.place.heading);
        }
        doc["tripCm"] = odometryPtr->getTrip();
        wheels["leftPulses"] = odometryPtr->getLeftPulses();
        wheels["rightPulses"] = odometryPtr->getRightPulses();
    }

    // Perimeter
    #if ENABLE_PERIMETER
    if (perimeterReceiverPtr != nullptr) {
        JsonObject perimeter = doc["perimeter"].to<JsonObject>();
        perimeter["state"] = perimeterReceiverPtr->getStateString();
        perimeter["hasSignal"] = perimeterReceiverPtr->hasSignal();
        perimeter["isInside"] = perimeterReceiverPtr->isInside();
        perimeter["signalStrength"] = perimeterReceiverPtr->getSignalStrength();
        perimeter["calibrated"] = perimeterReceiverPtr->isCalibrated();
        perimeter["calibration"] = perimeterReceiverPtr->getCalibrationString();
        perimeter["guardEnabled"] = perimeterReceiverPtr->isGuardEnabled();
        perimeter["distanceToCable"] = perimeterReceiverPtr->getDistanceToCable();

        if (perimeterClientPtr != nullptr) {
            perimeter["senderConnected"] = perimeterClientPtr->isConnected();
            perimeter["senderRunning"] = perimeterClientPtr->isSenderRunning();
            perimeter["senderState"] = perimeterClientPtr->getSenderState();
        }
    }
    #endif

    // System info
    doc["version"] = VERSION_STRING(BUILD_VERSION);
    doc["uptime"] = millis();
    doc["freeHeap"] = ESP.getFreeHeap();

    String output;
    serializeJson(doc, output);
    return output;
}

String WebAPI::createLogsJSON(int count) {
    // Hent logs fra Logger
    return Logger::getRecentLogs(count);
}

String WebAPI::createSettingsJSON() {
    JsonDocument doc;

    doc["obstacleThreshold"] = (int)settings.obstacleThreshold;
    doc["motorCruiseSpeed"] = (int)settings.cruiseSpeed;
    doc["rowWidth"] = (int)settings.rowWidth;
    doc["turnAngle"] = TURN_ANGLE;
    doc["fieldLength"] = (int)settings.fieldLength;
    doc["fieldWidth"] = (int)settings.fieldWidth;
    doc["fieldLeft"] = (bool)settings.fieldLeft;
    doc["crossPass"] = (bool)settings.crossPass;
    doc["maxMinutes"] = (int)settings.maxMinutes;
    doc["cruiseCmPerSec"] = (float)settings.cruiseCmPerSec;
    doc["stopButton"] = (bool)settings.stopButton;
    doc["liftSensor"] = (bool)settings.liftSensor;
    doc["bumper"] = (bool)settings.bumper;
    doc["motorBattery"] = (bool)settings.motorBattery;
    doc["wheelSensors"] = (bool)settings.wheelSensors;
    doc["cmPerPulse"] = (float)settings.cmPerPulse;

    String output;
    serializeJson(doc, output);
    return output;
}

void WebAPI::setMowingReferences(MowingNavigator* navigator, PathPlanner* planner,
                                 CoverageMap* map, Odometry* odometry) {
    navigatorPtr = navigator;
    plannerPtr = planner;
    mapPtr = map;
    odometryPtr = odometry;
}

void WebAPI::handleCalibrateSpeed(AsyncWebServerRequest *request) {
    float measured = request->hasParam("measured", true)
        ? request->getParam("measured", true)->value().toFloat() : 0;
    float trip = fabsf(odometryPtr->getEstimatedTrip());

    if (motorsPtr->isMoving() || stateManagerPtr->isActive()) {
        request->send(409, "application/json", "{\"error\":\"Stop robotten først\"}");
        return;
    }
    if (trip < 50 || measured < 50) {
        request->send(400, "application/json", "{\"error\":\"Kør og mål mindst 50 cm\"}");
        return;
    }
    float speed = settings.cruiseCmPerSec * measured / trip;
    if (speed < 5 || speed > 100) {
        request->send(400, "application/json", "{\"error\":\"Målingen passer ikke med kørslen - prøv igen\"}");
        return;
    }

    // Samme tur måler hjulsensorerne op
    float cmPerPulse = settings.cmPerPulse;
    if (wheelSensors.isActive()) {
        float left = abs(odometryPtr->getLeftPulses());
        float right = abs(odometryPtr->getRightPulses());
        if (min(left, right) < 0.7f * max(left, right) || left + right < 2) {
            request->send(400, "application/json", "{\"error\":\"Hjulsensorerne tæller forskelligt - tjek ledninger og magneter\"}");
            return;
        }
        cmPerPulse = measured * 2 / (left + right);
        if (cmPerPulse > WHEEL_MAX_CM_PER_PULSE) {
            request->send(400, "application/json", "{\"error\":\"For få pulser fra hjulsensorerne - sæt flere magneter på\"}");
            return;
        }
    }

    settings.cruiseCmPerSec = speed;
    settings.cmPerPulse = cmPerPulse;
    settings.save();
    odometryPtr->resetTrip();
    Logger::info("Speed calibrated: " + String(speed, 1) + " cm/s");
    request->send(200, "application/json", createSettingsJSON());
}

// ============================================================================
// Manuel kontrol handlers
// ============================================================================

void WebAPI::handleManualForward(AsyncWebServerRequest *request) {
    if (motorsPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Motors not initialized\"}");
        return;
    }

    int speed = MOTOR_CRUISE_SPEED;
    if (request->hasParam("speed", true)) {
        speed = request->getParam("speed", true)->value().toInt();
    }

    if (!requestManualDrive(abs(speed))) {
        sendErrorState(request);
        return;
    }
    request->send(200, "application/json", "{\"status\":\"forward\",\"speed\":" + String(speed) + "}");
}

void WebAPI::handleManualBackward(AsyncWebServerRequest *request) {
    if (motorsPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Motors not initialized\"}");
        return;
    }

    int speed = MOTOR_CRUISE_SPEED;
    if (request->hasParam("speed", true)) {
        speed = request->getParam("speed", true)->value().toInt();
    }

    if (!requestManualDrive(-abs(speed))) {
        sendErrorState(request);
        return;
    }
    request->send(200, "application/json", "{\"status\":\"backward\",\"speed\":" + String(speed) + "}");
}

void WebAPI::handleManualLeft(AsyncWebServerRequest *request) {
    if (motorsPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Motors not initialized\"}");
        return;
    }

    int speed = MOTOR_TURN_SPEED;
    if (request->hasParam("speed", true)) {
        speed = request->getParam("speed", true)->value().toInt();
    }

    if (!requestManualSpeeds(-abs(speed) / 2, abs(speed))) {
        sendErrorState(request);
        return;
    }
    request->send(200, "application/json", "{\"status\":\"left\",\"speed\":" + String(speed) + "}");
}

void WebAPI::handleManualRight(AsyncWebServerRequest *request) {
    if (motorsPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Motors not initialized\"}");
        return;
    }

    int speed = MOTOR_TURN_SPEED;
    if (request->hasParam("speed", true)) {
        speed = request->getParam("speed", true)->value().toInt();
    }

    if (!requestManualSpeeds(abs(speed), -abs(speed) / 2)) {
        sendErrorState(request);
        return;
    }
    request->send(200, "application/json", "{\"status\":\"right\",\"speed\":" + String(speed) + "}");
}

void WebAPI::handleManualStop(AsyncWebServerRequest *request) {
    if (motorsPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Motors not initialized\"}");
        return;
    }

    // Bliv i manuel tilstand - "Stop" i hovedkontrollen går tilbage til IDLE.
    // Stop også direkte her, så der ikke ventes på loop().
    requestManualDrive(0);
    motorsPtr->stop();

    request->send(200, "application/json", "{\"status\":\"stopped\"}");
    Logger::info("API: Manual stop");
}

void WebAPI::handleManualSetSpeed(AsyncWebServerRequest *request) {
    if (motorsPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Motors not initialized\"}");
        return;
    }

    if (!request->hasParam("left", true) || !request->hasParam("right", true)) {
        request->send(400, "application/json", "{\"error\":\"Missing left or right speed parameter\"}");
        return;
    }

    int leftSpeed = request->getParam("left", true)->value().toInt();
    int rightSpeed = request->getParam("right", true)->value().toInt();

    if (!requestManualSpeeds(leftSpeed, rightSpeed)) {
        sendErrorState(request);
        return;
    }
    request->send(200, "application/json",
                 "{\"status\":\"speed_set\",\"left\":" + String(leftSpeed) +
                 ",\"right\":" + String(rightSpeed) + "}");
}

void WebAPI::handleCuttingStart(AsyncWebServerRequest *request) {
    if (cuttingMechPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Cutting mechanism not initialized\"}");
        return;
    }

    bool wasRunning = cuttingMechPtr->isRunning();
    const char* error = requestCuttingStart();
    if (error != nullptr) {
        request->send(409, "application/json", "{\"error\":\"" + String(error) + "\"}");
        return;
    }
    request->send(200, "application/json", "{\"status\":\"cutting_started\"}");
    if (!wasRunning) {
        Logger::info("API: Cutting mechanism started");
    }
}

void WebAPI::handleCuttingStop(AsyncWebServerRequest *request) {
    if (cuttingMechPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Cutting mechanism not initialized\"}");
        return;
    }

    // Lås også, ellers starter kniven igen med det samme under klipning
    requestCuttingLock(true);
    request->send(200, "application/json", "{\"status\":\"cutting_stopped\"}");
    Logger::info("API: Cutting mechanism stopped");
}

void WebAPI::handleGetCurrent(AsyncWebServerRequest *request) {
    if (motorsPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Motors not initialized\"}");
        return;
    }

    JsonDocument doc;
    doc["leftCurrent"] = motorsPtr->getLeftCurrent();
    doc["rightCurrent"] = motorsPtr->getRightCurrent();
    doc["totalCurrent"] = motorsPtr->getTotalCurrent();
    doc["warning"] = motorsPtr->isCurrentWarning();
    doc["maxCurrent"] = MOTOR_CURRENT_MAX;
    doc["warningThreshold"] = MOTOR_CURRENT_WARNING;

    String output;
    serializeJson(doc, output);
    request->send(200, "application/json", output);
}

// ============================================================================
// Perimeter handlers
// ============================================================================

#if ENABLE_PERIMETER
void WebAPI::setPerimeterReferences(PerimeterReceiver* receiver, PerimeterClient* client) {
    perimeterReceiverPtr = receiver;
    perimeterClientPtr = client;
    Logger::info("WebAPI perimeter references set");
}

void WebAPI::handlePerimeterStatus(AsyncWebServerRequest *request) {
    JsonDocument doc;

    // Receiver status
    if (perimeterReceiverPtr != nullptr) {
        JsonObject receiver = doc["receiver"].to<JsonObject>();
        receiver["state"] = perimeterReceiverPtr->getStateString();
        receiver["hasSignal"] = perimeterReceiverPtr->hasSignal();
        receiver["isInside"] = perimeterReceiverPtr->isInside();
        receiver["isOutside"] = perimeterReceiverPtr->isOutside();
        receiver["signalStrength"] = perimeterReceiverPtr->getSignalStrength();
        receiver["signalMagnitude"] = perimeterReceiverPtr->getSignalMagnitude();
        receiver["calibrated"] = perimeterReceiverPtr->isCalibrated();
        receiver["calibration"] = perimeterReceiverPtr->getCalibrationString();
        receiver["guardEnabled"] = perimeterReceiverPtr->isGuardEnabled();
        receiver["distanceToCable"] = perimeterReceiverPtr->getDistanceToCable();
    }

    // Sender status
    if (perimeterClientPtr != nullptr) {
        JsonObject sender = doc["sender"].to<JsonObject>();
        sender["connected"] = perimeterClientPtr->isConnected();
        sender["running"] = perimeterClientPtr->isSenderRunning();
        sender["state"] = perimeterClientPtr->getSenderState();
        sender["current_mA"] = perimeterClientPtr->getSenderCurrent();
        sender["runtime_ms"] = perimeterClientPtr->getSenderRuntime();
        sender["ip"] = perimeterClientPtr->getSenderIP();
    }

    String output;
    serializeJson(doc, output);
    request->send(200, "application/json", output);
}

void WebAPI::handlePerimeterStart(AsyncWebServerRequest *request) {
    if (perimeterClientPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Perimeter client not initialized\"}");
        return;
    }

    bool success = perimeterClientPtr->startSignal();
    if (success) {
        request->send(200, "application/json", "{\"status\":\"started\",\"message\":\"Perimeter signal started\"}");
        Logger::info("API: Perimeter signal started");
    } else {
        String error = perimeterClientPtr->getLastError();
        request->send(500, "application/json", "{\"error\":\"" + error + "\"}");
        Logger::error("API: Failed to start perimeter signal: " + error);
    }
}

void WebAPI::handlePerimeterStop(AsyncWebServerRequest *request) {
    if (perimeterClientPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Perimeter client not initialized\"}");
        return;
    }

    bool success = perimeterClientPtr->stopSignal();
    if (success) {
        request->send(200, "application/json", "{\"status\":\"stopped\",\"message\":\"Perimeter signal stopped\"}");
        Logger::info("API: Perimeter signal stopped");
    } else {
        String error = perimeterClientPtr->getLastError();
        request->send(500, "application/json", "{\"error\":\"" + error + "\"}");
        Logger::error("API: Failed to stop perimeter signal: " + error);
    }
}

void WebAPI::handlePerimeterCalibrate(AsyncWebServerRequest *request) {
    if (perimeterReceiverPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"Perimeter receiver not initialized\"}");
        return;
    }

    if (stateManagerPtr != nullptr && stateManagerPtr->isActive()) {
        request->send(409, "application/json", "{\"error\":\"Stop the robot first\"}");
        return;
    }

    if (!perimeterReceiverPtr->startCalibration()) {
        request->send(400, "application/json", "{\"error\":\"Perimeter receiver gives no measurements\"}");
        return;
    }

    Logger::info("API: Perimeter calibration started");
    request->send(200, "application/json",
        "{\"status\":\"calibrating\",\"message\":\"Result is in perimeter.calibration in /api/status\"}");
}

void WebAPI::handlePerimeterGuard(AsyncWebServerRequest *request, bool enabled) {
    if (perimeterReceiverPtr == nullptr || !perimeterReceiverPtr->setGuardEnabled(enabled)) {
        request->send(400, "application/json", "{\"error\":\"Calibrate the perimeter wire first\"}");
        return;
    }
    Logger::info(enabled ? "API: Perimeter guard ON" : "API: Perimeter guard OFF - robot ignores the wire!");
    request->send(200, "application/json", enabled ? "{\"guardEnabled\":true}" : "{\"guardEnabled\":false}");
}

void WebAPI::handleReturnToBase(AsyncWebServerRequest *request) {
    if (stateManagerPtr == nullptr) {
        request->send(500, "application/json", "{\"error\":\"State manager not initialized\"}");
        return;
    }

    if (perimeterReceiverPtr == nullptr || !perimeterReceiverPtr->hasSignal()) {
        request->send(400, "application/json",
            "{\"error\":\"No perimeter signal - cannot return to base\"}");
        return;
    }

    stateManagerPtr->returnToBase();
    request->send(200, "application/json",
        "{\"status\":\"returning\",\"message\":\"Robot is returning to base following perimeter wire\"}");
    Logger::info("API: Return to base requested");
}
#endif
