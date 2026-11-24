#include "btstack.h"
#include "host_obs.h"
#include "pico/cyw43_arch.h"

#include <cstdarg>
#include <cstring>
#include <stdio.h>

// Observations of the firmware's calls into BTstack, plus the link security
// the real ATT server would copy out of gap_* (att_server.c around the
// encryption-change handler). gap_* below is what a firmware check would see.

static uint8_t g_sm_auth_req = 0xff;
static int g_sm_io = -1;
static int g_adv_enable_count = 0;
static int g_last_adv_enabled = 0;
static uint8_t g_adv_filter_policy = 0xff;
static uint8_t g_adv_type = 0xff;
static uint8_t g_adv_data[31];
static uint8_t g_adv_data_len = 0;
static uint8_t g_scan_rsp[31];
static uint8_t g_scan_rsp_len = 0;
static btstack_packet_handler_t g_packet_handler = nullptr;

static hci_con_handle_t g_sec_handle = HCI_CON_HANDLE_INVALID;
static uint8_t g_key_size = 0;
static int g_authenticated = 0;
static int g_secure_connection = 0;
static int g_bonded = 0;
static int g_display_mutations = 0;

static att_write_callback_t g_firmware_write = nullptr;

extern "C" void test_reset_observations(void) {
    g_sm_auth_req = 0xff;
    g_sm_io = -1;
    g_adv_enable_count = 0;
    g_last_adv_enabled = 0;
    g_adv_filter_policy = 0xff;
    g_adv_type = 0xff;
    g_adv_data_len = 0;
    g_scan_rsp_len = 0;
    g_display_mutations = 0;
}

extern "C" void test_deliver_hci(const uint8_t * packet, uint16_t size) {
    if (g_packet_handler == nullptr) return;
    g_packet_handler(HCI_EVENT_PACKET, 0, const_cast<uint8_t *>(packet), size);
}

extern "C" void test_set_link_security(hci_con_handle_t handle, uint8_t key_size, int authenticated, int secure_connection, int bonded) {
    g_sec_handle = handle;
    g_key_size = key_size;
    g_authenticated = authenticated;
    g_secure_connection = secure_connection;
    g_bonded = bonded;
}

extern "C" uint8_t test_sm_auth_requirements(void) { return g_sm_auth_req; }
extern "C" int test_sm_io_capability(void) { return g_sm_io; }
extern "C" int test_adv_enable_count(void) { return g_adv_enable_count; }
extern "C" int test_last_adv_enabled(void) { return g_last_adv_enabled; }
extern "C" uint8_t test_adv_filter_policy(void) { return g_adv_filter_policy; }
extern "C" uint8_t test_adv_type(void) { return g_adv_type; }
extern "C" const uint8_t * test_adv_data(void) { return g_adv_data; }
extern "C" uint8_t test_adv_data_len(void) { return g_adv_data_len; }
extern "C" const uint8_t * test_scan_response(void) { return g_scan_rsp; }
extern "C" uint8_t test_scan_response_len(void) { return g_scan_rsp_len; }
extern "C" void test_note_display_mutation(void) { g_display_mutations++; }
extern "C" void test_reset_display_mutations(void) { g_display_mutations = 0; }
extern "C" int test_display_mutations(void) { return g_display_mutations; }

extern "C" int cyw43_arch_init(void) { return 0; }
extern "C" void l2cap_init(void) {}
extern "C" void sm_init(void) {}

extern "C" void sm_set_io_capabilities(io_capability_t io_capability) {
    g_sm_io = (int)io_capability;
}

extern "C" void sm_set_authentication_requirements(uint8_t auth_req) {
    g_sm_auth_req = auth_req;
}

// att_server_write_callback (att_server.c) forwards a Write Request to the
// firmware callback after the ATT database has already accepted it. CCC
// bookkeeping does not consume the value. This records that forward.
static int host_att_server_write_callback(hci_con_handle_t con_handle, uint16_t attribute_handle,
                                         uint16_t transaction_mode, uint16_t offset, uint8_t * buffer,
                                         uint16_t buffer_size) {
    switch (transaction_mode) {
    case ATT_TRANSACTION_MODE_VALIDATE:
    case ATT_TRANSACTION_MODE_EXECUTE:
    case ATT_TRANSACTION_MODE_CANCEL:
        if (g_firmware_write == nullptr) return 0;
        return g_firmware_write(con_handle, 0, transaction_mode, 0, nullptr, 0);
    default:
        break;
    }
    if (att_is_persistent_ccc(attribute_handle) && offset == 0 && buffer_size == 2 && buffer != nullptr) {
        (void)little_endian_read_16(buffer, 0);
    }
    if (g_firmware_write == nullptr) return 0;
    return g_firmware_write(con_handle, attribute_handle, transaction_mode, offset, buffer, buffer_size);
}

extern "C" void att_server_init(uint8_t const * db, att_read_callback_t, att_write_callback_t write_callback) {
    g_firmware_write = write_callback;
    att_set_db(db);
    att_set_write_callback(host_att_server_write_callback);
}

extern "C" uint8_t att_server_notify(hci_con_handle_t, uint16_t, const uint8_t *, uint16_t) { return 0; }

extern "C" void hci_add_event_handler(btstack_packet_callback_registration_t * callback_handler) {
    g_packet_handler = callback_handler->callback;
}

extern "C" int hci_power_control(HCI_POWER_MODE) { return 0; }

extern "C" void gap_advertisements_set_params(uint16_t, uint16_t, uint8_t adv_type,
                                              uint8_t, bd_addr_t, uint8_t, uint8_t filter_policy) {
    g_adv_type = adv_type;
    g_adv_filter_policy = filter_policy;
}

extern "C" void gap_advertisements_set_data(uint8_t advertising_data_length, uint8_t * advertising_data) {
    g_adv_data_len = advertising_data_length > sizeof(g_adv_data) ? sizeof(g_adv_data) : advertising_data_length;
    if (advertising_data != nullptr && g_adv_data_len > 0) {
        memcpy(g_adv_data, advertising_data, g_adv_data_len);
    }
}

extern "C" void gap_scan_response_set_data(uint8_t scan_response_data_length, uint8_t * scan_response_data) {
    g_scan_rsp_len = scan_response_data_length > sizeof(g_scan_rsp) ? sizeof(g_scan_rsp) : scan_response_data_length;
    if (scan_response_data != nullptr && g_scan_rsp_len > 0) {
        memcpy(g_scan_rsp, scan_response_data, g_scan_rsp_len);
    }
}

extern "C" void gap_advertisements_enable(int enabled) {
    g_last_adv_enabled = enabled;
    if (enabled) g_adv_enable_count++;
}

// Same relationships as hci.c gap_encryption_key_size / gap_authenticated /
// gap_secure_connection / gap_bonded for an LE link: authentication and
// secure-connection are reported only while the link is encrypted, and
// bonded means the peer is in the LE device database.
extern "C" uint8_t gap_encryption_key_size(hci_con_handle_t con_handle) {
    if (con_handle != g_sec_handle) return 0;
    return g_key_size;
}

extern "C" bool gap_authenticated(hci_con_handle_t con_handle) {
    if (con_handle != g_sec_handle || g_key_size == 0) return false;
    return g_authenticated != 0;
}

extern "C" bool gap_secure_connection(hci_con_handle_t con_handle) {
    if (con_handle != g_sec_handle || g_key_size == 0) return false;
    return g_secure_connection != 0;
}

extern "C" bool gap_bonded(hci_con_handle_t con_handle) {
    if (con_handle != g_sec_handle) return false;
    return g_bonded != 0;
}

extern "C" int btstack_run_loop_remove_timer(btstack_timer_source_t *) { return 0; }

extern "C" void hci_dump_log(int, const char *, ...) {}
