CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Wno-unused-parameter -O1 -g
CFLAGS ?= -std=c11 -Wall -Wno-unused-parameter -O1 -g

ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
REPO := $(abspath $(ROOT)/../..)
BTSTACK := $(REPO)/tests/third_party/btstack
GEN := $(ROOT)/build/generated
BUILD := $(ROOT)/build

INC_FW := -I$(ROOT)/include -I$(GEN) -I$(REPO)/BLEasylap
INC_ATT := -I$(ROOT) -I$(BTSTACK)/src -I$(BTSTACK)/src/ble

TESTS := \
	unauthenticated_central_gets_no_hit \
	unauthenticated_hold_does_not_block_scorer \
	bonded_scorer_receives_transponder_and_heartbeat \
	encryption_required_at_notification_time \
	other_bonded_central_receives_nothing \
	write_command_does_not_bypass

.PHONY: test clean

test: $(BUILD)/open_notifications_test
	@fail=0; \
	for t in $(TESTS); do \
	  if $(BUILD)/open_notifications_test $$t; then \
	    echo "PASS $$t"; \
	  else \
	    echo "FAIL $$t"; \
	    fail=1; \
	  fi; \
	done; \
	exit $$fail

$(GEN)/picodmd.h: $(REPO)/BLEasylap/picodmd.gatt $(BTSTACK)/tool/compile_gatt.py
	mkdir -p $(GEN)
	python3 $(BTSTACK)/tool/compile_gatt.py $(REPO)/BLEasylap/picodmd.gatt $(GEN)/picodmd.h

$(BUILD)/att_db.o: $(BTSTACK)/src/ble/att_db.c $(GEN)/picodmd.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(INC_ATT) -c $(BTSTACK)/src/ble/att_db.c -o $@

$(BUILD)/btstack_util.o: $(BTSTACK)/src/btstack_util.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(INC_ATT) -c $(BTSTACK)/src/btstack_util.c -o $@

$(BUILD)/host_stack.o: $(ROOT)/host_stack.cpp $(ROOT)/host_stack.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC_FW) $(INC_ATT) -c $(ROOT)/host_stack.cpp -o $@

$(BUILD)/ble_server.o: $(REPO)/BLEasylap/ble_server.cpp $(GEN)/picodmd.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC_FW) -c $(REPO)/BLEasylap/ble_server.cpp -o $@

# Keep function-local statics intact. Export only the decoder and timer entry
# points the tests call, by renaming the local symbols to the external C++ names.
$(BUILD)/main.o: $(REPO)/BLEasylap/main.cpp $(GEN)/picodmd.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC_FW) -Dmain=bleasylap_main -c $(REPO)/BLEasylap/main.cpp -o $@
	objcopy \
		--redefine-sym _ZL18scan_timer_handlerP20btstack_timer_source=_Z18scan_timer_handlerP20btstack_timer_source \
		--redefine-sym _ZL17heartbeat_handlerP20btstack_timer_source=_Z17heartbeat_handlerP20btstack_timer_source \
		--redefine-sym _ZL4bits=bits \
		--redefine-sym _ZL5state=state \
		--globalize-symbol=_Z18scan_timer_handlerP20btstack_timer_source \
		--globalize-symbol=_Z17heartbeat_handlerP20btstack_timer_source \
		--globalize-symbol=bits \
		--globalize-symbol=state \
		$@

$(BUILD)/open_notifications_test.o: $(ROOT)/open_notifications_test.cpp $(GEN)/picodmd.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC_FW) -c $(ROOT)/open_notifications_test.cpp -o $@

$(BUILD)/open_notifications_test: $(BUILD)/open_notifications_test.o $(BUILD)/host_stack.o $(BUILD)/ble_server.o $(BUILD)/main.o $(BUILD)/att_db.o $(BUILD)/btstack_util.o
	$(CXX) $(CXXFLAGS) -o $@ $^

clean:
	rm -rf $(BUILD)
