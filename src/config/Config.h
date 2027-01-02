#ifndef CONFIG_H
#define CONFIG_H

// ============================================================================
// ROBOT MOWER CONFIGURATION
// ============================================================================
// Alle konstanter og pin-definitioner for robot plæneklipperen
// ============================================================================

// ============================================================================
// PIN DEFINITIONER - ESP32-WROOM-32U 38-Pin
// ============================================================================
// Pin layout optimeret så hver komponent bruger tilstødende pins
// Se PINOUT.md for detaljeret pinout diagram

// Motor Pins (Double BTS7960 43A H-bridge High-power Motor Driver)
// Venstre motor driver - Grupperet på GPIO 32-34 (tilstødende pins)
#define MOTOR_LEFT_RPWM     32     // PWM til venstre motor fremad
#define MOTOR_LEFT_LPWM     33     // PWM til venstre motor baglæns
#define MOTOR_LEFT_R_EN     25     // Enable for højre side (fremad)
#define MOTOR_LEFT_L_EN     26     // Enable for venstre side (baglæns)
#define MOTOR_LEFT_IS       34     // Strømsensor, R_IS (ADC1_CH6, input-only)

// Højre motor driver - Grupperet på GPIO 13-14, 18, 27, 36
#define MOTOR_RIGHT_RPWM    27     // PWM til højre motor fremad
#define MOTOR_RIGHT_LPWM    14     // PWM til højre motor baglæns
#define MOTOR_RIGHT_R_EN    18     // Enable for højre side (fremad) - FLYTTET FRA GPIO 12
#define MOTOR_RIGHT_L_EN    13     // Enable for venstre side (baglæns)
#define MOTOR_RIGHT_IS      36     // Strømsensor, R_IS (ADC1_CH0, input-only, VP)

// Ultralyd Sensor Pins (HC-SR04) - Grupperet sammen
#define SENSOR_LEFT_TRIG    15     // Venstre sensor trigger
#define SENSOR_LEFT_ECHO    2      // Venstre sensor echo (ADC2_CH2)

#define SENSOR_MIDDLE_TRIG  4      // Midter sensor trigger
#define SENSOR_MIDDLE_ECHO  16     // Midter sensor echo

#define SENSOR_RIGHT_TRIG   17     // Højre sensor trigger
#define SENSOR_RIGHT_ECHO   5      // Højre sensor echo

// IMU Pins (MPU-9250/6050 - I2C) - Standard ESP32 I2C pins
#define IMU_SDA             21     // I2C Data (standard)
#define IMU_SCL             22     // I2C Clock (standard)

// Klippermotor Pin (Relay)
#define CUTTING_RELAY       23     // Relay til klippermotor

// Batteri Monitoring Pin (ledningen sad før på GPIO 19, som ikke har ADC)
#define BATTERY_PIN         39     // ADC1_CH3, input-only, VN

// Perimeter Wire Receiver Pin (ledningen sad før på GPIO 0, som er ADC2)
// Coil (100-150mH) -> LM386 forstærker -> spændingsdeler -> GPIO pin
#define PERIMETER_SIGNAL_PIN  35   // ADC1_CH7, input-only

// GPIO 35 og 39 blev før brugt til L_IS på motordriverne. Sidder ledningerne
// der stadig, kører robotten som før, blot uden batterimåling og kabel.

// Kun ADC1 (GPIO 32-39) kan bruges til analoge målinger sammen med WiFi
#define IS_ADC1_PIN(pin)    ((pin) >= 32 && (pin) <= 39)

// Sikkerhedssensorer på MCP23017 modul (I2C, samme bus som IMU'en)
#define EXPANDER_ADDR           0x20   // A0, A1 og A2 til GND
#define EXPANDER_STOP           0      // GPA0: målepunkt efter stopknappen
#define EXPANDER_LIFT           1      // GPA1: målepunkt efter løftekontakten
#define EXPANDER_BUMPER_LEFT    2      // GPA2: kofanger venstre
#define EXPANDER_BUMPER_RIGHT   3      // GPA3: kofanger højre (brug ikke GPA7/GPB7 som input)

// INA260 modul på motorbatteriet (I2C, samme bus)
#define MOTOR_BATTERY_ADDR      0x40   // A0 og A1 til GND

// Hjulsensorer (Hall, open collector). Bruges kun når de er slået til i web.
// GPIO 13 er ellers MOTOR_RIGHT_L_EN: med hjulsensorer skal L_EN på højre
// driver forbindes til R_EN i stedet
#define WHEEL_LEFT_PIN          19
#define WHEEL_RIGHT_PIN         13

// Display - IKKE I BRUG (ESP32-WROOM-32U har ikke indbygget display)
// Display funktionalitet er deaktiveret i denne version
// #define DISPLAY_SDA         21     // Ville dele I2C med IMU
// #define DISPLAY_SCL         22     // Ville dele I2C med IMU

// Status LED (kan tilsluttes eksternt hvis ønsket)
// #define LED_BUILTIN         18     // Nu brugt til MOTOR_RIGHT_R_EN
// Hvis du vil have status LED, brug GPIO 0 eller en anden ledig pin

// ============================================================================
// SENSOR KONSTANTER
// ============================================================================

// Ultralyd sensorer
#define ULTRASONIC_MAX_DISTANCE     200    // Maksimal måleafstand (cm)
#define OBSTACLE_THRESHOLD          30     // Forhindring tærskel (cm)
#define OBSTACLE_CRITICAL           15     // Kritisk forhindring afstand (cm)
#define OBSTACLE_CRITICAL_DISTANCE  15     // Alias for konsistens
#define SENSOR_UPDATE_INTERVAL      100    // Interval for en fuld runde af alle 3 sensorer (ms)
#define SENSOR_TIMEOUT              15000  // Sensor timeout (microsekunder) - 200 cm tager ca. 12000

// IMU kalibrering
#define IMU_CALIBRATION_SAMPLES     100    // Antal samples til kalibrering
#define IMU_UPDATE_INTERVAL         20     // IMU opdaterings interval (ms)
#define HEADING_TOLERANCE           5.0    // Acceptabel heading afvigelse (grader)

// ============================================================================
// MOTOR KONSTANTER
// ============================================================================
// OBS: Motorerne er beregnet til 12V, men forsynes med 18V (5S LiPo)
// PWM værdierne er justeret med faktor ~0.67 (12V/18V) for at kompensere

#define MOTOR_MAX_SPEED             170    // Maksimal PWM værdi (justeret for 18V)
#define MOTOR_MIN_SPEED             67     // Minimal PWM for at overvinde friktion
#define MOTOR_CRUISE_SPEED          133    // Normal kørehastighed
#define MOTOR_TURN_SPEED            120    // Hastighed under drejning
#define MOTOR_SLOW_SPEED            100    // Langsom hastighed (nær forhindringer)
#define MOTOR_BACKUP_SPEED          113    // Hastighed ved bakning

#define MOTOR_PWM_FREQUENCY         25000  // PWM frekvens (Hz) - 25 kHz
#define MOTOR_PWM_RESOLUTION        8      // PWM opløsning (bits)

// PID konstanter for lige kørsel
#define MOTOR_KP                    2.0    // PWM pr. grad fejl
#define MOTOR_KI                    0.5    // PWM pr. grad pr. sekund (udligner uens motorer)
#define MOTOR_KD                    0.1    // PWM pr. grad/sekund
#define MOTOR_PID_INTERVAL          50     // Tid mellem kurskorrektioner (ms)
#define MOTOR_PID_I_MAX             40.0   // Maksimalt integral bidrag (PWM)

// Strømovervågning (BTS7960)
#define MOTOR_CURRENT_MAX           43.0   // Maksimal strøm pr. driver (A)
#define MOTOR_CURRENT_WARNING       35.0   // Advarsel tærskel (A)
#define CURRENT_SENSE_RATIO         0.01   // 10mV/A fra BTS7960

// ============================================================================
// NAVIGATION KONSTANTER
// ============================================================================

// Klipningsmønster
#define MOWING_PATTERN_WIDTH        30     // Afstand mellem rækker (cm)
#define FIELD_LENGTH_DEFAULT        500    // Feltets længde frem fra start (cm) - ændres i web
#define FIELD_WIDTH_DEFAULT         500    // Feltets bredde til siden (cm) - ændres i web
#define FIELD_SIZE_MAX              3000   // Største længde/bredde (cm)
#define TURN_ANGLE                  90.0   // Drejnings vinkel (grader)

// Bevægelse

// Path planning
#define ESTIMATED_CRUISE_SPEED      20.0   // Anslået fart ved MOTOR_CRUISE_SPEED (cm/s) - måles i web
#define TURN_TIMEOUT                60000  // Maks tid for en vending, inkl. forsøg på at komme fri (ms)
#define ROW_TIME_MAX                240000 // Maks tid i en række (ms)

// Linjefølgning: robotten styres tilbage mod rækkens linje
#define LINE_GAIN                   1.0    // Grader pr. cm afvigelse
#define LINE_ANGLE_MAX              30.0   // Største vinkel ind mod linjen (grader)
#define PIVOT_ERROR                 45.0   // Drej på stedet hvis kursen er mere forkert (grader)

// Kørsel uden om forhindringer
#define BYPASS_BACKUP               25     // Bak så langt (cm)
#define BYPASS_SIDE                 50     // Kør så langt til siden (cm)
#define BYPASS_PASS                 90     // Kør så langt forbi punktet hvor forhindringen blev set (cm)
#define BYPASS_ATTEMPTS             3      // Herefter regnes den for en kant, og rækken slutter
#define EDGE_MARGIN                 60     // Forhindring så tæt på en kendt kant er kanten (cm)
#define ROBOT_FRONT                 20     // Fra robottens midte til sensorerne (cm)

// Sidder fast
#define STUCK_TURN_TIME             3000   // Uden fremgang i en drejning så længe = sidder fast (ms)
#define STUCK_TURN_DEGREES          8.0    // Mindste fremgang i den tid (grader)
#define STUCK_DRIVE_TIME            4000   // Skæv kurs så længe under ligekørsel = sidder fast (ms)
#define STUCK_DRIVE_DEGREES         20.0   // Kursfejl der tæller som skæv (grader)
#define STUCK_ATTEMPTS              3      // Forsøg på at komme fri før fejl

// Gyroen nulstilles ved at holde stille, ellers vrider mønsteret sig med tiden
#define GYRO_REST_INTERVAL          120000 // Tid mellem nulstillinger under klipning (ms)
#define GYRO_REST_TIME              3500   // Så længe holdes stille (ms)

// ============================================================================
// TIMING KONSTANTER
// ============================================================================

#define DISPLAY_UPDATE_INTERVAL     500    // Display opdaterings interval (ms)
#define WEBSOCKET_UPDATE_INTERVAL   200    // WebSocket broadcast interval (ms)
#define STATUS_UPDATE_INTERVAL      1000   // Status opdaterings interval (ms)
#define BATTERY_CHECK_INTERVAL      5000   // Batteri check interval (ms)
#define WATCHDOG_TIMEOUT            10     // Genstart hvis loop() hænger så længe (sekunder)
#define MANUAL_COMMAND_TIMEOUT      1000   // Stop hvis manuel kommando ikke gentages (ms)
#define MANUAL_CUTTING_TIMEOUT      3000   // Stop kniven i manuel tilstand hvis start ikke gentages (ms)
#define CUTTING_AUTO_LOCK_TIME      300000 // Lås kniven igen hvis den ikke bruges så længe (ms)

// ============================================================================
// BATTERI KONSTANTER
// ============================================================================
// OBS: Motorer og klippemotor forsynes separat med 18V (5S LiPo)
// Styringsdelen (ESP32) forsynes med 12V (3S LiPo) via regulator

#define BATTERY_MAX_VOLTAGE         12.6   // Fuldt ladet (3S LiPo for styring)
#define BATTERY_NOMINAL_VOLTAGE     11.1   // Nominal spænding
#define BATTERY_LOW_VOLTAGE         10.5   // Lav batteri advarsel
#define BATTERY_CRITICAL_VOLTAGE    10.0   // Kritisk batteri - stop operation
#define BATTERY_MIN_VOLTAGE         9.0    // Absolut minimum

// Motor batteri (18V - 5S LiPo). Måles kun med INA260 modulet, som slås til i web.
#define MOTOR_BATTERY_MAX_VOLTAGE   21.0   // Fuldt ladet (5S LiPo)
#define MOTOR_BATTERY_NOMINAL       18.5   // Nominal spænding
#define MOTOR_BATTERY_RECHARGED     19.5   // Herover regnes et fladt batteri for opladet eller skiftet
#define MOTOR_BATTERY_LOW           17.5   // Hold pause (3,5 V pr. celle)
#define MOTOR_BATTERY_CRITICAL      16.5   // Fejl (3,3 V pr. celle)
#define MOTOR_BATTERY_PRESENT       6.0    // Herunder er batteriet eller ledningen ikke tilsluttet
#define MOTOR_BATTERY_LOW_TIME      5000   // Spændingen dykker kort, når motorerne starter (ms)
#define MOTOR_BATTERY_CRITICAL_TIME 2000   // (ms)
#define MOTOR_BATTERY_POLL_INTERVAL 100    // Tid mellem målinger (ms)
#define BLADE_CURRENT_MAX           10.0   // Relæets grænse (A)
#define BLADE_CURRENT_TIME          2000   // Kniven må trække mere så længe under opstart (ms)

#define BATTERY_PRESENT_VOLTAGE     6.0    // Under dette ved opstart er ledningen ikke tilsluttet

// Voltage divider beregning (tilpas efter dit hardware)
#define BATTERY_R1                  10000.0  // Modstand R1 (ohm)
#define BATTERY_R2                  2200.0   // Modstand R2 (ohm)

// ============================================================================
// WEB SERVER KONSTANTER
// ============================================================================

#define WEB_SERVER_PORT             80     // HTTP server port
#define WEBSOCKET_PORT              81     // WebSocket port (samme som HTTP normalt)
#define MDNS_HOSTNAME               "robot-mower"  // mDNS navn (robot-mower.local)

#define MAX_WEBSOCKET_CLIENTS       4      // Maksimalt antal WebSocket klienter
#define WEBSOCKET_PING_INTERVAL     30000  // WebSocket ping interval (ms)

// ============================================================================
// OTA UPDATE KONSTANTER
// ============================================================================

#define OTA_USERNAME                "admin"        // Brugernavn på /update siden
#ifndef OTA_PASSWORD
#define OTA_PASSWORD                "robot2024"    // OTA password (ÆNDR DETTE! Skal matche --auth i platformio.ini)
#endif
#define OTA_HASH_CHECK              true           // Verificer MD5 hash

// ============================================================================
// WIFI MANAGER KONSTANTER (Captive Portal)
// ============================================================================

#define CAPTIVE_PORTAL_SSID         "RobotMower-Setup"  // AP SSID ved første opstart
#define CAPTIVE_PORTAL_PASSWORD     ""                   // Åben AP (ingen password)
#define WIFI_MAX_RETRY              10                   // Max antal retry før fallback til AP
#define WIFI_RETRY_INTERVAL         30000                // Retry interval (ms)

// ============================================================================
// AUTO UPDATE KONSTANTER
// ============================================================================

#define GITHUB_REPO_OWNER           "joachimth"          // GitHub repository ejer
#define GITHUB_REPO_NAME            "RobotMower"         // GitHub repository navn
#define CURRENT_FIRMWARE_VERSION    "1.0.0"              // Nuværende firmware version
#define AUTO_UPDATE_CHECK_INTERVAL  86400000             // Check interval (24 timer)

// ============================================================================
// LOGGING KONSTANTER
// ============================================================================

#define LOG_BUFFER_SIZE             50     // Antal log entries at gemme (reduceret for at spare RAM)
#define SERIAL_BAUD_RATE            115200 // Serial kommunikations hastighed
#define LOG_TO_SERIAL               true   // Log til Serial Monitor
#define LOG_TO_WEBSOCKET            true   // Log til WebSocket klienter

// ============================================================================
// STATE MACHINE KONSTANTER
// ============================================================================

#define STATE_TIMEOUT               300000 // Max tid i en state (5 minutter), undtagen på vej hjem
#define CALIBRATION_TIMEOUT         30000  // Kalibrerings timeout (30 sekunder)
#define MOWING_MAX_MINUTES          60     // Pause efter så lang klipning - ændres i web
#define MOWING_START_DELAY          5000   // Hold stille så længe efter Start, så folk kan gå væk (ms)
#define BLADE_SPINUP_TIME           1500   // Lad kniven nå op i fart før robotten kører (ms)

// ============================================================================
// SIKKERHED KONSTANTER
// ============================================================================

#define EMERGENCY_STOP_ENABLED      false  // Aktiver emergency stop
#define TILT_ANGLE_THRESHOLD        30.0   // Kniv og motorer stopper ved større hældning (grader)
#define OBSTACLE_STOP_DISTANCE      10     // Stop afstand ved forhindring (cm)

// Stopknap, løftekontakt og kofanger. Slås til i web.
#define SAFETY_POLL_INTERVAL        10     // Tid mellem aflæsninger (ms)
#define BUMPER_STUCK_TIME           10000  // Fejl hvis kofangeren ikke slipper igen, mens robotten kører selv (ms)

// Hjulsensorer
#define WHEEL_MIN_PULSE_US          250    // Hurtigere pulser regnes for støj (mikrosekunder)
#define WHEEL_MAX_CM_PER_PULSE      3.0    // Grovere sensorer giver for upræcis position (cm)
#define WHEEL_BLOCKED_TIME          1500   // Intet svar fra et hjul så længe: bak fri (ms)
#define WHEEL_SILENT_TIME           3000   // Intet svar fra et hjul så længe: fejl (ms)

// ============================================================================
// DEBUG KONSTANTER
// ============================================================================

#define DEBUG_MODE                  true   // Aktiver debug mode (nødvendig for status)
#define DEBUG_SENSORS               false  // Debug sensor readings
#define DEBUG_MOTORS                true   // Debug motor commands (nødvendig for motorhastighed)
#define DEBUG_NAVIGATION            false  // Debug navigation logic
#define DEBUG_WEBSOCKET             false  // Debug WebSocket messages (verbose)

// ============================================================================
// FEATURE FLAGS
// ============================================================================

#define ENABLE_DISPLAY              false  // Deaktiveret - ESP32-WROOM-32U har ikke display
#define ENABLE_IMU                  true   // Aktiver IMU
#define ENABLE_WEBSOCKET            true   // Aktiver WebSocket
#define ENABLE_MDNS                 true   // Aktiver mDNS
#define ENABLE_OTA                  true   // Aktiver OTA updates (ArduinoOTA + Web Upload)
#define ENABLE_WIFI_MANAGER         true   // Aktiver WiFi Manager med captive portal
#define ENABLE_AUTO_UPDATE          false  // Deaktiver auto-update feature (sparer ~50KB)
#define ENABLE_PERIMETER            true   // Aktiver perimeter wire detektion

// ============================================================================
// PERIMETER WIRE KONSTANTER
// ============================================================================

// Perimeter sender API (separat ESP32). IP adresse eller navn på netværket
#define PERIMETER_SENDER_IP         "perimeter-sender.local"
#define PERIMETER_SENDER_PORT       80               // HTTP port på sender
#define PERIMETER_API_TIMEOUT       1000             // API timeout (ms)

// Signal detektion (selve signalet er beskrevet i PerimeterSignal.h)
#define PERIMETER_MIN_QUALITY       35      // Mindste lighed med signalet (%)
#define PERIMETER_MIN_AMPLITUDE     1.5     // Mindste signal (ADC trin)
#define PERIMETER_CONFIRM_COUNT     2       // Ens målinger før siden skifter (15 ms pr. stk.)
#define PERIMETER_TIMEOUT_MS        1000    // Tid uden signal før det regnes for mistet

// Kalibrering: robotten står inden for kablet med spolen så langt fra det (cm)
#define PERIMETER_CALIBRATION_DISTANCE 100
#define PERIMETER_CALIBRATION_QUALITY  50   // Mindste lighed for at godkende (%)

// Adfærd ved perimeter
#define PERIMETER_BACKUP_DISTANCE   30      // Så langt ind køres der efter kablet er krydset (cm)
#define PERIMETER_RECOVERY_TIMEOUT  10000   // Stop med fejl hvis robotten ikke er inde igen (ms)
#define PERIMETER_TURN_OUTSIDE_TIME 8000    // Så længe må spolen svinge ud over kablet i en drejning (ms)
#define PERIMETER_SIGNAL_WAIT       10000   // Vent så længe på et mistet signal før fejl (ms)

// Grænser på vej hjem langs kablet
#define RETURN_SEARCH_TIMEOUT       300000  // Find kablet inden for så lang tid (ms)
#define RETURN_MAX_LAPS             2       // Stop efter så mange omgange uden at være stoppet
#define RETURN_MAX_TIME             2400000 // Stop under alle omstændigheder efter så lang tid (ms)
#define RETURN_BLOCKED_TIMEOUT      300000  // Vent så længe på at en forhindring flyttes (ms)

// ============================================================================
// RETNING KONSTANTER
// ============================================================================

enum Direction {
    FORWARD,
    BACKWARD,
    LEFT,
    RIGHT,
    STOP
};

// ============================================================================
// AVOIDANCE DIRECTION KONSTANTER
// ============================================================================

enum AvoidanceDirection {
    AVOID_LEFT,
    AVOID_RIGHT,
    AVOID_BACK
};

#endif // CONFIG_H
