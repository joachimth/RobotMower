// Robotklipperens webinterface. Al styring går gennem HTTP, og status kommer
// over WebSocket, eller over HTTP når den er nede.

const $ = id => document.getElementById(id);

const MOWING_STATES = ['MOWING', 'TURNING', 'AVOIDING'];
const STALE_MS = 5000;      // Ældre status end det er ikke til at stole på

let status = null;          // Seneste status fra robotten
let lastStatusTime = 0;
let settings = null;
let historyEntries = [];
let currentView = 'klip';

// ============================================================================
// FORBINDELSE
// ============================================================================

let socket = null;
let reconnectTimer = null;

function connect() {
    clearTimeout(reconnectTimer);
    if (socket && socket.readyState <= WebSocket.OPEN) {
        return;
    }
    socket = new WebSocket(`ws://${location.host}/ws`);
    socket.onmessage = event => {
        const message = JSON.parse(event.data);
        if (message.type === 'status') {
            receiveStatus(message.data);
        }
    };
    socket.onclose = () => {
        socket = null;
        clearTimeout(reconnectTimer);
        reconnectTimer = setTimeout(connect, 3000);
    };
}

function isOffline() {
    return Date.now() - lastStatusTime > STALE_MS;
}

function showConnection() {
    const offline = isOffline();
    document.body.classList.toggle('offline', offline);
    $('connection').classList.toggle('lost', offline && lastStatusTime > 0);
    $('connection').textContent = !offline ? 'Forbundet' :
        lastStatusTime ? `Ingen kontakt siden ${clock(new Date(lastStatusTime))}` : 'Forbinder';
    if (status) {
        showButtons();
    }
}

/** Kald robotten. Giver svaret, eller kaster en fejl med en tekst til brugeren. */
async function request(url, form, timeout = 4000) {
    const options = { signal: AbortSignal.timeout(timeout) };
    if (form !== undefined) {
        options.method = 'POST';
        options.body = new URLSearchParams(form || {});
    }
    let response;
    try {
        response = await fetch(url, options);
    } catch (e) {
        throw new Error('Ingen kontakt med robotten');
    }
    const data = await response.json().catch(() => ({}));
    if (response.status === 401) {
        fetchAccess();
    }
    if (!response.ok) {
        throw new Error(API_ERRORS[data.error] || data.error || `Robotten svarede ${response.status}`);
    }
    return data;
}

const API_ERRORS = {
    'Robot in ERROR state - reset the error first': 'Nulstil fejlen først',
    'Stop the robot first': 'Stop robotten først',
    'Calibrate the perimeter wire first': 'Kalibrér kablet først',
    'Perimeter receiver gives no measurements': 'Modtageren måler ikke noget',
    'No perimeter signal - cannot return to base': 'Der er intet signal fra kablet',
    'No magnetometer detected': 'Robotten har ikke noget kompas'
};

/** Send en kommando, og fortæl hvordan det gik */
async function command(url, form, success) {
    try {
        const data = await request(url, form || null);
        if (success) {
            toast(success);
        }
        refreshStatus();
        return data;
    } catch (e) {
        toast(e.message);
        return null;
    }
}

let toastTimer = null;

function toast(text) {
    $('toast').textContent = text;
    $('toast').classList.add('show');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => $('toast').classList.remove('show'), 4000);
}

async function refreshStatus() {
    try {
        receiveStatus(await request('/api/status'));
    } catch (e) {
        showConnection();
    }
}

// ============================================================================
// STATUS
// ============================================================================

const STATE_NAMES = {
    IDLE: 'Klar', MANUAL: 'Du kører selv', CALIBRATING: 'Kalibrerer', MOWING: 'Klipper',
    TURNING: 'Vender', AVOIDING: 'Kører uden om noget', RETURNING: 'Følger kablet hjem',
    CHARGING: 'Lader', ERROR: 'Stoppet'
};
const WIRE_STATES = {
    INSIDE: 'Inden for kablet', OUTSIDE: 'Uden for kablet', NO_SIGNAL: 'Intet signal',
    NOT_CALIBRATED: 'Ikke kalibreret', DISABLED: 'Modtageren måler ikke'
};

function clock(date) {
    return date.toLocaleTimeString('da-DK', { hour: '2-digit', minute: '2-digit' });
}

function duration(minutes) {
    minutes = Math.round(minutes);
    return minutes < 60 ? `${minutes} min` : `${Math.floor(minutes / 60)} t ${minutes % 60} min`;
}

function meters(cm) {
    return (Math.abs(cm) / 100).toFixed(1).replace('.', ',') + ' m';
}

const isMowing = () => MOWING_STATES.includes(status.state);
const isBusy = () => isMowing() || status.state === 'RETURNING' || status.state === 'CALIBRATING';

function receiveStatus(data) {
    const before = status;
    status = data;
    lastStatusTime = Date.now();

    showConnection();
    showError();
    showState();
    showDetails();
    showSetup();
    if ($('startDialog').open) {
        showStartDialog();
    }

    const placing = job => Boolean(job) && !job.canContinueHere;
    const jobChanged = !before || !before.mowing.job !== !data.mowing.job ||
        placing(before.mowing.job) !== placing(data.mowing.job) || MOWING_STATES.includes(before.state) !== isMowing();
    if (jobChanged) {
        fetchMap();
        fetchHistory();
    }
    if (before && before.uptime > data.uptime) {
        sendClock(); // Robotten er genstartet, og uret er gået i stå
    }
    if (window.onRobotStatus) {
        window.onRobotStatus(data);
    }
}

function showError() {
    const error = status.state === 'ERROR' ? status.error || 'Ukendt fejl' : '';
    $('errorCard').classList.toggle('hidden', !error);
    if (!error || $('errorCard').dataset.error === error) {
        return;
    }
    $('errorCard').dataset.error = error;
    const help = errorHelp(error);
    $('errorTitle').textContent = help.title;
    $('errorSteps').replaceChildren(...help.steps.map(text => element('li', text)));
    $('errorRaw').textContent = help.title === error ? '' : `Robottens egen besked: ${error}`;
}

function element(tag, text, className) {
    const node = document.createElement(tag);
    node.textContent = text;
    if (className) {
        node.className = className;
    }
    return node;
}

function showState() {
    const { mowing, cutting } = status;
    const job = mowing.job;
    const active = isMowing();
    let title = STATE_NAMES[status.state] || status.state;
    let detail = '';

    if (mowing.startsIn > 0) {
        title = `Går i gang om ${mowing.startsIn}`;
        detail = cutting.safetyLocked ? 'Kniven er låst.' : 'Hold afstand. Kniven starter.';
    } else if (active) {
        detail = `Række ${mowing.row} af ${mowing.rows}` + (mowing.passes > 1 ? `, omgang ${mowing.pass} af ${mowing.passes}` : '');
        if (cutting.safetyLocked) {
            title = 'Prøvekører';
            detail += '. Kniven er låst.';
        }
    } else if (job) {
        title = status.state === 'IDLE' ? 'Holder pause' : title;
        detail = `${stopReason(job.reason)} ${job.percent}% er klippet.`;
    } else if (status.state === 'IDLE' && mowing.note) {
        title = mowing.note === 'Feltet er færdigt' ? 'Færdig' : title;
        detail = mowing.note === 'Feltet er færdigt' ? 'Hele plænen er kørt igennem.' : stopReason(mowing.note);
    } else if (status.state === 'RETURNING') {
        detail = 'Tryk Stop, når den er hjemme.';
    }

    $('robotState').textContent = title;
    $('stateDetail').textContent = detail;

    const percent = active ? mowing.percent : job ? job.percent : 0;
    const seconds = active || !job ? mowing.seconds : job.seconds;
    $('progress').classList.toggle('hidden', !active && !job);
    $('progressFill').style.width = `${percent}%`;
    $('mowingArea').textContent = `${Math.round(mowing.areaM2)} m²`;
    $('mowingTime').textContent = duration(Math.floor(seconds / 60));
    $('mowingLeft').textContent = percent >= 5 && seconds > 60 ? `ca. ${duration(seconds * (100 - percent) / percent / 60)}` : '-';

    showButtons();
}

function showButtons() {
    const offline = isOffline();
    const busy = isBusy();
    const error = status.state === 'ERROR';
    const job = status.mowing.job;
    const moving = busy || status.motors.isMoving || status.cutting.running;

    // Stop må gerne trykkes, selv om forbindelsen er usikker
    $('btnStop').classList.toggle('hidden', !moving && !(offline && lastStatusTime));
    $('startButtons').classList.toggle('hidden', busy || error);
    $('btnResume').classList.toggle('hidden', !job);
    $('btnStart').textContent = job ? 'Begynd forfra' : 'Start klipning';
    $('btnStart').classList.toggle('btn-primary', !job);
    $('btnStart').disabled = $('btnResume').disabled = offline;

    document.querySelectorAll('[data-drive]').forEach(button => button.disabled = offline || busy || error);
    $('btnBladeLock').disabled = offline || error || busy;
    $('btnCuttingStart').disabled = offline || error || busy || status.cutting.safetyLocked;
    $('btnHome').disabled = offline || error || busy || !status.perimeter || !status.perimeter.hasSignal;
    ['btnCalibrateGyro', 'btnCalibrateMag', 'btnCalibratePerimeter', 'btnInstall'].forEach(id => $(id).disabled = offline || busy);
    if (installing) {
        $('btnInstall').disabled = true;
    }
}

function wireText(wire) {
    return (WIRE_STATES[wire.state] || wire.state) + (wire.calibrated && !wire.guardEnabled ? ', slået fra' : '');
}

function showDetails() {
    const { battery, cutting, perimeter: wire, sensors, imu, motors } = status;

    $('battery').textContent = battery.available ? `${battery.percentage}%, ${battery.voltage.toFixed(1).replace('.', ',')} V` : 'Måles ikke';
    const blade = cutting.running ? 'kører' : cutting.safetyLocked ? 'låst' : 'låst op';
    document.querySelectorAll('.bladeStatus').forEach(node => node.textContent = blade);
    $('btnBladeLock').textContent = cutting.safetyLocked ? 'Lås kniven op' : 'Lås kniven';

    if (wire) {
        $('perimeterState').textContent = $('wirePosition').textContent = wireText(wire);
        const distance = wire.hasSignal && wire.distanceToCable < 999 ? `, ca. ${wire.distanceToCable} cm til kablet` : '';
        $('wireSignal').textContent = `${wire.signalStrength}%${distance}`;
        $('wireSender').textContent = !wire.senderConnected ? 'Ingen forbindelse' : wire.senderRunning ? 'Sender' : `Stoppet (${wire.senderState})`;
        $('btnPerimeterGuard').textContent = wire.guardEnabled ? 'Slå kablet fra' : 'Slå kablet til';
        $('btnPerimeterGuard').disabled = !wire.calibrated;
        showWireCalibration(wire.calibration);
    }

    const cm = value => value > 0 ? Math.round(value) : '-';
    $('sensors').textContent = `${cm(sensors.left)}, ${cm(sensors.middle)}, ${cm(sensors.right)} cm`;
    $('heading').textContent = `${Math.round(imu.heading)}°`;
    $('tilt').textContent = `${Math.round(imu.pitch)}°, ${Math.round(imu.roll)}°`;
    $('motorCurrent').textContent = `${motors.current.left.toFixed(1)}, ${motors.current.right.toFixed(1)} A`;
    $('uptime').textContent = duration(status.uptime / 60000);
    $('freeHeap').textContent = `${Math.floor(status.freeHeap / 1024)} KB`;
    $('tripDistance').textContent = Math.abs(Math.round(status.tripCm));
    $('version').textContent = status.version || 'ukendt';
}

let wireCalibration = null;

function showWireCalibration(state) {
    if (wireCalibration === 'RUNNING' && state === 'OK') {
        toast('Kablet er kalibreret og slået til');
    } else if (wireCalibration === 'RUNNING' && state === 'FAILED') {
        toast('Kablet blev ikke fundet. Tænd senderen, og stil fronten 1 meter fra kablet.');
    }
    wireCalibration = state;
    $('btnCalibratePerimeter').textContent = state === 'RUNNING' ? 'Kalibrerer' : 'Kalibrér';
}

// ============================================================================
// START OG STOP
// ============================================================================

const HOLD_MS = 1200;
let resuming = false;

function openStartDialog(resume) {
    resuming = resume;
    const here = resume && status.mowing.job.canContinueHere;
    document.querySelector('input[value="here"]').disabled = !here;
    document.querySelector(`input[value="${here ? 'here' : 'placed'}"]`).checked = true;
    $('startBlade').checked = true;
    showStartDialog();
    $('startDialog').showModal();
    $('startDialog').scrollTop = 0;
}

const startMode = () => resuming ? document.querySelector('input[name="place"]:checked').value : 'new';

// Skiltes i retningen på de fire sider af plænen
function facing(heading) {
    const side = ((Math.round(heading / 90) % 4) + 4) % 4;
    return ['samme vej som ved start', 'til højre, set fra startretningen', 'modsat startretningen', 'til venstre, set fra startretningen'][side];
}

function placementText(job) {
    const parts = [];
    if (Math.abs(job.placeForward) >= 10) {
        parts.push(`${meters(job.placeForward)} ${job.placeForward > 0 ? 'frem' : 'tilbage'}`);
    }
    if (Math.abs(job.placeRight) >= 10) {
        parts.push(`${meters(job.placeRight)} til ${job.placeRight > 0 ? 'højre' : 'venstre'}`);
    }
    const where = parts.length ? `${parts.join(' og ')} fra det sted, hvor den startede` : 'samme sted, som den startede';
    return `Stil robotten ${where}. Næsen skal pege ${facing(job.placeHeading)}. Stedet er markeret på kortet.`;
}

function expectedMinutes() {
    const rows = Math.max(1, Math.round(settings.fieldWidth / settings.rowWidth));
    const passes = settings.crossPass && rows > 1 ? 2 : 1;
    const speed = settings.cruiseCmPerSec * settings.motorCruiseSpeed / 133;
    return rows * settings.fieldLength * passes / speed / 60 * 1.2; // 20% til vendinger
}

/** Hvad der er godt at vide før start. level: ok, warn eller stop-check (kan ikke starte) */
function startChecks() {
    const { battery, imu, perimeter: wire, sensors } = status;
    const checks = [];
    const add = (level, text) => checks.push({ level, text });

    if (status.safety && status.safety.problem) {
        add('stop-check', status.safety.problem);
    }
    const motorBattery = status.motorBattery;
    if (motorBattery && motorBattery.enabled) {
        add(motorBattery.problem || motorBattery.isLow ? 'stop-check' : 'ok',
            motorBattery.problem || `Motorbatteriet er på ${motorBattery.percentage}%`);
    }
    if (battery.available) {
        add(battery.isLow ? 'stop-check' : 'ok', `Batteriet til elektronikken er på ${battery.percentage}%`);
    }
    if (imu.gyroCalibrated) {
        add('ok', 'Retningssensoren er klar');
    } else {
        add('stop-check', 'Retningssensoren er ikke klar. Mål den under Opsætning');
    }
    if (wire && wire.guardEnabled) {
        add(wire.state === 'INSIDE' ? 'ok' : 'stop-check',
            wire.state === 'INSIDE' ? 'Robotten er inden for kablet' : `Kablet: ${WIRE_STATES[wire.state] || wire.state}`);
    } else {
        add('warn', 'Kablet er ikke i brug. Kun plænens mål og forhindringer holder robotten inde');
    }
    const nearest = Math.min(...[sensors.left, sensors.middle, sensors.right].filter(value => value > 0), 999);
    if (settings && nearest < settings.obstacleThreshold) {
        add('warn', `Der står noget ${Math.round(nearest)} cm foran robotten`);
    }
    if (settings && !speedMeasured()) {
        add('warn', 'Farten er ikke målt, så rækkerne kan passe dårligt');
    }
    return checks;
}

function showStartDialog() {
    const job = status.mowing.job;
    if (resuming && !job || isBusy() || status.state === 'ERROR') {
        $('startDialog').close();
        return;
    }
    const mode = startMode();

    $('startTitle').textContent = resuming ? `Fortsæt ved ${job.percent}%` : 'Start en ny klipning';
    $('resumeChoice').classList.toggle('hidden', !resuming);
    let placement = '';
    if (mode === 'placed') {
        placement = placementText(job);
    } else if (mode === 'here') {
        placement = `Den fortsætter, hvor den slap, omkring række ${job.row} af ${job.rows}.`;
    } else if (settings) {
        placement = `Stil robotten i plænens hjørne med næsen langs den lange side. Den klipper ${meters(settings.fieldLength)} frem og ` +
            `${meters(settings.fieldWidth)} til ${settings.fieldLeft ? 'venstre' : 'højre'}. Det tager ca. ${duration(expectedMinutes())}.`;
    }
    $('startPlacement').textContent = placement;

    const checks = startChecks();
    $('startChecks').replaceChildren(...checks.map(check => element('li', check.text, check.level)));
    $('btnHoldStart').disabled = isOffline() || checks.some(check => check.level === 'stop-check');
    $('holdText').textContent = $('startBlade').checked ? 'Hold nede: start med kniv' : 'Hold nede: prøvekør uden kniv';
}

let holdTimer = null;

function beginHold(event) {
    event.preventDefault();
    if ($('btnHoldStart').disabled || holdTimer) {
        return;
    }
    $('btnHoldStart').classList.add('holding');
    holdTimer = setTimeout(() => {
        cancelHold();
        $('startDialog').close();
        command('/api/start', { mode: startMode(), blade: $('startBlade').checked ? 1 : 0 });
    }, HOLD_MS);
}

function cancelHold() {
    clearTimeout(holdTimer);
    holdTimer = null;
    $('btnHoldStart').classList.remove('holding');
}

// Stop er det eneste, der prøves igen af sig selv
async function stopRobot() {
    driveId++;
    cuttingId++;
    for (let attempt = 0; attempt < 5; attempt++) {
        try {
            await request('/api/stop', null, 1500);
            toast('Robotten er stoppet, og kniven er låst');
            refreshStatus();
            return;
        } catch (e) {
            toast('Stop er ikke nået frem. Prøver igen');
            await pause(300);
        }
    }
    toast('Stop nåede ikke frem. Gå hen til robotten');
}

const pause = ms => new Promise(resolve => setTimeout(resolve, ms));

// ============================================================================
// KØR SELV
// ============================================================================

const DRIVE_REPEAT_MS = 300;    // Robotten stopper selv efter 1 sekund uden kommando
const CUTTING_REPEAT_MS = 1000; // Kniven stopper selv efter 3 sekunder uden kommando
let driveId = 0;                // Skifter ved hver ny kørsel og hvert stop
let cuttingId = 0;

async function drive(direction) {
    const id = ++driveId;
    try {
        while (id === driveId) {
            await request(`/api/manual/${direction}`, { speed: $('manualSpeed').value }, 2000);
            await pause(DRIVE_REPEAT_MS);
        }
    } catch (e) {
        if (id === driveId) {
            toast(e.message);
            stopDriving();
        }
    }
}

async function stopDriving() {
    const id = ++driveId;
    await request('/api/manual/stop', null, 1500).catch(() => {});
    // En kommando der var undervejs, kan være nået frem efter stop
    await pause(150);
    if (id === driveId) {
        request('/api/manual/stop', null, 1500).catch(() => {});
    }
}

function setupHoldToDrive() {
    document.querySelectorAll('[data-drive]').forEach(button => {
        let held = false;
        const release = () => {
            if (held) {
                held = false;
                stopDriving();
            }
        };
        button.addEventListener('pointerdown', event => {
            event.preventDefault();
            button.setPointerCapture(event.pointerId);
            held = true;
            drive(button.dataset.drive);
        });
        ['pointerup', 'pointercancel', 'lostpointercapture'].forEach(name => button.addEventListener(name, release));
        button.addEventListener('contextmenu', event => event.preventDefault());
    });

    // Piletaster på en computer
    const keys = { ArrowUp: 'forward', ArrowDown: 'backward', ArrowLeft: 'left', ArrowRight: 'right' };
    let activeKey = null;
    const releaseKey = () => {
        if (activeKey) {
            activeKey = null;
            stopDriving();
        }
    };
    document.addEventListener('keydown', event => {
        if (currentView !== 'koer' || !keys[event.key] || event.target.tagName === 'INPUT' || $('startDialog').open) {
            return;
        }
        event.preventDefault();
        if (!event.repeat && !isBusy() && status.state !== 'ERROR') {
            activeKey = event.key;
            drive(keys[event.key]);
        }
    });
    document.addEventListener('keyup', event => event.key === activeKey && releaseKey());
    window.addEventListener('blur', releaseKey);
}

async function runBlade() {
    const id = ++cuttingId;
    try {
        while (id === cuttingId) {
            await request('/api/cutting/start', null, 2000);
            await pause(CUTTING_REPEAT_MS);
        }
    } catch (e) {
        // Start ikke kniven igen af sig selv, når forbindelsen kommer tilbage
        if (id === cuttingId) {
            cuttingId++;
            toast(`Kniven stopper: ${e.message}`);
        }
    }
}

function toggleBladeLock() {
    if (!status.cutting.safetyLocked) {
        cuttingId++;
        command('/api/cutting/lock', null, 'Kniven er låst');
    } else if (confirm('Lås kniven op? Hold mennesker og dyr væk.')) {
        command('/api/cutting/unlock', null, 'Kniven er låst op');
    }
}

function driveHome() {
    if (confirm('Robotten begynder at køre med det samme, uden kniv. Er der fri bane?')) {
        command('/api/return-to-base', null, 'Robotten kører til kablet');
    }
}

// ============================================================================
// KORT
// ============================================================================

const MAP_COLORS = { 1: '--map-driven', 2: '--map-cut', 3: '--map-obstacle' };
let fetchingMap = false;
let lastMap = null;

async function fetchMap() {
    if (fetchingMap) {
        return;
    }
    fetchingMap = true;
    try {
        lastMap = await request('/api/map');
        drawMap();
    } catch (e) {
        // Næste hentning prøver igen
    } finally {
        fetchingMap = false;
    }
}

function drawMap() {
    if (!lastMap) {
        return;
    }
    const map = lastMap;
    const canvas = $('mapCanvas');
    const ctx = canvas.getContext('2d');
    const color = name => getComputedStyle(document.documentElement).getPropertyValue(name);
    ctx.fillStyle = color('--map-bg');
    ctx.fillRect(0, 0, canvas.width, canvas.height);

    // Efter en genstart ved robotten ikke, hvor den står. Vis hvor den skal stilles.
    const job = status && status.mowing.job;
    const place = job && !job.canContinueHere ? job : null;
    $('legendPlace').classList.toggle('hidden', !place);

    if (map.rows.length === 0) {
        ctx.fillStyle = color('--muted');
        ctx.font = '26px -apple-system, system-ui, sans-serif';
        ctx.textAlign = 'center';
        ctx.fillText('Kortet tegnes, når robotten kører', canvas.width / 2, canvas.height / 2);
        return;
    }

    const rows = map.rows.length, cols = map.rows[0].length;
    const size = Math.min((canvas.width - 60) / cols, (canvas.height - 60) / rows, 40);
    const left = (canvas.width - cols * size) / 2;
    const bottom = (canvas.height + rows * size) / 2;
    const toX = right => left + (right - map.right) / map.cell * size;
    const toY = forward => bottom - (forward - map.forward) / map.cell * size;

    map.rows.forEach((cells, row) => {
        for (let col = 0; col < cols; col++) {
            if (MAP_COLORS[cells[col]]) {
                ctx.fillStyle = color(MAP_COLORS[cells[col]]);
                ctx.fillRect(left + col * size, bottom - (row + 1) * size, size + 0.5, size + 0.5);
            }
        }
    });

    if (place) {
        ctx.save();
        ctx.translate(toX(place.placeRight), toY(place.placeForward));
        ctx.rotate(place.placeHeading * Math.PI / 180);
        ctx.fillStyle = color('--map-place');
        ctx.strokeStyle = color('--map-bg');
        ctx.lineWidth = 4;
        ctx.beginPath();
        ctx.moveTo(0, -26);
        ctx.lineTo(18, 20);
        ctx.lineTo(0, 10);
        ctx.lineTo(-18, 20);
        ctx.closePath();
        ctx.stroke();
        ctx.fill();
        ctx.restore();
    } else {
        ctx.fillStyle = color('--map-robot');
        ctx.strokeStyle = color('--map-bg');
        ctx.lineWidth = 4;
        ctx.beginPath();
        ctx.arc(toX(map.robot.right), toY(map.robot.forward), 11, 0, 2 * Math.PI);
        ctx.stroke();
        ctx.fill();
    }
}

// ============================================================================
// HISTORIK
// ============================================================================

async function fetchHistory() {
    try {
        const data = await request('/api/history');
        historyEntries = data.entries;
        showHistory(data);
        showSetup();
    } catch (e) {
        // Næste hentning prøver igen
    }
}

function showHistory(data) {
    $('bladeHours').textContent = duration(data.bladeMinutes);

    const entries = data.entries;
    const area = entries.reduce((sum, entry) => sum + entry.areaM2, 0);
    const minutes = entries.reduce((sum, entry) => sum + entry.minutes, 0);
    $('historySummary').textContent = entries.length ?
        `${entries.length === 1 ? 'Én klipning' : `${entries.length} klipninger`}, ${area} m² på ${duration(minutes)}.` :
        'Her kommer datoen, tiden og arealet, når robotten har klippet.';

    $('historyList').replaceChildren(...entries.map(entry => {
        const item = document.createElement('li');
        const date = entry.startedAt ? new Date(entry.startedAt * 1000) : null;
        const line = document.createElement('div');
        line.append(
            element('strong', date ? `${date.toLocaleDateString('da-DK', { weekday: 'short', day: 'numeric', month: 'short' })} kl. ${clock(date)}` : 'Ukendt dato'),
            element('span', `${entry.areaM2} m², ${duration(entry.minutes)}`));
        const result = entry.finished ? 'Færdig.' : `Nåede ${entry.percent}%. ${stopReason(entry.reason)}`;
        item.append(line, element('p', result + (entry.blade ? '' : ' Uden kniv.'), 'hint'));
        return item;
    }));
}

function bladeReplaced() {
    if (confirm('Nulstil knivens timer?')) {
        command('/api/blade/replaced', null, 'Knivens timer er nulstillet').then(() => setTimeout(fetchHistory, 300));
    }
}

// ============================================================================
// OPSÆTNING
// ============================================================================

const speedMeasured = () => settings.cruiseCmPerSec !== 20; // 20 cm/s er et gæt fra Config.h

function showSetup() {
    if (!status || !settings) {
        return;
    }
    const wire = status.perimeter;
    const done = {
        gyro: status.imu.gyroCalibrated && (!status.imu.hasMagnetometer || status.imu.magCalibrated),
        speed: speedMeasured(),
        lawn: settings.fieldLength !== 500 || settings.fieldWidth !== 500,
        wire: Boolean(wire && wire.calibrated && wire.guardEnabled),
        trial: historyEntries.length > 0 || Boolean(status.mowing.job)
    };
    for (const step in done) {
        $(`step-${step}`).classList.toggle('done', done[step]);
    }
    const missing = Object.values(done).filter(value => !value).length;
    $('setupSummary').textContent = missing ? `${missing} af 5 trin mangler. Tag dem i rækkefølge.` : 'Alt er sat op.';
    $('magPart').classList.toggle('hidden', !status.imu.hasMagnetometer);
}

function showSettings(data) {
    settings = data;
    $('obstacleThreshold').value = data.obstacleThreshold;
    $('rowWidth').value = data.rowWidth;
    $('motorSpeed').value = data.motorCruiseSpeed;
    $('fieldLength').value = data.fieldLength / 100;
    $('fieldWidth').value = data.fieldWidth / 100;
    $('fieldLeft').value = String(data.fieldLeft);
    $('crossPass').checked = data.crossPass;
    $('maxMinutes').value = data.maxMinutes;
    $('cruiseSpeed').textContent = data.cruiseCmPerSec.toFixed(1).replace('.', ',');
    showSetup();
}

async function loadSettings() {
    try {
        showSettings(await request('/api/settings'));
    } catch (e) {
        setTimeout(loadSettings, 3000);
    }
}

async function saveSettings() {
    const body = {
        obstacleThreshold: Number($('obstacleThreshold').value),
        rowWidth: Number($('rowWidth').value),
        motorCruiseSpeed: Number($('motorSpeed').value),
        fieldLength: Math.round(Number($('fieldLength').value) * 100),
        fieldWidth: Math.round(Number($('fieldWidth').value) * 100),
        fieldLeft: $('fieldLeft').value === 'true',
        crossPass: $('crossPass').checked,
        maxMinutes: Number($('maxMinutes').value)
    };
    try {
        const response = await fetch('/api/settings', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify(body),
            signal: AbortSignal.timeout(4000)
        });
        if (response.status === 401) {
            fetchAccess();
            throw new Error();
        }
        if (!response.ok) {
            throw new Error();
        }
        showSettings(await response.json()); // Robotten kan have begrænset værdierne
        toast('Gemt på robotten');
    } catch (e) {
        toast('Indstillingerne blev ikke gemt');
    }
}

async function saveSpeed() {
    const data = await command('/api/calibrate/speed/finish', { measured: $('measuredDistance').value });
    if (data) {
        showSettings(data);
        toast(`Farten er gemt: ${data.cruiseCmPerSec.toFixed(1).replace('.', ',')} cm/s`);
    }
}

function togglePerimeterGuard() {
    const enabled = status.perimeter.guardEnabled;
    if (!enabled || confirm('Uden kablet kan robotten køre ud af haven. Slå kablet fra?')) {
        command(`/api/perimeter/${enabled ? 'disable' : 'enable'}`, null, enabled ? 'Kablet er slået fra' : 'Kablet er slået til');
    }
}

/** Telefonen stiller robottens ur, så historikken får datoer */
function sendClock() {
    request('/api/time', { epoch: Math.floor(Date.now() / 1000) }).catch(() => {});
}

// ============================================================================
// KODE
// ============================================================================

async function fetchAccess() {
    let access;
    try {
        access = await request('/api/access');
    } catch (e) {
        setTimeout(fetchAccess, 3000);
        return;
    }
    const wasHidden = $('loginCard').classList.contains('hidden');
    $('loginCard').classList.toggle('hidden', access.allowed);
    $('codePanel').classList.toggle('hidden', !access.allowed);
    $('codeStatus').textContent = access.codeSet ? 'Robotten har en kode. Skifter du den, skal alle andre telefoner skrive den nye.' :
        'Der er ingen kode. Alle på dit WiFi kan starte robotten og låse kniven op.';
    if (!access.allowed && wasHidden) {
        window.scrollTo(0, 0);
    }
}

async function sendCode(event, url, input, success) {
    event.preventDefault();
    if (await command(url, { code: $(input).value }, success)) {
        $(input).value = '';
        $(input).blur();
    }
    fetchAccess();
}

// ============================================================================
// OPDATERING
// ============================================================================

const RELEASE_URL = 'https://api.github.com/repos/joachimth/RobotMower/releases/tags/latest';
let installing = false;

async function checkUpdate() {
    $('updateDownloads').replaceChildren();
    $('updateResult').textContent = 'Søger';
    try {
        const response = await fetch(RELEASE_URL, { signal: AbortSignal.timeout(10000) });
        const release = await response.json();
        const assets = release.assets.sort((a, b) => b.created_at.localeCompare(a.created_at));
        const web = assets.find(asset => asset.name.endsWith('-littlefs.bin'));
        const firmware = web && assets.find(asset => asset.name === web.name.replace('-littlefs', ''));
        if (!firmware) {
            throw new Error();
        }
        const version = firmware.name.replace(/^RobotMower-|\.bin$/g, '');
        if (version === status.version) {
            $('updateResult').textContent = 'Du har den nyeste version.';
            return;
        }
        const date = new Date(firmware.created_at).toLocaleDateString('da-DK', { day: 'numeric', month: 'long', year: 'numeric' });
        $('updateResult').textContent = `Nyeste version er ${version} fra ${date}. Hent begge filer, og vælg dem herunder.`;
        $('updateDownloads').replaceChildren(...[[firmware, 'Hent firmware'], [web, 'Hent webinterface']].map(([asset, text]) => {
            const link = element('a', text, 'btn');
            link.href = asset.browser_download_url;
            link.target = '_blank';
            link.rel = 'noopener';
            return link;
        }));
    } catch (e) {
        $('updateResult').textContent = 'Kunne ikke spørge GitHub. Telefonen skal have internet.';
    }
}

/** Send en fil til robotten. more: vent med at genstarte, der kommer en fil mere. */
function uploadFile(file, more, onProgress) {
    return new Promise((resolve, reject) => {
        const form = new FormData();
        form.append('update', file, file.name);
        const upload = new XMLHttpRequest();
        upload.open('POST', more ? '/update?more=1' : '/update');
        upload.setRequestHeader('Authorization', 'Basic ' + btoa(`admin:${$('updatePassword').value}`));
        upload.upload.onprogress = event => onProgress(event.loaded / event.total);
        upload.onload = () => upload.status === 200 ? resolve() :
            reject(new Error(upload.status === 401 ? 'Forkert kodeord' : 'Robotten afviste filen'));
        upload.onerror = () => reject(new Error('Forbindelsen blev afbrudt'));
        upload.send(form);
    });
}

async function installUpdate() {
    const files = [...$('updateFiles').files];
    const web = files.find(file => /^RobotMower-.*-littlefs.*\.bin$/.test(file.name));
    const firmware = files.find(file => /^RobotMower-.*\.bin$/.test(file.name) && file !== web);
    const version = file => file.name.replace(/^RobotMower-/, '').replace(/(-littlefs)?( ?\(\d+\)| \d+)?\.bin$/, '');
    if (files.length !== 2 || !web || !firmware) {
        $('updateStatus').textContent = 'Vælg de to filer, der begynder med RobotMower. Den ene har littlefs i navnet.';
        return;
    }
    if (version(web) !== version(firmware)) {
        $('updateStatus').textContent = 'De to filer er ikke fra samme version.';
        return;
    }

    installing = true;
    showButtons();
    $('updateProgress').classList.remove('hidden');
    const total = web.size + firmware.size;
    let sent = 0;
    const progress = file => part => $('updateProgressFill').style.width = `${(sent + part * file.size) / total * 100}%`;
    const before = status.uptime;
    try {
        $('updateStatus').textContent = 'Sender webinterfacet. Bliv på siden.';
        await uploadFile(web, true, progress(web));
        sent = web.size;
        $('updateStatus').textContent = 'Sender firmwaren. Bliv på siden.';
        await uploadFile(firmware, false, progress(firmware));
        $('updateStatus').textContent = 'Robotten genstarter. Lad den stå stille.';
        for (let i = 0; i < 30; i++) {
            await pause(2000);
            const data = await request('/api/status', undefined, 1500).catch(() => null);
            if (data && data.uptime < before) {
                location.reload();
                return;
            }
        }
        $('updateStatus').textContent = 'Robotten svarer ikke endnu. Sluk og tænd den, hvis det varer ved.';
    } catch (e) {
        $('updateStatus').textContent = `${e.message}. Robotten kører stadig med den gamle firmware. Prøv igen.`;
    }
    installing = false;
    showButtons();
}

// ============================================================================
// LOG
// ============================================================================

async function fetchLogs() {
    try {
        const entries = await request('/api/logs?count=50'); // Nyeste først
        $('logs').replaceChildren(...entries.map(entry =>
            element('div', `${duration(entry.timestamp / 60000)}: ${entry.message}`, entry.level.toLowerCase())));
    } catch (e) {
        // Næste hentning prøver igen
    }
}

// ============================================================================
// OPSTART
// ============================================================================

function showView(name) {
    currentView = name;
    document.querySelectorAll('.view').forEach(view => view.classList.toggle('hidden', view.id !== `view-${name}`));
    document.querySelectorAll('nav button').forEach(button => {
        if (button.dataset.view === name) {
            button.setAttribute('aria-current', 'page');
        } else {
            button.removeAttribute('aria-current');
        }
    });
    window.scrollTo(0, 0);
    refreshView();
}

// Hent kun det der er fremme på skærmen, robotten har ikke meget at give af
function refreshView() {
    if (document.hidden) {
        return;
    }
    if (currentView === 'klip' && status && isMowing()) {
        fetchMap();
    } else if (currentView === 'historik') {
        fetchHistory();
    } else if (currentView === 'opsaetning') {
        fetchLogs();
    }
}

function setupButtons() {
    const on = (id, handler) => $(id).addEventListener('click', handler);

    document.querySelectorAll('[data-view]').forEach(button => button.addEventListener('click', () => showView(button.dataset.view)));
    document.querySelectorAll('.save-settings').forEach(button => button.addEventListener('click', saveSettings));

    on('btnStop', stopRobot);
    on('btnStart', () => openStartDialog(false));
    on('btnResume', () => openStartDialog(true));
    on('btnCancelStart', () => $('startDialog').close());
    on('btnResetError', () => command('/api/reset-error'));
    $('startDialog').addEventListener('change', showStartDialog);
    $('startDialog').addEventListener('close', cancelHold);
    $('btnHoldStart').addEventListener('pointerdown', beginHold);
    ['pointerup', 'pointercancel', 'pointerleave'].forEach(name => $('btnHoldStart').addEventListener(name, cancelHold));
    $('btnHoldStart').addEventListener('contextmenu', event => event.preventDefault());
    $('btnHoldStart').addEventListener('keydown', event => (event.key === 'Enter' || event.key === ' ') && beginHold(event));
    $('btnHoldStart').addEventListener('keyup', cancelHold);

    on('btnBladeLock', toggleBladeLock);
    on('btnCuttingStart', runBlade);
    on('btnHome', driveHome);
    on('btnBladeReplaced', bladeReplaced);

    on('btnCalibrateGyro', () => command('/api/calibrate', null, 'Måler. Lad robotten stå stille'));
    on('btnCalibrateMag', () => command('/api/calibrate/mag', null, 'Drej robotten langsomt rundt i 30 sekunder'));
    on('btnCalibratePerimeter', () => command('/api/perimeter/calibrate', null, 'Kalibrerer. Lad robotten stå stille'));
    on('btnPerimeterGuard', togglePerimeterGuard);
    on('btnSpeedStart', () => command('/api/calibrate/speed/start', null, 'Hold nu Kør frem nede'));
    on('btnSpeedFinish', saveSpeed);
    $('loginCard').addEventListener('submit', event => sendCode(event, '/api/login', 'loginCode', 'Telefonen er godkendt'));
    $('codePanel').addEventListener('submit', event => sendCode(event, '/api/code', 'newCode', 'Koden er gemt'));
    on('btnCheckUpdate', checkUpdate);
    on('btnInstall', installUpdate);
}

document.addEventListener('DOMContentLoaded', () => {
    setupButtons();
    setupHoldToDrive();
    showView('klip');
    connect();
    refreshStatus();
    fetchAccess();
    loadSettings();
    sendClock();
    fetchMap();
    fetchHistory();

    setInterval(() => {
        showConnection();
        if (!document.hidden && Date.now() - lastStatusTime > 2000) {
            refreshStatus();
        }
    }, 1000);
    setInterval(refreshView, 3000);

    // iPhone lukker forbindelsen, når skærmen låses. Hent frisk status med det samme.
    document.addEventListener('visibilitychange', () => {
        if (!document.hidden) {
            connect();
            refreshStatus();
            refreshView();
        }
    });
    window.matchMedia('(prefers-color-scheme: dark)').addEventListener('change', drawMap);
});
