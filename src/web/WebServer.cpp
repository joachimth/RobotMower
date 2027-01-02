#include "WebServer.h"
#include "AccessCode.h"
#include <LittleFS.h>
#include <ArduinoJson.h>

// Stopper motorer og klipper (main.cpp)
extern void prepareForUpdate();

#if ENABLE_OTA
static bool webUpdateSucceeded = false;
#endif

// Telefonen skal hente filerne igen efter en opdatering, ellers passer de ikke
// sammen med firmwaren
static void sendFile(AsyncWebServerRequest *request, const char* path, const char* type) {
    if (!LittleFS.exists(path)) {
        request->send(404, "text/plain", "File not found");
        return;
    }
    AsyncWebServerResponse *response = request->beginResponse(LittleFS, path, type);
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
}

static String cookieOf(AsyncWebServerRequest *request) {
    return request->hasHeader("Cookie") ? request->header("Cookie") : String("");
}

static void sendAccessError(AsyncWebServerRequest *request, const char* error) {
    request->send(401, "application/json", "{\"error\":\"" + String(error) + "\"}");
}

static void sendAccessCookie(AsyncWebServerRequest *request) {
    AsyncWebServerResponse *response = request->beginResponse(200, "application/json", "{\"status\":\"ok\"}");
    response->addHeader("Set-Cookie", accessCode.getCookie());
    request->send(response);
}

MowerWebServer::MowerWebServer() {
    server = nullptr;
    wifiConnected = false;
    apMode = false;
    ipAddress = "";
    lastWiFiCheck = 0;
    initialized = false;
    wifiManager = nullptr;
    updateManager = nullptr;
}

bool MowerWebServer::begin() {
    Logger::info("Starting web server...");

    // Initialize LittleFS for serving static files
    if (!LittleFS.begin(true)) {
        Logger::warning("LittleFS Mount Failed - continuing without static files");
    } else {
        Logger::info("LittleFS mounted successfully");
    }

    // Opret server objekt
    server = new AsyncWebServer(WEB_SERVER_PORT);

    if (server == nullptr) {
        Logger::error("Failed to create web server");
        return false;
    }

    // Forbind til WiFi
    #if ENABLE_WIFI_MANAGER
    // Hvis WiFiManager er sat, brug den (den håndterer forbindelse selv)
    if (wifiManager != nullptr) {
        wifiConnected = wifiManager->isConnected();
        apMode = wifiManager->isAPMode();
        ipAddress = wifiManager->getIPAddress();
        Logger::info("Using WiFiManager - AP Mode: " + String(apMode ? "YES" : "NO"));
    } else {
        Logger::warning("WiFiManager not set - using fallback");
        if (!connectWiFi()) {
            Logger::warning("WiFi connection failed - starting Access Point");
            setupAccessPoint();
        }
    }
    #else
    // Gammel adfærd uden WiFiManager
    if (!connectWiFi()) {
        Logger::warning("WiFi connection failed - starting Access Point");
        setupAccessPoint();
    }
    #endif

    // Opsæt mDNS
    #if ENABLE_MDNS
    setupMDNS();
    #endif

    // Opsæt OTA
    #if ENABLE_OTA
    setupOTA();
    #endif

    // Opsæt routes
    setupRoutes();

    // Start server
    server->begin();

    initialized = true;

    Logger::info("Web server started successfully");
    Logger::info("IP: " + ipAddress);

    return true;
}

void MowerWebServer::update() {
    if (!initialized) {
        return;
    }

    if (restartTime != 0 && (long)(millis() - restartTime) >= 0) {
        prepareForUpdate();
        ESP.restart();
    }

    // Håndter OTA opdateringer
    #if ENABLE_OTA
    handleOTA();
    #endif

    // Tjek WiFi status periodisk
    unsigned long currentTime = millis();
    if (currentTime - lastWiFiCheck > 30000) { // Hver 30 sekund
        lastWiFiCheck = currentTime;

        // WiFiManager genforbinder selv (uden at blokere)
        if (wifiManager == nullptr && !apMode && WiFi.status() != WL_CONNECTED) {
            Logger::warning("WiFi connection lost - reconnecting...");
            wifiConnected = false;
            connectWiFi();
        }
    }
}

void MowerWebServer::scheduleRestart() {
    unsigned long time = millis() + 1000;
    restartTime = (time == 0) ? 1 : time; // 0 betyder ingen genstart
}

void MowerWebServer::setupRoutes() {
    if (server == nullptr) {
        return;
    }

    // Før alle andre: kald der ændrer noget kræver koden, hvis der er valgt en.
    // Uden WiFi skal robotten stadig kunne få et nyt netværk.
    accessCode.begin();
    server->addMiddleware([this](AsyncWebServerRequest *request, ArMiddlewareNext next) {
        bool wifiSetup = wifiManager != nullptr && wifiManager->isAPMode() && request->url() == "/wifi/save";
        if (wifiSetup || accessCode.isAllowed(request->method() != HTTP_GET, request->url(), cookieOf(request))) {
            next();
        } else {
            sendAccessError(request, "Skriv koden først");
        }
    });

    // GET /api/access
    server->on("/api/access", HTTP_GET, [](AsyncWebServerRequest *request) {
        bool open = !accessCode.isSet() || accessCode.isKnown(cookieOf(request));
        request->send(200, "application/json", String("{\"codeSet\":") + (accessCode.isSet() ? "true" : "false") +
                      ",\"allowed\":" + (open ? "true" : "false") + "}");
    });

    // POST /api/login (code)
    server->on("/api/login", HTTP_POST, [](AsyncWebServerRequest *request) {
        const char* error = accessCode.login(request->hasParam("code", true) ? request->getParam("code", true)->value() : String(""));
        if (error != nullptr) {
            Logger::warning("Wrong access code");
            sendAccessError(request, error);
            return;
        }
        sendAccessCookie(request);
    });

    // POST /api/code (code = den nye). Har man ikke den gamle, er kaldet allerede afvist.
    server->on("/api/code", HTTP_POST, [](AsyncWebServerRequest *request) {
        const char* error = accessCode.change(request->hasParam("code", true) ? request->getParam("code", true)->value() : String(""));
        if (error != nullptr) {
            request->send(400, "application/json", "{\"error\":\"" + String(error) + "\"}");
            return;
        }
        Logger::info("Access code changed");
        sendAccessCookie(request);
    });

    // Serve static files from LittleFS
    // Note: Root handler "/" is defined in WiFi Manager section below

    static const char* const FILES[][2] = {
        {"/style.css", "text/css"},
        {"/app.js", "application/javascript"},
        {"/help.js", "application/javascript"},
        {"/safety.js", "application/javascript"},
        {"/icon.png", "image/png"},
    };
    for (auto& file : FILES) {
        const char* path = file[0];
        const char* type = file[1];
        server->on(path, HTTP_GET, [path, type](AsyncWebServerRequest *request) {
            sendFile(request, path, type);
        });
    }

    // OTA update endpoint (Web Upload)
    #if ENABLE_OTA
    server->on("/update", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (!request->authenticate(OTA_USERNAME, OTA_PASSWORD)) {
            return request->requestAuthentication();
        }
        String html = "<!DOCTYPE html><html><head><meta charset='utf-8'><title>OTA Update</title>";
        html += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
        html += "<style>body{font-family:Arial;margin:40px;background:#f0f0f0;}";
        html += ".container{max-width:600px;margin:auto;background:white;padding:30px;border-radius:10px;box-shadow:0 2px 10px rgba(0,0,0,0.1);}";
        html += "h1{color:#333;}input[type=file]{margin:20px 0;}";
        html += "input[type=submit]{background:#4CAF50;color:white;padding:12px 30px;border:none;border-radius:5px;cursor:pointer;font-size:16px;}";
        html += "input[type=submit]:hover{background:#45a049;}</style>";
        html += "</head><body><div class='container'>";
        html += "<h1>🔄 Firmware Update</h1>";
        html += "<p>Upload ny firmware (.bin), eller web interface (filnavn med &quot;littlefs&quot;)</p>";
        html += "<form method='POST' action='/update' enctype='multipart/form-data'>";
        html += "<input type='file' name='update' accept='.bin' required><br>";
        html += "<input type='submit' value='Upload Firmware'>";
        html += "</form></div></body></html>";
        request->send(200, "text/html", html);
    });

    server->on("/update", HTTP_POST, [this](AsyncWebServerRequest *request) {
        if (!request->authenticate(OTA_USERNAME, OTA_PASSWORD)) {
            return request->requestAuthentication();
        }
        bool succeeded = webUpdateSucceeded;
        webUpdateSucceeded = false;

        // "more": der kommer en fil mere, så vent med at genstarte
        bool shouldReboot = succeeded && !request->hasParam("more");
        AsyncWebServerResponse *response = request->beginResponse(succeeded ? 200 : 500, "text/html",
            succeeded ?
            "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Update Success</title></head><body><h1>✅ Update Success!</h1><p>Robotten genstarter...</p></body></html>" :
            "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Update Failed</title></head><body><h1>❌ Update Failed!</h1><p>Prøv igen.</p></body></html>");
        response->addHeader("Connection", "close");
        request->send(response);

        if (shouldReboot) {
            Logger::info("OTA Update successful - rebooting...");
            scheduleRestart();
        }
    }, [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
        if (!request->authenticate(OTA_USERNAME, OTA_PASSWORD)) {
            return;
        }
        if (!index) {
            Logger::info("OTA Update Start: " + filename);
            webUpdateSucceeded = false;
            prepareForUpdate();
            bool isWebFiles = filename.indexOf("littlefs") >= 0;
            if (isWebFiles) {
                LittleFS.end();
            }
            if (!Update.begin(UPDATE_SIZE_UNKNOWN, isWebFiles ? U_SPIFFS : U_FLASH)) {
                Update.printError(Serial);
            }
        }
        if (!Update.hasError()) {
            if (Update.write(data, len) != len) {
                Update.printError(Serial);
            }
        }
        if (final) {
            if (Update.end(true)) {
                webUpdateSucceeded = true;
                if (filename.indexOf("littlefs") >= 0) {
                    LittleFS.begin(); // Siden skal kunne vises, hvis næste fil ikke kommer
                }
                Logger::info("OTA Update Success: " + String(index + len) + " bytes");
            } else {
                Update.printError(Serial);
            }
        }
    });
    #endif

    // WiFi Manager routes
    #if ENABLE_WIFI_MANAGER
    // Captive portal page
    server->on("/", HTTP_GET, [this](AsyncWebServerRequest *request) {
        // Hvis i AP mode, vis captive portal
        if (wifiManager != nullptr && wifiManager->isAPMode()) {
            request->send(200, "text/html", WiFiManager::getCaptivePortalHTML());
        } else {
            // Normal root handling
            if (LittleFS.exists("/index.html")) {
                sendFile(request, "/index.html", "text/html");
            } else {
                String html = "<!DOCTYPE html><html><head><title>Robot Mower</title>";
                html += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
                html += "</head><body>";
                html += "<h1>Robot Mower Control</h1>";
                html += "<p>Welcome! <a href='/api/status'>View Status</a></p>";
                html += "</body></html>";
                request->send(200, "text/html", html);
            }
        }
    });

    // WiFi scan endpoint
    server->on("/wifi/scan", HTTP_GET, [](AsyncWebServerRequest *request) {
        // Scanningen tager sekunder og må ikke blokere web task'en (watchdog).
        // 202 = i gang, spørg igen.
        int n = WiFi.scanComplete();
        if (n < 0) {
            if (n == WIFI_SCAN_FAILED) {
                WiFi.scanNetworks(true);
            }
            request->send(202, "application/json", "[]");
            return;
        }

        JsonDocument doc;
        JsonArray networks = doc.to<JsonArray>();
        for (int i = 0; i < n; i++) {
            JsonObject network = networks.add<JsonObject>();
            network["ssid"] = WiFi.SSID(i);
            network["rssi"] = WiFi.RSSI(i);
            network["encryption"] = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN) ? "Open" : "Secured";
        }
        WiFi.scanDelete();

        String json;
        serializeJson(doc, json);
        request->send(200, "application/json", json);
    });

    // WiFi save credentials
    server->on("/wifi/save", HTTP_POST, [this](AsyncWebServerRequest *request) {
        if (wifiManager == nullptr) {
            request->send(500, "application/json", "{\"error\":\"WiFiManager not available\"}");
            return;
        }

        String ssid = "";
        String password = "";

        if (request->hasParam("ssid", true)) {
            ssid = request->getParam("ssid", true)->value();
        }
        if (request->hasParam("password", true)) {
            password = request->getParam("password", true)->value();
        }

        if (ssid.length() > 0) {
            wifiManager->saveCredentials(ssid, password);
            request->send(200, "application/json", "{\"status\":\"saved\"}");

            // Stop captive portal og reconnect
            Logger::info("Credentials saved, restarting...");
            scheduleRestart();
        } else {
            request->send(400, "application/json", "{\"error\":\"Missing SSID\"}");
        }
    });

    // WiFi reset (force AP mode)
    server->on("/wifi/reset", HTTP_POST, [this](AsyncWebServerRequest *request) {
        if (wifiManager != nullptr) {
            wifiManager->clearCredentials();
            request->send(200, "application/json", "{\"status\":\"cleared\"}");
            scheduleRestart();
        } else {
            request->send(500, "application/json", "{\"error\":\"WiFiManager not available\"}");
        }
    });
    #endif

    // Auto-update routes
    #if ENABLE_AUTO_UPDATE
    // Check for updates
    server->on("/api/update/check", HTTP_GET, [this](AsyncWebServerRequest *request) {
        if (updateManager == nullptr) {
            request->send(500, "application/json", "{\"error\":\"UpdateManager not available\"}");
            return;
        }

        bool updateAvailable = updateManager->checkForUpdate();

        String json = "{";
        json += "\"updateAvailable\":" + String(updateAvailable ? "true" : "false") + ",";
        json += "\"currentVersion\":\"" + updateManager->getCurrentVersion() + "\",";
        json += "\"latestVersion\":\"" + updateManager->getLatestVersion() + "\",";
        json += "\"status\":\"" + String(updateManager->getStatus()) + "\"";
        json += "}";

        request->send(200, "application/json", json);
    });

    // Perform update
    server->on("/api/update/install", HTTP_POST, [this](AsyncWebServerRequest *request) {
        if (updateManager == nullptr) {
            request->send(500, "application/json", "{\"error\":\"UpdateManager not available\"}");
            return;
        }

        request->send(200, "application/json", "{\"status\":\"updating\"}");

        // Start update i baggrunden
        delay(500);
        updateManager->performUpdate();
        // Hvis vi kommer hertil, fejlede update
        // (normalt genstarter ESP efter succesfuld update)
    });

    // Get update status
    server->on("/api/update/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
        if (updateManager == nullptr) {
            request->send(500, "application/json", "{\"error\":\"UpdateManager not available\"}");
            return;
        }

        String json = "{";
        json += "\"status\":" + String(updateManager->getStatus()) + ",";
        json += "\"progress\":" + String(updateManager->getProgress()) + ",";
        json += "\"error\":\"" + updateManager->getError() + "\"";
        json += "}";

        request->send(200, "application/json", json);
    });

    // Get version info
    server->on("/api/update/version", HTTP_GET, [this](AsyncWebServerRequest *request) {
        if (updateManager == nullptr) {
            request->send(500, "application/json", "{\"error\":\"UpdateManager not available\"}");
            return;
        }

        String json = "{";
        json += "\"current\":\"" + updateManager->getCurrentVersion() + "\",";
        json += "\"latest\":\"" + updateManager->getLatestVersion() + "\"";
        json += "}";

        request->send(200, "application/json", json);
    });
    #endif

    // Not found handler
    server->onNotFound([this](AsyncWebServerRequest *request) {
        handleNotFound(request);
    });

    Logger::info("Web routes configured (with WiFiManager and UpdateManager support)");
}

bool MowerWebServer::isClientConnected() {
    return wifiConnected && (WiFi.status() == WL_CONNECTED);
}

AsyncWebServer* MowerWebServer::getServer() {
    return server;
}

bool MowerWebServer::isWiFiConnected() {
    return wifiConnected;
}

String MowerWebServer::getIPAddress() {
    return ipAddress;
}

bool MowerWebServer::connectWiFi() {
    Logger::info("Connecting to WiFi: " + String(WIFI_SSID));

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    unsigned long startAttempt = millis();

    while (WiFi.status() != WL_CONNECTED &&
           millis() - startAttempt < WIFI_TIMEOUT) {
        delay(500);
        Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        wifiConnected = true;
        ipAddress = WiFi.localIP().toString();
        Logger::info("WiFi connected! IP: " + ipAddress);
        return true;
    } else {
        wifiConnected = false;
        Logger::error("WiFi connection failed");
        return false;
    }
}

void MowerWebServer::setupAccessPoint() {
    Logger::info("Setting up Access Point: " + String(AP_SSID));

    WiFi.mode(WIFI_AP);
    bool success = WiFi.softAP(AP_SSID, AP_PASSWORD, AP_CHANNEL, AP_HIDDEN, AP_MAX_CONNECTIONS);

    if (success) {
        apMode = true;
        ipAddress = WiFi.softAPIP().toString();
        Logger::info("AP started! IP: " + ipAddress);
    } else {
        Logger::error("Failed to start Access Point");
    }
}

void MowerWebServer::setupMDNS() {
    if (MDNS.begin(MDNS_HOSTNAME)) {
        MDNS.addService("http", "tcp", WEB_SERVER_PORT);
        Logger::info("mDNS started: " + String(MDNS_HOSTNAME) + ".local");
    } else {
        Logger::error("mDNS failed to start");
    }
}


void MowerWebServer::handleNotFound(AsyncWebServerRequest *request) {
    // Hvis i AP mode (captive portal), omdiriger alle anmodninger til captive portal siden
    // Dette gør at smartphones og computere automatisk åbner captive portal
    if (wifiManager != nullptr && wifiManager->isAPMode()) {
        Logger::info("Captive portal redirect: " + request->url());
        request->send(200, "text/html", WiFiManager::getCaptivePortalHTML());
        return;
    }

    // Normal 404 handling når ikke i AP mode
    String message = "404 Not Found\n\n";
    message += "URI: " + request->url() + "\n";
    message += "Method: " + String((request->method() == HTTP_GET) ? "GET" : "POST") + "\n";

    request->send(404, "text/plain", message);
    Logger::warning("404: " + request->url());
}

void MowerWebServer::setupOTA() {
    // Opsæt ArduinoOTA
    ArduinoOTA.setHostname(MDNS_HOSTNAME);
    ArduinoOTA.setPassword(OTA_PASSWORD);

    ArduinoOTA.onStart([]() {
        prepareForUpdate();
        String type;
        if (ArduinoOTA.getCommand() == U_FLASH) {
            type = "sketch";
        } else { // U_SPIFFS
            type = "filesystem";
        }
        Logger::info("OTA: Start updating " + type);
    });

    ArduinoOTA.onEnd([]() {
        Logger::info("OTA: Update complete");
    });

    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        feedLoopWDT();
        static unsigned int lastPercent = 0;
        unsigned int percent = (progress / (total / 100));
        if (percent != lastPercent && percent % 10 == 0) {
            Logger::info("OTA Progress: " + String(percent) + "%");
            lastPercent = percent;
        }
    });

    ArduinoOTA.onError([](ota_error_t error) {
        String errorMsg = "OTA Error[" + String(error) + "]: ";
        if (error == OTA_AUTH_ERROR) errorMsg += "Auth Failed";
        else if (error == OTA_BEGIN_ERROR) errorMsg += "Begin Failed";
        else if (error == OTA_CONNECT_ERROR) errorMsg += "Connect Failed";
        else if (error == OTA_RECEIVE_ERROR) errorMsg += "Receive Failed";
        else if (error == OTA_END_ERROR) errorMsg += "End Failed";
        Logger::error(errorMsg);
    });

    ArduinoOTA.begin();

    Logger::info("ArduinoOTA initialized");
    Logger::info("OTA Hostname: " + String(MDNS_HOSTNAME));
}

void MowerWebServer::handleOTA() {
    ArduinoOTA.handle();
}

void MowerWebServer::setWiFiManager(WiFiManager* wifiMgr) {
    wifiManager = wifiMgr;
    Logger::info("WiFiManager reference set");
}

void MowerWebServer::setUpdateManager(UpdateManager* updateMgr) {
    updateManager = updateMgr;
    Logger::info("UpdateManager reference set");
}
