#!/bin/sh
# Compile the forged-lap-hit tests against BLEasylap/main.cpp and run them.
# Exit status is non-zero while CRC-only infrared frames are reported as hits.
set -eu
cd "$(dirname "$0")/.."
g++ -std=c++17 -Wall -Wextra -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-parameter -Wno-unused-function -O0 -g \
    -I tests/stubs -I BLEasylap \
    tests/forged_ir_lap_hit_test.cpp -o /tmp/forged_ir_lap_hit_test
/tmp/forged_ir_lap_hit_test
