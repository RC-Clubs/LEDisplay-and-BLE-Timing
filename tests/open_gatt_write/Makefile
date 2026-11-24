# Host tests for open GATT writes on the race display.
# BTstack is the pico-sdk 2.3.1 submodule pin (bluekitchen/btstack eb0bb8b5).
#
#   make -C tests/open_gatt_write
#
# The suite is expected to fail until writes require a bonded, encrypted,
# authenticated LE Secure Connection.

ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
BTSTACK_COMMIT := eb0bb8b5ea6d234ccb940313b47f7a5c3b4e20ec
BTSTACK_SRC ?= $(abspath $(dir $(lastword $(MAKEFILE_LIST))))/third_party/btstack
BUILD := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))/build
CXX ?= g++
CC ?= gcc
CXXFLAGS := -std=c++17 -Wall -Wextra -Wno-unused-parameter -I$(ROOT)/tests/open_gatt_write/include -I$(ROOT)/tests/open_gatt_write -I$(BTSTACK_SRC)/src -I$(ROOT)/BLE-Reporter -I$(BUILD) -DENABLE_BLE=1
CFLAGS := -std=c11 -Wall -Wextra -Wno-unused-parameter -I$(ROOT)/tests/open_gatt_write/include -I$(BTSTACK_SRC)/src -I$(ROOT)/BLE-Reporter -DENABLE_BLE=1

.PHONY: all fetch test clean

all: test

fetch:
	@if [ ! -f "$(BTSTACK_SRC)/src/ble/att_db.c" ]; then \
		rm -rf "$(BTSTACK_SRC)"; \
		git clone --filter=blob:none --sparse https://github.com/bluekitchen/btstack.git "$(BTSTACK_SRC)"; \
		git -C "$(BTSTACK_SRC)" sparse-checkout set src tool; \
		git -C "$(BTSTACK_SRC)" checkout $(BTSTACK_COMMIT); \
	fi
	@test "$$(git -C "$(BTSTACK_SRC)" rev-parse HEAD)" = "$(BTSTACK_COMMIT)"

$(BUILD)/picodmd.h: $(ROOT)/BLE-Reporter/picodmd.gatt fetch
	mkdir -p $(BUILD)
	python3 $(BTSTACK_SRC)/tool/compile_gatt.py $< $@

$(BUILD)/att_db.o: $(BTSTACK_SRC)/src/ble/att_db.c fetch
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/btstack_util.o: $(BTSTACK_SRC)/src/btstack_util.c fetch
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/ble_server.o: $(ROOT)/BLE-Reporter/ble_server.cpp $(BUILD)/picodmd.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/hub75.o: $(ROOT)/BLE-Reporter/HUB75_84x84/hub75.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/font.o: $(ROOT)/BLE-Reporter/font.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/platform_stubs.o: platform_stubs.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/display_wrap.o: display_wrap.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/test_open_gatt_write.o: test_open_gatt_write.cpp $(BUILD)/picodmd.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/test_open_gatt_write: $(BUILD)/test_open_gatt_write.o $(BUILD)/ble_server.o $(BUILD)/hub75.o $(BUILD)/font.o $(BUILD)/platform_stubs.o $(BUILD)/display_wrap.o $(BUILD)/att_db.o $(BUILD)/btstack_util.o
	$(CXX) -o $@ $^ -Wl,--wrap=_ZN5HUB755clearEv -Wl,--wrap=_ZN5HUB7513drawFullWidthEPKc5Colorib -Wl,--wrap=_ZN5HUB759draw_textEiiPKc5Colori

test: $(BUILD)/test_open_gatt_write
	$(BUILD)/test_open_gatt_write

clean:
	rm -rf $(BUILD)
