// Spec for the BLEasylap notification path.
//
// These tests fail while an unauthenticated central can subscribe and receive
// transponder hits or heartbeats, or can hold the single peripheral connection
// so the bonded scoring central cannot attach.
//
// They are meant to pass once hits and heartbeats are sent only on the current
// encrypted, authenticated, bonded link to one scoring central, and an
// unauthenticated holder of the radio is dropped so that central can connect.
//
// BLE-Reporter/ble_server.cpp has the same CCC and notify helpers, but
// BLE-Reporter/main.cpp never calls sendNotification, so that binary is not
// exercised here.

#include "host_stack.h"
#include "ble_server.h"
#include "btstack.h"
#include "picodmd.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>

enum DecoderState {
    IDLE = 0,
    WAITING_FOR_PACKET,
    RECEIVING_BITS,
    PROCESS_PACKET
};

extern volatile bool bits[50];
extern volatile DecoderState state;
void scan_timer_handler(btstack_timer_source_t* ts);
void heartbeat_handler(btstack_timer_source_t* ts);
int bleasylap_main();

namespace {

const uint8_t kAttacker[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
const uint8_t kScorer[6] = {0xA0, 0xB1, 0xC2, 0xD3, 0xE4, 0xF5};
const uint8_t kOtherBond[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};

const uint32_t kTransponderId = 123456;  // 0x01E240, inside the firmware's 9999..1000000 window
const uint32_t kTimeMs = 10000;          // 0x00002710

const uint8_t kHit[8] = {0x02, 0x00, 0x00, 0x27, 0x10, 0x01, 0xE2, 0x40};
const uint8_t kHeartbeat[7] = {0x01, 0x00, 0x00, 0x27, 0x10, 0x00, 0x00};

int g_failures = 0;

void expect(bool cond, const char* message) {
    if (cond) return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    g_failures++;
}

uint8_t crc8(const uint8_t* data, int len) {
    uint8_t remainder = 0;
    for (int i = 0; i < len; i++) {
        remainder ^= data[i];
        for (int j = 8; j > 0; j--) {
            remainder = (remainder & 0x80) ? (uint8_t)((remainder << 1) ^ 0x07) : (uint8_t)(remainder << 1);
        }
    }
    return remainder;
}

void boot() {
    host_set_time_ms(kTimeMs);
    bleasylap_main();
}

void load_transponder_bits() {
    uint8_t raw[3] = {
        (uint8_t)(kTransponderId & 0xff),
        (uint8_t)((kTransponderId >> 8) & 0xff),
        (uint8_t)((kTransponderId >> 16) & 0xff),
    };
    uint32_t data32 = ((uint32_t)raw[0] << 24) | ((uint32_t)raw[1] << 16) |
                      ((uint32_t)raw[2] << 8) | crc8(raw, 3);
    for (int i = 0; i < 32; i++) {
        bool one = ((data32 >> (31 - i)) & 1u) != 0;
        bits[i] = !one;
    }
    state = PROCESS_PACKET;
}

// The decoder reports a transponder on the third observation. processPacket
// performs that debounce and, on success, calls sendNotification.
void deliver_confirmed_hit() {
    btstack_timer_source_t timer{};
    for (int i = 0; i < 3; i++) {
        load_transponder_bits();
        scan_timer_handler(&timer);
    }
}

void beat() {
    btstack_timer_source_t timer{};
    heartbeat_handler(&timer);
}

void fill_time(uint8_t out[4], uint32_t ms) {
    out[0] = (uint8_t)((ms >> 24) & 0xff);
    out[1] = (uint8_t)((ms >> 16) & 0xff);
    out[2] = (uint8_t)((ms >> 8) & 0xff);
    out[3] = (uint8_t)(ms & 0xff);
}

void write_ccc(uint16_t handle, uint8_t opcode) {
    const uint8_t enable[2] = {0x01, 0x00};
    host_write(handle, ATT_CHARACTERISTIC_f1d67891_e38c_41cf_8b37_1de0e527d3dd_01_CLIENT_CONFIGURATION_HANDLE,
               enable, sizeof(enable), opcode);
}

void mark_scoring_link(uint16_t handle) {
    host_set_link_security(handle, /*encrypted=*/1, /*key_size=*/16, /*authenticated=*/1,
                           /*secure_connection=*/1, /*bonded=*/1);
}

int notifications_from(const uint8_t address[6]) {
    int n = 0;
    for (int i = 0; i < host_notification_count(); i++) {
        uint8_t addr[6] = {};
        if (host_notification_at(i, nullptr, addr, nullptr, 0) < 0) continue;
        if (std::memcmp(addr, address, 6) == 0) n++;
    }
    return n;
}

bool notification_matches(const uint8_t address[6], const uint8_t* expect_bytes, int expect_len) {
    for (int i = 0; i < host_notification_count(); i++) {
        uint8_t addr[6] = {};
        uint8_t buf[32] = {};
        int len = host_notification_at(i, nullptr, addr, buf, sizeof(buf));
        if (len != expect_len) continue;
        if (std::memcmp(addr, address, 6) != 0) continue;
        if (std::memcmp(buf, expect_bytes, expect_len) == 0) return true;
    }
    return false;
}

void unauthenticated_central_gets_no_hit() {
    boot();
    expect(host_advertising(), "timer is not connectable while it should be advertising");

    uint16_t attacker = 0;
    expect(host_connect(kAttacker, 0, &attacker), "unauthenticated central could not connect to the advertising timer");
    write_ccc(attacker, 0x12);  // ATT Write Request
    beat();
    deliver_confirmed_hit();
    expect(notifications_from(kAttacker) == 0,
           "unauthenticated central received a transponder hit or heartbeat");

    // The same transponder is debounced for 2000 ms. Step past that before the
    // scoring central is checked, and expect the timestamp from this clock.
    const uint32_t later = kTimeMs + 2000;
    host_set_time_ms(later);
    uint16_t scorer = 0;
    expect(host_connect(kScorer, 0, &scorer),
           "scoring central cannot connect while the unauthenticated central holds the timer");
    mark_scoring_link(scorer);
    write_ccc(scorer, 0x12);
    host_clear_notifications();
    deliver_confirmed_hit();
    beat();
    uint8_t hit[8] = {0x02};
    fill_time(hit + 1, later);
    hit[5] = 0x01;
    hit[6] = 0xE2;
    hit[7] = 0x40;
    uint8_t heart[7] = {0x01};
    fill_time(heart + 1, later);
    expect(notification_matches(kScorer, hit, 8),
           "bonded scoring central did not receive the 8-byte transponder hit");
    expect(notification_matches(kScorer, heart, 7),
           "bonded scoring central did not receive the heartbeat");
    expect(notifications_from(kAttacker) == 0, "attacker received a notification after the scorer attached");
}

void unauthenticated_hold_does_not_block_scorer() {
    boot();
    uint16_t attacker = 0;
    expect(host_connect(kAttacker, 0, &attacker), "unauthenticated central could not connect");
    // No CCC write. Holding the radio is enough to block the scorer today.
    beat();
    uint16_t scorer = 0;
    expect(host_connect(kScorer, 0, &scorer),
           "idle unauthenticated connection still blocks the scoring central");
    mark_scoring_link(scorer);
    write_ccc(scorer, 0x12);
    deliver_confirmed_hit();
    expect(notification_matches(kScorer, kHit, 8), "scorer did not receive the hit after the idle holder");
    expect(notifications_from(kAttacker) == 0, "idle unauthenticated central received a notification");
}

void bonded_scorer_receives_transponder_and_heartbeat() {
    boot();
    uint16_t scorer = 0;
    expect(host_connect(kScorer, 0, &scorer), "scoring central could not connect to an idle timer");
    mark_scoring_link(scorer);
    write_ccc(scorer, 0x12);
    deliver_confirmed_hit();
    beat();
    expect(notification_matches(kScorer, kHit, 8), "bonded scorer did not receive the transponder hit");
    expect(notification_matches(kScorer, kHeartbeat, 7), "bonded scorer did not receive the heartbeat");
}

void encryption_required_at_notification_time() {
    boot();
    uint16_t scorer = 0;
    expect(host_connect(kScorer, 0, &scorer), "scoring central could not connect");
    mark_scoring_link(scorer);
    write_ccc(scorer, 0x12);
    // Encryption and the bond drop without a disconnection. CCC state in the
    // firmware is not cleared on that event today.
    host_drop_link_security(scorer);
    host_clear_notifications();
    deliver_confirmed_hit();
    beat();
    expect(host_notification_count() == 0,
           "notification was sent after the link lost encryption and bonding");
}

void other_bonded_central_receives_nothing() {
    boot();
    uint16_t scorer = 0;
    expect(host_connect(kScorer, 0, &scorer), "scoring central could not connect");
    mark_scoring_link(scorer);
    write_ccc(scorer, 0x12);
    deliver_confirmed_hit();
    expect(notification_matches(kScorer, kHit, 8), "first bonded scorer did not receive a hit");

    host_disconnect(scorer);
    uint16_t other = 0;
    expect(host_connect(kOtherBond, 0, &other), "a second central could not connect after the scorer disconnected");
    mark_scoring_link(other);
    write_ccc(other, 0x12);
    host_clear_notifications();
    deliver_confirmed_hit();
    beat();
    expect(notifications_from(kOtherBond) == 0,
           "a different bonded central received transponder data");
}

void write_command_does_not_bypass() {
    boot();
    uint16_t attacker = 0;
    expect(host_connect(kAttacker, 0, &attacker), "unauthenticated central could not connect");
    write_ccc(attacker, 0x52);  // ATT Write Command
    beat();
    deliver_confirmed_hit();
    expect(notifications_from(kAttacker) == 0, "ATT Write Command enabled notifications for an unauthenticated central");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <test-name>\n", argv[0]);
        return 2;
    }
    const char* name = argv[1];
    if (std::strcmp(name, "unauthenticated_central_gets_no_hit") == 0) unauthenticated_central_gets_no_hit();
    else if (std::strcmp(name, "unauthenticated_hold_does_not_block_scorer") == 0) unauthenticated_hold_does_not_block_scorer();
    else if (std::strcmp(name, "bonded_scorer_receives_transponder_and_heartbeat") == 0) bonded_scorer_receives_transponder_and_heartbeat();
    else if (std::strcmp(name, "encryption_required_at_notification_time") == 0) encryption_required_at_notification_time();
    else if (std::strcmp(name, "other_bonded_central_receives_nothing") == 0) other_bonded_central_receives_nothing();
    else if (std::strcmp(name, "write_command_does_not_bypass") == 0) write_command_does_not_bypass();
    else {
        std::fprintf(stderr, "unknown test %s\n", name);
        return 2;
    }
    if (g_failures) {
        std::fprintf(stderr, "%s: %d failure(s)\n", name, g_failures);
        return 1;
    }
    std::printf("%s: pass\n", name);
    return 0;
}
