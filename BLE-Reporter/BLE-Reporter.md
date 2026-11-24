### BLE Reporter System Overview

The BLE Reporter system is a timing system that communicates over Bluetooth Low Energy (BLE) to a race management hardware. It provides real-time lap timing and race status updates.

### Communication Details

- **Device Name Prefix:** `BLE Reporter`
- **Service UUID:** `ace1c514-1b38-4468-bf83-81b4c617616f` (Human Interface Device)
- **Characteristic UUID:** `f1d67891-e38c-41cf-8b37-1de0e527d3de` (Report)

### Pairing

Writes are accepted only from the bonded race controller over an encrypted,
authenticated LE Secure Connections link. Other centrals get an
"Insufficient Authentication" error and are disconnected after a few seconds.

- A controller can pair only during the first two minutes after the board is
  powered on. Pairing attempts after that are refused.
- When pairing starts, the board shows `PAIR` and a 6-digit passkey. Enter it
  on the controller (the controller's OS needs keyboard input, e.g.
  KeyboardOnly or KeyboardDisplay).
- A successful pairing replaces any earlier bond, so only the most recently
  paired controller can drive the board. To pair a different controller,
  power-cycle the board and pair within the window.


### Outgoing Data (Commands)

Commands are sent to the hardware using `writeValue`.

#### 1. Race Status Commands (0x03)
- **Type:** `0x03`
- **Format:** `[0x03, CommandByte, ...OptionalArgs]`
- **Commands:**
    - `0x03`: Stop (Race Finished/Aborted)
    - `0x04`: Get Ready
    - `0x05`: Go (Race Started)
    - `0x06`: Line Up
    - `0x07`: Ready
    - `0x08`: Set
    - `0x09`: Countdown (followed by 2 bytes for remaining seconds, MSB first)
    - `0x0A`: Last Lap
    - `0x0B`: Complete (Race Finished)

#### 2. Lap Time Broadcast (0x04)
- **Type:** `0x04`
- **Format:** `[0x04, MS1, MS2, MS3, MS4]`
- **Data:** Lap time in milliseconds (4 bytes, MSB first)
- **Usage:** Sent in Practice Mode after each recorded lap.

#### 3. Transponder Broadcast (0x05)
- **Type:** `0x05`
- **Format:** `[0x05, ID1, ID2, ID3]`
- **Data:** Transponder ID (3 bytes, MSB first)
- **Usage:** Sent when a transponder is detected but no race/practice is currently active.
