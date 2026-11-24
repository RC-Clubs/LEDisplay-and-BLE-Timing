#ifndef BTSTACK_CONFIG_H
#define BTSTACK_CONFIG_H

// Minimal config so the vendored BTstack ATT database engine
// (tests/third_party/btstack, commit eb0bb8b5ea6d234ccb940313b47f7a5c3b4e20ec)
// compiles on the host. ENABLE_BLE matches pico_btstack_ble. The product's
// BLEasylap/btstack_config.h supplies ENABLE_LE_PERIPHERAL and the ACL size
// the firmware is built with; those are not required to compile att_db.c.

#define ENABLE_BLE
#define ENABLE_LE_PERIPHERAL
#define MAX_ATT_DB_SIZE 512

#endif
