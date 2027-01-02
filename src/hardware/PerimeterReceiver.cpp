#include "PerimeterReceiver.h"
#include <Preferences.h>

static const char* PERIMETER_NAMESPACE = "perimeter";

PerimeterReceiver::PerimeterReceiver()
    : _side(PERIMETER_NO_SIGNAL)
    , _lastSignalTime(0)
    , _lastSampleTime(0)
    , _hasSamples(false)
    , _quality(0)
    , _amplitude(0)
    , _newSideCount(0)
    , _calibrated(false)
    , _guardEnabled(false)
    , _polarity(1)
    , _template(1)
    , _referenceAmplitude(0)
    , _calibration(PERIMETER_CAL_NONE)
    , _savePending(false)
    , _calibrationStart(0)
    , _calibrationCount(0)
{
}

void PerimeterReceiver::begin() {
    Preferences prefs;
    if (prefs.begin(PERIMETER_NAMESPACE, true)) {
        _polarity = prefs.getInt("polarity", 1) < 0 ? -1 : 1;
        _template = constrain(prefs.getInt("template", 1), 0, PerimeterDecoder::TEMPLATE_COUNT - 1);
        _referenceAmplitude = prefs.getFloat("reference", 0);
        _guardEnabled = prefs.getBool("guard", false);
        _calibrated = _referenceAmplitude > 0;
        prefs.end();
    }
    Serial.println(_calibrated ? "[Perimeter] Calibration loaded"
                               : "[Perimeter] Not calibrated - wire is ignored");
}

// ============================================================================
// SAMPLER TASK
// ============================================================================

void PerimeterReceiver::addSamples(const int16_t* samples, int count, float sampleRate) {
    _lastSampleTime = millis();
    _hasSamples = true;

    for (int i = 0; i < count; i++) {
        if (!_decoder.push(samples[i], sampleRate)) {
            continue;
        }
        if (_calibration == PERIMETER_CAL_RUNNING) {
            addCalibrationResult();
        } else {
            handleResult(_decoder.decode(_template));
        }
    }
}

void PerimeterReceiver::samplesLost() {
    _decoder.clear();
}

void PerimeterReceiver::handleResult(const PerimeterDecoder::Result& result) {
    _quality = (int)(fabsf(result.correlation) * 100);
    _amplitude = result.amplitude;

    // Lige over kablet forsvinder signalet. Så gælder den sidst kendte side.
    if (!result.clear || _quality < PERIMETER_MIN_QUALITY || result.amplitude < PERIMETER_MIN_AMPLITUDE) {
        _newSideCount = 0;
        return;
    }

    PerimeterState side = (result.correlation * _polarity > 0) ? PERIMETER_INSIDE : PERIMETER_OUTSIDE;
    bool signalWasLost = millis() - _lastSignalTime > PERIMETER_TIMEOUT_MS;

    if (side == _side && !signalWasLost) {
        _newSideCount = 0;
        _lastSignalTime = millis();
    } else if (++_newSideCount >= PERIMETER_CONFIRM_COUNT) {
        // To ens i træk, så én forstyrret måling ikke vender robotten
        _newSideCount = 0;
        _side = side;
        _lastSignalTime = millis();
    }
}

void PerimeterReceiver::addCalibrationResult() {
    for (int t = 0; t < PerimeterDecoder::TEMPLATE_COUNT; t++) {
        PerimeterDecoder::Result result = _decoder.decode(t);
        _correlationSum[t] += result.correlation;
        _amplitudeSum[t] += result.amplitude;
    }
    if (++_calibrationCount < CALIBRATION_RESULTS) {
        return;
    }

    int best = 0;
    for (int t = 1; t < PerimeterDecoder::TEMPLATE_COUNT; t++) {
        if (fabsf(_correlationSum[t]) > fabsf(_correlationSum[best])) {
            best = t;
        }
    }

    // Skifter fortegnet undervejs, udligner summen sig selv, og det fejler
    float correlation = _correlationSum[best] / CALIBRATION_RESULTS;
    float amplitude = _amplitudeSum[best] / CALIBRATION_RESULTS;
    _quality = (int)(fabsf(correlation) * 100);
    _amplitude = amplitude;

    if (_quality < PERIMETER_CALIBRATION_QUALITY || amplitude < PERIMETER_MIN_AMPLITUDE) {
        _calibration = PERIMETER_CAL_FAILED;
        return;
    }

    _polarity = correlation > 0 ? 1 : -1;
    _template = best;
    _referenceAmplitude = amplitude;
    _side = PERIMETER_INSIDE;
    _newSideCount = 0;
    _lastSignalTime = millis();
    _calibrated = true;
    _guardEnabled = true;
    _savePending = true;
    _calibration = PERIMETER_CAL_OK;
}

// ============================================================================
// LOOP OG WEB
// ============================================================================

void PerimeterReceiver::update() {
    // Uden målinger bliver kalibreringen aldrig færdig
    if (_calibration == PERIMETER_CAL_RUNNING && millis() - _calibrationStart > 5000) {
        _calibration = PERIMETER_CAL_FAILED;
    }

    if (!_savePending) {
        return;
    }
    _savePending = false;

    Preferences prefs;
    if (prefs.begin(PERIMETER_NAMESPACE, false)) {
        prefs.putInt("polarity", _polarity);
        prefs.putInt("template", _template);
        prefs.putFloat("reference", _referenceAmplitude);
        prefs.putBool("guard", _guardEnabled);
        prefs.end();
    }
}

bool PerimeterReceiver::startCalibration() {
    if (!isReceiving()) {
        return false;
    }
    if (_calibration == PERIMETER_CAL_RUNNING) {
        return true;
    }
    _calibrationCount = 0;
    for (int t = 0; t < PerimeterDecoder::TEMPLATE_COUNT; t++) {
        _correlationSum[t] = 0;
        _amplitudeSum[t] = 0;
    }
    _calibrationStart = millis();
    _calibration = PERIMETER_CAL_RUNNING; // Sidst: herefter skriver samplerens task
    return true;
}

bool PerimeterReceiver::setGuardEnabled(bool enabled) {
    if (enabled && !_calibrated) {
        return false;
    }
    _guardEnabled = enabled;
    _savePending = true; // Gemmes fra loop()
    return true;
}

bool PerimeterReceiver::isReceiving() const {
    unsigned long lastSample = _lastSampleTime; // Se getState()
    return _hasSamples && millis() - lastSample < 1000;
}

PerimeterState PerimeterReceiver::getState() const {
    // Tiden læses før uret: den anden task kan opdatere den imens, og en tid i
    // fremtiden ville ligne et meget gammelt signal
    unsigned long lastSignal = _lastSignalTime;

    // Fortegnet siger intet før kalibrering
    if (!_calibrated || millis() - lastSignal > PERIMETER_TIMEOUT_MS) {
        return PERIMETER_NO_SIGNAL;
    }
    return _side;
}

String PerimeterReceiver::getStateString() const {
    if (!isReceiving()) return "DISABLED";
    if (!_calibrated) return "NOT_CALIBRATED";
    switch (getState()) {
        case PERIMETER_INSIDE:  return "INSIDE";
        case PERIMETER_OUTSIDE: return "OUTSIDE";
        default:                return "NO_SIGNAL";
    }
}

String PerimeterReceiver::getCalibrationString() const {
    switch (_calibration) {
        case PERIMETER_CAL_RUNNING: return "RUNNING";
        case PERIMETER_CAL_OK:      return "OK";
        case PERIMETER_CAL_FAILED:  return "FAILED";
        default:                    return "NONE";
    }
}

int PerimeterReceiver::getDistanceToCable() const {
    if (!hasSignal() || _amplitude <= 0) {
        return 999;
    }
    // Feltet fra en lang ledning falder omvendt med afstanden
    float distance = PERIMETER_CALIBRATION_DISTANCE * _referenceAmplitude / _amplitude;
    return (int)constrain(distance, 0.0f, 999.0f);
}
