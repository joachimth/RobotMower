#!/bin/sh
# Bygger og kører simuleringen på en PC (kræver kun g++)
set -e
cd "$(dirname "$0")"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
g++ -std=c++17 -Wall -Wno-format -Istubs -o "$OUT/sim" sim.cpp \
    ../../src/hardware/IMU.cpp ../../src/hardware/Motors.cpp \
    ../../src/navigation/Movement.cpp ../../src/navigation/PathPlanner.cpp \
    ../../src/system/Settings.cpp ../../src/utils/Math.cpp
"$OUT/sim"
