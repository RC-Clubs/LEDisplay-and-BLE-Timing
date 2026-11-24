#!/bin/sh
# Compile and run the lap-name out-of-bounds tests against the firmware handler.
# Exits 0 only when every test passes. On the unfixed tree the short-write and
# unterminated-name tests fail.
set -eu
cd "$(dirname "$0")/../.."
OUT="${TMPDIR:-/tmp}/lap_name_oob_test"
g++ -std=c++17 -fsanitize=address -fno-omit-frame-pointer -g -O1 \
    -I BLE-Reporter/HUB75_84x84 \
    -I BLE-Reporter \
    BLE-Reporter/test/lap_name_oob_test.cpp \
    -o "$OUT"
ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0:abort_on_error=1}" "$OUT"
