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
// BLE device name : "BLEasylap"
// Service UUID    : ace1c514-1b38-4468-bf83-81b4c617616d
// Characteristic  : f1d67891-e38c-41cf-8b37-1de0e527d3dd (Read|Write|Notify)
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


#define IR_RECEIVER_PIN   11
#define ACTIVELED_PIN     10
#define POWER33_PIN     9

#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "ir_timing.pio.h"
#include "btstack.h"

#include "ble_server.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>  // snprintf via stdio

#include "hardware/sync.h"
#include "pico/multicore.h"


// ---------------------------------------------------------------------------
// BTstack software timers
// ---------------------------------------------------------------------------
static btstack_timer_source_t s_scan_timer;
static btstack_timer_source_t s_heartbeat_timer;
static btstack_timer_source_t s_cmd_timer;


// ---------------------------------------------------------------------------
// Hardware pins
// ---------------------------------------------------------------------------


// PIO state machine used for IR edge timing
static PIO  ir_pio = pio0;
static int ir_sm  = -1;

// ---------------------------------------------------------------------------
// IR decoder — ported from testBLE.ino
// ---------------------------------------------------------------------------
#define TIMING_TOLERANCE  2     // µs tolerance for pulse-width comparisons

enum DecoderState {
    IDLE,
    WAITING_FOR_PACKET,
    RECEIVING_BITS,
    PROCESS_PACKET
};


static volatile int bitPos = 0;
static volatile bool       bits[50];          // decoded bit stream (main-loop only)
static uint8_t    dataBytes[4];       // decoded bytes (3 data + 1 CRC)
static volatile DecoderState state = IDLE;


 // uint32_t d[50];
 // uint8_t bp[50];
 // uint8_t s[50];
 // uint8_t dbp =0;

// ---------------------------------------------------------------------------
// Debounce table — suppresses repeat detections of the same transponder
// ---------------------------------------------------------------------------
#define DEBOUNCE_MS       2000
#define MAX_TRANSPONDERS  16
#define EMPTY_ID          0xFFFFFFFFu

struct TransponderRecord {
    uint32_t id;
    uint32_t lastSeenMs;
    uint8_t count;
};
static TransponderRecord transponders[MAX_TRANSPONDERS];

// Active-LED auto-off: non-zero means turn LED off after 100 ms
static volatile uint32_t msLedTime = 0;



// ---------------------------------------------------------------------------
// IR helper functions
// ---------------------------------------------------------------------------

static inline bool isInRange(uint32_t value, uint32_t target) {
    return value >= (target - TIMING_TOLERANCE) &&
           value <= (target + TIMING_TOLERANCE);
}

static uint8_t getCRC8(const uint8_t* data, uint8_t len) {
    uint8_t remainder = 0;
    for (uint8_t i = 0; i < len; i++) {
        remainder ^= data[i];
        for (uint8_t j = 8; j > 0; j--)
            remainder = (remainder & 0x80) ? (remainder << 1) ^ 0x07
                                           : (remainder << 1);
    }
    return remainder;
}

static void debounceInit() {
    for (int i = 0; i < MAX_TRANSPONDERS; i++) {
        transponders[i].id         = EMPTY_ID;
        transponders[i].lastSeenMs = 0;
    }
}

static bool debounceCheck(uint32_t id) {
    uint32_t now = to_ms_since_boot(get_absolute_time());
    int freeSlot   = -1;
    int oldestSlot =  0;
    uint32_t oldestAge = 0;

    for (int i = 0; i < MAX_TRANSPONDERS; i++) {
        uint32_t age = now - transponders[i].lastSeenMs;

        if ( age >= DEBOUNCE_MS)
        {
            transponders[i].id = EMPTY_ID;
        }

        if (transponders[i].id == id) {
            if (transponders[i].count == 2 ) {
                // transponders[i].lastSeenMs = now;
                // transponders[i].count=0;
                transponders[i].count++;
                return true;
            }
            if (transponders[i].count < 2 )
            {
                transponders[i].count++;
            }
            return false;
        }

        if (transponders[i].id == EMPTY_ID ) {
            if (freeSlot < 0) freeSlot = i;
        }
        if (age > oldestAge) {
            oldestAge = age;
            oldestSlot = i;
        }
    }

    // New ID or ID that was evicted/expired
    int slot = (freeSlot >= 0) ? freeSlot : oldestSlot;
    transponders[slot].id          = id;
    transponders[slot].lastSeenMs  = now;
    transponders[slot].count=1;
    return false;
}

static void resetDecoder(bool output) {
     // if (output) printf("resetDecoder()\n");
     //  for (int i = 0; i < 30; i++) {
     //    if (output)  printf("duration %lu %d %d\n", (unsigned long)d[i], bp[i], s[i]);
     //      d[i] = 0;
     //      bp[i] = 0;
     //     s[i] = 0;
     //  }
     //  dbp = 0;

    //sleep_ms(10);

    bitPos = 0;
    state = WAITING_FOR_PACKET;
}

// ---------------------------------------------------------------------------
// Core 1 entry point: drains PIO RX FIFO and runs the IR decoder.
// Replaces the GPIO interrupt; PIO measures rising-to-rising intervals
// in µs with no CPU involvement, eliminating ISR jitter.
// ---------------------------------------------------------------------------

#define PACKET_BITS 32

// Even parity over bits[end-8 .. end-1]; `end` must be a byte boundary in 8..32.
static bool parityCheck(int end)
{
    if (end < 8 || end > PACKET_BITS) return false;
    int ones = 0;
    for (int b = end - 8; b < end; b++)
        if (!bits[b]) ones++;
    return !(ones & 1);
}

uint32_t roundToNearest5Int(uint32_t num) {
  return ((num + 2) / 5) * 5;
}

static void decodeIR(uint32_t duration)
{
    duration = roundToNearest5Int(duration);

    // Work on one local copy of the index so every bits[] access below is
    // checked against the same value; 0..PACKET_BITS is the only valid range.
    int pos = bitPos;
    if (state == RECEIVING_BITS && (pos < 0 || pos > PACKET_BITS)) {
        resetDecoder(false);
        return;
    }

    if (state == RECEIVING_BITS && duration > 110 && pos > 25 && pos < PACKET_BITS )
    {
        uint8_t obitPos = pos;
        for (int i = pos ; i <= PACKET_BITS; i++)
         bits[i] = false;

        bitPos = PACKET_BITS;
        const bool parityOk = parityCheck(PACKET_BITS);
        if (parityOk != bits[PACKET_BITS]) {
            //printf("[IR] Parity error3 at bit %d o%d\n", bitPos, obitPos);
            resetDecoder(0);
            return;
        }
        //printf("[IR] PROCESS_PACKET3 b%d\n", obitPos );
        state = PROCESS_PACKET;
        return;
    }

    // if (bitPos == 32 && state == RECEIVING_BITS)
    // {
    //     bits[bitPos++] = true;
    // }



    if (pos >= PACKET_BITS || state == PROCESS_PACKET) {
        if (state == RECEIVING_BITS)
        {
            bitPos = PACKET_BITS;
            // const bool parityOk = parityCheck();
            // if (parityOk == bits[bitPos]) {
            //     printf("[IR] Parity error4 \n");
            //     resetDecoder(1);
            //     return;
            // }
            state = PROCESS_PACKET;
        }
        return;
    }


    if (duration > 400) {
        if (state == WAITING_FOR_PACKET)
        {

            // dbp=0;
            //  d[dbp] = duration;
            //  s[dbp] = state;

            state = RECEIVING_BITS;
            bitPos = 0;

            // bp[dbp++] = bitPos;
        }
        return;
    }

    if (state != RECEIVING_BITS) return;

      // d[dbp] = duration;
      // s[dbp] = state;
      // bp[dbp++] = bitPos;



    while (duration > 0) {
        if (pos < 0 || pos >= PACKET_BITS) {
            //state = PROCESS_PACKET;
            break;
        }
        if (duration > 15) {
            bits[pos++] = false;
            duration -= 10;
        } else if (duration == 15) {
            // A 15 us mark retracts the previous bit; with nothing stored it
            // is not a valid packet, so start over.
            if (pos == 0) {
                resetDecoder(false);
                return;
            }
            if (pos == 8 || pos == 16 || pos == 24 || pos == 32) {
                // int ones = 0;
                // for (int b = bitPos - 8; b < bitPos; b++)
                //     if (!bits[b]) ones++;
                const bool parityOk = parityCheck(pos);
                if (parityOk == bits[pos]) {
                    //printf("[IR] Parity error2 at bit %d\n", bitPos);
                    resetDecoder(false);
                    return;
                }
                if (pos == 32)
                {
                    //printf("[IR] PROCESS_PACKET1\n");
                    bitPos = pos;
                    state = PROCESS_PACKET;
                    return;
                }
            }
            pos--;
            duration = 0;
        } else {
            bits[pos++] = true;
            duration = 0;
        }


    }

    bitPos = pos;
}

void core1_entry() {
    while (true) {

        // 1. Drain IR FIFO and decode (now on Core 1)
        // This ensures low-latency processing of the PIO timing data.
        while (ir_sm != -1 && !pio_sm_is_rx_fifo_empty(ir_pio, (uint)ir_sm)) {
            uint32_t duration = pio_sm_get_blocking (ir_pio, (uint)ir_sm) + 4;
                decodeIR(duration);
        }
    }
}

// ---------------------------------------------------------------------------
// processPacket — decode accumulated edge timings and send BLE notification.
// Called from BTstack run-loop context (ir_poll_timer), never from ISR.
// ---------------------------------------------------------------------------
static void processPacket() {
    // for (int i = 0; i < 30; i++) {
    //     printf("duration %lu %d \n", (unsigned long)d[i], bp[i]);
    // }
    uint32_t data32 = 0;
    for (int i = 0; i < 32; i++) {
        if (!bits[i])
            data32 |= (1u << (31 - i));   // MSB first
    }

    dataBytes[0] = (data32 >> 24) & 0xFF;
    dataBytes[1] = (data32 >> 16) & 0xFF;
    dataBytes[2] = (data32 >>  8) & 0xFF;
    dataBytes[3] =  data32        & 0xFF;

    //if (dataBytes[2] == 0xFF) return;

   //printf("[IR] RAW data %x %x %x %x \n",  dataBytes[0], dataBytes[1], dataBytes[2], dataBytes[3]);

    uint8_t crc = getCRC8(dataBytes, 3);

     // if (dataBytes[3]  < crc - 1 ||  dataBytes[3]  >crc +1)
     // {
     //     return;
     // }

    if (crc != dataBytes[3] ) return;

    uint32_t transponderID = ((uint32_t)dataBytes[2] << 16)
                           | ((uint32_t)dataBytes[1] <<  8)
                           |  (uint32_t)dataBytes[0];


    uint32_t now_ms = to_ms_since_boot(get_absolute_time());
    if (transponderID > 1000000) return;
    if (transponderID < 9999) return;
    //printf("[IR] RAW Transponder %d at %lu ms\n", (unsigned)transponderID, (unsigned long)now_ms);
    if (!debounceCheck(transponderID)) return;

   // uint32_t now_ms = to_ms_since_boot(get_absolute_time());


    //printf("[IR] Transponder %d at %lu ms\n",
    //       (unsigned)transponderID, (unsigned long)now_ms);

    uint8_t notice[8] = {
        0x02,
        (uint8_t)((now_ms >> 24) & 0xFF),
        (uint8_t)((now_ms >> 16) & 0xFF),
        (uint8_t)((now_ms >>  8) & 0xFF),
        (uint8_t)( now_ms        & 0xFF),
        dataBytes[2], dataBytes[1], dataBytes[0]
    };
    if (ble_server.isConnected())
    {
        ble_server.sendNotification(notice, sizeof(notice));
    }

    // Flash the active LED for 100 ms
    gpio_put(ACTIVELED_PIN, 0);
    msLedTime = now_ms;
}


static void scan_timer_handler(btstack_timer_source_t* ts) {

    // 2. Process complete IR packets
    // Packet processing and BLE notifications must happen on Core 0.
    if (state == PROCESS_PACKET) {
        processPacket();
        //bitPos = 0;
        resetDecoder(false);
    }

    if (msLedTime) {
        uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        if (now_ms - msLedTime > 100) {
            msLedTime = 0;
            gpio_put(ACTIVELED_PIN, 1);   // LED back on (active HIGH = idle)
        }
    }
    btstack_run_loop_set_timer(ts, 2);
    btstack_run_loop_add_timer(ts);
}

// Sends a heartbeat notification to the connected central every 1 s.
static void heartbeat_handler(btstack_timer_source_t* ts) {
    if (ble_server.isConnected()) {
        uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        uint8_t data[7] = {
            0x01,
            (uint8_t)((now_ms >> 24) & 0xFF),
            (uint8_t)((now_ms >> 16) & 0xFF),
            (uint8_t)((now_ms >>  8) & 0xFF),
            (uint8_t)( now_ms        & 0xFF),
            0,   // battery voltage integer part (not measured)
            0    // battery voltage decimal part
        };
        ble_server.sendNotification(data, sizeof(data));
    }
    btstack_run_loop_set_timer(ts, 1000);
    btstack_run_loop_add_timer(ts);
}



// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------
int main() {
    stdio_init_all();
    sleep_ms(500);   // let USB CDC enumerate so early printf() is visible

    printf("[BLEASYLAP] Initialising...\n");


    gpio_init(POWER33_PIN);
    gpio_set_dir(POWER33_PIN, GPIO_OUT);
    gpio_put(POWER33_PIN, 0);

    // Active LED (HIGH = idle/on, LOW = hit flash)
    gpio_init(ACTIVELED_PIN);
    gpio_set_dir(ACTIVELED_PIN, GPIO_OUT);
    gpio_put(ACTIVELED_PIN, 1);

    // IR receiver: PIO-based edge timer (replaces GPIO interrupt)
    uint ir_offset = pio_add_program(ir_pio, &ir_timing_program);
    ir_sm = pio_claim_unused_sm(ir_pio, true);
    ir_timing_program_init(ir_pio, (uint)ir_sm, ir_offset, IR_RECEIVER_PIN);
    debounceInit();
    state = WAITING_FOR_PACKET;

    // BLE
    ble_server.init();
    //btstack_run_loop_set_timer_handler(&s_cmd_timer, cmd_timer_handler);



    btstack_run_loop_set_timer_handler(&s_scan_timer, scan_timer_handler);
    btstack_run_loop_set_timer(&s_scan_timer, 2);
    btstack_run_loop_add_timer(&s_scan_timer);


    // Heartbeat: every 1000 ms
    btstack_run_loop_set_timer_handler(&s_heartbeat_timer, heartbeat_handler);
    btstack_run_loop_set_timer(&s_heartbeat_timer, 1000);
    btstack_run_loop_add_timer(&s_heartbeat_timer);

    printf("[BLEASYLAP] Running - advertising as \"BLEasylap\"\n");

    sleep_ms(500);
    // Start Core 1 for IR timing and decoding
    multicore_launch_core1(core1_entry);

    sleep_ms(500);

    // Blocks forever, dispatching BLE and timer events
    btstack_run_loop_execute();

    return 0;
}
