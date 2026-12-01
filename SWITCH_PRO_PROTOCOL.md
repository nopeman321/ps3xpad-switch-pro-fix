# Switch Pro — USB Protocol Reference

Source: `BetterJoy/BetterJoyForCemu/Joycon.cs` (current `master`).

## 1. MAC / Status Handshake

| # | Byte | Meaning |
|---|------|---------|
| 1 | `0x80` | Sync byte (always the first byte of every command/ack) |
| 2 | `0x01` | MAC/status — tells the controller to send its MAC address |

Controller replies with MAC (6 bytes) + status. BetterJoy then sends:

| # | Byte | Meaning |
|---|------|---------|
| 1 | `0x80` | Sync |
| 2 | `0x02` | Handshake 1 — acknowledge receipt of MAC |
| 1 | `0x80` | Sync |
| 2 | `0x03` | Baudrate 3 Mbit — set 0x40 in the 3 Mbit register (byte 2) |
| 1 | `0x80` | Sync |
| 2 | `0x02` | Handshake 2 — acknowledge baud change |

## 2. Disable / Enable USB Timeout

After the handshake sequence:

* **Disable timeout / Force HID** → `{ 0x80, 0x04 }` (byte 0x04 tells the controller to enter Force HID mode and disables the internal USB timeout).
* **Enable timeout on disconnect** → `{ 0x80, 0x05 }` sent when the pad is disconnected.

## 3. Output Report 0x01 — Subcommand

Full 16-byte report (byte 0 = report ID):

| Byte(s) | Field | Notes |
|---------|-------|-------|
| 0 | `0x01` | Report ID for subcommand |
| 1 | `global_count & 0x0F` | Wraps 0x00…0x0F after each send (`if (global_count == 0xf) global_count = 0; else ++global_count;`) |
| 2–9 | Rumble bytes | **Neutral**: `00 01 40 40 00 01 40 40` (default_buf in Joycon.cs). The rumble data is shared across subcommands — it stays at neutral until a specific rumble subcommand is sent. |
| 10 | Subcommand code | See table below |
| 11–15+ | Arguments | Optional, depending on subcommand |

### Key Subcommands

| Code (byte 10) | Purpose | Args (bytes 11+) |
|----------------|---------|-------------------|
| `0x10` | SPI read | 2 bytes: command (0x80 or 0x60) + address offset; response returned in next input report |
| `0x03` | Set Input Mode 0x30 (Full) | 0x30 |
| `0x40` | Enable IMU (gyro/accel) | 0x01 |
| `0x48` | Enable Vibration | 0x01 |
| `0x30` | Set Player LEDs | up to 5 bytes for LED pattern |

### Initialization Sequence (third-party controllers)

```
Send { 0x01, cnt, rumble[8], 0x10, cmd, addr }   // SPI read (cmd=0x80 or 0x60)
Send { 0x01, cnt, rumble[8], 0x03, 0x30 }         // Full Mode 60 Hz
Send { 0x01, cnt, rumble[8], 0x40, 0x01 }         // Enable IMU
Send { 0x01, cnt, rumble[8], 0x48, 0x01 }         // Enable Vibration
Send { 0x01, cnt, rumble[8], 0x30, leds[] }       // Set LEDs
```

> **SPI fallback (third-party / 8BitDo):** When `thirdParty == true`, `dump_calibration_data()` skips the SPI read entirely and uses hardcoded calibration values from `App.config` (`acc_sensiti`, `gyr_sensiti`, `stick_cal`, `stick2_cal`, `deadzone`, `deadzone2`). This avoids the fragile SPI timeout that causes initialization to fail on some third-party pads.

## 4. Output Report 0x10 — Rumble Only

| Byte(s) | Field | Notes |
|---------|-------|-------|
| 0 | `0x10` | Report ID for rumble-only |
| 1–16 | Rumble data | Two sets of 8 bytes (left motor, right motor, repeated) |

This is used when the controller only needs a rumble update without changing any mode or parameters.

## 5. Input Reports

### Report 0x30 — Full Mode + IMU (49 bytes BT / 64 bytes USB)

| Byte(s) | Field |
|---------|-------|
| 0 | Report ID = `0x30` |
| 1 | Timer / packet counter (`0x00`–`0xFF`) |
| 2 | Battery level (upper nibble) + connection info (lower nibble) |
| 3–5 | Buttons — 3 packed bitfield bytes (right `[3]`, shared `[4]`, left `[5]`) |
| 6–11 | Sticks — packed 12-bit unsigned (`LX/LY` in `6..8`, `RX/RY` in `9..11`) |
| 12 | Vibrator input report / rumble ack byte |
| 13–48 | IMU data — **3 frames of IMU**, each 12 bytes |

> **USB padding:** Over Bluetooth, `0x30` reports are **49 bytes** (`1 + 1 + 1 + 3 + 6 + 1 + 36`). Over USB, controllers pad the interrupt transfer to 64 bytes (`len >= 49` is validated by `src/main.c`).

**IMU layout per frame (12 bytes):**
- Bytes 0–5: Accelerometer X, Y, Z (`int16_t` little-endian × 3)
- Bytes 6–11: Gyroscope X, Y, Z (`int16_t` little-endian × 3)

The three frames are consecutive, so frame *n* starts at byte `13 + 12*n` (`13`, `25`, `37`) and ends at byte `48`.

### Report 0x21 — Subcommand Reply + Input (49 bytes BT / 64 bytes USB)

| Byte(s) | Field |
|---------|-------|
| 0 | Report ID = `0x21` |
| 1–12 | Standard input report header, buttons (`3..5`), packed 12-bit sticks (`6..11`), vibrator (`12`) |
| 13 | Subcommand ACK byte |
| 14 | Subcommand ID that was acknowledged (`readBuf[14]` in `src/main.c`) |
| 15+ | Subcommand reply payload (e.g., SPI calibration data) |

### Report 0x3F — Simple HID Mode Fallback (12 bytes)

| Byte(s) | Field |
|---------|-------|
| 0 | Report ID = `0x3F` |
| 1–2 | Buttons (16-bit little-endian bitmask) |
| 3 | D-pad hat (`0`–`7`, `> 7` neutral) |
| 4–11 | Sticks — 4 axes (`LX`, `LY`, `RX`, `RY`) as **16-bit little-endian** (`uint16_t` LE) |

Each 16-bit LE axis in `4..11` is right-shifted by 4 (`>> 4`) to a 12-bit value `[0..4095]` and scaled via `swpro_scale_axis_12bit_fast()` with `invert = 0` (Simple HID Y is already down-positive). This is the initial mode the controller enters before Full Mode (`0x30`) is enabled, and serves as a fallback for third-party pads that stay in `0x3F`.

## 5b. Button & Stick Layout

The button data in `0x30` and `0x21` reports occupies **three packed bitfields** (bytes `3`, `4`, and `5`).

### Byte 3 — right cluster

| Bit | Button | PS3 mapping (physical) |
|-----|--------|------------------------|
| 0 | Y (left) | Square |
| 1 | X (top) | Triangle |
| 2 | B (bottom) | Cross |
| 3 | A (right) | Circle |
| 4 | SR (right) | — |
| 5 | SL (right) | — |
| 6 | R | R1 |
| 7 | ZR | R2 |

### Byte 4 — shared cluster

| Bit | Button | PS3 mapping |
|-----|--------|-------------|
| 0 | Minus | Select |
| 1 | Plus | Start |
| 2 | Right stick click | R3 |
| 3 | Left stick click | L3 |
| 4 | Home | PS (`CELL_PAD_CTRL_LDD_PS`) |
| 5 | Capture | Overlay / Spoof toggle |

### Byte 5 — left cluster

| Bit | Button | PS3 mapping |
|-----|--------|-------------|
| 0 | Down | Down |
| 1 | Up | Up |
| 2 | Right | Right |
| 3 | Left | Left |
| 4 | SR (left) | — |
| 5 | SL (left) | — |
| 6 | L | L1 |
| 7 | ZL | L2 |

**Face-button mapping:** By default (`switch_layout == 0`), `src/main.c` maps face buttons by **physical position** (`Y->Square`, `X->Triangle`, `B->Cross`, `A->Circle`). When `switch_layout` is enabled in the XMB UI, it switches to Nintendo label mapping (`A->Cross`, `B->Circle`, `X->Square`, `Y->Triangle`).

### Sticks (bytes 6–11 in `0x30`/`0x21`)

Each stick is packed into 3 bytes as two 12-bit unsigned values (`0`–`4095`, center `2048`):

```c
lx_12 = (uint16_t)buf[6] | ((uint16_t)(buf[7] & 0x0F) << 8);
ly_12 = (uint16_t)(buf[7] >> 4) | ((uint16_t)buf[8] << 4);
rx_12 = (uint16_t)buf[9] | ((uint16_t)(buf[10] & 0x0F) << 8);
ry_12 = (uint16_t)(buf[10] >> 4) | ((uint16_t)buf[11] << 4);
```

`swpro_scale_axis_12bit_fast()` converts each 12-bit sample to PS3 8-bit `[0x00..0xFF]` (center `0x80`) using Q16 fixed-point calibration (`center = 2048`, `deadzone = 140`, `inv_pos_q16 = 6606`, `inv_neg_q16 = 6658`). In `0x30`/`0x21` reports, `ly_12` and `ry_12` are inverted (`invert = 1`) to match PS3's up-negative Y convention.

## 6. SPI Calibration — Key Addresses

| Address | Field | Size |
|---------|-------|------|
| `0x80 + offset` | User stick calibration (per-stick) | 9 bytes |
| `0x60 + offset` | Factory stick calibration | 9 bytes |
| `0x603D` / `0x6046` | Stick calibration (older notation) | — |
| `0x604E` / `0x6057` | IMU calibration | — |

Offset values depend on left/right and Joycon vs Pro Controller:

| Controller | Side | User SPI offset | Factory SPI offset |
|------------|------|-----------------|--------------------|
| Joycon | Left  | `0x12` | `0x3D` |
| Joycon | Right | `0x1D` | `0x46` |
| Pro (left stick) | Left  | `0x1D` | `0x3D` |
| Pro (right stick) | Right | `0x12` | `0x46` |

Third-party controllers skip the SPI reads and use the `App.config` defaults directly.

## 7. USB Pipe Addresses

| Direction | Endpoint Address | Description |
|-----------|-----------------|-------------|
| IN (pad → host) | `0x81` | Interrupt pipe for input reports |
| OUT (host → pad) | `0x01` or `0x02` | Interrupt pipe for output reports |

Both pipes must be opened for full Switch Pro functionality. The OUT pipe is required to send subcommands and rumble updates; the IN pipe receives the 49-byte (BT) / 64-byte (USB) Full Mode input reports.

## 8. Rumble Byte Reference

### Neutral (default)
```
00 01 40 40  00 01 40 40
```
Low byte = `0x00`, high byte = `0x01` for both motors (no vibration).

### Full rumble
```
FF 00 FF 00  FF 00 FF 00
```
Maximum rumble on both motors.

### Byte order in the 8-byte rumble field:
| Byte | Motor | Meaning |
|------|-------|---------|
| 0 | Left low | Low-frequency motor, left |
| 1 | Left high | High-frequency motor, left |
| 2 | Right low | Low-frequency motor, right |
| 3 | Right high | High-frequency motor, right |
| 4 | Left low (repeat) | — |
| 5 | Left high (repeat) | — |
| 6 | Right low (repeat) | — |
| 7 | Right high (repeat) | — |
