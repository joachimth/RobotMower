# 🌐 Web API Dokumentation

Robot Plæneklipper REST API og WebSocket interface.

## Base URL

```
http://robot-mower.local
```

Eller brug IP adresse (se Serial Monitor)

---

## Kode

Uden en valgt kode kan alle på netværket bruge hele API'et. Er der valgt en, svarer alle POST kald 401,
indtil telefonen har sendt koden til `/api/login` og fået en cookie. Undtaget er `/api/stop`, `/api/pause`,
`/api/manual/stop`, `/api/cutting/stop`, `/api/cutting/lock`, `/api/time` og `/update` (som har OTA kodeordet).
Gennem WebSocket kan man så kun stoppe robotten.

- `GET /api/access`: `{"codeSet": true, "allowed": false}`
- `POST /api/login`, felt `code`. Efter 5 forkerte forsøg skal man vente et minut.
- `POST /api/code`, felt `code` (6-32 tegn): vælg eller skift kode.

Eksempel med curl: `curl -c robot.txt -d code=... http://robot-mower.local/api/login`, og derefter `curl -b robot.txt -X POST ...`

## REST API Endpoints

### GET /api/status

Returnerer nuværende robot status.

**Response:**
```json
{
  "state": "MOWING",
  "error": "",
  "timeInState": 45230,
  "battery": {
    "available": true,
    "voltage": 12.1,
    "percentage": 85,
    "isLow": false,
    "isCritical": false
  },
  "heading": 45.2,
  "pitch": 2.1,
  "roll": -1.3,
  "sensors": {
    "left": 150.5,
    "middle": 200.0,
    "right": 180.2
  },
  "motors": {
    "left": 200,
    "right": 200,
    "isMoving": true,
    "current": {
      "left": 12.5,
      "right": 13.2,
      "total": 25.7,
      "warning": false
    }
  },
  "cutting": {
    "running": true,
    "safetyLocked": false
  },
  "mowing": {
    "active": true,
    "paused": false,
    "startsIn": 0,
    "percent": 42,
    "row": 6,
    "rows": 13,
    "pass": 1,
    "passes": 2,
    "areaM2": 11.2,
    "seconds": 540,
    "note": ""
  },
  "safety": {
    "enabled": true,
    "ok": true,
    "problem": "",
    "stop": "ok",
    "lift": "ok",
    "bumperLeft": "ok",
    "bumperRight": "ok"
  },
  "motorBattery": {
    "enabled": true,
    "voltage": 19.8,
    "percentage": 65,
    "isLow": false,
    "bladeCurrent": 3.2,
    "problem": ""
  },
  "wheels": {
    "enabled": true,
    "restartNeeded": false,
    "calibrated": true,
    "inUse": true,
    "problem": "",
    "leftPulses": 0,
    "rightPulses": 0
  },
  "tripCm": 0,
  "uptime": 3600000,
  "freeHeap": 234567
}
```

`safety` viser hver kontakt som `off` (ikke slået til), `ok`, `active` (udløst, eller ledningen er af) eller `unknown`. `problem` er grunden til, at robotten ikke må køre. `wheels.inUse` er `true`, når positionen bygger på hjulsensorerne.

**States:**
- `IDLE` - Venter på kommando
- `MANUAL` - Manuel kontrol aktiv
- `CALIBRATING` - Kalibrerer sensorer
- `MOWING` - Klipper aktivt
- `TURNING` - Drejer
- `AVOIDING` - Undgår forhindring
- `RETURNING` - Vender hjem
- `CHARGING` - Lader
- `ERROR` - Fejltilstand

---

### POST /api/start

Starter klipning. Robotten holder stille i 5 sekunder, før den går i gang.

**Felter (form, valgfri):**
- `mode`: `new` (nyt mønster, robotten står i hjørnet), `here` (fortsæt, hvor den står) eller `placed`
  (fortsæt den gemte klipning, robotten er stillet på plads). Uden `mode` fortsættes efter pause, ellers begyndes et nyt mønster.
- `blade=1`: lås også kniven op

Svarer 409 med en dansk tekst i `error`, hvis robotten ikke kan starte.

**Response:**
```json
{
  "status": "started"
}
```

---

### GET /api/history

De seneste 20 klipninger, nyeste først, og knivens minutter siden den blev skiftet.

```json
{
  "bladeMinutes": 734,
  "entries": [
    {"startedAt": 1798880400, "minutes": 17, "areaM2": 25, "percent": 100, "finished": true, "blade": true, "reason": ""}
  ]
}
```

`startedAt` er sekunder siden 1970, eller 0 hvis uret ikke var stillet. `reason` er tom, når brugeren selv stoppede.

### POST /api/blade/replaced

Nulstiller knivens minutter.

### POST /api/time

Stiller robottens ur. Felt: `epoch`, sekunder siden 1970. Webinterfacet gør det selv.

---

### POST /api/stop

Stopper klipning og går til IDLE. Klipningen er gemt og kan fortsættes med `mode=here` eller `mode=placed`.
Findes der en klipning at fortsætte, står den i `mowing.job` i `/api/status`.
`placeForward`, `placeRight` (cm) og `placeHeading` (grader) er stedet, robotten skal stilles, målt fra startpunktet.

**Response:**
```json
{
  "status": "stopped"
}
```

---

### POST /api/pause

Pauser klipning (kan genoptages).

**Response:**
```json
{
  "status": "paused"
}
```

---

### POST /api/reset-error

Nulstiller fejltilstand og går til IDLE. Find og ret årsagen først.

I fejltilstand svarer start, kalibrering og manuel kørsel med `409`.

**Response:**
```json
{
  "status": "reset"
}
```

---

### POST /api/calibrate

Starter IMU kalibrering.

**Note:** Robot skal være helt stille!

**Response:**
```json
{
  "status": "calibrating"
}
```

---

### GET /api/logs

Henter seneste log entries.

**Parameters:**
- `count` (optional) - Antal log entries (default: 50)

**Example:**
```
GET /api/logs?count=100
```

**Response:**
```json
[
  {
    "level": "INFO",
    "message": "System starting...",
    "timestamp": 1234
  },
  {
    "level": "DEBUG",
    "message": "Sensors updated",
    "timestamp": 1335
  }
]
```

**Log Levels:**
- `DEBUG` - Debug information
- `INFO` - Informational messages
- `WARN` - Warnings
- `ERROR` - Errors

---

### GET /api/settings

Henter nuværende indstillinger.

**Response:**
```json
{
  "obstacleThreshold": 30,
  "motorCruiseSpeed": 133,
  "rowWidth": 30,
  "turnAngle": 90,
  "fieldLength": 500,
  "fieldWidth": 500,
  "fieldLeft": false,
  "crossPass": true,
  "maxMinutes": 60,
  "cruiseCmPerSec": 20,
  "stopButton": false,
  "liftSensor": false,
  "bumper": false,
  "motorBattery": false,
  "wheelSensors": false,
  "cmPerPulse": 0
}
```

`stopButton`, `liftSensor`, `bumper`, `motorBattery` og `wheelSensors` fortæller, hvad der er monteret. `wheelSensors` virker efter genstart. `cmPerPulse` måles sammen med farten.

`fieldLength` og `fieldWidth` er plænens mål i cm set fra startpunktet (30-3000). `cruiseCmPerSec` ændres kun med fartmålingen herunder.

---

### POST /api/calibrate/speed/start

Nulstiller den kørte strækning. Kør derefter robotten ligeud med `/api/manual/forward`.

### POST /api/calibrate/speed/finish

Gemmer robottens rigtige fart ud fra en afstand målt med målebånd.

**Parameter (form):** `measured` - afstand i cm, mindst 50. Svarer med indstillingerne, `400` hvis målingen ikke passer, eller `409` hvis robotten kører.

---

### GET /api/map

Kort over klippet område. Opad (`forward`) er startretningen, og 0,0 er startpunktet.

```json
{
  "cell": 10,
  "forward": -20,
  "right": -20,
  "robot": { "forward": 310, "right": 60 },
  "rows": ["0022", "0122"]
}
```

`cell` er cellernes størrelse i cm. `forward` og `right` er position af den første celle. Hver streng er én række celler, begyndende nederst: `0` ikke besøgt, `1` kørt uden kniv, `2` klippet, `3` forhindring.

---

### POST /api/settings

Opdaterer indstillinger.

**Request Body:**
```json
{
  "obstacleThreshold": 35,
  "motorCruiseSpeed": 120,
  "rowWidth": 25
}
```

Felter der udelades, beholder deres værdi. Indstillingerne gemmes i flash.

**Response:** De gemte værdier, i samme format som `GET /api/settings`. Værdier uden for det tilladte område begrænses.

---

### Manuel kørsel

Robotten stopper selv, hvis der ikke kommer en ny kommando inden for 1 sekund. Gentag derfor kommandoen, f.eks. hvert 300. ms, så længe robotten skal køre.

---

### POST /api/manual/forward

Kører motorer fremad med specificeret hastighed.

**Parameters:**
- `speed` (optional) - PWM hastighed 67-170 (default: 133)

**Example:**
```
POST /api/manual/forward
FormData: speed=200
```

**Response:**
```json
{
  "status": "forward",
  "speed": 200
}
```

---

### POST /api/manual/backward

Kører motorer baglæns med specificeret hastighed.

**Parameters:**
- `speed` (optional) - PWM hastighed 67-170 (default: 133)

**Response:**
```json
{
  "status": "backward",
  "speed": 200
}
```

---

### POST /api/manual/left

Drejer venstre med specificeret hastighed.

**Parameters:**
- `speed` (optional) - PWM hastighed 67-170 (default: 120)

**Response:**
```json
{
  "status": "left",
  "speed": 150
}
```

---

### POST /api/manual/right

Drejer højre med specificeret hastighed.

**Parameters:**
- `speed` (optional) - PWM hastighed 67-170 (default: 120)

**Response:**
```json
{
  "status": "right",
  "speed": 150
}
```

---

### POST /api/manual/stop

Stopper begge motorer øjeblikkeligt.

**Response:**
```json
{
  "status": "stopped"
}
```

---

### POST /api/manual/speed

Sætter individuel hastighed for venstre og højre motor.

**Parameters:**
- `left` (required) - Venstre motor hastighed -170 til 170
- `right` (required) - Højre motor hastighed -170 til 170

**Example:**
```
POST /api/manual/speed
FormData: left=200&right=180
```

**Response:**
```json
{
  "status": "speed_set",
  "left": 200,
  "right": 180
}
```

---

### POST /api/cutting/start

Starter klippermotor.

**Response:**
```json
{
  "status": "cutting_started"
}
```

Virker kun når robotten står stille eller køres manuelt. Gentag kommandoen hvert sekund, ellers stopper kniven efter 3 sekunder. Svarer `409`, hvis kniven er låst.

---

### POST /api/cutting/unlock

Låser kniven op. Under klipning starter den derefter automatisk. Kniven låses igen ved stop, pause, fejl, genstart og efter 5 minutter uden brug.

---

### POST /api/cutting/lock

Stopper og låser kniven.

---

### POST /api/cutting/stop

Stopper og låser klippermotor.

**Response:**
```json
{
  "status": "cutting_stopped"
}
```

---

### GET /api/current

Henter real-time strømdata fra BTS7960 motor drivers.

**Response:**
```json
{
  "leftCurrent": 12.5,
  "rightCurrent": 13.2,
  "totalCurrent": 25.7,
  "warning": false,
  "maxCurrent": 43.0,
  "warningThreshold": 35.0
}
```

**Fields:**
- `leftCurrent` - Venstre motor strøm i Ampere
- `rightCurrent` - Højre motor strøm i Ampere
- `totalCurrent` - Total strøm for begge motorer
- `warning` - true hvis strømmen overstiger warning threshold
- `maxCurrent` - Maximum driver kapacitet (43A for BTS7960)
- `warningThreshold` - Advarsel tærskel (35A)

---

## WiFi Manager Endpoints

### GET /wifi/scan

Scanner tilgængelige WiFi netværk. Svarer `202` mens scanningen kører. Spørg da igen efter et sekund.

**Response:**
```json
[
  {
    "ssid": "MyWiFi",
    "rssi": -45,
    "encryption": "Secured"
  }
]
```

---

### POST /wifi/save

Gemmer WiFi credentials (persistent i NVS flash).

**Form Data:**
- `ssid` - WiFi SSID
- `password` - WiFi password

**Response:**
```json
{
  "status": "saved"
}
```

**Note:** Robot genstarter og forbinder til WiFi.

---

### POST /wifi/reset

Nulstiller WiFi og starter captive portal.

**Response:**
```json
{
  "status": "cleared"
}
```

---

## Auto-Update Endpoints

### GET /api/update/check

Tjekker for ny firmware på GitHub.

**Response:**
```json
{
  "updateAvailable": true,
  "currentVersion": "1.0.0",
  "latestVersion": "1.0.1"
}
```

---

### POST /api/update/install

Installer update fra GitHub.

**Response:**
```json
{
  "status": "updating"
}
```

**Note:** Robot downloader og installerer automatisk, derefter genstart.

---

### GET /api/update/status

Update progress.

**Response:**
```json
{
  "status": 4,
  "progress": 67,
  "error": ""
}
```

---

### GET /api/update/version

Version info.

**Response:**
```json
{
  "current": "1.0.0",
  "latest": "1.0.1"
}
```

---

### GET /update

Viser OTA firmware update interface (manuel upload).

**Browser Interface:**
Åbn `http://robot-mower.local/update` i en browser for at uploade ny firmware.

**Response:**
HTML formular til upload af .bin firmware fil.

---

### POST /update

Uploader ny firmware til robotten (OTA update). Kræver login: brugernavn `admin` og dit OTA password.

Indeholder filnavnet `littlefs`, opdateres web interfacet i stedet for firmwaren.

**Content-Type:** `multipart/form-data`

**Form Field:**
- `update` - .bin fil med firmware eller web interface

Med `/update?more=1` genstarter robotten ikke, så den anden fil kan sendes bagefter. Fejl giver status 500.

**Response:**
```html
✅ Update Success! Robotten genstarter...
```
Eller ved fejl:
```html
❌ Update Failed! Prøv igen.
```

**Note:**
- Robotten genstarter automatisk efter succesfuld upload
- Brug Arduino IDE: Sketch → Export Compiled Binary for at generere .bin fil
- OTA password: Se `OTA_PASSWORD` i Config.h, eller definér den i Credentials.h

---

## WebSocket API

### Connection

```javascript
const ws = new WebSocket('ws://robot-mower.local/ws');
```

### Message Types

#### 1. Status Update

Sendes periodisk med robot status.

```json
{
  "type": "status",
  "data": {
    "state": "MOWING",
    "battery": { ... },
    "heading": 45.2,
    "sensors": { ... }
  }
}
```

#### 2. Sensor Data

Real-time sensor updates.

```json
{
  "type": "sensor",
  "data": {
    "left": 150.0,
    "middle": 200.0,
    "right": 180.0
  }
}
```

#### 3. Log Message

Real-time log messages.

```json
{
  "type": "log",
  "level": "INFO",
  "message": "Started mowing",
  "timestamp": 123456
}
```

### Client → Server Commands

Send kommandoer til robot:

```json
{
  "command": "start"
}
```

**Supported Commands:**
- `start` - Start mowing
- `stop` - Stop mowing
- `pause` - Pause mowing
- `calibrate` - Start calibration
- `forward` - Manual forward
- `backward` - Manual backward
- `left` - Manual left
- `right` - Manual right
- `manualStop` - Stop manual movement
- `cuttingStart` - Start cutting motor
- `cuttingStop` - Stop cutting motor

---

## Error Handling

### HTTP Error Codes

- `200 OK` - Request succesfuld
- `400 Bad Request` - Ugyldig request
- `401 Unauthorized` - Login mangler (kun `/update`)
- `404 Not Found` - Endpoint ikke fundet
- `409 Conflict` - Robotten er i fejltilstand, eller sikkerhedslåsen er aktiv
- `500 Internal Server Error` - Server fejl

### Error Response Format

```json
{
  "error": "Description of error"
}
```

---

## Rate Limiting

Ingen rate limiting implementeret, men det anbefales at:
- Ikke sende flere end 10 requests/sekund til REST API
- WebSocket updates sendes max hver 200ms

---

## CORS

CORS er ikke aktiveret per default. Hvis du vil tilgå API fra anden origin:

Tilføj i `WebServer.cpp`:
```cpp
server->on(...).setFilter(ON_STA_FILTER)
     .setAuthentication("user", "password");
```

---

## Authentication

Kun `/update` kræver login. Alle på samme netværk kan styre robotten, så brug den kun på et netværk du stoler på.

---

## JavaScript Example

```javascript
// Fetch status (with current monitoring)
async function getStatus() {
  const response = await fetch('/api/status');
  const data = await response.json();
  console.log('Robot state:', data.state);
  console.log('Battery:', data.battery.percentage + '%');
  console.log('Motor current:', data.motors.current.total + 'A');
}

// Start mowing
async function startMowing() {
  const response = await fetch('/api/start', {
    method: 'POST'
  });
  const data = await response.json();
  console.log('Started:', data.status);
}

// Manual control - forward
async function manualForward(speed = 200) {
  const formData = new FormData();
  formData.append('speed', speed);

  const response = await fetch('/api/manual/forward', {
    method: 'POST',
    body: formData
  });
  const data = await response.json();
  console.log('Moving forward:', data.speed);
}

// Get current monitoring data
async function getCurrentData() {
  const response = await fetch('/api/current');
  const data = await response.json();
  console.log('Left motor:', data.leftCurrent + 'A');
  console.log('Right motor:', data.rightCurrent + 'A');
  console.log('Total:', data.totalCurrent + 'A');
  if (data.warning) {
    console.warn('High current warning!');
  }
}

// WebSocket connection
const ws = new WebSocket('ws://' + location.host + '/ws');

ws.onmessage = function(event) {
  const message = JSON.parse(event.data);

  switch(message.type) {
    case 'status':
      updateDashboard(message.data);
      break;
    case 'sensor':
      updateSensors(message.data);
      break;
    case 'log':
      addLog(message.level, message.message);
      break;
  }
};

// Send command via WebSocket
function sendCommand(cmd) {
  ws.send(JSON.stringify({ command: cmd }));
}
```

---

## Python Example

```python
import requests
import json

BASE_URL = "http://robot-mower.local"

# Get status
response = requests.get(f"{BASE_URL}/api/status")
status = response.json()
print(f"State: {status['state']}")
print(f"Battery: {status['battery']['percentage']}%")

# Start mowing
response = requests.post(f"{BASE_URL}/api/start")
print(response.json())

# Get logs
response = requests.get(f"{BASE_URL}/api/logs?count=10")
logs = response.json()
for log in logs:
    print(f"[{log['level']}] {log['message']}")
```

---

## curl Examples

```bash
# Get status (with current data)
curl http://robot-mower.local/api/status

# Start mowing
curl -X POST http://robot-mower.local/api/start

# Stop mowing
curl -X POST http://robot-mower.local/api/stop

# Manual control - forward with speed
curl -X POST http://robot-mower.local/api/manual/forward \
  -d "speed=200"

# Manual control - turn left
curl -X POST http://robot-mower.local/api/manual/left

# Manual control - stop
curl -X POST http://robot-mower.local/api/manual/stop

# Set individual motor speeds
curl -X POST http://robot-mower.local/api/manual/speed \
  -d "left=200&right=180"

# Start cutting motor
curl -X POST http://robot-mower.local/api/cutting/start

# Stop cutting motor
curl -X POST http://robot-mower.local/api/cutting/stop

# Get current monitoring data
curl http://robot-mower.local/api/current

# Get logs
curl "http://robot-mower.local/api/logs?count=20"

# Update settings
curl -X POST http://robot-mower.local/api/settings \
  -H "Content-Type: application/json" \
  -d '{"obstacleThreshold": 35}'
```

---

## OTA Updates (Over-The-Air)

Robotten understøtter to typer OTA opdatering:

### 1. Web Upload

Upload firmware via browser:
1. Åbn `http://robot-mower.local/update` i browser
2. Vælg .bin firmware fil
3. Klik "Upload Firmware"
4. Vent på upload og automatisk genstart

### 2. ArduinoOTA

Upload direkte fra Arduino IDE:

**Opsætning i Arduino IDE:**
1. Tjek at robotten er forbundet til WiFi
2. Vælg Port: **Network Port** (robot-mower at <IP-adresse>)
3. Upload som normalt (Ctrl+U)
4. Indtast OTA password når prompted

**OTA Konfiguration:**
- Hostname: `robot-mower`
- Port: `3232`
- Password: Se `OTA_PASSWORD` i Config.h (ændres før første brug!)

**Terminal Upload (alternativ):**
```bash
# Install espota.py hvis ikke allerede installeret
python ~/.arduino15/packages/esp32/hardware/esp32/*/tools/espota.py \
  -i robot-mower.local \
  -p 3232 \
  --auth=robot2024 \
  -f RobotMower.ino.bin
```

⚠️ **VIGTIGT**:
- Ændr OTA_PASSWORD i Config.h før første brug
- Sørg for god WiFi forbindelse under OTA opdatering
- Undgå at afbryde strømmen under opdatering

---

## Notes

- Alle timestamps er i millisekunder siden boot (millis())
- Alle distance værdier er i centimeter
- Alle vinkler er i grader (0-360)
- Alle hastigheder er PWM værdier (0-255) for motorer
- Strøm værdier er i Ampere (A)
- BTS7960 current sense: 10mV/A output
- Max motor current: 43A per driver
- Current warning threshold: 35A
- WebSocket broadcast interval: 200ms
- Status update interval: 1000ms
- Current monitoring update: 100ms

