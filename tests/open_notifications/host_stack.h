#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

// Test driver for the host BTstack stand-in. Link security is reported through
// the same gap_/sm_/le_device_db_ queries the firmware uses; this header only
// lets the test set that state and inject ATT writes.

#ifdef __cplusplus
extern "C" {
#endif

void host_set_time_ms(uint32_t ms);

// Returns false when the peripheral is not accepting connections
// (advertising disabled, or the single peripheral role is already taken).
bool host_connect(const uint8_t address[6], uint8_t address_type, uint16_t* out_handle);

void host_disconnect(uint16_t handle);

// Reports the link the way BTstack does after pairing / encryption change.
// bonded stores the peer address in the LE device database at a fresh index.
void host_set_link_security(uint16_t handle, int encrypted, int key_size, int authenticated,
                            int secure_connection, int bonded);

// Drops encryption and the bond index without a disconnection complete event.
void host_drop_link_security(uint16_t handle);

// ATT Write Request (0x12) or Write Command (0x52) through att_handle_request.
bool host_write(uint16_t conn_handle, uint16_t att_handle, const uint8_t* value, uint16_t length, uint8_t opcode);

void host_clear_notifications(void);
int host_notification_count(void);
// Fills buffer with notification i. Returns the byte count, or -1.
int host_notification_at(int index, uint16_t* conn_handle, uint8_t address[6], uint8_t* buffer, uint16_t buffer_len);

bool host_advertising(void);
int host_open_connections(void);

#ifdef __cplusplus
}
#endif
