#ifndef BTSTACK_CONFIG_H
#define BTSTACK_CONFIG_H

// BTstack configuration for PicoDMD (BLE peripheral, no Classic BT)

// Roles (ENABLE_BLE is already set by the SDK CMake via -DENABLE_BLE=1)
#define ENABLE_LE_PERIPHERAL    // required by sm.c

// Logging
// ENABLE_PRINTF_HEXDUMP is required by hci_dump_embedded_stdout when any log level is active
#define ENABLE_PRINTF_HEXDUMP
#define ENABLE_LOG_ERROR
#define ENABLE_LOG_INFO

// HCI buffer
#define HCI_ACL_PAYLOAD_SIZE          (1691 + 4)
#define MAX_NR_HCI_CONNECTIONS        4
#define MAX_NR_CONTROLLER_ACL_BUFFERS 4

// CYW43 transport requirements (btstack_hci_transport_cyw43.c checks these)
#define HCI_OUTGOING_PRE_BUFFER_SIZE  4   // must be >= CYW43_PACKET_HEADER_SIZE (4)
#define HCI_ACL_CHUNK_SIZE_ALIGNMENT  4   // must be a multiple of 4

// Advertising
#define MAX_NR_ADVERTISEMENT_PACKETS  10

// SM (Security Manager)
#define MAX_NR_SM_LOOKUP_ENTRIES      3
#define ENABLE_LE_SECURE_CONNECTIONS
#define ENABLE_MICRO_ECC_P256

// ATT DB static allocation (required by att_db_util.c; use HAVE_MALLOC instead to switch to dynamic)
#define MAX_ATT_DB_SIZE               512

// GATT client (we only act as server, but the stack needs this)
#define MAX_NR_GATT_CLIENTS           1

// LE device / bonding storage (stored in flash via pico_btstack_flash_bank)
#define NVM_NUM_LINK_KEYS             16
#define NVM_NUM_DEVICE_DB_ENTRIES     16
#define LE_DEVICE_DB_LOCAL_IDENTITY_SIZE 16
#define MAX_NR_LE_DEVICE_DB_ENTRIES   16

#endif // BTSTACK_CONFIG_H
