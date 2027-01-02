#ifndef CONFIG_H
#define CONFIG_H

// ============================================================================
// PERIMETER WIRE SENDER CONFIGURATION
// ============================================================================
// Konfiguration til perimeterkabel signal sender
// ============================================================================

// ============================================================================
// PIN DEFINITIONER - ESP32
// ============================================================================

// Motor Driver Pins (MC33926 eller L298N)
// Skiftes direkte mellem de to retninger. Strømmen justeres på DC/DC converteren.
#define DRIVER_PIN_A        25     // IN1 (skal være under GPIO 32)
#define DRIVER_PIN_B        26     // IN2 (skal være under GPIO 32)
#define DRIVER_ENABLE       27     // Enable pin (EN)

// Strømmåling
#define CURRENT_SENSE_PIN   34     // ADC til strømmåling (ADC1_CH6, input-only)

// Status LED
#define STATUS_LED_PIN      2      // Indbygget LED på de fleste ESP32 boards

// Signalet selv ligger i PerimeterSignal.h, som robotten også bruger
#include "../../../src/config/PerimeterSignal.h"

// ============================================================================
// STRØM OVERVÅGNING
// ============================================================================

#define CURRENT_MAX_MA          1000    // Maksimal strøm (mA) - juster potentiometer!
#define CURRENT_WARNING_MA      800     // Advarsel tærskel (mA)
#define CURRENT_WIRE_MIN_MA     80      // Under dette er kablet nok brudt (mA)

// En ACS712 genkendes selv ved opstart, fordi den giver ca. 2,5 V uden strøm.
// Bruges MC33926's FB ben i stedet, sættes CURRENT_SENSE_FB til true.
#define CURRENT_SENSE_FB        false
#define CURRENT_FB_MV_PER_A     525     // MC33926
#define CURRENT_ACS_MV_PER_A    185     // ACS712-5A
#define CURRENT_ACS_MIN_MV      1800    // Hvilespænding der tyder på en ACS712
#define CURRENT_ACS_MAX_MV      2900

// ============================================================================
// TIMING KONSTANTER
// ============================================================================

#define STATUS_UPDATE_INTERVAL  1000    // Status opdatering (ms)
#define CURRENT_CHECK_INTERVAL  200     // Strøm check interval (ms)
#define SIGNAL_HEALTH_INTERVAL  5000    // Signal sundhedstjek (ms)

// ============================================================================
// WEB SERVER KONSTANTER
// ============================================================================

#define WEB_SERVER_PORT         80      // HTTP server port
#define MDNS_HOSTNAME           "perimeter-sender"  // mDNS navn

// ============================================================================
// WIFI KONSTANTER
// ============================================================================

#define AP_SSID                 "PerimeterWire-Setup"
#define AP_PASSWORD             ""      // Åben AP
#define WIFI_CONNECT_TIMEOUT    10000   // WiFi forbindelsestimeout (ms)
#define WIFI_RETRY_INTERVAL     300000  // Prøv WiFi igen fra AP mode (ms)

// ============================================================================
// SIKKERHED KONSTANTER
// ============================================================================

#define OVERCURRENT_SHUTDOWN    true    // Sluk ved overstrøm
#define AUTO_RESTART_DELAY      5000    // Auto genstart efter overstrøm (ms)
#define AUTO_RESTART_MAX        3       // Giv op efter så mange forsøg

// ============================================================================
// DEBUG KONSTANTER
// ============================================================================

#define DEBUG_MODE              true    // Debug mode
#define SERIAL_BAUD_RATE        115200  // Serial baudrate

// ============================================================================
// SENDER TILSTANDE
// ============================================================================

enum SenderState {
    SENDER_OFF,
    SENDER_RUNNING,
    SENDER_OVERCURRENT
};

#endif // CONFIG_H
