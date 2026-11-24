#include "host_stack.h"

#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/pio.h"
#include "ir_timing.pio.h"

#include <cstring>
#include <cstdio>

extern "C" {
#include "ble/att_db.h"
#include "btstack_util.h"
}

// hci_cmd.h: HCI_POWER_ON is the second enumerator, HCI_STATE_WORKING the third.
static const int kHciPowerOn = 1;
static const uint8_t kHciStateWorking = 2;

// Same layout as tests/open_notifications/include/btstack.h. Not taken from the
// vendored run-loop header, which the firmware translation unit does not see.
struct btstack_timer_source {
    void* item;
    uint32_t timeout;
    void (*process)(struct btstack_timer_source* ts);
    void* context;
};
typedef struct btstack_timer_source btstack_timer_source_t;

// ---------------------------------------------------------------------------
// Pico / PIO stubs used by BLEasylap/main.cpp
// ---------------------------------------------------------------------------

extern "C" {

struct pio_inst pio0_storage;
struct pio_program ir_timing_program = {nullptr, 0, -1};

void stdio_init_all(void) {}
void sleep_ms(uint32_t) {}
void multicore_launch_core1(void (*)(void)) {}
int cyw43_arch_init(void) { return 0; }

void gpio_init(unsigned) {}
void gpio_set_dir(unsigned, int) {}
void gpio_put(unsigned, int) {}

unsigned pio_add_program(PIO, const void*) { return 0; }
int pio_claim_unused_sm(PIO, bool) { return 0; }
bool pio_sm_is_rx_fifo_empty(PIO, unsigned) { return true; }
uint32_t pio_sm_get_blocking(PIO, unsigned) { return 0; }
void ir_timing_program_init(PIO, unsigned, unsigned, unsigned) {}

static uint32_t g_now_ms = 0;

absolute_time_t get_absolute_time(void) { return g_now_ms; }
uint32_t to_ms_since_boot(absolute_time_t t) { return (uint32_t)t; }

}  // extern "C"

void host_set_time_ms(uint32_t ms) { g_now_ms = ms; }

// ---------------------------------------------------------------------------
// BTstack peripheral + ATT server stand-in.
//
// Connection admission follows hci.c (eb0bb8b5): le_max_number_peripheral_connections
// defaults to 1, and advertising is not offered to a new central while that many
// slave roles are open. ATT Write Request / Write Command go through att_handle_request
// in the vendored att_db.c, which calls att_validate_security before the firmware
// write callback. att_server_notify does not consult link security.
// ---------------------------------------------------------------------------

namespace {

struct Link {
    bool open;
    uint16_t handle;
    uint8_t address[6];
    uint8_t address_type;
    uint8_t encrypted;
    uint8_t key_size;
    uint8_t authenticated;
    uint8_t secure;
    int db_index;
    att_connection_t att;
};

struct DbEntry {
    bool used;
    int addr_type;
    uint8_t address[6];
};

constexpr int kMaxLinks = 4;
constexpr int kMaxNotes = 64;
constexpr int kMaxHandlers = 8;
constexpr int kMaxWhitelist = 8;
constexpr int kMaxDb = 16;

struct Note {
    uint16_t handle;
    uint8_t address[6];
    uint16_t length;
    uint8_t data[32];
};

Link g_links[kMaxLinks];
DbEntry g_db[kMaxDb];
Note g_notes[kMaxNotes];
int g_note_count = 0;
uint16_t g_next_handle = 0x0040;

btstack_packet_handler_t g_handlers[kMaxHandlers];
int g_handler_count = 0;

int g_max_peripheral = 1;  // hci.c hci_init, ENABLE_LE_PERIPHERAL
bool g_adv_enabled = false;
uint8_t g_filter_policy = 0;

struct WhitelistEntry {
    bool used;
    uint8_t address_type;
    uint8_t address[6];
};
WhitelistEntry g_whitelist[kMaxWhitelist];

uint8_t g_auth_req = 0;
bool g_request_security = false;

void sync_att(Link& link) {
    link.att.con_handle = link.handle;
    link.att.mtu = ATT_DEFAULT_MTU;
    link.att.max_mtu = ATT_DEFAULT_MTU;
    link.att.mtu_exchanged = false;
    // att_server.c sets these to 0 on LE connection complete, then copies
    // gap_encryption_key_size / gap_authenticated / gap_secure_connection
    // on HCI_EVENT_ENCRYPTION_CHANGE.
    if (link.encrypted) {
        link.att.encryption_key_size = link.key_size;
        link.att.authenticated = link.authenticated ? 1u : 0u;
        link.att.secure_connection = link.secure ? 1u : 0u;
    } else {
        link.att.encryption_key_size = 0;
        link.att.authenticated = 0;
        link.att.secure_connection = 0;
    }
    link.att.authorized = 0;
}

Link* find_open(uint16_t handle) {
    for (auto& link : g_links) {
        if (link.open && link.handle == handle) return &link;
    }
    return nullptr;
}

int open_count() {
    int n = 0;
    for (const auto& link : g_links) {
        if (link.open) n++;
    }
    return n;
}

bool whitelisted(uint8_t address_type, const uint8_t address[6]) {
    for (const auto& entry : g_whitelist) {
        if (entry.used && entry.address_type == address_type &&
            std::memcmp(entry.address, address, 6) == 0) {
            return true;
        }
    }
    return false;
}

bool admission_open(const uint8_t address[6], uint8_t address_type) {
    if (!g_adv_enabled) return false;
    if (open_count() >= g_max_peripheral) return false;
    // hci.c treats a non-zero advertising filter policy as "uses whitelist".
    if (g_filter_policy != 0 && !whitelisted(address_type, address)) return false;
    return true;
}

void emit(uint8_t* packet, uint16_t size) {
    btstack_packet_handler_t copy[kMaxHandlers];
    int n = g_handler_count;
    std::memcpy(copy, g_handlers, sizeof(copy));
    for (int i = 0; i < n; i++) {
        if (copy[i]) copy[i](HCI_EVENT_PACKET, 0, packet, size);
    }
}

void remember_address(Link& link) {
    if (link.db_index >= 0) return;
    for (int i = 0; i < kMaxDb; i++) {
        if (g_db[i].used) continue;
        g_db[i].used = true;
        g_db[i].addr_type = link.address_type;
        std::memcpy(g_db[i].address, link.address, 6);
        link.db_index = i;
        return;
    }
    link.db_index = -1;
}

}  // namespace

extern "C" {

void l2cap_init(void) {}
void sm_init(void) {
    g_auth_req = 0;
    g_request_security = false;
}
void sm_set_io_capabilities(int) {}
void sm_set_authentication_requirements(uint8_t auth_req) { g_auth_req = auth_req; }
void sm_set_request_security(bool enable) { g_request_security = enable; }
void sm_request_pairing(hci_con_handle_t) {}

int sm_le_device_index(hci_con_handle_t con_handle) {
    Link* link = find_open(con_handle);
    if (!link) return -1;
    return link->db_index;
}

void le_device_db_info(int index, int* addr_type, bd_addr_t addr, sm_key_t irk) {
    if (irk) std::memset(irk, 0, 16);
    if (index < 0 || index >= kMaxDb || !g_db[index].used) {
        if (addr_type) *addr_type = 0;
        if (addr) std::memset(addr, 0, 6);
        return;
    }
    if (addr_type) *addr_type = g_db[index].addr_type;
    if (addr) std::memcpy(addr, g_db[index].address, 6);
}

void att_server_init(uint8_t const* db, att_read_callback_t read_callback, att_write_callback_t write_callback) {
    att_set_db(db);
    att_set_read_callback(read_callback);
    att_set_write_callback(write_callback);
}

uint8_t att_server_notify(hci_con_handle_t con_handle, uint16_t attribute_handle, const uint8_t* value, uint16_t value_len) {
    (void)attribute_handle;
    Link* link = find_open(con_handle);
    if (!link) return ERROR_CODE_UNKNOWN_CONNECTION_IDENTIFIER;
    if (g_note_count >= kMaxNotes) return ERROR_CODE_SUCCESS;
    Note& note = g_notes[g_note_count++];
    note.handle = con_handle;
    std::memcpy(note.address, link->address, 6);
    note.length = value_len > sizeof(note.data) ? sizeof(note.data) : value_len;
    if (value && note.length) std::memcpy(note.data, value, note.length);
    return ERROR_CODE_SUCCESS;
}

void hci_add_event_handler(btstack_packet_callback_registration_t* callback_handler) {
    if (!callback_handler || g_handler_count >= kMaxHandlers) return;
    g_handlers[g_handler_count++] = callback_handler->callback;
}

int hci_power_control(int power_mode) {
    if (power_mode == kHciPowerOn) {
        uint8_t event[3] = {BTSTACK_EVENT_STATE, 1, kHciStateWorking};
        emit(event, sizeof(event));
    }
    return 0;
}

void gap_advertisements_set_params(uint16_t, uint16_t, uint8_t, uint8_t, bd_addr_t, uint8_t, uint8_t filter_policy) {
    g_filter_policy = filter_policy;
}

void gap_advertisements_set_data(uint8_t, uint8_t*) {}
void gap_scan_response_set_data(uint8_t, uint8_t*) {}

void gap_advertisements_enable(int enabled) { g_adv_enabled = enabled != 0; }

void gap_set_max_number_peripheral_connections(int max_peripheral_connections) {
    g_max_peripheral = max_peripheral_connections;
}

uint8_t gap_disconnect(hci_con_handle_t handle) {
    Link* link = find_open(handle);
    if (!link) return ERROR_CODE_UNKNOWN_CONNECTION_IDENTIFIER;
    link->open = false;
    uint8_t event[6] = {};
    event[0] = HCI_EVENT_DISCONNECTION_COMPLETE;
    event[1] = 4;
    event[3] = (uint8_t)(handle & 0xff);
    event[4] = (uint8_t)((handle >> 8) & 0xff);
    emit(event, sizeof(event));
    return ERROR_CODE_SUCCESS;
}

uint8_t gap_whitelist_add(bd_addr_type_t address_type, const bd_addr_t address) {
    for (auto& entry : g_whitelist) {
        if (entry.used) continue;
        entry.used = true;
        entry.address_type = (uint8_t)address_type;
        std::memcpy(entry.address, address, 6);
        return ERROR_CODE_SUCCESS;
    }
    return 0x07;  // memory capacity exceeded
}

uint8_t gap_whitelist_remove(bd_addr_type_t address_type, const bd_addr_t address) {
    for (auto& entry : g_whitelist) {
        if (!entry.used || entry.address_type != address_type) continue;
        if (std::memcmp(entry.address, address, 6) != 0) continue;
        entry.used = false;
        return ERROR_CODE_SUCCESS;
    }
    return ERROR_CODE_UNKNOWN_CONNECTION_IDENTIFIER;
}

uint8_t gap_whitelist_clear(void) {
    for (auto& entry : g_whitelist) entry.used = false;
    return ERROR_CODE_SUCCESS;
}

uint8_t gap_encryption_key_size(hci_con_handle_t con_handle) {
    Link* link = find_open(con_handle);
    if (!link || !link->encrypted) return 0;
    return link->key_size;
}

bool gap_authenticated(hci_con_handle_t con_handle) {
    Link* link = find_open(con_handle);
    if (!link || !link->encrypted) return false;
    return link->authenticated != 0;
}

bool gap_secure_connection(hci_con_handle_t con_handle) {
    Link* link = find_open(con_handle);
    if (!link || !link->encrypted) return false;
    return link->secure != 0;
}

bool gap_bonded(hci_con_handle_t con_handle) {
    Link* link = find_open(con_handle);
    if (!link) return false;
    return link->db_index >= 0;
}

void btstack_run_loop_set_timer_handler(btstack_timer_source_t* timer, void (*process)(btstack_timer_source_t*)) {
    if (timer) timer->process = process;
}
void btstack_run_loop_set_timer(btstack_timer_source_t* timer, uint32_t timeout_in_ms) {
    if (timer) timer->timeout = timeout_in_ms;
}
void btstack_run_loop_add_timer(btstack_timer_source_t*) {}
void btstack_run_loop_execute(void) {}

}  // extern "C"

bool host_connect(const uint8_t address[6], uint8_t address_type, uint16_t* out_handle) {
    if (!admission_open(address, address_type)) return false;
    Link* slot = nullptr;
    for (auto& link : g_links) {
        if (!link.open) {
            slot = &link;
            break;
        }
    }
    if (!slot) return false;
    std::memset(slot, 0, sizeof(*slot));
    slot->open = true;
    slot->handle = g_next_handle++;
    if (g_next_handle == HCI_CON_HANDLE_INVALID) g_next_handle = 0x0040;
    std::memcpy(slot->address, address, 6);
    slot->address_type = address_type;
    slot->db_index = -1;
    sync_att(*slot);

    uint8_t event[20] = {};
    event[0] = HCI_EVENT_LE_META;
    event[1] = sizeof(event) - 2;
    event[2] = HCI_SUBEVENT_LE_CONNECTION_COMPLETE;
    event[3] = 0;
    event[4] = (uint8_t)(slot->handle & 0xff);
    event[5] = (uint8_t)((slot->handle >> 8) & 0xff);
    event[6] = 0x01;
    event[7] = address_type;
    reverse_bytes(address, &event[8], 6);
    uint16_t handle = slot->handle;
    emit(event, sizeof(event));
    if (out_handle) *out_handle = handle;
    return true;
}

void host_disconnect(uint16_t handle) { gap_disconnect(handle); }

void host_set_link_security(uint16_t handle, int encrypted, int key_size, int authenticated,
                            int secure_connection, int bonded) {
    Link* link = find_open(handle);
    if (!link) return;
    link->encrypted = encrypted ? 1u : 0u;
    link->key_size = (uint8_t)key_size;
    link->authenticated = authenticated ? 1u : 0u;
    link->secure = secure_connection ? 1u : 0u;
    if (bonded && link->encrypted) {
        remember_address(*link);
    } else if (!bonded) {
        link->db_index = -1;
    }
    sync_att(*link);
}

void host_drop_link_security(uint16_t handle) {
    Link* link = find_open(handle);
    if (!link) return;
    link->encrypted = 0;
    link->key_size = 0;
    link->authenticated = 0;
    link->secure = 0;
    link->db_index = -1;
    sync_att(*link);
}

bool host_write(uint16_t conn_handle, uint16_t att_handle, const uint8_t* value, uint16_t length, uint8_t opcode) {
    Link* link = find_open(conn_handle);
    if (!link) return false;
    uint8_t request[32];
    if (length + 3u > sizeof(request)) return false;
    request[0] = opcode;
    request[1] = (uint8_t)(att_handle & 0xff);
    request[2] = (uint8_t)((att_handle >> 8) & 0xff);
    if (length && value) std::memcpy(&request[3], value, length);
    uint8_t response[23] = {};
    uint16_t response_len = att_handle_request(&link->att, request, (uint16_t)(length + 3), response);
    if (opcode == ATT_WRITE_COMMAND) return true;
    return response_len >= 1 && response[0] == ATT_WRITE_RESPONSE;
}

void host_clear_notifications(void) { g_note_count = 0; }

int host_notification_count(void) { return g_note_count; }

int host_notification_at(int index, uint16_t* conn_handle, uint8_t address[6], uint8_t* buffer, uint16_t buffer_len) {
    if (index < 0 || index >= g_note_count) return -1;
    const Note& note = g_notes[index];
    if (conn_handle) *conn_handle = note.handle;
    if (address) std::memcpy(address, note.address, 6);
    uint16_t n = note.length;
    if (buffer) {
        if (n > buffer_len) n = buffer_len;
        std::memcpy(buffer, note.data, n);
    }
    return (int)note.length;
}

bool host_advertising(void) { return g_adv_enabled && open_count() < g_max_peripheral; }

int host_open_connections(void) { return open_count(); }
