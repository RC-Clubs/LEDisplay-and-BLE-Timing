#pragma once
#include <stdint.h>
#include <stddef.h>
#include "bluetooth.h"

#ifdef __cplusplus
extern "C" {
#endif

void test_reset_observations(void);
void test_deliver_hci(const uint8_t * packet, uint16_t size);
void test_set_link_security(hci_con_handle_t handle, uint8_t key_size, int authenticated, int secure_connection, int bonded);

uint8_t test_sm_auth_requirements(void);
int test_sm_io_capability(void);
int test_adv_enable_count(void);
int test_last_adv_enabled(void);
uint8_t test_adv_filter_policy(void);
uint8_t test_adv_type(void);
const uint8_t * test_adv_data(void);
uint8_t test_adv_data_len(void);
const uint8_t * test_scan_response(void);
uint8_t test_scan_response_len(void);

void test_note_display_mutation(void);
void test_reset_display_mutations(void);
int test_display_mutations(void);

#ifdef __cplusplus
}
#endif
