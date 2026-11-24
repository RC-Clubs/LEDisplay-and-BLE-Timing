// Host stand-in for the umbrella header. Declarations match BTstack
// eb0bb8b5 (the btstack pin of pico-sdk 2.3.1). Event field offsets come
// from the real btstack_event.h included below.
#ifndef BTSTACK_H
#define BTSTACK_H

#include "btstack_config.h"
#include "bluetooth.h"
#include "bluetooth_data_types.h"
#include "btstack_defines.h"
#include "btstack_event.h"
#include "btstack_util.h"
#include "btstack_run_loop.h"
#include "hci_cmd.h"
#include "ble/att_db.h"

#ifdef __cplusplus
extern "C" {
#endif

void l2cap_init(void);
void sm_init(void);
void sm_set_io_capabilities(io_capability_t io_capability);
void sm_set_authentication_requirements(uint8_t auth_req);

void att_server_init(uint8_t const * db, att_read_callback_t read_callback, att_write_callback_t write_callback);
uint8_t att_server_notify(hci_con_handle_t con_handle, uint16_t attribute_handle, const uint8_t * value, uint16_t value_len);

void hci_add_event_handler(btstack_packet_callback_registration_t * callback_handler);
int hci_power_control(HCI_POWER_MODE mode);

void gap_advertisements_set_params(uint16_t adv_int_min, uint16_t adv_int_max, uint8_t adv_type,
                                   uint8_t direct_address_typ, bd_addr_t direct_address,
                                   uint8_t channel_map, uint8_t filter_policy);
void gap_advertisements_set_data(uint8_t advertising_data_length, uint8_t * advertising_data);
void gap_scan_response_set_data(uint8_t scan_response_data_length, uint8_t * scan_response_data);
void gap_advertisements_enable(int enabled);

uint8_t gap_encryption_key_size(hci_con_handle_t con_handle);
bool gap_authenticated(hci_con_handle_t con_handle);
bool gap_secure_connection(hci_con_handle_t con_handle);
bool gap_bonded(hci_con_handle_t con_handle);

#ifdef __cplusplus
}
#endif

#endif
