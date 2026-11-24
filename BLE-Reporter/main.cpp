//
// EasyLap BLE + DMD display
//
// IR transponder reader: captures pulse timings via GPIO interrupt,
// decodes 24-bit transponder ID with CRC8, debounces hits, and sends
// binary BLE notifications to a connected central.
//
// DMD (3 × P10 HUB12 panels, 96 × 16 px) shows the transponder ID
// locally on each valid hit.
//
// BLE device name : "EasyLap BLE"
// Service UUID    : ace1c514-1b38-4468-bf83-81b4c617616f
// Characteristic  : f1d67891-e38c-41cf-8b37-1de0e527d3de (Read|Write|Notify)
//
// Notification packets:
//   [0x01, ms3..ms0, v_int, v_dec]       heartbeat, every 1 s
//   [0x02, ms3..ms0, id2, id1, id0]      transponder hit
//
// Pin assignment:
//   GP2  SPI0 SCK   DMD shift clock
//   GP3  SPI0 MOSI  DMD serial data
//   GP4  A          DMD row-select bit 0
//   GP5  B          DMD row-select bit 1
//   GP6  /OE        DMD output enable (active LOW)
//   GP7  LAT        DMD latch (active HIGH pulse)
//   GP8  IR_IN      IR receiver signal (rising-edge interrupt)
//   GP9  ACTIVE_LED Active-hit indicator LED (HIGH = on)
//




#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/gpio.h"
#include "btstack.h"

#include "ble_server.h"
#include "ble_security.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>  // snprintf via stdio

#include "hardware/sync.h"
#include "pico/multicore.h"

static void formatLapTime(uint32_t ms, char* buf, size_t bufsz);

// ---------------------------------------------------------------------------
// BTstack software timers
// ---------------------------------------------------------------------------
static btstack_timer_source_t s_cmd_timer;

#include "HUB75_84x84/hub75_8484.h"
//#include "tassie/tassie.h"

// ---------------------------------------------------------------------------
// Hardware pins
// ---------------------------------------------------------------------------





// ---------------------------------------------------------------------------
// BLE command handling
//
// Incoming write packet formats:
//   [0x03, sub, ...]  Race status commands (see handle_race_cmd)
//   [0x04, MS1..MS4]  Lap time broadcast (ms, MSB first)
//   [0x05, ID1..ID3]  Transponder broadcast (MSB first)
//
// Race status sub-commands (data[1]):
//   0x03  Stop           0x07  Ready
//   0x04  Get Ready      0x08  Set
//   0x05  Go *           0x09  Countdown [sec_hi, sec_lo]
//   0x06  Line Up        0x0A  Last Lap
//                        0x0B  Complete
//



static void show_pairing_passkey(uint32_t passkey) {
    char buf[16];
    snprintf(buf, sizeof(buf), "PAIR\n%06lu", (unsigned long)passkey);
    dmd.clear();
    dmd.drawFullWidth(buf, BLUE, 2, false);
}

static void end_pairing_display() {
    showlogo();
}

void core1_entry() {
    while (true) {

        dodmdscan();
        sleep_ms(2);
    }
}




// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------
int main() {
    stdio_init_all();
    sleep_ms(500);   // let USB CDC enumerate so early printf() is visible

    printf("[BLEReporter] Initialising...\n");




    // BLE
    ble_server.setCommandCallback(&on_ble_command);
    ble_server.init();
    ble_security_init(&show_pairing_passkey, &end_pairing_display);
    btstack_run_loop_set_timer_handler(&s_cmd_timer, cmd_timer_handler);

    // DMD
    dodmdinit();
    dmd.scan_rows = 28;
    showlogo();
    //
    // // Start Core 1 for DMD Scan
    multicore_launch_core1(core1_entry);



    printf("[BLEReporter] Running - advertising as \"BLEReporter\"\n");

    // Blocks forever, dispatching BLE and timer events
    btstack_run_loop_execute();

    return 0;
}

// Format milliseconds as "SS.mm" (seconds + hundredths)
static void formatLapTime(uint32_t ms, char* buf, size_t bufsz) {
    uint32_t secs  = ms / 1000;
    uint32_t cents = (ms % 1000) / 10;
    snprintf(buf, bufsz, "%lu.%02lu", (unsigned long)secs, (unsigned long)cents);
}
