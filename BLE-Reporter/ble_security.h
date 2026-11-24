#ifndef BLE_SECURITY_H
#define BLE_SECURITY_H

#include <stdint.h>

// ---------------------------------------------------------------------------
// Pairing policy for the race display.
//
// - A race controller can pair only during the first two minutes after
//   power-on. The board shows the 6-digit passkey and the controller types
//   it in (LE Secure Connections, MITM protected, bonded).
// - The first authenticated bond closes the window and replaces any earlier
//   bond, so exactly one controller is trusted until the next pairing.
// - A link that is not the bonded controller is dropped after a short
//   timeout, so an idle central cannot hold the only connection slot.
//
// Call after ble_server.init() and before btstack_run_loop_execute().
// ---------------------------------------------------------------------------
typedef void (*BLEPasskeyCallback)(uint32_t passkey);
typedef void (*BLEPairingEndedCallback)(void);

void ble_security_init(BLEPasskeyCallback show_passkey,
                       BLEPairingEndedCallback pairing_ended);

#endif // BLE_SECURITY_H
