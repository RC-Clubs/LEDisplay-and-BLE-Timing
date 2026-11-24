#pragma once

// Host stand-in for the BTstack headers the firmware includes.
// Declarations match bluekitchen/btstack eb0bb8b5ea6d234ccb940313b47f7a5c3b4e20ec
// (the btstack submodule of raspberrypi/pico-sdk 2.3.1). The ATT write path
// itself is the vendored att_db.c, not this header.

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint16_t hci_con_handle_t;
#define HCI_CON_HANDLE_INVALID 0xffffu

#define BD_ADDR_LEN 6
typedef uint8_t bd_addr_t[BD_ADDR_LEN];

typedef enum {
    BD_ADDR_TYPE_LE_PUBLIC = 0,
    BD_ADDR_TYPE_LE_RANDOM = 1,
    BD_ADDR_TYPE_LE_PUBLIC_IDENTITY = 2,
    BD_ADDR_TYPE_LE_RANDOM_IDENTITY = 3,
    BD_ADDR_TYPE_SCO = 0xfc,
    BD_ADDR_TYPE_ACL = 0xfd,
    BD_ADDR_TYPE_UNKNOWN = 0xfe
} bd_addr_type_t;

#define HCI_EVENT_PACKET 0x04u
#define HCI_EVENT_DISCONNECTION_COMPLETE 0x05u
#define HCI_EVENT_LE_META 0x3Eu
#define HCI_SUBEVENT_LE_CONNECTION_COMPLETE 0x01u
#define BTSTACK_EVENT_STATE 0x60u

typedef enum {
    HCI_STATE_OFF = 0,
    HCI_STATE_INITIALIZING,
    HCI_STATE_WORKING,
    HCI_STATE_HALTING,
    HCI_STATE_SLEEPING,
    HCI_STATE_FALLING_ASLEEP
} HCI_STATE;

typedef enum {
    HCI_POWER_OFF = 0,
    HCI_POWER_ON,
    HCI_POWER_SLEEP
} HCI_POWER_MODE;

#define ERROR_CODE_SUCCESS 0x00u
#define ERROR_CODE_UNKNOWN_CONNECTION_IDENTIFIER 0x02u

#define BLUETOOTH_DATA_TYPE_FLAGS 0x01
#define BLUETOOTH_DATA_TYPE_INCOMPLETE_LIST_OF_128_BIT_SERVICE_CLASS_UUIDS 0x06
#define BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_128_BIT_SERVICE_CLASS_UUIDS 0x07
#define BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME 0x09

#define GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION 1u

typedef enum {
    IO_CAPABILITY_DISPLAY_ONLY = 0,
    IO_CAPABILITY_DISPLAY_YES_NO,
    IO_CAPABILITY_KEYBOARD_ONLY,
    IO_CAPABILITY_NO_INPUT_NO_OUTPUT,
    IO_CAPABILITY_KEYBOARD_DISPLAY
} io_capability_t;

#define SM_AUTHREQ_NO_BONDING 0x00
#define SM_AUTHREQ_BONDING 0x01
#define SM_AUTHREQ_MITM_PROTECTION 0x04
#define SM_AUTHREQ_SECURE_CONNECTION 0x08

typedef enum {
    LEVEL_0 = 0,
    LEVEL_1,
    LEVEL_2,
    LEVEL_3,
    LEVEL_4
} gap_security_level_t;

typedef uint8_t sm_key_t[16];

typedef void (*btstack_packet_handler_t)(uint8_t packet_type, uint16_t channel, uint8_t* packet, uint16_t size);

typedef struct {
    void* item;
    btstack_packet_handler_t callback;
} btstack_packet_callback_registration_t;

typedef struct btstack_timer_source {
    void* item;
    uint32_t timeout;
    void (*process)(struct btstack_timer_source* ts);
    void* context;
} btstack_timer_source_t;

typedef uint16_t (*att_read_callback_t)(hci_con_handle_t con_handle, uint16_t attribute_handle,
                                        uint16_t offset, uint8_t* buffer, uint16_t buffer_size);
typedef int (*att_write_callback_t)(hci_con_handle_t con_handle, uint16_t attribute_handle,
                                    uint16_t transaction_mode, uint16_t offset, uint8_t* buffer,
                                    uint16_t buffer_size);

uint16_t little_endian_read_16(const uint8_t* buffer, int position);
void reverse_bytes(const uint8_t* src, uint8_t* dest, int len);

// btstack_event.h: hci_event_packet_get_type, btstack_event_state_get_state,
// hci_event_le_meta_get_subevent_code, hci_subevent_le_connection_complete_get_connection_handle,
// hci_subevent_le_connection_complete_get_peer_address.
static inline uint8_t hci_event_packet_get_type(const uint8_t* event) {
    return event[0];
}
static inline uint8_t btstack_event_state_get_state(const uint8_t* event) {
    return event[2];
}
static inline uint8_t hci_event_le_meta_get_subevent_code(const uint8_t* event) {
    return event[2];
}
static inline hci_con_handle_t hci_subevent_le_connection_complete_get_connection_handle(const uint8_t* event) {
    return little_endian_read_16(event, 4);
}
static inline uint8_t hci_subevent_le_connection_complete_get_peer_address_type(const uint8_t* event) {
    return event[7];
}
static inline void hci_subevent_le_connection_complete_get_peer_address(const uint8_t* event, bd_addr_t peer_address) {
    reverse_bytes(&event[8], peer_address, 6);
}

void l2cap_init(void);
void sm_init(void);
void sm_set_io_capabilities(io_capability_t io_capability);
void sm_set_authentication_requirements(uint8_t auth_req);
void sm_set_request_security(bool enable);
void sm_request_pairing(hci_con_handle_t con_handle);
int sm_le_device_index(hci_con_handle_t con_handle);

void att_server_init(uint8_t const* db, att_read_callback_t read_callback, att_write_callback_t write_callback);
uint8_t att_server_notify(hci_con_handle_t con_handle, uint16_t attribute_handle, const uint8_t* value, uint16_t value_len);

void hci_add_event_handler(btstack_packet_callback_registration_t* callback_handler);
int hci_power_control(HCI_POWER_MODE power_mode);

void gap_advertisements_set_params(uint16_t adv_int_min, uint16_t adv_int_max, uint8_t adv_type,
                                   uint8_t direct_address_type, bd_addr_t direct_address,
                                   uint8_t channel_map, uint8_t filter_policy);
void gap_advertisements_set_data(uint8_t advertising_data_length, uint8_t* advertising_data);
void gap_scan_response_set_data(uint8_t scan_response_data_length, uint8_t* scan_response_data);
void gap_advertisements_enable(int enabled);
void gap_set_max_number_peripheral_connections(int max_peripheral_connections);
uint8_t gap_disconnect(hci_con_handle_t handle);
uint8_t gap_whitelist_add(bd_addr_type_t address_type, const bd_addr_t address);
uint8_t gap_whitelist_remove(bd_addr_type_t address_type, const bd_addr_t address);
uint8_t gap_whitelist_clear(void);

// LE security as implemented in hci.c for ENABLE_BLE without ENABLE_CLASSIC.
// gap_security_level() is compiled only under ENABLE_CLASSIC (hci.c), which
// pico_btstack_ble does not define, so it is not declared here.
uint8_t gap_encryption_key_size(hci_con_handle_t con_handle);
bool gap_authenticated(hci_con_handle_t con_handle);
bool gap_secure_connection(hci_con_handle_t con_handle);
bool gap_bonded(hci_con_handle_t con_handle);

void le_device_db_info(int index, int* addr_type, bd_addr_t addr, sm_key_t irk);

void btstack_run_loop_set_timer_handler(btstack_timer_source_t* timer, void (*process)(btstack_timer_source_t* _timer));
void btstack_run_loop_set_timer(btstack_timer_source_t* timer, uint32_t timeout_in_ms);
void btstack_run_loop_add_timer(btstack_timer_source_t* timer);
void btstack_run_loop_execute(void);

#ifdef __cplusplus
}
#endif
