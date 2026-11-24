# Host-side lap-timer tests. They compile BLEasylap/main.cpp against stubs
# for the Pico SDK and BTstack. From this directory:
#   make test
#
# The eviction tests fail until confirming slots are kept for the whole
# confirmation window. That failure is the expected result on the current firmware.

CXX ?= g++
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter \
	-Istubs -I../BLEasylap
BIN := /tmp/lap_drop_slot_eviction_test

.PHONY: test clean

test: $(BIN)
	$(BIN)

$(BIN): lap_drop_slot_eviction_test.cpp ../BLEasylap/main.cpp \
		stubs/pico/time.h stubs/hardware/pio.h stubs/ir_timing.pio.h
	$(CXX) $(CXXFLAGS) -o $(BIN) lap_drop_slot_eviction_test.cpp

clean:
	rm -f $(BIN)
