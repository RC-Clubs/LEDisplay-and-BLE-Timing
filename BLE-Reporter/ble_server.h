#ifndef BLE_SERVER_H
#define BLE_SERVER_H

#include <stdint.h>

// ---------------------------------------------------------------------------
// BLEServer
//
// Thin C++ wrapper around BTstack for the EasyLap BLE peripheral.
// Exposes a single custom service/characteristic that sends binary
// notification packets to a connected central:
//
//   Heartbeat  [0x01, ms3..ms0, v_int, v_dec]       7 bytes, every 1 s
//   Transponder[0x02, ms3..ms0, id2, id1, id0]      8 bytes, on detection
//
// Usage:
//   ble_server.init();                  // call before btstack_run_loop_execute
//   btstack_run_loop_execute();         // blocks forever
// ---------------------------------------------------------------------------
// Callback fired when the central writes to the EasyLap characteristic.
typedef void (*BLEDataCallback)(const uint8_t* data, uint16_t len);

class BLEServer {
public:
    BLEServer() = default;

    // Initialise BTstack, register the GATT profile, and start advertising.
    // Must be called from main before btstack_run_loop_execute().
    void init();

    // Register a callback invoked when the central writes to the characteristic.
    void setCommandCallback(BLEDataCallback cb) { _on_command = cb; }

    // Send a binary notification to the connected central.
    // No-op if not connected or notifications are not enabled.
    void sendNotification(const uint8_t* data, uint16_t len);

    // True when a central is currently connected.
    bool isConnected() const;

    // True when con_handle is the bonded race controller: an encrypted
    // (16-byte key), MITM-authenticated LE Secure Connections link to the
    // central stored in the bonding database. Only that link may write.
    bool isRaceController(uint16_t con_handle) const;

    // Called by the ATT write callback — do not use directly.
    void handleWrite(const uint8_t* data, uint16_t len);

private:
    BLEDataCallback _on_command = nullptr;
};

// Single global instance used by the static BTstack C callbacks.
extern BLEServer ble_server;

#endif // BLE_SERVER_H
