#include "ble_server.h"

// BTstack headers (C library)
#include "btstack.h"
#include "pico/cyw43_arch.h"

// Generated from picodmd.gatt by pico_btstack_make_gatt_header().
// Provides:  profile_data[]  and  ATT_CHARACTERISTIC_*_HANDLE  defines.
#include "picodmd.h"

#include <cstring>
#include <cstdio>

// ---------------------------------------------------------------------------
// Shorter aliases for the verbose BTstack-generated handle names.
// If the build fails here, run:
//   grep "define ATT_" build/picodmd.h
// to find the exact names produced by compile_gatt.py for your .gatt file.
// ---------------------------------------------------------------------------
#define EL_VALUE_HANDLE \
    ATT_CHARACTERISTIC_f1d67891_e38c_41cf_8b37_1de0e527d3de_01_VALUE_HANDLE

#define EL_CCC_HANDLE \
    ATT_CHARACTERISTIC_f1d67891_e38c_41cf_8b37_1de0e527d3de_01_CLIENT_CONFIGURATION_HANDLE

// ---------------------------------------------------------------------------
// Module-level state
// ---------------------------------------------------------------------------
BLEServer ble_server;

static hci_con_handle_t s_con_handle = HCI_CON_HANDLE_INVALID;
static uint16_t         s_ccc        = 0;   // notifications subscription flag

static btstack_packet_callback_registration_t s_hci_cb;

// ---------------------------------------------------------------------------
// Advertising payload
//
// Flags + 128-bit EasyLap service UUID in adv_data (21 bytes).
// Full device name "BLEReporter" in scan response (13 bytes).
//
// EasyLap service UUID: ace1c514-1b38-4468-bf83-81b4c617616f
// Little-endian bytes : 6F 61 17 C6 B4 81 83 BF 68 44 38 1B 14 C5 E1 AC
// ---------------------------------------------------------------------------
static const uint8_t s_adv_data[] = {
    0x02, BLUETOOTH_DATA_TYPE_FLAGS,
          0x06,                         // LE General Disc. | no BR/EDR

    // Complete list of 128-bit service UUIDs, little-endian
    0x11, BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_128_BIT_SERVICE_CLASS_UUIDS,
          0x6F, 0x61, 0x17, 0xC6, 0xB4, 0x81, 0x83, 0xBF,
          0x68, 0x44, 0x38, 0x1B, 0x14, 0xC5, 0xE1, 0xAC,
};

static const uint8_t s_scan_resp[] = {
    0x0C, BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME,
          'B','L','E','R','e','p','o','r','t','e','r'
};

// ---------------------------------------------------------------------------
// ATT callbacks (must be plain C functions for BTstack)
// ---------------------------------------------------------------------------

static uint16_t att_read_cb(hci_con_handle_t  /*con_handle*/,
                             uint16_t          /*att_handle*/,
                             uint16_t          /*offset*/,
                             uint8_t*          /*buffer*/,
                             uint16_t          /*buffer_size*/)
{
    return 0;
}

static int att_write_cb(hci_con_handle_t  con_handle,
                        uint16_t          att_handle,
                        uint16_t          transaction_mode,
                        uint16_t          /*offset*/,
                        uint8_t*          buffer,
                        uint16_t          buffer_size)
{
    if (att_handle != EL_VALUE_HANDLE && att_handle != EL_CCC_HANDLE) return 0;

    if (!ble_server.isRaceController(con_handle)) {
        return ATT_ERROR_INSUFFICIENT_AUTHENTICATION;
    }

    // Commands are short enough for a single Write Request; queued (prepared)
    // writes would otherwise run each fragment as a separate command.
    if (transaction_mode != ATT_TRANSACTION_MODE_NONE) {
        return ATT_ERROR_REQUEST_NOT_SUPPORTED;
    }

    if (att_handle == EL_VALUE_HANDLE) {
        ble_server.handleWrite(buffer, buffer_size);
        return 0;
    }
    if (buffer_size >= 2) {
        s_ccc = little_endian_read_16(buffer, 0);
        printf("[BLE] Notifications %s\n", s_ccc ? "enabled" : "disabled");
    }
    return 0;
}

// ---------------------------------------------------------------------------
// HCI event handler
// ---------------------------------------------------------------------------

static void packet_handler(uint8_t  packet_type,
                            uint16_t /*channel*/,
                            uint8_t* packet,
                            uint16_t /*size*/)
{
    if (packet_type != HCI_EVENT_PACKET) return;

    switch (hci_event_packet_get_type(packet)) {
    case BTSTACK_EVENT_STATE:
        if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) {
            // Advertising parameters: connectable undirected, 100 ms interval
            bd_addr_t null_addr;
            memset(null_addr, 0, 6);
            gap_advertisements_set_params(
                0x00A0, 0x00A0,                     // min/max interval (× 0.625 ms = 100 ms)
                0,                                  // ADV_IND: connectable undirected
                0,                                  // own address: public
                null_addr,
                0x07,                               // all three advertising channels
                0                                   // filter policy: none
            );

            gap_advertisements_set_data(sizeof(s_adv_data),
                                        const_cast<uint8_t*>(s_adv_data));
            gap_scan_response_set_data(sizeof(s_scan_resp),
                                       const_cast<uint8_t*>(s_scan_resp));

            gap_advertisements_enable(1);
            printf("[BLE] Advertising as BLEReporter\n");
        }
        break;

    case HCI_EVENT_LE_META:
        if (hci_event_le_meta_get_subevent_code(packet) ==
                HCI_SUBEVENT_LE_CONNECTION_COMPLETE) {
            s_con_handle = hci_subevent_le_connection_complete_get_connection_handle(packet);
            printf("[BLE] Connected, handle=0x%04x\n", s_con_handle);
        }
        break;

    case HCI_EVENT_DISCONNECTION_COMPLETE:
        printf("[BLE] Disconnected\n");
        s_con_handle = HCI_CON_HANDLE_INVALID;
        s_ccc        = 0;
        gap_advertisements_enable(1);   // re-advertise
        break;

    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// BLEServer public methods
// ---------------------------------------------------------------------------

void BLEServer::init() {
    if (cyw43_arch_init() != 0) {
        printf("[BLE] cyw43_arch_init() failed\n");
        return;
    }

    l2cap_init();

    sm_init();
    // Passkey pairing: the board shows the code on the LED matrix and the
    // race controller types it in (see ble_security.cpp).
    sm_set_io_capabilities(IO_CAPABILITY_DISPLAY_ONLY);
    sm_set_authentication_requirements(SM_AUTHREQ_BONDING |
                                       SM_AUTHREQ_MITM_PROTECTION |
                                       SM_AUTHREQ_SECURE_CONNECTION);

    att_server_init(profile_data, att_read_cb, att_write_cb);

    s_hci_cb.callback = &packet_handler;
    hci_add_event_handler(&s_hci_cb);

    hci_power_control(HCI_POWER_ON);
}

bool BLEServer::isConnected() const {
    return s_con_handle != HCI_CON_HANDLE_INVALID;
}

bool BLEServer::isRaceController(uint16_t con_handle) const {
    hci_con_handle_t handle = con_handle;
    return gap_encryption_key_size(handle) >= 16 &&
           gap_authenticated(handle) &&
           gap_secure_connection(handle) &&
           gap_bonded(handle);
}

void BLEServer::handleWrite(const uint8_t* data, uint16_t len) {
    if (_on_command) _on_command(data, len);
}

void BLEServer::sendNotification(const uint8_t* data, uint16_t len) {
    if (s_con_handle == HCI_CON_HANDLE_INVALID) return;
    if (!isRaceController(s_con_handle)) return;
    if (!(s_ccc & GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION)) return;

    att_server_notify(s_con_handle, EL_VALUE_HANDLE, data, len);
}
