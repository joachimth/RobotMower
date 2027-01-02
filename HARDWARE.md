# 🔧 Hardware Specifikationer

Komplet hardware liste for Robot Plæneklipper projektet.

## 📦 Hovedkomponenter

### 1. Microcontroller
- **ESP32-WROOM-32U Development Board (38-Pin)**
  - ESP32 chip (original, ikke S3)
  - WiFi + Bluetooth
  - Ingen indbygget display
  - 4MB Flash (standard)
  - USB til Serial (CP2102 eller CH340)
  - Standard 38-pin breadboard-friendly layout
  - Pris: ~$5-10 (meget billigere end Heltec)

### 2. Motor Driver
- **2x Double BTS7960 43A H-Bridge Motor Driver**
  - 1 driver per motor
  - Max 43A kontinuerligt per driver
  - Separate PWM for fremad/baglæns
  - Built-in current sensing (10mV/A)
  - Overload og kortslutnings beskyttelse
  - Isoleret logik interface
  - Pris: ~$10-15 per stk

### 3. Drive Motors
- **2x DC Gear Motors**
  - 12V, 100-200 RPM
  - Med encoder (optional men anbefalet)
  - Minimum 30-50mm hjul diameter
  - Pris: ~$10-15 per stk

### 4. Ultralyd Sensorer
- **3x HC-SR04 Ultrasonic Sensor**
  - Range: 2-400cm
  - 5V operation
  - 15° detection vinkel
  - Pris: ~$2 per stk

### 5. IMU (Gyroscope + Accelerometer)
- **MPU-6050** (budget option)
  - 6-axis (3 gyro + 3 accel)
  - I2C interface
  - Pris: ~$3-5

ELLER

- **MPU-9250** (anbefalet)
  - 9-axis (3 gyro + 3 accel + 3 mag)
  - Magnetometer for bedre heading
  - Pris: ~$8-12

### 6. Relay Modul
- **1-Channel 5V Relay**
  - For klippermotor kontrol
  - Max 10A / 250VAC
  - Optocoupler isolation
  - Pris: ~$2-3

### 7. Klippermotor
- **DC Motor** 12V eller
- **Brushless Motor** med ESC
  - Afhængig af dit design
  - Med klipperblade
  - Pris: Varierer

### 8. Batteri

**Motor Batteri:**
- **5S LiPo Battery** (til motorer)
  - 18.5V nominal (21V full)
  - Minimum 3000mAh
  - Anbefalet: 5000-8000mAh
  - XT60 connector
  - High discharge rate (25C+)
  - Pris: ~$40-80

**Kontrol Batteri:**
- **3S LiPo Battery** (til elektronik)
  - 11.1V nominal (12.6V full)
  - 2000-3000mAh tilstrækkeligt
  - XT60 eller T-plug connector
  - Pris: ~$20-40

**Alternativt:** Brug kun én 5S LiPo med Buck converter til at levere 5V til elektronik

### 9. Batteri Charger
- **LiPo Balance Charger**
  - For 3S LiPo
  - Auto-cutoff ved fuld
  - Pris: ~$15-30

### 10. Voltage Regulator
- **Buck Converter** (DC-DC Step Down)
  - Input: 12V
  - Output: 5V, 3A minimum
  - For ESP32 og sensorer
  - Pris: ~$3-5

## 🔌 Elektronik Komponenter

### Modstande
- **10kΩ** - 1x (voltage divider til batteri, R1)
- **2.2kΩ** - 1x (voltage divider til batteri, R2)
- **220Ω** - 1x (LED strømbegrænsning, optional)

### Kondensatorer (anbefalet for støj reduktion)
- 100µF electrolytic - 2x
- 0.1µF ceramic - 5x

### Dioder (flyback protection)
- 1N4007 - 2x

### Forbindingsledninger
- Dupont jumper wires (hun-hun, han-han, han-hun)
- Minimum 40 stk mixed
- Pris: ~$5-10

### Prototype Board / Perfboard
- For permanent montering
- 70x90mm eller større
- Pris: ~$3-5

### Wire
- 22 AWG for signal
- 18 AWG for power
- Forskellige farver
- Pris: ~$10-15

## 🏗️ Mekaniske Komponenter

### Chassis
- Plast, aluminium eller 3D printed
- Minimum størrelse: 300x300mm
- Skal kunne bære ~2-3 kg

### Hjul
- 2x drive hjul (65-100mm diameter)
- 1x støtte hjul (caster wheel)
- God grip til græs
- Pris: ~$10-20

### Motor Beslag
- L-brackets for motor montering
- M3 eller M4 bolte og møtrikker
- Pris: ~$5

### Enclosures / Kasser
- Til elektronik beskyttelse
- Vandtæt anbefalet
- Pris: ~$10-20

## 🛠️ Værktøj Påkrævet

- Loddekolbe og tin
- Wire strippers
- Skruetrækkere (Phillips og flathead)
- Multimeter
- Breadboard (til prototyping)
- Afbitningstang
- Hot glue gun (optional)

## 💰 Samlet Pris Estimat

| Kategori | Pris (USD) |
|----------|------------|
| Microcontroller | $5-10 |
| Motor Drivers (2x BTS7960) | $20-30 |
| Motors (2x) | $20-30 |
| Sensorer (3x) | $6 |
| IMU | $5-12 |
| Relay | $3 |
| Motor Batteri (5S LiPo) | $40-80 |
| Kontrol Batteri (3S LiPo) | $20-40 |
| Chargers | $30-40 |
| Regulator | $5 |
| Elektronik dele | $20 |
| Mekanik | $30-50 |
| **TOTAL** | **~$205-325** |

*Priser er ca. og varierer efter leverandør og region*

## 🛒 Hvor at Købe

### Online Butikker
- **AliExpress** - Billigst, langsom shipping
- **Amazon** - Hurtig shipping, højere priser
- **eBay** - God til brugte dele
- **Adafruit** - Kvalitets komponenter
- **SparkFun** - Kvalitets komponenter
- **Digikey** - Professionelle komponenter

### Lokalt (Danmark)
- **Elfa Distrelec**
- **Conrad Electronic**
- **Farnell**

## 🖥️ Display (Optional)

Da ESP32-WROOM-32U ikke har indbygget display, kan du tilføje et eksternt display hvis ønsket:

- **0.96" OLED Display (128x64)**
  - I2C interface (SSD1306)
  - Deler I2C bus med IMU
  - Pris: ~$3-5
  - Note: Kræver software ændringer for at aktivere

## 🔍 Valgfrie Opgraderinger

### GPS Modul
- **NEO-6M** eller **NEO-8M**
- For præcis position tracking
- Pris: ~$10-20

### Perimeter Wire Sensor
- Induktions spole
- For boundary detection
- Pris: ~$5-15

### Kamera
- **ESP32-CAM** modul
- For græs detection / obstacles
- Pris: ~$8-12

### Rain Sensor
- Enkel resistiv sensor
- Auto-stop ved regn
- Pris: ~$2-5

### Charging Station
- Auto-dock system
- Kræver IR beacon eller lignende
- DIY projekt

### Stopknap, løftekontakt, kofanger og hjulsensorer
Firmwaren understøtter dem. Forbindelser og afprøvning står i [PINOUT.md](PINOUT.md).
- 1x MCP23017 I2C modul (3.3V, adresse 0x20)
- 1x INA260 I2C modul til motorbatteriet (36V, 15A, adresse 0x40)
- 1x låsende stopknap med NC kontakt (IP65)
- 2x tætnet mikroswitch til løft, der kan tåle relæets strøm
- 2x tætnet mikroswitch med NC kontakt til kofangeren
- 2x Hall-sensor med open collector og magneter, eller Hall-encoder på motorerne
- Modstande: 2x 10kΩ, 2x 15kΩ, 2x 1kΩ

## ⚡ Power Budget

**Motor Power (18V - 5S LiPo):**

| Komponent | Strøm (@ 18V) |
|-----------|---------------|
| Motors (2x) | 2-10A (last afhængig) |
| Klippermotor | 2-5A |
| **Motor Total** | **4-15A** |

Med 5000mAh 5S LiPo batteri:
- Aktiv klipning: ~30-60 minutter (afhængig af belastning)

**Kontrol Power (5V fra Buck):**

| Komponent | Strøm (@ 5V) |
|-----------|--------------|
| ESP32-WROOM-32U | ~200mA (peak 500mA) |
| BTS7960 Logic (2x) | ~20mA |
| Sensorer (3x) | ~15mA x 3 = 45mA |
| IMU | ~5mA |
| Display | ~20mA |
| Relay Module | ~20mA |
| **Kontrol Total** | **~310-600mA** |

Med 3000mAh 3S LiPo batteri:
- Drift: ~5-10 timer

**Total System Power:**
- Idle: ~1-2W
- Aktiv klipning: ~75-300W (afhængig af belastning)

## 🔧 Vedligeholdelse Dele

Dele der slides/skal udskiftes:
- Klipperblade (hver 20-50 timer)
- Hjul (hver 100+ timer)
- Batteri (efter 300-500 cycles)

---

**Note**: Dette er en reference liste. Du kan substituere komponenter med lignende specifikationer.

