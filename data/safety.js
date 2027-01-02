// Panelet "Sikkerhed og hjul": stopknap, løftekontakt, kofanger og hjulsensorer

const CONTACT_TEXT = {
    off: ['Ikke monteret', ''],
    ok: ['I orden', 'status-ok'],
    active: ['Udløst', 'status-error'],
    unknown: ['Ukendt', 'status-error']
};

// Panelet bygges her, så index.html kun skal hente filen
const safetyPanel = document.createElement('section');
safetyPanel.className = 'panel';
safetyPanel.innerHTML = `
    <h2>Sikkerhed og hjul</h2>
    <div class="status-item"><label>Stopknap:</label><span id="safetyStop" class="status-badge">-</span></div>
    <div class="status-item"><label>Løftekontakt:</label><span id="safetyLift" class="status-badge">-</span></div>
    <div class="status-item"><label>Kofanger, venstre:</label><span id="safetyBumperLeft" class="status-badge">-</span></div>
    <div class="status-item"><label>Kofanger, højre:</label><span id="safetyBumperRight" class="status-badge">-</span></div>
    <div class="status-item"><label>Hjulsensorer:</label><span id="wheelStatus" class="status-badge">-</span></div>
    <div class="status-item"><label>Motorbatteri:</label><span id="motorBatteryStatus" class="status-badge">-</span></div>
    <p id="safetyMessage" class="hint"></p>
    <h3>Monteret på robotten</h3>
    <p><label><input type="checkbox" data-sensor="stopButton" disabled> Stopknap</label></p>
    <p><label><input type="checkbox" data-sensor="liftSensor" disabled> Løftekontakt</label></p>
    <p><label><input type="checkbox" data-sensor="bumper" disabled> Kofanger</label></p>
    <p><label><input type="checkbox" data-sensor="wheelSensors" disabled> Hjulsensorer</label></p>
    <p><label><input type="checkbox" data-sensor="motorBattery" disabled> Måler på motorbatteriet</label></p>
    <p class="hint">Sæt kun hak ved det, der er monteret. Er der hak ved en sikkerhedssensor eller batterimåler, der mangler eller er af, kører robotten ikke.</p>`;

const extraPanels = document.getElementById('extraPanels');
if (extraPanels) extraPanels.append(safetyPanel);
else document.querySelector('.imu-panel').after(safetyPanel);

function showBadge(id, [text, style]) {
    const badge = document.getElementById(id);
    badge.textContent = text;
    badge.className = `status-badge ${style}`;
}

function wheelText(wheels) {
    if (wheels.restartNeeded) return ['Sluk og tænd robotten', 'status-warning'];
    if (!wheels.enabled) return ['Ikke monteret', ''];
    if (wheels.problem) return ['Intet signal', 'status-error'];
    if (!wheels.calibrated) return ['Skal måles op', 'status-warning'];
    return ['I brug', 'status-ok'];
}

function motorBatteryText(battery) {
    if (!battery || !battery.enabled) return ['Ikke monteret', ''];
    if (battery.voltage === 0) return ['Ingen måling', 'status-error'];
    const text = `${battery.percentage} % (${battery.voltage.toFixed(1)} V), kniv ${battery.bladeCurrent.toFixed(1)} A`;
    if (battery.problem) return [text, 'status-error'];
    return [text, battery.isLow ? 'status-warning' : 'status-ok'];
}

// Kaldes fra app.js ved hver status
window.onRobotStatus = data => {
    const { safety, wheels } = data;
    if (!safety || !wheels) return;

    showBadge('safetyStop', CONTACT_TEXT[safety.stop]);
    showBadge('safetyLift', CONTACT_TEXT[safety.lift]);
    showBadge('safetyBumperLeft', CONTACT_TEXT[safety.bumperLeft]);
    showBadge('safetyBumperRight', CONTACT_TEXT[safety.bumperRight]);
    showBadge('wheelStatus', wheelText(wheels));

    const battery = data.motorBattery;
    showBadge('motorBatteryStatus', motorBatteryText(battery));

    let message = safety.problem || (battery && battery.problem) || wheels.problem;
    if (!message && battery && battery.isLow) message = 'Motorbatteriet skal oplades. Tag det af robotten imens.';
    if (!message && wheels.enabled && !wheels.restartNeeded && !wheels.calibrated) {
        message = 'Følg "Mål farten" under Indstillinger for at måle hjulsensorerne op. ' +
                  'Indtil da anslås positionen som før.';
    }
    document.getElementById('safetyMessage').textContent = message;
};

const sensorBoxes = safetyPanel.querySelectorAll('[data-sensor]');

function showSensorSettings(settings) {
    sensorBoxes.forEach(box => {
        box.checked = settings[box.dataset.sensor] === true;
        box.disabled = false;
    });
}

async function requestSensorSettings(options) {
    const message = document.getElementById('safetyMessage');
    try {
        const response = await fetch('/api/settings', options);
        if (response.status === 401) {
            message.textContent = 'Skriv koden først.';
            return false;
        }
        if (!response.ok) throw new Error(response.status);
        showSensorSettings(await response.json());
        return true;
    } catch (e) {
        message.textContent = 'Ingen forbindelse til robotten. Genindlæs siden.';
        return false;
    }
}

sensorBoxes.forEach(box => box.addEventListener('change', async () => {
    const wanted = box.checked;
    box.disabled = true;
    const saved = await requestSensorSettings({
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ [box.dataset.sensor]: wanted })
    });
    if (!saved) {
        box.checked = !wanted; // Blev ikke gemt
        box.disabled = false;
    }
}));

requestSensorSettings();
