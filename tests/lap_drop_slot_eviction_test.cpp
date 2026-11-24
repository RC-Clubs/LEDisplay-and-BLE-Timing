// Host test for the BLEasylap lap path at the firmware sources included below.
//
// Each infrared packet is a rising-edge interval list. core1_entry() adds the
// PIO's 4µs correction and calls decodeIR(). The 2ms scan timer then runs
// processPacket(), which checks CRC8, the 9999..1000000 id window, the
// 16-slot debounce table, and (when a central is connected and subscribed)
// the lap notification.
//
// Run from tests/:
//   make test
//
// The eviction cases are expected to fail until a confirming transponder is
// kept for the whole confirmation window.

#include "pico/time.h"
#include "hardware/pio.h"

#include <cstdint>
#include <cstdio>
#include <vector>

struct LapNote {
    uint8_t b[8];
    uint16_t len;
};

static std::vector<LapNote> g_notes;
static bool g_connected = true;
static bool g_subscribed = true;

#define main bleasylap_firmware_main
#include "../BLEasylap/main.cpp"
#undef main

bool BLEServer::isConnected() const {
    return g_connected;
}

void BLEServer::sendNotification(const uint8_t* data, uint16_t len) {
    // Mirrors BLEasylap/ble_server.cpp: a connected central with the
    // notification bit clear must not receive the packet.
    if (!g_connected || !g_subscribed) return;
    LapNote note{};
    note.len = len;
    uint16_t n = len > 8 ? 8 : len;
    for (uint16_t i = 0; i < n; i++) note.b[i] = data[i];
    g_notes.push_back(note);
}

void BLEServer::init() {}

void BLEServer::handleWrite(const uint8_t* data, uint16_t len) {
    (void)data;
    (void)len;
}

BLEServer ble_server;

static void set_ms(uint32_t ms) {
    host_time_us() = (uint64_t)ms * 1000ull;
}

static void push_interval_us(uint32_t interval_us) {
    // ir_timing.pio pushes a ~4µs under-count. core1_entry adds 4.
    host_ir_fifo_push(interval_us - 4u);
}

static void queue_packet(uint32_t id, bool corrupt_crc) {
    uint8_t raw[3] = {
        (uint8_t)(id & 0xFFu),
        (uint8_t)((id >> 8) & 0xFFu),
        (uint8_t)((id >> 16) & 0xFFu),
    };
    uint8_t crc = getCRC8(raw, 3);
    if (corrupt_crc) crc = (uint8_t)(crc ^ 0xFFu);

    bool one[32];
    uint8_t bytes[4] = {raw[0], raw[1], raw[2], crc};
    for (int b = 0; b < 4; b++) {
        for (int bit = 0; bit < 8; bit++) {
            one[b * 8 + bit] = ((bytes[b] >> (7 - bit)) & 1) != 0;
        }
    }

    host_ir_fifo_reset();
    // Long gap moves WAITING_FOR_PACKET into RECEIVING_BITS.
    push_interval_us(500);
    int i = 0;
    while (i < 32) {
        if (!one[i]) {
            // 10µs rising-edge spacing is a single 0 bit.
            push_interval_us(10);
            i++;
            continue;
        }
        int j = i;
        while (j < 32 && one[j]) j++;
        if (j == 32) {
            // A run of 1-bits through bit 31. decodeIR stops at bit 32.
            push_interval_us(10u * (uint32_t)(32 - i + 1));
            break;
        }
        // N 1-bits followed by a 0-bit occupy one (N+1)*10µs gap.
        push_interval_us(10u * (uint32_t)(j - i + 1));
        i = j + 1;
    }
    // The following edge sees bitPos >= 32 and marks PROCESS_PACKET.
    push_interval_us(10);
}

static bool drain_core1() {
    host_ir_fifo().escape = 1;
    if (setjmp(host_ir_fifo().jmp) == 0) {
        core1_entry();
    }
    host_ir_fifo().escape = 0;
    return state == PROCESS_PACKET;
}

static bool feed(uint32_t id, bool corrupt_crc = false) {
    queue_packet(id, corrupt_crc);
    if (!drain_core1()) {
        std::fprintf(stderr,
                     "  decoder stopped in state %d at bit %d for id %u\n",
                     (int)state, bitPos, id);
        return false;
    }
    btstack_timer_source_t timer{};
    scan_timer_handler(&timer);
    return state == WAITING_FOR_PACKET;
}

static void reset_firmware() {
    debounceInit();
    for (int i = 0; i < MAX_TRANSPONDERS; i++) {
        transponders[i].count = 0;
    }
    bitPos = 0;
    state = WAITING_FOR_PACKET;
    for (int i = 0; i < 50; i++) bits[i] = false;
    msLedTime = 0;
    ir_sm = 0;
    g_notes.clear();
    g_connected = true;
    g_subscribed = true;
    host_ir_fifo().escape = 0;
    host_ir_fifo_reset();
}

static uint32_t note_id(const LapNote& note) {
    return ((uint32_t)note.b[5] << 16) | ((uint32_t)note.b[6] << 8) | note.b[7];
}

static uint32_t note_ms(const LapNote& note) {
    return ((uint32_t)note.b[1] << 24) | ((uint32_t)note.b[2] << 16) |
           ((uint32_t)note.b[3] << 8) | note.b[4];
}

static void dump_notes() {
    std::fprintf(stderr, "  notifications: %zu\n", g_notes.size());
    for (const LapNote& note : g_notes) {
        if (note.len != 8 || note.b[0] != 0x02) {
            std::fprintf(stderr, "    len=%u type=0x%02x\n", note.len,
                         note.len ? note.b[0] : 0);
            continue;
        }
        std::fprintf(stderr, "    lap id=%u t=%u\n", note_id(note), note_ms(note));
    }
}

static int count_laps(uint32_t id) {
    int count = 0;
    for (const LapNote& note : g_notes) {
        if (note.len == 8 && note.b[0] == 0x02 && note_id(note) == id) count++;
    }
    return count;
}

static bool expect_one_lap(uint32_t id, uint32_t at_ms) {
    if (count_laps(id) != 1 || g_notes.size() != 1) {
        std::fprintf(stderr, "  expected one lap for %u at %u ms\n", id, at_ms);
        dump_notes();
        return false;
    }
    if (note_ms(g_notes[0]) != at_ms || note_id(g_notes[0]) != id) {
        std::fprintf(stderr, "  lap payload mismatch for %u\n", id);
        dump_notes();
        return false;
    }
    return true;
}

static bool expect_no_laps() {
    if (!g_notes.empty()) {
        std::fprintf(stderr, "  expected no lap notification\n");
        dump_notes();
        return false;
    }
    return true;
}

static bool third_sighting_of_one_car_notifies() {
    reset_firmware();
    const uint32_t id = 12345;
    set_ms(5000);
    if (!feed(id)) return false;
    set_ms(5002);
    if (!feed(id)) return false;
    set_ms(5004);
    if (!feed(id)) return false;
    return expect_one_lap(id, 5004);
}

static bool repeated_sightings_inside_window_notify_once() {
    reset_firmware();
    const uint32_t id = 22222;
    uint32_t t = 6000;
    for (int i = 0; i < 10; i++) {
        set_ms(t);
        if (!feed(id)) return false;
        t += 2;
    }
    return expect_one_lap(id, 6004);
}

static bool third_sighting_at_end_of_first_seen_window_notifies() {
    reset_firmware();
    const uint32_t id = 33333;
    set_ms(10000);
    if (!feed(id)) return false;
    set_ms(11000);
    if (!feed(id)) return false;
    set_ms(11999);
    if (!feed(id)) return false;
    return expect_one_lap(id, 11999);
}

static bool silence_of_two_seconds_starts_a_new_lap() {
    reset_firmware();
    const uint32_t id = 44444;
    set_ms(20000);
    if (!feed(id)) return false;
    set_ms(20010);
    if (!feed(id)) return false;
    set_ms(20020);
    if (!feed(id)) return false;
    set_ms(22020);
    if (!feed(id)) return false;
    set_ms(22022);
    if (!feed(id)) return false;
    set_ms(22024);
    if (!feed(id)) return false;
    if (count_laps(id) != 2 || g_notes.size() != 2) {
        std::fprintf(stderr, "  expected two laps for %u\n", id);
        dump_notes();
        return false;
    }
    if (note_ms(g_notes[0]) != 20020 || note_ms(g_notes[1]) != 22024) {
        std::fprintf(stderr, "  lap timestamps mismatch\n");
        dump_notes();
        return false;
    }
    return true;
}

static bool sighting_two_seconds_after_last_repeat_does_not_finish_lap() {
    reset_firmware();
    const uint32_t id = 55555;
    set_ms(10000);
    if (!feed(id)) return false;
    set_ms(11999);
    if (!feed(id)) return false;
    set_ms(13999);
    if (!feed(id)) return false;
    return expect_no_laps();
}

static bool bad_crc_packets_cannot_evict_a_confirming_car() {
    reset_firmware();
    const uint32_t id = 60001;
    set_ms(30000);
    if (!feed(id)) return false;
    set_ms(30002);
    if (!feed(id)) return false;
    uint32_t t = 30002;
    for (int i = 0; i < MAX_TRANSPONDERS * 2; i++) {
        t += 2;
        set_ms(t);
        if (!feed(70000u + (uint32_t)i, true)) return false;
    }
    t += 2;
    set_ms(t);
    if (!feed(id)) return false;
    return expect_one_lap(id, t);
}

static bool out_of_range_ids_cannot_evict_a_confirming_car() {
    reset_firmware();
    const uint32_t id = 60002;
    set_ms(40000);
    if (!feed(id)) return false;
    set_ms(40002);
    if (!feed(id)) return false;
    uint32_t t = 40002;
    for (int i = 0; i < MAX_TRANSPONDERS; i++) {
        t += 2;
        set_ms(t);
        if (!feed(9998u)) return false;
        t += 2;
        set_ms(t);
        if (!feed(1000001u)) return false;
    }
    t += 2;
    set_ms(t);
    if (!feed(id)) return false;
    return expect_one_lap(id, t);
}

static bool ids_outside_window_never_notify() {
    reset_firmware();
    const uint32_t ids[] = {0u, 1u, 9998u, 1000001u, 16777215u};
    uint32_t t = 45000;
    for (uint32_t id : ids) {
        for (int n = 0; n < 3; n++) {
            set_ms(t);
            if (!feed(id)) return false;
            t += 2;
        }
    }
    return expect_no_laps();
}

static bool boundary_ids_notify() {
    reset_firmware();
    set_ms(47000);
    if (!feed(9999u)) return false;
    set_ms(47002);
    if (!feed(9999u)) return false;
    set_ms(47004);
    if (!feed(9999u)) return false;
    set_ms(47010);
    if (!feed(1000000u)) return false;
    set_ms(47012);
    if (!feed(1000000u)) return false;
    set_ms(47014);
    if (!feed(1000000u)) return false;
    if (count_laps(9999u) != 1 || count_laps(1000000u) != 1 || g_notes.size() != 2) {
        std::fprintf(stderr, "  expected laps for both boundary ids\n");
        dump_notes();
        return false;
    }
    if (note_ms(g_notes[0]) != 47004 || note_id(g_notes[0]) != 9999u ||
        note_ms(g_notes[1]) != 47014 || note_id(g_notes[1]) != 1000000u) {
        std::fprintf(stderr, "  boundary lap payload mismatch\n");
        dump_notes();
        return false;
    }
    return true;
}

static bool sixteen_distinct_cars_all_notify() {
    reset_firmware();
    uint32_t ids[MAX_TRANSPONDERS];
    for (int i = 0; i < MAX_TRANSPONDERS; i++) ids[i] = 30000u + (uint32_t)i;
    for (int round = 0; round < 3; round++) {
        for (int i = 0; i < MAX_TRANSPONDERS; i++) {
            set_ms(8000u + (uint32_t)round * 40u + (uint32_t)i * 2u);
            if (!feed(ids[i])) return false;
        }
    }
    if (g_notes.size() != (size_t)MAX_TRANSPONDERS) {
        std::fprintf(stderr, "  expected %d laps, got %zu\n",
                     MAX_TRANSPONDERS, g_notes.size());
        dump_notes();
        return false;
    }
    for (int i = 0; i < MAX_TRANSPONDERS; i++) {
        if (count_laps(ids[i]) != 1) {
            std::fprintf(stderr, "  missing lap for car %u\n", ids[i]);
            dump_notes();
            return false;
        }
    }
    return true;
}

static bool disconnected_central_receives_nothing() {
    reset_firmware();
    g_connected = false;
    g_subscribed = true;
    const uint32_t id = 61000;
    set_ms(9000);
    if (!feed(id)) return false;
    set_ms(9002);
    if (!feed(id)) return false;
    set_ms(9004);
    if (!feed(id)) return false;
    return expect_no_laps();
}

static bool unsubscribed_central_receives_nothing() {
    reset_firmware();
    g_connected = true;
    g_subscribed = false;
    const uint32_t id = 61001;
    set_ms(9100);
    if (!feed(id)) return false;
    set_ms(9102);
    if (!feed(id)) return false;
    set_ms(9104);
    if (!feed(id)) return false;
    return expect_no_laps();
}

// Schedule a confirming id, then enough newer ids to overflow the table,
// without leaving the two-second window. Returns the timestamp of the
// sighting that must produce the lap, or 0 if a packet did not decode.
static uint32_t flood_between(uint32_t id, int sightings_before_flood) {
    const int fillers = MAX_TRANSPONDERS - 1;
    const int extras = MAX_TRANSPONDERS;
    const int steps = sightings_before_flood + fillers + extras +
                      (3 - sightings_before_flood);
    if (steps * 2 >= DEBOUNCE_MS) {
        std::fprintf(stderr, "  flood schedule %d ms leaves the confirmation window\n",
                     steps * 2);
        return 0;
    }

    uint32_t t = 5000;
    for (int s = 0; s < sightings_before_flood; s++) {
        set_ms(t);
        if (!feed(id)) return 0;
        t += 2;
    }
    for (int i = 0; i < fillers; i++) {
        set_ms(t);
        if (!feed(20000u + (uint32_t)i)) return 0;
        t += 2;
    }
    for (int i = 0; i < extras; i++) {
        set_ms(t);
        if (!feed(50000u + (uint32_t)i)) return 0;
        t += 2;
    }
    for (int s = sightings_before_flood; s < 3; s++) {
        set_ms(t);
        if (!feed(id)) return 0;
        if (s == 2) return t;
        t += 2;
    }
    return 0;
}

static bool car_seen_once_is_not_evicted_by_newer_ids() {
    reset_firmware();
    const uint32_t id = 12345;
    uint32_t lap_ms = flood_between(id, 1);
    if (lap_ms == 0) return false;
    if (!expect_one_lap(id, lap_ms)) {
        std::fprintf(stderr,
                     "  a car seen once was dropped while newer ids were still inside the confirmation window\n");
        return false;
    }
    return true;
}

static bool car_seen_twice_is_not_evicted_before_third_sighting() {
    reset_firmware();
    const uint32_t id = 12346;
    uint32_t lap_ms = flood_between(id, 2);
    if (lap_ms == 0) return false;
    if (!expect_one_lap(id, lap_ms)) {
        std::fprintf(stderr,
                     "  a car seen twice was dropped before its third sighting\n");
        return false;
    }
    return true;
}

static bool repeat_sighting_refreshes_confirmation_window() {
    reset_firmware();
    const uint32_t id = 12347;
    // 1999ms gaps. The third sighting is inside 2000ms of the second and
    // outside 2000ms of the first, so the first timestamp must be refreshed.
    set_ms(10000);
    if (!feed(id)) return false;
    set_ms(11999);
    if (!feed(id)) return false;
    set_ms(13998);
    if (!feed(id)) return false;
    if (!expect_one_lap(id, 13998)) {
        std::fprintf(stderr,
                     "  repeat sighting left the original timestamp in place\n");
        return false;
    }
    return true;
}

int main() {
    struct Case {
        const char* name;
        bool (*fn)();
    };
    const Case cases[] = {
        {"third_sighting_of_one_car_notifies", third_sighting_of_one_car_notifies},
        {"repeated_sightings_inside_window_notify_once",
         repeated_sightings_inside_window_notify_once},
        {"third_sighting_at_end_of_first_seen_window_notifies",
         third_sighting_at_end_of_first_seen_window_notifies},
        {"silence_of_two_seconds_starts_a_new_lap",
         silence_of_two_seconds_starts_a_new_lap},
        {"sighting_two_seconds_after_last_repeat_does_not_finish_lap",
         sighting_two_seconds_after_last_repeat_does_not_finish_lap},
        {"bad_crc_packets_cannot_evict_a_confirming_car",
         bad_crc_packets_cannot_evict_a_confirming_car},
        {"out_of_range_ids_cannot_evict_a_confirming_car",
         out_of_range_ids_cannot_evict_a_confirming_car},
        {"ids_outside_window_never_notify", ids_outside_window_never_notify},
        {"boundary_ids_notify", boundary_ids_notify},
        {"sixteen_distinct_cars_all_notify", sixteen_distinct_cars_all_notify},
        {"disconnected_central_receives_nothing",
         disconnected_central_receives_nothing},
        {"unsubscribed_central_receives_nothing",
         unsubscribed_central_receives_nothing},
        {"car_seen_once_is_not_evicted_by_newer_ids",
         car_seen_once_is_not_evicted_by_newer_ids},
        {"car_seen_twice_is_not_evicted_before_third_sighting",
         car_seen_twice_is_not_evicted_before_third_sighting},
        {"repeat_sighting_refreshes_confirmation_window",
         repeat_sighting_refreshes_confirmation_window},
    };

    int failed = 0;
    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    for (int i = 0; i < total; i++) {
        bool ok = cases[i].fn();
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", cases[i].name);
        if (!ok) failed++;
    }
    std::printf("%d failed, %d passed\n", failed, total - failed);
    return failed == 0 ? 0 : 1;
}
