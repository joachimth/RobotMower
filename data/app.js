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
    document.getElementById('btnCalibrate').addEventListener('click', handleCalibrate);

    // IMU Calibration buttons
    document.getElementById('btnCalibrateGyro').addEventListener('click', handleCalibrateGyro);
    document.getElementById('btnCalibrateMag').addEventListener('click', handleCalibrateMag);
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

    // Logs controls
    document.getElementById('btnClearLogs').addEventListener('click', clearLogs);
    document.getElementById('chkAutoScroll').addEventListener('change', function(e) {
        autoScroll = e.target.checked;
    });

    // Settings
    document.getElementById('btnSaveSettings').addEventListener('click', handleSaveSettings);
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
    updateInterval = setInterval(fetchStatus, 1000); // Every 1 second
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
        document.getElementById('robotState').textContent = data.state;
    }

    // Battery
    if (data.battery) {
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
    ctx.fillText('E', centerX + radius + 10, centerY);
    ctx.fillText('W', centerX - radius - 10, centerY);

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
async function handleStart() {
    try {
        const response = await fetch('/api/start', { method: 'POST' });
        if (response.ok) {
            addLog('info', 'Start kommando sendt');
        }
    } catch(e) {
        addLog('error', 'Fejl ved start kommando');
    }
}

async function handleStop() {
    try {
        const response = await fetch('/api/stop', { method: 'POST' });
        if (response.ok) {
            addLog('info', 'Stop kommando sendt');
        }
    } catch(e) {
        addLog('error', 'Fejl ved stop kommando');
    }
}

async function handlePause() {
    try {
        const response = await fetch('/api/pause', { method: 'POST' });
        if (response.ok) {
            addLog('info', 'Pause kommando sendt');
        }
    } catch(e) {
        addLog('error', 'Fejl ved pause kommando');
    }
}

async function handleCalibrate() {
    try {
        const response = await fetch('/api/calibrate', { method: 'POST' });
        if (response.ok) {
            addLog('info', 'Kalibrering startet');
        }
    } catch(e) {
        addLog('error', 'Fejl ved kalibrering');
    }
}

// Save settings
async function handleSaveSettings() {
    const settings = {
        obstacleThreshold: document.getElementById('obstacleThreshold').value,
        rowWidth: document.getElementById('rowWidth').value,
        motorSpeed: document.getElementById('motorSpeed').value
    };

    try {
        const response = await fetch('/api/settings', {
            method: 'POST',
            headers: {
                'Content-Type': 'application/json'
            },
            body: JSON.stringify(settings)
        });

        if (response.ok) {
            addLog('info', 'Indstillinger gemt');
        }
    } catch(e) {
        addLog('error', 'Fejl ved gem indstillinger');
    }
}

// Manual Control Functions

async function handleManualForward() {
    const speed = document.getElementById('manualSpeed').value;
    try {
        const response = await fetch('/api/manual/forward', {
            method: 'POST',
            headers: {
                'Content-Type': 'application/x-www-form-urlencoded'
            },
            body: `speed=${speed}`
        });

        if (response.ok) {
            addLog('info', `Kører fremad med hastighed ${speed}`);
        } else {
            addLog('error', 'Fejl ved fremad kommando');
        }
    } catch(e) {
        addLog('error', 'Fejl ved fremad kommando: ' + e.message);
    }
}

async function handleManualBackward() {
    const speed = document.getElementById('manualSpeed').value;
    try {
        const response = await fetch('/api/manual/backward', {
            method: 'POST',
            headers: {
                'Content-Type': 'application/x-www-form-urlencoded'
            },
            body: `speed=${speed}`
        });

        if (response.ok) {
            addLog('info', `Kører tilbage med hastighed ${speed}`);
        } else {
            addLog('error', 'Fejl ved tilbage kommando');
        }
    } catch(e) {
        addLog('error', 'Fejl ved tilbage kommando: ' + e.message);
    }
}

async function handleManualLeft() {
    const speed = document.getElementById('manualSpeed').value;
    try {
        const response = await fetch('/api/manual/left', {
            method: 'POST',
            headers: {
                'Content-Type': 'application/x-www-form-urlencoded'
            },
            body: `speed=${speed}`
        });

        if (response.ok) {
            addLog('info', `Drejer til venstre med hastighed ${speed}`);
        } else {
            addLog('error', 'Fejl ved venstre kommando');
        }
    } catch(e) {
        addLog('error', 'Fejl ved venstre kommando: ' + e.message);
    }
}

async function handleManualRight() {
    const speed = document.getElementById('manualSpeed').value;
    try {
        const response = await fetch('/api/manual/right', {
            method: 'POST',
            headers: {
                'Content-Type': 'application/x-www-form-urlencoded'
            },
            body: `speed=${speed}`
        });

        if (response.ok) {
            addLog('info', `Drejer til højre med hastighed ${speed}`);
        } else {
            addLog('error', 'Fejl ved højre kommando');
        }
    } catch(e) {
        addLog('error', 'Fejl ved højre kommando: ' + e.message);
    }
}

async function handleManualStop() {
    try {
        const response = await fetch('/api/manual/stop', {
            method: 'POST'
        });

        if (response.ok) {
            addLog('info', 'Stoppet');
        } else {
            addLog('error', 'Fejl ved stop kommando');
        }
    } catch(e) {
        addLog('error', 'Fejl ved stop kommando: ' + e.message);
    }
}

async function handleCuttingStart() {
    try {
        const response = await fetch('/api/cutting/start', {
            method: 'POST'
        });

        if (response.ok) {
            addLog('info', 'Klippemotor startet');
        } else {
            addLog('error', 'Fejl ved start af klippemotor');
        }
    } catch(e) {
        addLog('error', 'Fejl ved start af klippemotor: ' + e.message);
    }
}

async function handleCuttingStop() {
    try {
        const response = await fetch('/api/cutting/stop', {
            method: 'POST'
        });

        if (response.ok) {
            addLog('info', 'Klippemotor stoppet');
        } else {
            addLog('error', 'Fejl ved stop af klippemotor');
        }
    } catch(e) {
        addLog('error', 'Fejl ved stop af klippemotor: ' + e.message);
    }
}

// Keyboard Control Handler
function handleKeyboardControl(event) {
    // Prevent keyboard control if typing in an input field
    if (event.target.tagName === 'INPUT' || event.target.tagName === 'TEXTAREA') {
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
            hideCalibrationModal();
            addLog('error', 'Fejl ved start af gyro kalibrering');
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
    addLog('info', 'Kalibrering afbrudt af bruger');
    // Note: Kalibrering på ESP32 fortsætter, men UI lukkes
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
            document.getElementById('calStatusText').textContent = 'Kalibrering færdig!';

            // Auto-hide after 2 seconds
            setTimeout(() => {
                hideCalibrationModal();
                addLog('info', 'Kalibrering gennemført');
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
