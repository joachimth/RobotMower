// Robot Mower Web Interface JavaScript

// Global variables
let ws = null;
let wsConnected = false;
let autoScroll = true;
let updateInterval = null;
let calibrationInProgress = false;
let calibrationTimer = null;

// Canvas contexts
let sensorCanvas = null;
let sensorCtx = null;
let compassCanvas = null;
let compassCtx = null;

// Initialize on page load
document.addEventListener('DOMContentLoaded', function() {
    console.log('Robot Mower Interface Loading...');

    initializeCanvas();
    initializeEventListeners();
    initializeWebSocket();
    startStatusUpdates();
    loadSettings();
    fetchLogs();
});

// Initialize canvas elements
function initializeCanvas() {
    sensorCanvas = document.getElementById('sensorCanvas');
    sensorCtx = sensorCanvas.getContext('2d');

    compassCanvas = document.getElementById('compassCanvas');
    compassCtx = compassCanvas.getContext('2d');

    // Draw initial states
    drawSensors(0, 0, 0);
    drawCompass(0);
}

// Initialize event listeners
function initializeEventListeners() {
    // Control buttons
    document.getElementById('btnStart').addEventListener('click', handleStart);
    document.getElementById('btnStop').addEventListener('click', handleStop);
    document.getElementById('btnPause').addEventListener('click', handlePause);
    document.getElementById('btnCalibrate').addEventListener('click', handleCalibrateGyro);
    document.getElementById('btnResetError').addEventListener('click', handleResetError);

    // IMU Calibration buttons
    document.getElementById('btnCalibrateGyro').addEventListener('click', handleCalibrateGyro);
    document.getElementById('btnCalibrateMag').addEventListener('click', handleCalibrateMag);
    document.getElementById('btnCalibratePerimeter').addEventListener('click', handleCalibratePerimeter);
    document.getElementById('btnPerimeterGuard').addEventListener('click', handlePerimeterGuard);
    document.getElementById('btnCancelCalibration').addEventListener('click', handleCancelCalibration);

    // Manual control buttons
    // Robotten kører kun så længe knappen holdes nede
    addHoldButton('btnForward', handleManualForward);
    addHoldButton('btnBackward', handleManualBackward);
    addHoldButton('btnLeft', handleManualLeft);
    addHoldButton('btnRight', handleManualRight);
    document.getElementById('btnManualStop').addEventListener('click', handleManualStop);

    // Manual speed control
    document.getElementById('manualSpeed').addEventListener('input', function(e) {
        document.getElementById('manualSpeedValue').textContent = e.target.value;
    });

    // Cutting motor control
    document.getElementById('btnCuttingStart').addEventListener('click', handleCuttingStart);
    document.getElementById('btnCuttingStop').addEventListener('click', handleCuttingStop);
    document.getElementById('btnBladeLock').addEventListener('click', handleBladeLock);

    // Logs controls
    document.getElementById('btnClearLogs').addEventListener('click', clearLogs);
    document.getElementById('chkAutoScroll').addEventListener('change', function(e) {
        autoScroll = e.target.checked;
    });

    // Settings
    document.getElementById('btnSaveSettings').addEventListener('click', handleSaveSettings);
    document.getElementById('btnSpeedStart').addEventListener('click', () =>
        sendCommand('/api/calibrate/speed/start', 'Måling begyndt - kør ligeud med Frem', 'Måling kunne ikke begynde'));
    document.getElementById('btnSpeedFinish').addEventListener('click', handleSpeedFinish);
    document.getElementById('motorSpeed').addEventListener('input', function(e) {
        document.getElementById('motorSpeedValue').textContent = e.target.value;
    });

    // Keyboard controls
    document.addEventListener('keydown', handleKeyboardControl);
    document.addEventListener('keyup', function(event) {
        if (event.key.startsWith('Arrow') && event.key === activeArrowKey) {
            activeArrowKey = null;
            handleManualStop();
        }
    });
    window.addEventListener('blur', function() {
        if (activeArrowKey) {
            activeArrowKey = null;
            handleManualStop();
        }
    });
}

// Kør mens knappen holdes nede, stop når den slippes
let activeArrowKey = null;

function addHoldButton(id, startHandler) {
    const button = document.getElementById(id);
    let held = false;

    button.addEventListener('pointerdown', function(event) {
        event.preventDefault();
        button.setPointerCapture(event.pointerId);
        held = true;
        startHandler();
    });

    ['pointerup', 'pointercancel', 'lostpointercapture'].forEach(function(name) {
        button.addEventListener(name, function() {
            if (held) {
                held = false;
                handleManualStop();
            }
        });
    });

    // Langt tryk på mobil må ikke åbne en menu
    button.addEventListener('contextmenu', event => event.preventDefault());
}

// Initialize WebSocket connection
function initializeWebSocket() {
    const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
    const wsUrl = `${protocol}//${window.location.host}/ws`;

    console.log('Connecting to WebSocket:', wsUrl);

    ws = new WebSocket(wsUrl);

    ws.onopen = function() {
        console.log('WebSocket connected');
        wsConnected = true;
        updateConnectionStatus(true);
        addLog('info', 'WebSocket forbundet');
    };

    ws.onclose = function() {
        console.log('WebSocket disconnected');
        wsConnected = false;
        updateConnectionStatus(false);
        addLog('warn', 'WebSocket forbindelse lukket');

        // Attempt reconnect after 5 seconds
        setTimeout(initializeWebSocket, 5000);
    };

    ws.onerror = function(error) {
        console.error('WebSocket error:', error);
        addLog('error', 'WebSocket fejl');
    };

    ws.onmessage = function(event) {
        handleWebSocketMessage(event.data);
    };
}

// Handle WebSocket messages
function handleWebSocketMessage(data) {
    try {
        const message = JSON.parse(data);

        switch(message.type) {
            case 'status':
                updateDashboard(message.data);
                break;
            case 'sensor':
                updateSensors(message.data);
                break;
            case 'log':
                addLog(message.level || 'info', message.message);
                break;
            default:
                console.log('Unknown message type:', message.type);
        }
    } catch(e) {
        console.error('Error parsing WebSocket message:', e);
    }
}

// Update connection status indicator
function updateConnectionStatus(connected) {
    const statusDot = document.getElementById('statusDot');
    const connectionText = document.getElementById('connectionText');

    if (connected) {
        statusDot.classList.add('connected');
        connectionText.textContent = 'Forbundet';
    } else {
        statusDot.classList.remove('connected');
        connectionText.textContent = 'Ikke forbundet';
    }
}

// Start periodic status updates via HTTP
function startStatusUpdates() {
    // Status kommer over WebSocket. HTTP bruges kun når den er nede.
    updateInterval = setInterval(function() {
        if (!wsConnected) {
            fetchStatus();
        }
    }, 1000);
    setInterval(fetchLogs, 3000);
    setInterval(fetchMap, 3000);
    fetchMap();
}

// Hent robottens egne log beskeder
let lastRobotLog = null; // { timestamp, message } for den nyeste viste
let fetchingLogs = false;

async function fetchLogs() {
    if (fetchingLogs) {
        return;
    }
    fetchingLogs = true;
    try {
        const response = await fetch('/api/logs?count=50');
        if (response.ok) {
            const entries = await response.json(); // Nyeste først
            let count = entries.length;
            if (lastRobotLog) {
                const seen = entries.findIndex(e =>
                    e.timestamp === lastRobotLog.timestamp && e.message === lastRobotLog.message);
                if (seen >= 0) {
                    count = seen;
                }
            }
            for (let i = count - 1; i >= 0; i--) {
                addLog(entries[i].level, 'Robot: ' + entries[i].message);
            }
            if (entries.length > 0) {
                lastRobotLog = entries[0];
            }
        }
    } catch(e) {
        console.error('Error fetching logs:', e);
    } finally {
        fetchingLogs = false;
    }
}

// Fetch status from API
async function fetchStatus() {
    try {
        const response = await fetch('/api/status');
        if (response.ok) {
            const data = await response.json();
            updateDashboard(data);
        }
    } catch(e) {
        console.error('Error fetching status:', e);
    }
}

// Update dashboard with status data
function updateDashboard(data) {
    // State
    if (data.state) {
        document.getElementById('robotState').textContent = stateText(data);
        if (data.cutting) {
            showBlade(data.cutting);
        }
        document.getElementById('btnResetError').classList.toggle('hidden', data.state !== 'ERROR');
    }

    if (data.mowing) {
        showMowing(data);
        if (window.onRobotStatus) window.onRobotStatus(data); // safety.js
    }

    // Battery
    if (data.battery && data.battery.available === false) {
        document.getElementById('batteryVoltage').textContent = 'Måles ikke';
        document.getElementById('batteryPercent').textContent = 'Batteriet måles ikke endnu';
    } else if (data.battery) {
        const voltage = data.battery.voltage.toFixed(1);
        const percentage = data.battery.percentage;

        document.getElementById('batteryVoltage').textContent = `${voltage}V`;
        document.getElementById('batteryPercent').textContent = `${percentage}%`;

        // Update battery bar
        const batteryLevel = document.getElementById('batteryLevel');
        batteryLevel.style.width = `${percentage}%`;

        // Color based on level
        if (data.battery.isCritical) {
            batteryLevel.style.background = '#f44336';
        } else if (data.battery.isLow) {
            batteryLevel.style.background = '#ff9800';
        } else {
            batteryLevel.style.background = 'linear-gradient(90deg, #f44336, #ff9800, #4CAF50)';
        }
    }

    // Heading
    if (data.heading !== undefined) {
        const heading = Math.round(data.heading);
        document.getElementById('heading').textContent = `${heading}°`;
        document.getElementById('compassHeading').textContent = heading;
        drawCompass(heading);
    }

    // IMU Status
    if (data.imu) {
        updateIMUStatus(data.imu);
    }

    // Sensors
    if (data.sensors) {
        updateSensors(data.sensors);
    }

    if (data.perimeter) {
        updatePerimeter(data.perimeter);
    }

    // Uptime
    if (data.uptime) {
        const uptimeSeconds = Math.floor(data.uptime / 1000);
        const hours = Math.floor(uptimeSeconds / 3600);
        const minutes = Math.floor((uptimeSeconds % 3600) / 60);
        const seconds = uptimeSeconds % 60;

        document.getElementById('uptime').textContent =
            `${hours.toString().padStart(2, '0')}:${minutes.toString().padStart(2, '0')}:${seconds.toString().padStart(2, '0')}`;
    }

    // Free heap
    if (data.freeHeap) {
        document.getElementById('freeHeap').textContent = Math.floor(data.freeHeap / 1024);
    }
}

// Perimeterkabel

const PERIMETER_STATES = {
    INSIDE: 'Inden for kablet',
    OUTSIDE: 'UDEN FOR kablet',
    NO_SIGNAL: 'Intet signal',
    NOT_CALIBRATED: 'Ikke kalibreret',
    DISABLED: 'Modtageren måler ikke'
};

let perimeterGuardEnabled = false;
let perimeterCalibration = null;

function updatePerimeter(perimeter) {
    const ignored = perimeter.calibrated && !perimeter.guardEnabled ? ' (kablet er slået fra)' : '';
    document.getElementById('perimeterState').textContent = (PERIMETER_STATES[perimeter.state] || perimeter.state) + ignored;

    const distance = perimeter.hasSignal && perimeter.distanceToCable < 999 ? `, ca. ${perimeter.distanceToCable} cm til kablet` : '';
    document.getElementById('perimeterSignal').textContent = `${perimeter.signalStrength}%${distance}`;
    document.getElementById('perimeterSender').textContent =
        !perimeter.senderConnected ? 'Ingen forbindelse' : (perimeter.senderRunning ? 'Sender' : `Stoppet (${perimeter.senderState})`);

    perimeterGuardEnabled = perimeter.guardEnabled;
    const guardButton = document.getElementById('btnPerimeterGuard');
    guardButton.textContent = perimeterGuardEnabled ? 'Slå kabel fra' : 'Slå kabel til';
    guardButton.disabled = !perimeter.calibrated;

    document.getElementById('btnCalibratePerimeter').disabled = perimeter.calibration === 'RUNNING';
    if (perimeterCalibration === 'RUNNING' && perimeter.calibration === 'OK') {
        addLog('info', 'Kablet er kalibreret, og robotten holder sig nu inden for det');
    } else if (perimeterCalibration === 'RUNNING' && perimeter.calibration === 'FAILED') {
        addLog('error', 'Kalibrering af kablet mislykkedes. Tænd senderen, og stil fronten 1 meter fra kablet.');
    }
    perimeterCalibration = perimeter.calibration;
}

function handleCalibratePerimeter() {
    sendCommand('/api/perimeter/calibrate', 'Kalibrerer kablet, lad robotten stå stille', 'Kablet kan ikke kalibreres');
}

function handlePerimeterGuard() {
    if (perimeterGuardEnabled && !confirm('Uden kablet kan robotten køre ud af haven. Slå kablet fra?')) {
        return;
    }
    const action = perimeterGuardEnabled ? 'disable' : 'enable';
    sendCommand(`/api/perimeter/${action}`, perimeterGuardEnabled ? 'Kablet er slået fra' : 'Kablet er slået til', 'Kablet kunne ikke ændres');
}

const STATE_NAMES = {
    IDLE: 'Klar', MANUAL: 'Manuel kørsel', CALIBRATING: 'Kalibrerer', MOWING: 'Klipper',
    TURNING: 'Vender', AVOIDING: 'Kører uden om noget', RETURNING: 'Kører hjem',
    CHARGING: 'Lader', ERROR: 'Fejl'
};
const ERROR_NAMES = {
    'Robot tilted': 'Robotten er løftet eller vippet',
    'Critical battery': 'Batteriet er fladt',
    'Critical battery voltage': 'Batteriet er fladt'
};

function stateText(data) {
    const name = STATE_NAMES[data.state] || data.state;
    return data.error ? `${name}: ${ERROR_NAMES[data.error] || data.error}` : name;
}

// Klipningens fremdrift, og hvad brugeren skal vide lige nu
let mowingNow = false;

function showMowing(data) {
    const mowing = data.mowing;
    const locked = data.cutting && data.cutting.safetyLocked;
    mowingNow = ['MOWING', 'TURNING', 'AVOIDING'].includes(data.state);

    let hint = mowing.note || '';
    if (mowing.startsIn > 0) {
        hint = `Går i gang om ${mowing.startsIn} sekunder. Hold afstand!`;
    } else if (mowingNow && locked) {
        hint = 'Kører uden at klippe, fordi kniven er låst.';
    } else if (data.state === 'IDLE' && locked && !hint) {
        hint = 'Kniven er låst. Lås den op under Manuel Kontrol, hvis der skal klippes.';
    }
    document.getElementById('mowingHint').textContent = hint;
    document.getElementById('btnStart').textContent = mowing.paused ? 'Fortsæt' : 'Start';

    const minutes = Math.floor(mowing.seconds / 60);
    document.getElementById('mowingProgress').style.width = `${mowing.percent}%`;
    document.getElementById('mowingRow').textContent = mowing.active ? `${mowing.row} af ${mowing.rows}` : '-';
    document.getElementById('mowingPass').textContent = mowing.active ? `${mowing.pass} af ${mowing.passes}` : '-';
    document.getElementById('mowingArea').textContent = `ca. ${mowing.areaM2.toFixed(0)} m²`;
    document.getElementById('mowingTime').textContent = `${minutes}:${(mowing.seconds % 60).toString().padStart(2, '0')}`;
    document.getElementById('tripDistance').textContent = Math.abs(Math.round(data.tripCm));
}

// Kort over klippet område
const MAP_COLORS = { 1: '#5b6b5c', 2: '#4CAF50', 3: '#f44336' };
let mapLoaded = false;
let fetchingMap = false;

async function fetchMap() {
    // Hent kun igen mens kortet ændrer sig
    if (fetchingMap || (mapLoaded && !mowingNow)) {
        return;
    }
    fetchingMap = true;
    try {
        const response = await fetch('/api/map');
        if (response.ok) {
            drawMap(await response.json());
            mapLoaded = true;
        }
    } catch(e) {
        console.error('Error fetching map:', e);
    } finally {
        fetchingMap = false;
    }
}

function drawMap(map) {
    const canvas = document.getElementById('mapCanvas');
    const ctx = canvas.getContext('2d');
    ctx.fillStyle = '#1a1a1a';
    ctx.fillRect(0, 0, canvas.width, canvas.height);

    if (map.rows.length === 0) {
        ctx.fillStyle = '#888';
        ctx.font = '16px Arial';
        ctx.textAlign = 'center';
        ctx.fillText('Kortet tegnes, når robotten klipper', canvas.width / 2, canvas.height / 2);
        return;
    }

    const rows = map.rows.length, cols = map.rows[0].length;
    const size = Math.min((canvas.width - 20) / cols, (canvas.height - 20) / rows, 24);
    const left = (canvas.width - cols * size) / 2;
    const bottom = (canvas.height + rows * size) / 2;

    map.rows.forEach((cells, row) => {
        for (let col = 0; col < cols; col++) {
            const color = MAP_COLORS[cells[col]];
            if (color) {
                ctx.fillStyle = color;
                ctx.fillRect(left + col * size, bottom - (row + 1) * size, size + 0.5, size + 0.5);
            }
        }
    });

    ctx.fillStyle = '#fff';
    ctx.beginPath();
    ctx.arc(left + (map.robot.right - map.right) / map.cell * size,
            bottom - (map.robot.forward - map.forward) / map.cell * size, 6, 0, 2 * Math.PI);
    ctx.fill();
}

async function handleSpeedFinish() {
    const measured = Number(document.getElementById('measuredDistance').value);
    try {
        const response = await fetch('/api/calibrate/speed/finish', {
            method: 'POST',
            headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
            body: `measured=${measured}`
        });
        const data = await response.json();
        if (response.ok) {
            document.getElementById('cruiseSpeed').textContent = data.cruiseCmPerSec.toFixed(1);
            addLog('info', `Farten er målt til ${data.cruiseCmPerSec.toFixed(1)} cm/s`);
        } else {
            addLog('error', data.error);
        }
    } catch(e) {
        addLog('error', 'Farten blev ikke gemt: ' + e.message);
    }
}

// Update sensor visualization
function updateSensors(sensors) {
    const left = sensors.left || 0;
    const middle = sensors.middle || 0;
    const right = sensors.right || 0;

    document.getElementById('sensorLeft').textContent = Math.round(left);
    document.getElementById('sensorMiddle').textContent = Math.round(middle);
    document.getElementById('sensorRight').textContent = Math.round(right);

    drawSensors(left, middle, right);
}

// Draw sensor visualization
function drawSensors(left, middle, right) {
    const ctx = sensorCtx;
    const width = sensorCanvas.width;
    const height = sensorCanvas.height;

    // Clear canvas
    ctx.fillStyle = '#1a1a1a';
    ctx.fillRect(0, 0, width, height);

    // Robot position (center bottom)
    const robotX = width / 2;
    const robotY = height - 30;
    const robotSize = 30;

    // Draw robot
    ctx.fillStyle = '#4CAF50';
    ctx.fillRect(robotX - robotSize/2, robotY - robotSize/2, robotSize, robotSize);

    // Draw sensor beams
    const maxDistance = 200; // cm
    const scale = (height - 50) / maxDistance;

    // Left sensor
    drawSensorBeam(ctx, robotX - 15, robotY - 10, -30, left, scale);

    // Middle sensor
    drawSensorBeam(ctx, robotX, robotY - 15, 0, middle, scale);

    // Right sensor
    drawSensorBeam(ctx, robotX + 15, robotY - 10, 30, right, scale);
}

// Draw individual sensor beam
function drawSensorBeam(ctx, x, y, angle, distance, scale) {
    const maxDist = 200;
    const dist = Math.min(distance, maxDist);
    const length = dist * scale;

    const angleRad = (angle - 90) * Math.PI / 180;
    const endX = x + Math.cos(angleRad) * length;
    const endY = y + Math.sin(angleRad) * length;

    // Color based on distance
    let color;
    if (dist < 30) {
        color = '#f44336'; // Red - obstacle close
    } else if (dist < 50) {
        color = '#ff9800'; // Orange - warning
    } else {
        color = '#4CAF50'; // Green - clear
    }

    ctx.strokeStyle = color;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(x, y);
    ctx.lineTo(endX, endY);
    ctx.stroke();

    // Draw obstacle marker if detected
    if (dist > 0 && dist < maxDist) {
        ctx.fillStyle = color;
        ctx.beginPath();
        ctx.arc(endX, endY, 5, 0, 2 * Math.PI);
        ctx.fill();
    }
}

// Draw compass
function drawCompass(heading) {
    const ctx = compassCtx;
    const width = compassCanvas.width;
    const height = compassCanvas.height;
    const centerX = width / 2;
    const centerY = height / 2;
    const radius = Math.min(width, height) / 2 - 20;

    // Clear canvas
    ctx.fillStyle = '#1a1a1a';
    ctx.fillRect(0, 0, width, height);

    // Draw compass circle
    ctx.strokeStyle = '#404040';
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.arc(centerX, centerY, radius, 0, 2 * Math.PI);
    ctx.stroke();

    // Draw cardinal directions
    ctx.fillStyle = '#888';
    ctx.font = '14px Arial';
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';

    ctx.fillText('N', centerX, centerY - radius - 10);
    ctx.fillText('S', centerX, centerY + radius + 10);
    ctx.fillText('Ø', centerX + radius + 10, centerY);
    ctx.fillText('V', centerX - radius - 10, centerY);

    // Draw heading arrow
    const headingRad = (heading - 90) * Math.PI / 180;
    const arrowX = centerX + Math.cos(headingRad) * (radius - 10);
    const arrowY = centerY + Math.sin(headingRad) * (radius - 10);

    ctx.strokeStyle = '#4CAF50';
    ctx.fillStyle = '#4CAF50';
    ctx.lineWidth = 3;
    ctx.beginPath();
    ctx.moveTo(centerX, centerY);
    ctx.lineTo(arrowX, arrowY);
    ctx.stroke();

    // Arrow head
    ctx.beginPath();
    ctx.arc(arrowX, arrowY, 6, 0, 2 * Math.PI);
    ctx.fill();
}

// Add log entry
function addLog(level, message) {
    const logsContainer = document.getElementById('logs');
    const logEntry = document.createElement('div');
    logEntry.className = `log-entry ${level.toLowerCase()}`;

    const timestamp = new Date().toLocaleTimeString();
    logEntry.textContent = `[${timestamp}] [${level.toUpperCase()}] ${message}`;

    logsContainer.appendChild(logEntry);

    // Auto-scroll if enabled
    if (autoScroll) {
        logsContainer.scrollTop = logsContainer.scrollHeight;
    }

    // Limit log entries to 100
    while (logsContainer.children.length > 100) {
        logsContainer.removeChild(logsContainer.firstChild);
    }
}

// Clear logs
function clearLogs() {
    document.getElementById('logs').innerHTML = '';
    addLog('info', 'Logs ryddet');
}

// Control button handlers
async function sendCommand(url, successText, errorText) {
    try {
        const response = await fetch(url, { method: 'POST' });
        if (response.ok) {
            addLog('info', successText);
        } else {
            const data = await response.json().catch(() => ({}));
            addLog('error', `${errorText}: ${data.error || response.status}`);
        }
    } catch(e) {
        addLog('error', `${errorText}: ${e.message}`);
    }
}

function handleStart() { sendCommand('/api/start', 'Start kommando sendt', 'Fejl ved start'); }
function handleStop() {
    driveId++; // Stop også en manuel kørsel der er i gang
    driving = false;
    cuttingId++;
    sendCommand('/api/stop', 'Stop kommando sendt', 'Fejl ved stop');
}
function handlePause() { sendCommand('/api/pause', 'Pause kommando sendt', 'Fejl ved pause'); }
function handleResetError() { sendCommand('/api/reset-error', 'Fejl nulstillet', 'Kunne ikke nulstille fejl'); }

function showSettings(data) {
    document.getElementById('obstacleThreshold').value = data.obstacleThreshold;
    document.getElementById('rowWidth').value = data.rowWidth;
    document.getElementById('motorSpeed').value = data.motorCruiseSpeed;
    document.getElementById('motorSpeedValue').textContent = data.motorCruiseSpeed;
    document.getElementById('fieldLength').value = data.fieldLength / 100;
    document.getElementById('fieldWidth').value = data.fieldWidth / 100;
    document.getElementById('fieldLeft').value = String(data.fieldLeft);
    document.getElementById('crossPass').checked = data.crossPass;
    document.getElementById('maxMinutes').value = data.maxMinutes;
    document.getElementById('cruiseSpeed').textContent = data.cruiseCmPerSec.toFixed(1);
}

async function loadSettings() {
    try {
        const response = await fetch('/api/settings');
        if (response.ok) {
            showSettings(await response.json());
        }
    } catch(e) {
        addLog('error', 'Kunne ikke hente indstillinger');
    }
}

// Save settings
async function handleSaveSettings() {
    const body = {
        obstacleThreshold: Number(document.getElementById('obstacleThreshold').value),
        rowWidth: Number(document.getElementById('rowWidth').value),
        motorCruiseSpeed: Number(document.getElementById('motorSpeed').value),
        fieldLength: Math.round(Number(document.getElementById('fieldLength').value) * 100),
        fieldWidth: Math.round(Number(document.getElementById('fieldWidth').value) * 100),
        fieldLeft: document.getElementById('fieldLeft').value === 'true',
        crossPass: document.getElementById('crossPass').checked,
        maxMinutes: Number(document.getElementById('maxMinutes').value)
    };

    try {
        const response = await fetch('/api/settings', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify(body)
        });

        if (response.ok) {
            showSettings(await response.json()); // Robotten kan have begrænset værdierne
            addLog('info', 'Indstillinger gemt');
        } else {
            addLog('error', 'Indstillinger blev ikke gemt');
        }
    } catch(e) {
        addLog('error', 'Fejl ved gem indstillinger');
    }
}

// Manual Control Functions

const DRIVE_NAMES = {
    forward: 'Kører fremad',
    backward: 'Kører tilbage',
    left: 'Drejer til venstre',
    right: 'Drejer til højre'
};
const DRIVE_REPEAT_MS = 300; // Robotten stopper selv efter 1 sekund uden kommando

let driveId = 0; // Skifter ved hver ny kørsel eller stop
let driving = false;

async function sendDrive(action, speed) {
    const response = await fetch(`/api/manual/${action}`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: `speed=${speed}`,
        signal: AbortSignal.timeout(2000)
    });
    if (!response.ok) {
        const data = await response.json().catch(() => ({}));
        throw new Error(data.error || `HTTP ${response.status}`);
    }
}

async function startDriving(action) {
    const id = ++driveId;
    driving = true;
    const speed = document.getElementById('manualSpeed').value;
    addLog('info', `${DRIVE_NAMES[action]} med hastighed ${speed}`);

    try {
        while (id === driveId) {
            await sendDrive(action, speed);
            if (id !== driveId) {
                break;
            }
            await new Promise(resolve => setTimeout(resolve, DRIVE_REPEAT_MS));
        }
    } catch(e) {
        addLog('error', 'Fejl ved manuel kørsel: ' + e.message);
        if (id === driveId) {
            driveId++;
            driving = false;
        }
    }

    // En kommando der var undervejs kan være nået frem efter stop
    if (!driving) {
        fetch('/api/manual/stop', { method: 'POST' }).catch(() => {});
    }
}

function handleManualForward() { startDriving('forward'); }
function handleManualBackward() { startDriving('backward'); }
function handleManualLeft() { startDriving('left'); }
function handleManualRight() { startDriving('right'); }

async function handleManualStop() {
    driveId++;
    driving = false;
    try {
        const response = await fetch('/api/manual/stop', { method: 'POST' });
        if (response.ok) {
            addLog('info', 'Stoppet');
        } else {
            addLog('error', 'Fejl ved stop kommando');
        }
    } catch(e) {
        addLog('error', 'Fejl ved stop kommando: ' + e.message);
    }
}

const CUTTING_REPEAT_MS = 1000; // Robotten stopper selv kniven efter 3 sekunder uden kommando
let cuttingId = 0;
let bladeLocked = true;

async function handleCuttingStart() {
    const id = ++cuttingId;
    let started = false;

    while (id === cuttingId) {
        try {
            const response = await fetch('/api/cutting/start', {
                method: 'POST',
                signal: AbortSignal.timeout(2000)
            });
            if (id !== cuttingId) {
                return;
            }
            if (!response.ok) {
                const data = await response.json().catch(() => ({}));
                addLog(started ? 'warn' : 'error', 'Klippemotor kører ikke: ' + (data.error || response.status));
                return;
            }
            if (!started) {
                addLog('info', 'Klippemotor startet');
                started = true;
            }
        } catch(e) {
            // Start ikke kniven igen af sig selv når forbindelsen kommer tilbage
            addLog('error', 'Ingen kontakt - kniven stopper selv: ' + e.message);
            return;
        }
        await new Promise(resolve => setTimeout(resolve, CUTTING_REPEAT_MS));
    }
}

function handleCuttingStop() {
    cuttingId++;
    sendCommand('/api/cutting/stop', 'Kniven er stoppet og låst', 'Fejl ved stop af klippemotor');
}

function handleBladeLock() {
    if (!bladeLocked) {
        handleCuttingStop();
        return;
    }
    if (confirm('Lås kniven op? Den starter, når du trykker Start. Hold mennesker og dyr væk.')) {
        sendCommand('/api/cutting/unlock', 'Kniven er låst op', 'Kniven kunne ikke låses op');
    }
}

function showBlade(cutting) {
    bladeLocked = cutting.safetyLocked;
    document.getElementById('bladeStatus').textContent =
        cutting.running ? 'Kører' : (bladeLocked ? 'Låst' : 'Låst op');
    document.getElementById('btnBladeLock').textContent = bladeLocked ? 'Lås kniven op' : 'Lås kniven';
}

// Keyboard Control Handler
function handleKeyboardControl(event) {
    // Prevent keyboard control if typing in an input field
    if (event.target.tagName === 'INPUT' || event.target.tagName === 'SELECT' || event.target.tagName === 'TEXTAREA') {
        return;
    }

    if (event.key.startsWith('Arrow')) {
        event.preventDefault();
        if (event.repeat) {
            return; // Tasten holdes stadig nede
        }
        activeArrowKey = event.key;
    }

    switch(event.key) {
        case 'ArrowUp':
            event.preventDefault();
            handleManualForward();
            break;
        case 'ArrowDown':
            event.preventDefault();
            handleManualBackward();
            break;
        case 'ArrowLeft':
            event.preventDefault();
            handleManualLeft();
            break;
        case 'ArrowRight':
            event.preventDefault();
            handleManualRight();
            break;
        case ' ':
            event.preventDefault();
            handleManualStop();
            break;
    }
}

// ========== IMU Kalibrering Funktioner ==========

// Update IMU status badges
function updateIMUStatus(imu) {
    const magStatus = document.getElementById('magStatus');
    const gyroStatus = document.getElementById('gyroStatus');

    // Magnetometer status
    if (!imu.hasMagnetometer) {
        magStatus.textContent = 'Ikke fundet';
        magStatus.className = 'status-badge status-error';
    } else if (imu.magCalibrated) {
        magStatus.textContent = 'Kalibreret';
        magStatus.className = 'status-badge status-ok';
    } else {
        magStatus.textContent = 'Ikke kalibreret';
        magStatus.className = 'status-badge status-warning';
    }

    // Gyro status
    if (imu.gyroCalibrated) {
        gyroStatus.textContent = 'Kalibreret';
        gyroStatus.className = 'status-badge status-ok';
    } else {
        gyroStatus.textContent = 'Ikke kalibreret';
        gyroStatus.className = 'status-badge status-warning';
    }

    // Disable mag calibration button if no magnetometer
    const btnCalibrateMag = document.getElementById('btnCalibrateMag');
    if (!imu.hasMagnetometer) {
        btnCalibrateMag.disabled = true;
        btnCalibrateMag.title = 'Magnetometer ikke tilgængelig';
    } else {
        btnCalibrateMag.disabled = false;
        btnCalibrateMag.title = '';
    }
}

// Handle Gyro Calibration
async function handleCalibrateGyro() {
    if (calibrationInProgress) return;

    showCalibrationModal(
        'Gyro Kalibrering',
        'Hold robotten HELT STILLE under kalibreringen!',
        5 // 5 sekunder for gyro
    );

    try {
        const response = await fetch('/api/calibrate', { method: 'POST' });
        if (response.ok) {
            addLog('info', 'Gyro kalibrering startet');
        } else {
            const data = await response.json().catch(() => ({}));
            hideCalibrationModal();
            addLog('error', data.error || 'Fejl ved start af gyro kalibrering');
        }
    } catch(e) {
        hideCalibrationModal();
        addLog('error', 'Fejl ved gyro kalibrering: ' + e.message);
    }
}

// Handle Magnetometer Calibration
async function handleCalibrateMag() {
    if (calibrationInProgress) return;

    showCalibrationModal(
        'Magnetometer Kalibrering',
        'ROTER robotten LANGSOMT i ALLE retninger!\n\nDrej 360° vandret, og vip den frem/tilbage og side til side for at dække alle orienteringer.',
        30 // 30 sekunder for magnetometer
    );

    try {
        const response = await fetch('/api/calibrate/mag', { method: 'POST' });
        const data = await response.json();

        if (response.ok) {
            addLog('info', 'Magnetometer kalibrering startet - roter robotten!');
        } else {
            hideCalibrationModal();
            addLog('error', data.error || 'Fejl ved start af magnetometer kalibrering');
        }
    } catch(e) {
        hideCalibrationModal();
        addLog('error', 'Fejl ved magnetometer kalibrering: ' + e.message);
    }
}

// Handle Cancel Calibration
function handleCancelCalibration() {
    hideCalibrationModal();
    addLog('info', 'Vinduet er lukket, men robotten gør kalibreringen færdig');
}

// Show Calibration Modal with progress
function showCalibrationModal(title, instructions, durationSec) {
    calibrationInProgress = true;

    document.getElementById('calModalTitle').textContent = title;
    document.getElementById('calInstructions').textContent = instructions;
    document.getElementById('calProgressFill').style.width = '0%';
    document.getElementById('calProgressText').textContent = '0%';
    document.getElementById('calStatusText').textContent = 'Kalibrering i gang...';
    document.getElementById('calibrationModal').classList.remove('hidden');

    // Start progress timer
    let elapsed = 0;
    const intervalMs = 100;
    const totalMs = durationSec * 1000;

    calibrationTimer = setInterval(() => {
        elapsed += intervalMs;
        const progress = Math.min(100, Math.round((elapsed / totalMs) * 100));

        document.getElementById('calProgressFill').style.width = progress + '%';
        document.getElementById('calProgressText').textContent = progress + '%';

        // Update status text
        const remaining = Math.ceil((totalMs - elapsed) / 1000);
        if (remaining > 0) {
            document.getElementById('calStatusText').textContent =
                `Kalibrering i gang... ${remaining} sekunder tilbage`;
        }

        if (elapsed >= totalMs) {
            clearInterval(calibrationTimer);
            document.getElementById('calStatusText').textContent = 'Færdig - se resultatet i loggen';

            // Auto-hide after 2 seconds
            setTimeout(() => {
                hideCalibrationModal();
            }, 2000);
        }
    }, intervalMs);
}

// Hide Calibration Modal
function hideCalibrationModal() {
    calibrationInProgress = false;

    if (calibrationTimer) {
        clearInterval(calibrationTimer);
        calibrationTimer = null;
    }

    document.getElementById('calibrationModal').classList.add('hidden');
}
