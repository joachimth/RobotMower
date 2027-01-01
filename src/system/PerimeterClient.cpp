#include "PerimeterClient.h"
#include <WiFi.h>
#include <ESPmDNS.h>

// ============================================================================
// CONSTRUCTOR
// ============================================================================

PerimeterClient::PerimeterClient()
    : _senderIP(PERIMETER_SENDER_IP)
    , _senderPort(PERIMETER_SENDER_PORT)
    , _initialized(false)
    , _connected(false)
    , _senderRunning(false)
    , _senderState("UNKNOWN")
    , _senderCurrent(0)
    , _senderRuntime(0)
    , _lastError("")
{
}

// ============================================================================
// PUBLIC METHODS
// ============================================================================

bool PerimeterClient::begin(const char* ip, int port) {
    _senderIP = ip;
    _resolvedIP = "";
    _senderPort = port;
    _initialized = true;

    Serial.println("[PerimeterClient] Initialized");
    Serial.printf("[PerimeterClient] Sender: http://%s:%d\n", _senderIP.c_str(), _senderPort);

    // Ingen HTTP kald her: begin() kaldes før WiFi er startet.
    // Status hentes løbende fra loop().
    return true;
}

bool PerimeterClient::startSignal() {
    if (!_initialized) {
        _lastError = "Not initialized";
        return false;
    }

    Serial.println("[PerimeterClient] Starting perimeter signal...");

    String response;
    int httpCode = httpPost("/api/start", response);

    if (httpCode == 200) {
        Serial.println("[PerimeterClient] Signal started");
        _connected = true;
        updateStatus();
        return true;
    } else {
        _lastError = "HTTP error: " + String(httpCode);
        Serial.printf("[PerimeterClient] Failed to start signal: %s\n", _lastError.c_str());
        return false;
    }
}

bool PerimeterClient::stopSignal() {
    if (!_initialized) {
        _lastError = "Not initialized";
        return false;
    }

    Serial.println("[PerimeterClient] Stopping perimeter signal...");

    String response;
    int httpCode = httpPost("/api/stop", response);

    if (httpCode == 200) {
        Serial.println("[PerimeterClient] Signal stopped");
        _connected = true;
        updateStatus();
        return true;
    } else {
        _lastError = "HTTP error: " + String(httpCode);
        Serial.printf("[PerimeterClient] Failed to stop signal: %s\n", _lastError.c_str());
        return false;
    }
}

bool PerimeterClient::resetSender() {
    if (!_initialized) {
        _lastError = "Not initialized";
        return false;
    }

    Serial.println("[PerimeterClient] Resetting perimeter sender...");

    String response;
    int httpCode = httpPost("/api/reset", response);

    if (httpCode == 200) {
        Serial.println("[PerimeterClient] Sender reset");
        _connected = true;
        updateStatus();
        return true;
    } else {
        _lastError = "HTTP error: " + String(httpCode);
        Serial.printf("[PerimeterClient] Failed to reset sender: %s\n", _lastError.c_str());
        return false;
    }
}

bool PerimeterClient::updateStatus() {
    if (!_initialized || WiFi.status() != WL_CONNECTED) {
        _connected = false;
        return false;
    }

    String response;
    int httpCode = httpGet("/api/status", response);

    if (httpCode == 200) {
        _connected = true;
        return parseStatusResponse(response);
    } else {
        _connected = false;
        _senderState = "DISCONNECTED";
        _lastError = "HTTP error: " + String(httpCode);
        return false;
    }
}

void PerimeterClient::setSenderIP(const char* ip) {
    _senderIP = ip;
    _resolvedIP = "";
    Serial.printf("[PerimeterClient] Sender IP changed to: %s\n", _senderIP.c_str());
}

// ============================================================================
// PRIVATE METHODS
// ============================================================================

int PerimeterClient::httpGet(const char* endpoint, String& response) {
    HTTPClient http;
    String url = buildURL(endpoint);
    if (url.isEmpty()) {
        response = "";
        return HTTPC_ERROR_CONNECTION_REFUSED;
    }

    http.begin(url);
    http.setConnectTimeout(PERIMETER_API_TIMEOUT);
    http.setTimeout(PERIMETER_API_TIMEOUT);

    int httpCode = http.GET();

    if (httpCode > 0) {
        response = http.getString();
    } else {
        response = "";
        _lastError = http.errorToString(httpCode);
        _resolvedIP = ""; // Senderen kan have fået en ny adresse
    }

    http.end();
    return httpCode;
}

int PerimeterClient::httpPost(const char* endpoint, String& response) {
    HTTPClient http;
    String url = buildURL(endpoint);
    if (url.isEmpty()) {
        response = "";
        return HTTPC_ERROR_CONNECTION_REFUSED;
    }

    http.begin(url);
    http.setConnectTimeout(PERIMETER_API_TIMEOUT);
    http.setTimeout(PERIMETER_API_TIMEOUT);
    http.addHeader("Content-Type", "application/json");

    int httpCode = http.POST("");  // Tom body

    if (httpCode > 0) {
        response = http.getString();
    } else {
        response = "";
        _lastError = http.errorToString(httpCode);
        _resolvedIP = ""; // Senderen kan have fået en ny adresse
    }

    http.end();
    return httpCode;
}

bool PerimeterClient::parseStatusResponse(const String& json) {
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, json);

    if (error) {
        _lastError = "JSON parse error: " + String(error.c_str());
        Serial.printf("[PerimeterClient] %s\n", _lastError.c_str());
        return false;
    }

    // Parser felter
    _senderState = doc["state"].as<String>();
    _senderRunning = doc["running"].as<bool>();
    _senderCurrent = doc["current_mA"].as<float>();
    _senderRuntime = doc["runtime_ms"].as<unsigned long>();

    return true;
}

String PerimeterClient::buildURL(const char* endpoint) {
    if (_resolvedIP.isEmpty()) {
        _resolvedIP = _senderIP;
        if (_senderIP.endsWith(".local")) {
            IPAddress address = MDNS.queryHost(_senderIP.substring(0, _senderIP.length() - 6), PERIMETER_API_TIMEOUT);
            if (address == IPAddress()) {
                _resolvedIP = "";
                _lastError = _senderIP + " not found";
                return "";
            }
            _resolvedIP = address.toString();
        }
    }
    return "http://" + _resolvedIP + ":" + String(_senderPort) + endpoint;
}
