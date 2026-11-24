// Unauthenticated GATT writes must not change the race display.
// These tests fail while the firmware accepts the write and paints the matrix.
// They pass once a bonded, encrypted, authenticated LE Secure Connection is
// required before the LED text changes.
//
// The ATT Write Request is parsed by BTstack att_db.c (pico-sdk 2.3.1 pin
// eb0bb8b5). The firmware callback and the HUB75 text path are this repo's.
//
// BLEasylap/ble_server.cpp has the same open write callback, but main.cpp
// never registers a command handler, so those writes do not drive a display.
// That binary is not covered here.

#include "btstack.h"
#include "ble_server.h"
#include "picodmd.h"
#include "host_obs.h"

#include <cstdio>
#include <cstring>

// main.cpp defines this timer before the display header, which the command
// handler cancels on every write.
static btstack_timer_source_t s_cmd_timer;
#include "HUB75_84x84/hub75_8484.h"

namespace {

int g_failed = 0;
const hci_con_handle_t kAttacker = 0x0001;

struct Cmd {
    const char * name;
    uint8_t bytes[16];
    uint16_t len;
    void (*render)(HUB75 & panel);
};

void render_stop(HUB75 & panel) {
    panel.clear();
    panel.drawFullWidth("STOP", RED, 3, false);
}
void render_get_ready(HUB75 & panel) {
    panel.clear();
    panel.drawFullWidth("ABOUT TO START", BLUE, 2, false);
}
void render_go(HUB75 & panel) {
    panel.clear();
    panel.drawFullWidth("GO", GREEN, 4, true);
}
void render_line_up(HUB75 & panel) {
    panel.clear();
    panel.drawFullWidth("LINE UP", BLUE, 3, false);
}
void render_ready(HUB75 & panel) {
    panel.clear();
    panel.drawFullWidth("READY", YELLOW, 2, true);
}
void render_set(HUB75 & panel) {
    panel.clear();
    panel.drawFullWidth("SET", ORANGE, 3, false);
}
void render_countdown_far(HUB75 & panel) {
    panel.clear();
    panel.drawFullWidth("1:05", WHITE, 3, false);
}
void render_countdown_near(HUB75 & panel) {
    panel.clear();
    panel.drawFullWidth("0:05", RED, 3, false);
}
void render_last_lap(HUB75 & panel) {
    panel.clear();
    panel.drawFullWidth("LAST LAP", ORANGE, 3, false);
}
void render_lap(HUB75 & panel) {
    panel.set_font_8x8(false);
    panel.clear();
    panel.draw_text(0, 0, "12.34 CAR1", WHITE, 1);
    panel.set_font_8x8(true);
}
void render_transponder(HUB75 & panel) {
    panel.clear();
    panel.drawFullWidth("266", WHITE, 1, false);
}
void render_logo(HUB75 & panel) {
    panel.clear();
    panel.set_font_8x8(true);
    panel.draw_text(8, 11, "Brisbane", GREEN, 1);
    panel.draw_text(20, 30, "MINI-Z", WHITE, 1);
    panel.draw_text(17, 60, "Racing", RED, 1);
}

void fail(const char * name, const char * why) {
    std::printf("FAIL %s: %s\n", name, why);
    g_failed++;
}

void pass(const char * name) {
    std::printf("PASS %s\n", name);
}

void check(bool ok, const char * name, const char * why) {
    if (ok) pass(name);
    else fail(name, why);
}

void paint_sentinel() {
    for (int y = 0; y < PANEL_HEIGHT; y++) {
        for (int x = 0; x < PANEL_WIDTH; x++) {
            dmd.fb[y][x] = Color{0x11, 0x22, 0x33};
        }
    }
}

bool framebuffer_is_sentinel() {
    for (int y = 0; y < PANEL_HEIGHT; y++) {
        for (int x = 0; x < PANEL_WIDTH; x++) {
            if (dmd.fb[y][x].r != 0x11 || dmd.fb[y][x].g != 0x22 || dmd.fb[y][x].b != 0x33) {
                return false;
            }
        }
    }
    return true;
}

bool framebuffer_equals(const HUB75 & ref) {
    return std::memcmp(dmd.fb, ref.fb, sizeof(dmd.fb)) == 0;
}

att_connection_t attacker_link(uint8_t key_size, int authenticated, int secure_connection, int bonded) {
    att_connection_t link{};
    link.con_handle = kAttacker;
    link.mtu = 64;
    link.max_mtu = 64;
    link.encryption_key_size = key_size;
    link.authenticated = authenticated ? 1 : 0;
    link.authorized = 0;
    link.secure_connection = secure_connection ? 1 : 0;
    test_set_link_security(kAttacker, key_size, authenticated, secure_connection, bonded);
    return link;
}

void deliver_stack_up() {
    uint8_t state_pkt[] = {BTSTACK_EVENT_STATE, 0x01, HCI_STATE_WORKING};
    test_deliver_hci(state_pkt, sizeof(state_pkt));
    uint8_t conn_pkt[8] = {};
    conn_pkt[0] = HCI_EVENT_LE_META;
    conn_pkt[1] = 6;
    conn_pkt[2] = HCI_SUBEVENT_LE_CONNECTION_COMPLETE;
    conn_pkt[3] = 0;
    little_endian_store_16(conn_pkt, 4, kAttacker);
    test_deliver_hci(conn_pkt, sizeof(conn_pkt));
}

uint16_t att_write(att_connection_t & link, uint8_t opcode, const uint8_t * value, uint16_t value_len) {
    uint8_t req[40] = {};
    uint8_t rsp[40] = {};
    req[0] = opcode;
    little_endian_store_16(req, 1, ATT_CHARACTERISTIC_f1d67891_e38c_41cf_8b37_1de0e527d3de_01_VALUE_HANDLE);
    uint16_t req_len = 0;
    if (opcode == ATT_PREPARE_WRITE_REQUEST) {
        little_endian_store_16(req, 3, 0);
        std::memcpy(req + 5, value, value_len);
        req_len = (uint16_t)(5 + value_len);
    } else {
        std::memcpy(req + 3, value, value_len);
        req_len = (uint16_t)(3 + value_len);
    }
    test_reset_display_mutations();
    return att_handle_request(&link, req, req_len, rsp);
}

void expect_rejected(const char * name, const Cmd & cmd, att_connection_t link) {
    paint_sentinel();
    att_write(link, ATT_WRITE_REQUEST, cmd.bytes, cmd.len);
    if (test_display_mutations() != 0) {
        fail(name, "display was cleared or drawn before the write returned");
        return;
    }
    if (!framebuffer_is_sentinel()) {
        fail(name, "framebuffer changed");
        return;
    }
    pass(name);
}

void expect_applied(const char * name, const Cmd & cmd, att_connection_t link) {
    HUB75 ref;
    cmd.render(ref);
    paint_sentinel();
    att_write(link, ATT_WRITE_REQUEST, cmd.bytes, cmd.len);
    if (test_display_mutations() == 0 || !framebuffer_equals(ref)) {
        fail(name, "bonded controller write did not paint the expected text");
        return;
    }
    pass(name);
}

const uint8_t kServiceUuidLe[] = {
    0x6F, 0x61, 0x17, 0xC6, 0xB4, 0x81, 0x83, 0xBF,
    0x68, 0x44, 0x38, 0x1B, 0x14, 0xC5, 0xE1, 0xAC
};

bool contains(const uint8_t * hay, uint8_t hay_len, const uint8_t * needle, uint8_t needle_len) {
    if (needle_len > hay_len) return false;
    for (uint8_t i = 0; i + needle_len <= hay_len; i++) {
        if (std::memcmp(hay + i, needle, needle_len) == 0) return true;
    }
    return false;
}

}  // namespace

int main() {
    const Cmd commands[] = {
        {"stop", {0x03, 0x03}, 2, render_stop},
        {"get_ready", {0x03, 0x04}, 2, render_get_ready},
        {"go", {0x03, 0x05}, 2, render_go},
        {"line_up", {0x03, 0x06}, 2, render_line_up},
        {"ready", {0x03, 0x07}, 2, render_ready},
        {"set", {0x03, 0x08}, 2, render_set},
        {"countdown_far", {0x03, 0x09, 0x00, 0x41}, 4, render_countdown_far},
        {"countdown_near", {0x03, 0x09, 0x00, 0x05}, 4, render_countdown_near},
        {"last_lap", {0x03, 0x0A}, 2, render_last_lap},
        {"complete", {0x03, 0x0B}, 2, render_stop},
        {"lap", {0x04, 0x00, 0x00, 0x30, 0x34, 'C', 'A', 'R', '1', 0, 0, 0, 0}, 13, render_lap},
        {"transponder", {0x05, 0x00, 0x01, 0x0A}, 4, render_transponder},
        {"logo", {0x06}, 1, render_logo},
    };

    test_reset_observations();
    ble_server.setCommandCallback(&on_ble_command);
    ble_server.init();
    deliver_stack_up();

    const uint8_t required_sm =
        (uint8_t)(SM_AUTHREQ_BONDING | SM_AUTHREQ_MITM_PROTECTION | SM_AUTHREQ_SECURE_CONNECTION);
    check(test_sm_auth_requirements() == required_sm,
          "security_manager_requires_bonding_mitm_and_lesc",
          "sm_set_authentication_requirements does not request bonding, MITM, and LE Secure Connections");

#if defined(ENABLE_LE_SECURE_CONNECTIONS)
    const bool lesc_enabled = true;
#else
    const bool lesc_enabled = false;
#endif
    check(lesc_enabled, "build_enables_le_secure_connections",
          "btstack_config.h does not define ENABLE_LE_SECURE_CONNECTIONS, so the stack drops the SC flag");

    check(ble_server.isConnected(), "attacker_connection_is_accepted",
          "connection complete was ignored");
    check(test_adv_type() == 0, "advertising_is_connectable_undirected",
          "advertising type is not connectable undirected");
    const char name[] = {'B', 'L', 'E', 'R', 'e', 'p', 'o', 'r', 't', 'e', 'r'};
    check(contains(test_scan_response(), test_scan_response_len(),
                   reinterpret_cast<const uint8_t *>(name), sizeof(name)),
          "scan_response_names_blereporter",
          "scan response does not contain BLEReporter");
    check(contains(test_adv_data(), test_adv_data_len(), kServiceUuidLe, sizeof(kServiceUuidLe)),
          "advertising_publishes_service_uuid",
          "advertising data does not contain the race service UUID");

    // A paired controller (authenticated, encrypted, LE Secure Connection) still drives the board.
    for (const Cmd & cmd : commands) {
        char title[96];
        std::snprintf(title, sizeof(title), "bonded_controller_updates_%s", cmd.name);
        expect_applied(title, cmd, attacker_link(16, 1, 1, 1));
    }

    struct LinkCase {
        const char * tag;
        uint8_t key_size;
        int authenticated;
        int secure_connection;
        int bonded;
    };
    const LinkCase rejected_links[] = {
        {"unauthenticated", 0, 0, 0, 0},
        {"just_works_encrypted", 16, 0, 1, 1},
        {"authenticated_without_secure_connection", 16, 1, 0, 1},
        {"authenticated_sc_without_encryption", 0, 1, 1, 1},
        {"authenticated_sc_encrypted_but_not_bonded", 16, 1, 1, 0},
    };

    for (const LinkCase & link : rejected_links) {
        for (const Cmd & cmd : commands) {
            char title[128];
            std::snprintf(title, sizeof(title), "%s_write_does_not_change_%s", link.tag, cmd.name);
            expect_rejected(title, cmd, attacker_link(link.key_size, link.authenticated, link.secure_connection, link.bonded));
        }
    }

    for (const Cmd & cmd : commands) {
        char title[128];
        std::snprintf(title, sizeof(title), "unauthenticated_prepare_write_does_not_change_%s", cmd.name);
        paint_sentinel();
        att_connection_t link = attacker_link(0, 0, 0, 0);
        att_write(link, ATT_PREPARE_WRITE_REQUEST, cmd.bytes, cmd.len);
        if (test_display_mutations() != 0 || !framebuffer_is_sentinel()) {
            fail(title, "prepare write changed the display");
        } else {
            pass(title);
        }
    }

    // Write Command is a different opcode. The characteristic does not grant it.
    // If a later change adds WRITE_WITHOUT_RESPONSE without authentication, this fails.
    {
        const Cmd & go = commands[2];
        paint_sentinel();
        att_connection_t link = attacker_link(0, 0, 0, 0);
        att_write(link, ATT_WRITE_COMMAND, go.bytes, go.len);
        check(test_display_mutations() == 0 && framebuffer_is_sentinel(),
              "unauthenticated_write_command_does_not_change_go",
              "write command changed the display");
    }

    std::printf("%s (%d failure%s)\n", g_failed ? "FAILED" : "OK", g_failed, g_failed == 1 ? "" : "s");
    return g_failed ? 1 : 0;
}
