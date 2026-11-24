#include "ble_security.h"
#include "ble_server.h"

#include "btstack.h"

#include <cstdio>

static constexpr uint32_t kPairingWindowMs      = 120 * 1000;
// Time allowed for a new controller to finish passkey entry.
static constexpr uint32_t kPairingLinkTimeoutMs = 60 * 1000;
// A bonded controller re-encrypts within a second or two of connecting.
static constexpr uint32_t kLinkTimeoutMs        = 10 * 1000;

static bool             s_pairing_open  = true;
static bool             s_passkey_shown = false;
static hci_con_handle_t s_link_handle   = HCI_CON_HANDLE_INVALID;

static btstack_timer_source_t s_window_timer;
static btstack_timer_source_t s_link_timer;

static btstack_packet_callback_registration_t s_hci_cb;
static btstack_packet_callback_registration_t s_sm_cb;

static BLEPasskeyCallback      s_show_passkey  = nullptr;
static BLEPairingEndedCallback s_pairing_ended = nullptr;

static void close_pairing_window() {
    if (!s_pairing_open) return;
    s_pairing_open = false;
    btstack_run_loop_remove_timer(&s_window_timer);
    printf("[SEC] Pairing window closed\n");
}

static void window_timeout(btstack_timer_source_t* /*ts*/) {
    close_pairing_window();
}

static void end_passkey_display() {
    if (!s_passkey_shown) return;
    s_passkey_shown = false;
    if (s_pairing_ended) s_pairing_ended();
}

static void drop_link(hci_con_handle_t handle, const char* why) {
    printf("[SEC] Disconnecting 0x%04x: %s\n", handle, why);
    gap_disconnect(handle);
}

static void delete_bond_at(int index) {
    int addr_type = BD_ADDR_TYPE_UNKNOWN;
    bd_addr_t addr;
    le_device_db_info(index, &addr_type, addr, nullptr);
    if (addr_type == BD_ADDR_TYPE_UNKNOWN) return;
    gap_delete_bonding(static_cast<bd_addr_type_t>(addr_type), addr);
}

static void link_timeout(btstack_timer_source_t* /*ts*/) {
    hci_con_handle_t handle = s_link_handle;
    if (handle == HCI_CON_HANDLE_INVALID) return;
    if (!ble_server.isRaceController(handle)) {
        drop_link(handle, "not the bonded race controller");
    }
}

static void on_pairing_complete(hci_con_handle_t handle, uint8_t status) {
    end_passkey_display();

    int index = sm_le_device_index(handle);
    if (status != ERROR_CODE_SUCCESS || !s_pairing_open ||
        !ble_server.isRaceController(handle)) {
        if (status == ERROR_CODE_SUCCESS && index >= 0) delete_bond_at(index);
        drop_link(handle, "pairing did not produce an authenticated bond");
        return;
    }

    for (int i = 0; i < le_device_db_max_count(); i++) {
        if (i != index) delete_bond_at(i);
    }
    close_pairing_window();
    printf("[SEC] Race controller bonded (db index %d)\n", index);
}

static void sm_packet_handler(uint8_t packet_type, uint16_t /*channel*/,
                              uint8_t* packet, uint16_t /*size*/) {
    if (packet_type != HCI_EVENT_PACKET) return;

    switch (hci_event_packet_get_type(packet)) {
    case SM_EVENT_JUST_WORKS_REQUEST:
        sm_bonding_decline(sm_event_just_works_request_get_handle(packet));
        break;

    case SM_EVENT_NUMERIC_COMPARISON_REQUEST:
        sm_bonding_decline(sm_event_numeric_comparison_request_get_handle(packet));
        break;

    case SM_EVENT_PAIRING_STARTED:
        if (!s_pairing_open) {
            drop_link(sm_event_pairing_started_get_handle(packet),
                      "pairing window closed");
        }
        break;

    case SM_EVENT_PASSKEY_DISPLAY_NUMBER: {
        hci_con_handle_t handle = sm_event_passkey_display_number_get_handle(packet);
        if (!s_pairing_open) {
            sm_bonding_decline(handle);
            drop_link(handle, "pairing window closed");
            break;
        }
        s_passkey_shown = true;
        if (s_show_passkey) {
            s_show_passkey(sm_event_passkey_display_number_get_passkey(packet));
        }
        break;
    }

    case SM_EVENT_PASSKEY_DISPLAY_CANCEL:
        end_passkey_display();
        break;

    case SM_EVENT_PAIRING_COMPLETE:
        on_pairing_complete(sm_event_pairing_complete_get_handle(packet),
                            sm_event_pairing_complete_get_status(packet));
        break;

    default:
        break;
    }
}

static void hci_packet_handler(uint8_t packet_type, uint16_t /*channel*/,
                               uint8_t* packet, uint16_t /*size*/) {
    if (packet_type != HCI_EVENT_PACKET) return;

    switch (hci_event_packet_get_type(packet)) {
    case HCI_EVENT_LE_META:
        if (hci_event_le_meta_get_subevent_code(packet) !=
                HCI_SUBEVENT_LE_CONNECTION_COMPLETE) break;
        if (hci_subevent_le_connection_complete_get_status(packet) != ERROR_CODE_SUCCESS) break;

        s_link_handle = hci_subevent_le_connection_complete_get_connection_handle(packet);
        btstack_run_loop_remove_timer(&s_link_timer);
        btstack_run_loop_set_timer(&s_link_timer,
                                   s_pairing_open ? kPairingLinkTimeoutMs : kLinkTimeoutMs);
        btstack_run_loop_add_timer(&s_link_timer);

        // Security Request: a bonded controller re-encrypts, a new one pairs.
        sm_request_pairing(s_link_handle);
        break;

    case HCI_EVENT_DISCONNECTION_COMPLETE:
        if (hci_event_disconnection_complete_get_connection_handle(packet) == s_link_handle) {
            btstack_run_loop_remove_timer(&s_link_timer);
            s_link_handle = HCI_CON_HANDLE_INVALID;
        }
        end_passkey_display();
        break;

    default:
        break;
    }
}

void ble_security_init(BLEPasskeyCallback show_passkey,
                       BLEPairingEndedCallback pairing_ended) {
    s_show_passkey  = show_passkey;
    s_pairing_ended = pairing_ended;

    sm_set_secure_connections_only_mode(true);

    s_sm_cb.callback = &sm_packet_handler;
    sm_add_event_handler(&s_sm_cb);

    s_hci_cb.callback = &hci_packet_handler;
    hci_add_event_handler(&s_hci_cb);

    btstack_run_loop_set_timer_handler(&s_link_timer, &link_timeout);
    btstack_run_loop_set_timer_handler(&s_window_timer, &window_timeout);
    btstack_run_loop_set_timer(&s_window_timer, kPairingWindowMs);
    btstack_run_loop_add_timer(&s_window_timer);
}
