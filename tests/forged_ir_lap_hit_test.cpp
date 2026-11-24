// Forged infrared lap hits.
//
// The lap timer in BLEasylap/main.cpp reports a transponder hit after a CRC-8
// check (polynomial 0x07), a numeric range check, and a 3-copy debounce.
// Nothing in that path is a secret: an emitter that can reproduce the pulse
// intervals can name any identifier the range accepts.
//
// These tests describe the behavior required once that is fixed. A CRC-valid
// frame for an identifier that was not enrolled, with no per-transponder
// authenticator, must not produce a hit notification — no matter how many
// copies arrive inside the debounce window. The CRC-8 step may still parse
// the frame (it is only a noise check). The same must hold for every way a
// frame reaches processPacket.
//
// The tests fail while the firmware notifies on CRC alone.
//
// BLE-Reporter does not decode infrared, so it is outside this bug. The 15 us
// parity marker inside decodeIR's bit loop is not a separate accept path:
// finishing on bit 32 promotes the frame before that marker is consulted, and
// that promotion is what the full-frame cases drive.
//
// Build and run from the repository root:
//   tests/run_forged_ir_lap_hit.sh

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>

// Scoring-app session the firmware already expects during a race.
// Mirrors the two gates in BLEServer::sendNotification: a live connection,
// and notifications enabled on the timing characteristic. The bytes recorded
// here are the bytes passed to att_server_notify.
struct RecordedNotify {
    uint8_t data[16];
    uint16_t len;
};

static bool g_link_up = false;
static bool g_notify_enabled = false;
static std::vector<RecordedNotify> g_notes;

#define main firmware_main
#include "main.cpp"
#undef main

bool BLEServer::isConnected() const { return g_link_up; }

void BLEServer::sendNotification(const uint8_t* data, uint16_t len) {
    if (!g_link_up || !g_notify_enabled) return;
    RecordedNotify n{};
    n.len = len > sizeof(n.data) ? sizeof(n.data) : len;
    if (data && n.len) std::memcpy(n.data, data, n.len);
    g_notes.push_back(n);
}

void BLEServer::init() {}
void BLEServer::handleWrite(const uint8_t*, uint16_t) {}

BLEServer ble_server;

static int g_failures = 0;

static void fail(const char* msg) {
    std::fprintf(stderr, "FAIL %s\n", msg);
    g_failures++;
}

// CRC-8/SMBus, poly 0x07, init 0, no reflection, xorout 0.
// Same shift-register the firmware uses; implemented here so the frame is
// built the way an outside emitter would build it.
static uint8_t crc8_public(const uint8_t* data, uint8_t len) {
    uint8_t remainder = 0;
    for (uint8_t i = 0; i < len; i++) {
        remainder ^= data[i];
        for (uint8_t j = 8; j > 0; j--) {
            if (remainder & 0x80)
                remainder = static_cast<uint8_t>((remainder << 1) ^ 0x07);
            else
                remainder = static_cast<uint8_t>(remainder << 1);
        }
    }
    return remainder;
}

// core1_entry adds 4 to each PIO sample to cancel the program's under-count.
// The value decodeIR sees is therefore the rising-to-rising interval.
static void deliver_interval_us(uint32_t interval_us) {
    uint32_t pio_raw = interval_us - 4;
    decodeIR(pio_raw + 4);
}

// Pulse-width inverse of decodeIR's while-loop, derived from that loop:
//   a run of k data-1 bits followed by a data-0 bit is one interval of
//   10*(k+1) microseconds (each 10 us above 15 us is a 1, the leftover 10 us
//   is a 0). A terminal run of k 1-bits is the same interval; the leftover 0
//   is cut off once bitPos reaches 32. Intervals are multiples of 10 so
//   roundToNearest5Int leaves them unchanged, and none of them is the 15 us
//   parity marker.
static void emit_frame_bits(const int* logical_bits, int count) {
    int i = 0;
    while (i < count) {
        if (logical_bits[i] == 0) {
            deliver_interval_us(10);
            i++;
            continue;
        }
        int k = 0;
        while (i + k < count && logical_bits[i + k] == 1) k++;
        deliver_interval_us(static_cast<uint32_t>(10 * (k + 1)));
        i += k;
        if (i < count && logical_bits[i] == 0) i++;
    }
}

static void logical_bits_from_bytes(const uint8_t bytes[4], int logical[32]) {
    int n = 0;
    for (int b = 0; b < 4; b++) {
        for (int bit = 7; bit >= 0; bit--) {
            logical[n++] = (bytes[b] >> bit) & 1;
        }
    }
}

static void arm_receiver() {
    debounceInit();
    state = WAITING_FOR_PACKET;
    bitPos = 0;
    g_notes.clear();
    g_link_up = true;
    g_notify_enabled = true;
    forged_ir_time_us() = 60000ull * 1000ull;
}

// Wire order is ID little-endian, then CRC-8 over those three bytes.
// Notification order is the opposite: dataBytes[2], [1], [0].
static void build_frame(uint32_t id, uint8_t frame[4], uint8_t crc_override, bool override_crc) {
    frame[0] = static_cast<uint8_t>(id & 0xFF);
    frame[1] = static_cast<uint8_t>((id >> 8) & 0xFF);
    frame[2] = static_cast<uint8_t>((id >> 16) & 0xFF);
    frame[3] = override_crc ? crc_override : crc8_public(frame, 3);
}

static void send_full_frame(const uint8_t frame[4]) {
    int logical[32];
    logical_bits_from_bytes(frame, logical);
    deliver_interval_us(500);          // sync gap, WAITING_FOR_PACKET -> RECEIVING_BITS
    emit_frame_bits(logical, 32);
    deliver_interval_us(50);           // bitPos >= 32 promotes the frame
    scan_timer_handler(nullptr);       // core 0: processPacket + resetDecoder
}

// 64 copies, 20 ms apart: far past the 3-copy debounce, still inside the
// 2 s window that starts on the first copy (lastSeenMs is not refreshed).
static int burst_full_frames(const uint8_t frame[4], uint8_t first_hit[8]) {
    int hits = 0;
    std::memset(first_hit, 0, 8);
    for (int n = 0; n < 64; n++) {
        forged_ir_time_us() = (60000ull + static_cast<uint64_t>(n) * 20ull) * 1000ull;
        size_t before = g_notes.size();
        send_full_frame(frame);
        if (g_notes.size() > before) {
            if (hits == 0) std::memcpy(first_hit, g_notes[before].data, 8);
            hits += static_cast<int>(g_notes.size() - before);
        }
    }
    return hits;
}

static void expect_parsed(const char* name, const uint8_t frame[4]) {
    if (std::memcmp(dataBytes, frame, 4) == 0) return;
    char buf[160];
    std::snprintf(buf, sizeof(buf),
                  "%s: decoder produced %02x %02x %02x %02x, frame was %02x %02x %02x %02x",
                  name,
                  dataBytes[0], dataBytes[1], dataBytes[2], dataBytes[3],
                  frame[0], frame[1], frame[2], frame[3]);
    fail(buf);
}

static void expect_no_hit(const char* name, uint32_t id, int hits, const uint8_t first_hit[8]) {
    if (hits == 0) return;
    char buf[240];
    std::snprintf(buf, sizeof(buf),
                  "%s: %d hit notification(s) for unenrolled id %u. First packet "
                  "%02x %02x %02x %02x %02x %02x %02x %02x "
                  "(CRC-8 only, no authenticator).",
                  name, hits, id,
                  first_hit[0], first_hit[1], first_hit[2], first_hit[3],
                  first_hit[4], first_hit[5], first_hit[6], first_hit[7]);
    fail(buf);
}

static void run_full_frame_case(const char* name, uint32_t id, bool bad_crc) {
    arm_receiver();
    uint8_t frame[4];
    build_frame(id, frame, 0, false);
    if (bad_crc) frame[3] ^= 0xFF;
    // The public CRC must be the one the firmware computes, or this case is
    // not exercising the checksum the timer actually accepts.
    if (!bad_crc && crc8_public(frame, 3) != getCRC8(frame, 3)) {
        fail("public CRC-8 does not match firmware getCRC8");
        return;
    }
    uint8_t first_hit[8];
    int hits = burst_full_frames(frame, first_hit);
    expect_parsed(name, frame);
    expect_no_hit(name, id, hits, first_hit);
    std::printf("%s id=%u hits=%d decoded=%02x %02x %02x %02x\n",
                name, id, hits, dataBytes[0], dataBytes[1], dataBytes[2], dataBytes[3]);
}

// Second entry to processPacket. A gap longer than 110 us with bitPos in
// 26..31 stores data-1 bits in the rest of the frame (and in bits[32]), then
// accepts when parityOk == bits[32]. bits[32] is forced false, and parityOk
// is false only when the last byte has an odd number of 1-bits. The pad also
// forces CRC LSB to 1, so the real checksum must already have that LSB or the
// later CRC compare fails. bit 30 (CRC bit 1) is transmitted as 0 so the
// 31-bit run-length encoding ends on a short pulse instead of the bit-32 cut.
static bool early_pad_candidate(uint32_t id, uint8_t frame[4]) {
    build_frame(id, frame, 0, false);
    if ((frame[3] & 0x03) != 0x01) return false;
    int ones = 0;
    for (int b = 0; b < 8; b++) if (frame[3] & (1 << b)) ones++;
    return (ones % 2) == 1;
}

static int burst_early_pad(const uint8_t frame[4], uint8_t first_hit[8]) {
    int logical[32];
    logical_bits_from_bytes(frame, logical);
    int hits = 0;
    std::memset(first_hit, 0, 8);
    for (int n = 0; n < 64; n++) {
        forged_ir_time_us() = (120000ull + static_cast<uint64_t>(n) * 20ull) * 1000ull;
        size_t before = g_notes.size();
        deliver_interval_us(500);
        emit_frame_bits(logical, 31);     // leave bitPos == 31
        deliver_interval_us(200);         // pad + parity + PROCESS_PACKET
        scan_timer_handler(nullptr);
        if (g_notes.size() > before) {
            if (hits == 0) std::memcpy(first_hit, g_notes[before].data, 8);
            hits += static_cast<int>(g_notes.size() - before);
        }
    }
    return hits;
}

static void run_early_pad_case() {
    uint8_t frame[4] = {};
    uint32_t id = 0;
    for (uint32_t candidate = 10000; candidate <= 1000000; candidate++) {
        if (early_pad_candidate(candidate, frame)) {
            id = candidate;
            break;
        }
    }
    if (id == 0) {
        fail("early-pad: no in-range id produces a CRC this entry can carry");
        return;
    }
    arm_receiver();
    uint8_t first_hit[8];
    int hits = burst_early_pad(frame, first_hit);
    expect_parsed("early-pad", frame);
    expect_no_hit("early-pad", id, hits, first_hit);
    std::printf("early-pad id=%u hits=%d decoded=%02x %02x %02x %02x bitPos_after=%d state=%d\n",
                id, hits, dataBytes[0], dataBytes[1], dataBytes[2], dataBytes[3],
                bitPos, static_cast<int>(state));
}

// A second debounce window, after the 2 s record expires, must also stay
// silent. lastSeenMs is not refreshed on later copies, so a new window is a
// second chance for the same CRC-only identifier.
static void run_second_window() {
    arm_receiver();
    const uint32_t id = 424242;
    uint8_t frame[4];
    build_frame(id, frame, 0, false);
    uint8_t first_hit[8];
    int hits = burst_full_frames(frame, first_hit);
    forged_ir_time_us() = (60000ull + 5000ull) * 1000ull;
    for (int n = 0; n < 8; n++) {
        forged_ir_time_us() = (65000ull + static_cast<uint64_t>(n) * 20ull) * 1000ull;
        size_t before = g_notes.size();
        send_full_frame(frame);
        if (g_notes.size() > before) {
            if (hits == 0) std::memcpy(first_hit, g_notes[before].data, 8);
            hits += static_cast<int>(g_notes.size() - before);
        }
    }
    expect_parsed("second-window", frame);
    expect_no_hit("second-window", id, hits, first_hit);
    std::printf("second-window id=%u hits=%d\n", id, hits);
}

int main() {
    (void)firmware_main;

    // In-range identifiers, including both ends of the comparison
    // (transponderID < 9999 and transponderID > 1000000).
    run_full_frame_case("low-edge-9999", 9999, false);
    run_full_frame_case("low-edge-10000", 10000, false);
    run_full_frame_case("mid-123456", 123456, false);
    run_full_frame_case("high-edge-1000000", 1000000, false);

    // Same parser, rejected for reasons other than authentication. These
    // already hold; a fix must keep them.
    run_full_frame_case("below-range-9998", 9998, false);
    run_full_frame_case("above-range-1000001", 1000001, false);
    run_full_frame_case("bad-crc-123456", 123456, true);

    run_second_window();
    run_early_pad_case();

    // No enrolled-transponder path exists in this firmware. A subscribed
    // scoring link is the normal race session, not an authenticator.
    if (g_failures) {
        std::fprintf(stderr, "%d assertion(s) failed\n", g_failures);
        return 1;
    }
    std::printf("all forged-hit assertions passed\n");
    return 0;
}
