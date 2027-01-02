#include "PathPlanner.h"
#include "../system/Settings.h"
#include "../utils/Math.h"

PathPlanner::PathPlanner() {
    initialized = false;
    startHeading = 0;
    reset();
}

bool PathPlanner::begin() {
    reset();
    initialized = true;
    Logger::info("PathPlanner initialized");
    return true;
}

void PathPlanner::reset() {
    baseHeading = 0;
    originX = originY = 0;
    sideSign = 1;
    rowLength = FIELD_LENGTH_DEFAULT;
    rowWidth = MOWING_PATTERN_WIDTH;
    totalRows = 1;
    pass = 1;
    totalPasses = 1;
    currentRow = 0;
    rowLine = 0;
    posX = posY = 0;
    along = side = 0;
    mapForward = mapRight = 0;
    minAlong = maxAlong = 0;
    hasKnownEdge[0] = hasKnownEdge[1] = false;
    knownEdge[0] = knownEdge[1] = 0;
    blockedShifts = 0;
    rowTime = 0;
    lastUpdateTime = 0;
    turning = false;
    patternActive = false;
    perimeterTriggered = false;
}

void PathPlanner::startNewPattern(float heading) {
    if (!initialized) {
        return;
    }

    reset();
    startHeading = baseHeading = MowerMath::normalizeAngle(heading);
    sideSign = settings.fieldLeft ? -1 : 1;
    rowLength = settings.fieldLength;
    rowWidth = settings.rowWidth;
    totalRows = max(1, (int)lroundf(settings.fieldWidth / rowWidth));
    totalPasses = (settings.crossPass && totalRows > 1) ? 2 : 1;
    rowTime = 0;
    patternActive = true;

    Logger::info("New mowing pattern: " + String(totalRows) + " rows of " + String((int)rowLength) + " cm");
}

PatternState PathPlanner::getState() const {
    PatternState state = {};
    float s = startHeading * PI / 180.0f;
    state.turned = MowerMath::angleDifference(startHeading, baseHeading);
    state.originForward = originX * sinf(s) + originY * cosf(s);
    state.originRight = originX * cosf(s) - originY * sinf(s);
    state.rowLength = rowLength;
    state.rowWidth = rowWidth;
    state.minAlong = minAlong;
    state.maxAlong = maxAlong;
    // Rækker med lige numre begynder ved hjørnets ende, hvor de er lette at finde.
    // Det koster højst, at én række bliver klippet igen.
    int next = min(turning ? currentRow + 1 : currentRow, totalRows - 1);
    state.row = next - next % 2;
    state.totalRows = totalRows;
    state.sideSign = sideSign;
    state.pass = pass;
    state.totalPasses = totalPasses;
    return state;
}

Placement PathPlanner::getPlacement(const PatternState& state) {
    float turned = state.turned * PI / 180.0f;
    float toSide = state.row * state.rowWidth * state.sideSign;
    Placement place;
    place.forward = state.originForward - toSide * sinf(turned);
    place.right = state.originRight + toSide * cosf(turned);
    place.heading = state.turned;
    return place;
}

void PathPlanner::resume(const PatternState& state, float heading, float& x, float& y) {
    reset();
    baseHeading = MowerMath::normalizeAngle(heading);
    startHeading = MowerMath::normalizeAngle(heading - state.turned);
    sideSign = state.sideSign;
    rowLength = state.rowLength;
    rowWidth = state.rowWidth;
    minAlong = state.minAlong;
    maxAlong = state.maxAlong;
    currentRow = state.row;
    rowLine = currentRow * rowWidth;
    totalRows = state.totalRows;
    pass = state.pass;
    totalPasses = state.totalPasses;

    float s = startHeading * PI / 180.0f;
    originX = state.originForward * sinf(s) + state.originRight * cosf(s);
    originY = state.originForward * cosf(s) - state.originRight * sinf(s);
    Placement place = getPlacement(state);
    x = place.forward * sinf(s) + place.right * cosf(s);
    y = place.forward * cosf(s) - place.right * sinf(s);
    patternActive = true;

    Logger::info("Resuming pattern at row " + String(currentRow + 1) + " of " + String(totalRows));
}

void PathPlanner::update(float x, float y) {
    posX = x;
    posY = y;

    // Kaldes ikke under pause, så et ophold tælles ikke med
    unsigned long now = millis();
    if (now - lastUpdateTime < 500) {
        rowTime += now - lastUpdateTime;
    }
    lastUpdateTime = now;

    float h = baseHeading * PI / 180.0f;
    float dx = x - originX, dy = y - originY;
    along = dx * sinf(h) + dy * cosf(h);
    side = (dx * cosf(h) - dy * sinf(h)) * sideSign;
    if (patternActive) {
        minAlong = min(minAlong, along);
        maxAlong = max(maxAlong, along);
    }

    float s = startHeading * PI / 180.0f;
    mapForward = x * sinf(s) + y * cosf(s);
    mapRight = x * cosf(s) - y * sinf(s);
}

bool PathPlanner::shouldTurn() {
    if (!patternActive || turning) {
        return false;
    }
    return perimeterTriggered || getRemaining() <= 0 || rowTime > ROW_TIME_MAX;
}

float PathPlanner::getTargetHeading() {
    return MowerMath::normalizeAngle(isForwardRow() ? baseHeading : baseHeading + 180.0f);
}

float PathPlanner::getSideHeading() {
    return MowerMath::normalizeAngle(baseHeading + TURN_ANGLE * sideSign);
}

float PathPlanner::getSteerHeading() {
    // Positiv = robotten er til højre for linjen, set i kørselsretningen
    float offset = (side - rowLine) * sideSign * (isForwardRow() ? 1 : -1);
    float correction = constrain(offset * (float)LINE_GAIN, -(float)LINE_ANGLE_MAX, (float)LINE_ANGLE_MAX);
    return MowerMath::normalizeAngle(getTargetHeading() - correction);
}

Direction PathPlanner::getTurnDirection() {
    return ((sideSign > 0) == isForwardRow()) ? RIGHT : LEFT;
}

void PathPlanner::startTurn() {
    turning = true;
}

bool PathPlanner::isTurning() {
    return turning;
}

float PathPlanner::getDistanceToNextRow() {
    return (currentRow + 1) * rowWidth - side;
}

void PathPlanner::nextRow(bool blocked) {
    if (!patternActive) {
        return;
    }

    turning = false;
    perimeterTriggered = false;
    rowTime = 0;
    blockedShifts = blocked ? blockedShifts + 1 : 0;

    // Spærret i begge ender af feltet: det er ikke en enkelt ting, men sidekanten
    bool sideEdge = blockedShifts >= 2;
    if (sideEdge) {
        Logger::info("Side edge reached after row " + String(currentRow));
    }

    if (sideEdge || currentRow + 1 >= totalRows) {
        if (pass >= totalPasses || !startCrossPass()) {
            Logger::info("Pattern complete!");
            patternActive = false;
        }
        return;
    }

    currentRow++;
    // Kunne robotten ikke komme helt over, så følg linjen hvor den er
    rowLine = blocked ? side : currentRow * rowWidth;
    Logger::info("Row " + String(currentRow + 1) + " of " + String(totalRows));
}

bool PathPlanner::startCrossPass() {
    // Begynd hvor robotten er, og kør på tværs tilbage gennem det klippede
    bool atFarEnd = along > (minAlong + maxAlong) / 2;
    float span = atFarEnd ? along - minAlong : maxAlong - along;
    float length = side;
    int rows = (int)lroundf(span / rowWidth) + 1;
    if (length < rowWidth * 2 || rows < 2) {
        return false;
    }

    baseHeading = MowerMath::normalizeAngle(baseHeading - 90.0f * sideSign);
    sideSign = atFarEnd ? -sideSign : sideSign;
    originX = posX;
    originY = posY;
    rowLength = length;
    totalRows = rows;
    currentRow = 0;
    rowLine = 0;
    pass++;
    blockedShifts = 0;
    hasKnownEdge[0] = hasKnownEdge[1] = false;
    along = side = minAlong = maxAlong = 0;

    Logger::info("Cross pass: " + String(totalRows) + " rows of " + String((int)rowLength) + " cm");
    return true;
}

float PathPlanner::getProgress() {
    return isForwardRow() ? along : -along;
}

float PathPlanner::getRemaining() {
    return isForwardRow() ? rowLength - along : along;
}

void PathPlanner::edgeFound() {
    int end = isForwardRow() ? 0 : 1;
    knownEdge[end] = along;
    hasKnownEdge[end] = true;
}

bool PathPlanner::isNearKnownEdge() {
    int end = isForwardRow() ? 0 : 1;
    return hasKnownEdge[end] && fabsf(along - knownEdge[end]) < EDGE_MARGIN;
}

float PathPlanner::getRoomToSide(bool right) {
    bool towardNextRows = right == (getTurnDirection() == RIGHT);
    return towardNextRows ? (totalRows - 1) * rowWidth - side : side;
}

bool PathPlanner::isMownSide(bool right) {
    return pass > 1 || right != (getTurnDirection() == RIGHT);
}

bool PathPlanner::isPatternComplete() {
    return !patternActive;
}

int PathPlanner::getPercent() {
    if (!patternActive) {
        return 0;
    }
    float row = turning ? 1.0f : constrain(1.0f - getRemaining() / rowLength, 0.0f, 1.0f);
    float inPass = (currentRow + row) / totalRows;
    return (int)((pass - 1 + inPass) / totalPasses * 100.0f);
}

void PathPlanner::perimeterReached() {
    if (!patternActive) {
        return;
    }
    perimeterTriggered = true;
    Logger::info("Perimeter boundary reached - ending row " + String(currentRow));
}

bool PathPlanner::wasPerimeterTriggered() {
    return perimeterTriggered;
}

void PathPlanner::clearPerimeterTrigger() {
    perimeterTriggered = false;
}
