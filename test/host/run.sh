#!/bin/sh
# Bygger og kører simuleringen på en PC (kræver kun g++)
# "run.sh draw" gemmer også tegninger af ruterne i /tmp/*.svg
set -e
cd "$(dirname "$0")"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT

# De to programmer er uafhængige og kører samtidig
(
g++ -std=c++17 -O2 -Wall -Wno-format -Istubs -o "$OUT/sim" sim.cpp \
    ../../src/hardware/IMU.cpp ../../src/hardware/Motors.cpp ../../src/hardware/Sensors.cpp ../../src/hardware/WheelSensors.cpp \
    ../../src/navigation/Movement.cpp ../../src/navigation/PathPlanner.cpp \
    ../../src/navigation/ObstacleAvoidance.cpp ../../src/navigation/Odometry.cpp \
    ../../src/navigation/CoverageMap.cpp ../../src/navigation/MowingNavigator.cpp \
    ../../src/system/Settings.cpp ../../src/system/MowingJournal.cpp ../../src/utils/Math.cpp
"$OUT/sim" "$@"
) > "$OUT/sim.log" 2>&1 &
SIM=$!

g++ -std=c++17 -O2 -Wall -Wno-format -Istubs -o "$OUT/perimeter" perimeter.cpp \
    ../../src/hardware/IMU.cpp ../../src/hardware/Motors.cpp ../../src/hardware/Sensors.cpp ../../src/hardware/WheelSensors.cpp \
    ../../src/hardware/PerimeterDecoder.cpp ../../src/hardware/PerimeterReceiver.cpp \
    ../../src/navigation/Movement.cpp ../../src/navigation/PerimeterGuard.cpp \
    ../../src/navigation/PerimeterFollower.cpp ../../src/navigation/PathPlanner.cpp \
    ../../src/system/StateManager.cpp \
    ../../src/navigation/ObstacleAvoidance.cpp ../../src/navigation/Odometry.cpp \
    ../../src/navigation/CoverageMap.cpp ../../src/navigation/MowingNavigator.cpp \
    ../../src/system/Settings.cpp ../../src/utils/Math.cpp
g++ -std=c++17 -O1 -Wall -Wno-format -Istubs -o "$OUT/safety" safety.cpp \
    ../../src/hardware/SafetySensors.cpp ../../src/system/Settings.cpp
g++ -std=c++17 -O1 -Wall -Wno-format -Istubs -o "$OUT/battery" battery.cpp \
    ../../src/hardware/MotorBattery.cpp ../../src/system/Settings.cpp
g++ -std=c++17 -O1 -Wall -Istubs -o "$OUT/access" access.cpp ../../src/web/AccessCode.cpp
RESULT=0
"$OUT/access" || RESULT=1
"$OUT/safety" || RESULT=1
"$OUT/battery" || RESULT=1
"$OUT/perimeter" || RESULT=1
wait $SIM || RESULT=1
cat "$OUT/sim.log"
exit $RESULT
