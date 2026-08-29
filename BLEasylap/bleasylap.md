### BLEasylap System Overview

The BLEasylap system is a timing system that communicates over Bluetooth Low Energy (BLE) to a race management hardware. It provides real-time lap timing and race status updates.

### Communication Details

- **Device Name Prefix:** `BLEasylap`
- **Service UUID:** `ace1c514-1b38-4468-bf83-81b4c617616d` (Human Interface Device)
- **Characteristic UUID:** `f1d67891-e38c-41cf-8b37-1de0e527d3dd` (Report)

### Incoming Data (Notifications)

The system receives real-time updates from the hardware via BLE notifications on the characteristic.

#### 1. Time & Battery Packet (0x01)
- **Type:** `0x01`
- **Length:** 7 bytes
- **Format:** `[0x01, T1, T2, T3, T4, V1, V2]`
- **Data:**
    - `T1-T4`: Current milliseconds (4 bytes, Big-Endian / MSB first)
    - `V1`: Battery voltage integer part
    - `V2`: Battery voltage decimal part

#### 2. Transponder Packet (0x02)
- **Type:** `0x02`
- **Length:** 8 bytes
- **Format:** `[0x02, T1, T2, T3, T4, ID1, ID2, ID3]`
- **Data:**
    - `T1-T4`: Detection timestamp in milliseconds (4 bytes, MSB first)
    - `ID1-ID3`: Transponder ID (3 bytes, MSB first)

