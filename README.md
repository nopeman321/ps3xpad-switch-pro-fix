**English** | [Español](README.es.md) | [Português (Brasil)](README.pt-BR.md)

# ps3xpad — Nintendo Switch Pro Controller support for PS3

[![CI](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml/badge.svg)](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml)
[![Donate](https://img.shields.io/badge/Donate-PayPal-00457C?logo=paypal&logoColor=white)](https://paypal.me/nopeman321)

`xpad.sprx` is a VSH plugin for PS3 (CFW / HFW with PS3HEN / webMAN MOD) that registers USB
gamepads with the system through the `cellUsbd` LDD interface, so games and the XMB see
them as first-party pads.

This fork adds a complete, non-blocking driver for the **Nintendo Switch Pro Controller
(USB VID:PID `057E:2009`)** — including third-party pads that speak the same protocol,
such as the 8BitDo Ultimate C in Switch mode — and remaps its face buttons to the
**PlayStation layout**.

---

## Why this fork exists

The stock `xpad` driver only handled Xbox 360 / XInput pads. The initial Switch Pro
support in this tree had three defects that made the pad unusable:

1. **Blocking init.** The init sequence ran inside the 10 ms poll thread with
   `sys_timer_usleep()`, stalling the USB input pump and deadlocking the endpoint.
   The pad never finished its handshake and stopped sending reports.
2. **Premature subcommands.** `register_ldd_controller()` and the LED refresh path
   pushed subcommands (`0x01`) onto the OUT pipe *before* the `0x80` handshake and the
   mode switch had completed. Those writes failed with `-1` and left `out_busy` stuck
   at `1`, which blocked every later OUT transfer.
3. **Missing cleanup on unload.** `swpro_detach_all()` was never called from
   `xpadd_thread()` or the `init_usb()` rollback. After an unload the kernel kept
   interrupt transfers pointing at freed memory, which crashed the console when an ISO
   was mounted or when the plugin was reloaded.

All three are fixed here.

---

## Features

| Feature | Status |
|---|---|
| USB HID enumeration (`057E:2009`, 8BitDo Switch mode) | ✅ |
| Wireless Bluetooth 5.3 Dongle (`0BDA:A729` Realtek, `0A12:0001`, `0A5C:21E8`) | ✅ |
| Realtek RTL8761BU on-dongle firmware loader (`0xFC20`) | ✅ |
| Asynchronous init state machine (`0x80` → `0x03` → IMU → vibration → LED) | ✅ |
| Bluetooth L2CAP stack (Signaling, HID Control & Interrupt) | ✅ |
| Full report `0x30` / subcommand reply `0x21` decoding | ✅ |
| Simple HID report `0x3F` fallback | ✅ |
| 12-bit little-endian analog sticks → 8-bit PS3 axes | ✅ |
| PlayStation face-button layout | ✅ |
| Rumble (`0x10`) with `0x80110001` backoff & player LED (`0x30`) | ✅ |
| Manual DS3 spoofing toggle via Capture hold (`0x0041`/`0x0048` `libio.sprx` lookup) | ✅ |
| Bluetooth keepalive and auto-reconnect with persistent MAC storage | ✅ |
| Clean detach, no leaked pipes on unload | ✅ |

---

## Installation

### PS3HEN + webMAN MOD (Mandatory Deferred Load)

On **PS3HEN + webMAN MOD**, loading `xpad.sprx` directly from `boot_plugins.txt` can race with HEN / VSH initialization. You **must** keep only `webftp_server.sprx` in `/dev_hdd0/boot_plugins.txt`:

```
/dev_hdd0/plugins/webftp_server.sprx
```

And load `xpad.sprx` deferred from `/dev_hdd0/autoexec.bat`:

```
wait xmb
wait 5
/vshplugin.ps3mapi?prx=/dev_hdd0/plugins/xpad.sprx&load_slot=3
```

### Evilnat 4.93 CFW (Single Load Entry — Avoid Double Load)

On **Evilnat 4.93 CFW**, load `xpad.sprx` from **only one** location — either `/dev_hdd0/boot_plugins.txt` **or** `/dev_hdd0/autoexec.bat`, **never both**. Double-loading causes Cobra/webMAN MOD to unload or replace the slot mid-boot (~2.6 s, logged as `unload requested during phase: boot settle`).

v2.2 starts quickly (**3 s** boot settle + USBD retry), stays completely silent on the XMB when no controller is connected (preventing trophy error `80022D03`, PS1/PS2 Memory Card creator softlocks, and Cobra NTFS freezes), and caps built-in registrations at **16** `cellUsbd` LDD slots so other plugins retain headroom.

### Wired Mode (USB)
1. Copy `src/xpad.sprx` to `/dev_hdd0/plugins/xpad.sprx` on your PS3.
2. Configure `/dev_hdd0/boot_plugins.txt` and `/dev_hdd0/autoexec.bat` as shown above (PS3HEN: deferred `autoexec.bat` only; CFW: **one** of the two, never both).
3. Reboot the console (or hot-reload via webMAN / PS3MAPI).

### Wireless Mode (Realtek RTL8761BU Bluetooth 5.3 Dongle)
1. Copy `xpad.sprx` and `rtl8761bu_fw.bin` to `/dev_hdd0/plugins/` on your PS3.
2. Plug the Realtek RTL8761BU USB Bluetooth dongle into any PS3 USB port.
3. Turn on your 8BitDo Ultimate C / Switch Pro controller (or hold pairing button for initial pair).
4. `xpad.sprx` will upload firmware to the dongle in ~1.3s, auto-discover the controller, and connect wirelessly.
5. The learned controller MAC address is persistently saved to `/dev_hdd0/plugins/xpad_bt_mac.bin` for instant reconnect on future boots.

> **Do not** load `xpad_game.sprx` from `boot_plugins.txt` or `autoexec.bat`. It is a game-process
> plugin for rumble forwarding and must be injected per-game (webMAN → *Game Plugins*),
> not loaded globally in VSH. Having it in `boot_plugins.txt` causes crashes when mounting ISO images.

### XMB Overlay (v1.4) & Unified PS3MAPI Spoofing (v2.2)

- **XMB Overlay (v1.4+):** Renders an in-XMB status overlay (connected controller state, mode, rumble, gyro, and `AUTO DS3 SPOOF` toggle) using VSH drawing primitives without interfering with game rendering. Press **Capture** in the XMB to toggle it.
- **Unified PS3MAPI `SET_PROC_MEM` DS3 Spoofing (`[MANUAL]` by default):** Automatic spoofing is **OFF by default** (zero syscall 8 calls during boot/mount and `inject_thread` is only spawned on demand). You can enable it via the overlay's `AUTO DS3 SPOOF` option or by creating `/dev_hdd0/plugins/xpad_auto_spoof.txt`.
- **Manual in-game toggle triggers:** Once a game has loaded, either **hold Capture for ~1 second** (Switch Pro) **or** press **`Start + Select + R3`** (XInput wired/wireless) / **`Plus + Minus + R3`** (Switch Pro `0x30`/`0x21`/`0x3F`) to **toggle DS3 spoofing ON/OFF**. Original OPDs are saved and restored fail-closed, and the EBOOT `.text` cave address is cached per PID so re-enabling after disabling works cleanly (e.g., *Blur*).
- **Lookup pipeline (`v2.2`):** Fast-path PS3MAPI `0x0041` + `0x0048` (`libio.sprx` segment lookup), falling back automatically to EBOOT `PT_LOAD` executable segments, full PRX space (`0x30000000..0x40000000`), low range (`0x00010000..0x10000000`), and a relaxed 6-word OPD-verified scan.
- **Custom Controllers & `xpad_devices.txt` overrides:** Listing a built-in VID/PID with a **different `XTYPE`** in `/dev_hdd0/plugins/xpad_devices.txt` overrides the built-in driver (e.g., `0x2dc8, 0x310b, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO`). `2DC8:3109` was removed from the built-in table to save LDD slots and avoid dead non-XInput attach; add it explicitly in `xpad_devices.txt` if needed.
- **`xpad_game.sprx` status (experimental on PS3HEN):** `xpad_auto_inject.txt` is **OFF by default**. `xpad_game.sprx` is only needed for forwarding `cellPadSetActDirect()` rumble to LDD pads and is **experimental on PS3HEN** — injecting it into titles such as *Blur* may crash or black-screen with both `make_fself` and `SIGN_GAME_SCETOOL=1` builds. On PS3HEN, prefer `xpad.sprx` without `xpad_game.sprx` if a game freezes.

### Button layout

The Pro Controller's physical layout is rotated relative to PlayStation's, so the
driver maps by **position**, not by Nintendo's letter:

| Physical position | Nintendo label | PS3 button |
|---|---|---|
| Left    | Y | **Square** |
| Top     | X | **Triangle** |
| Bottom  | B | **Cross** |
| Right   | A | **Circle** |
| —       | Home | **PS** |

This matches what a player expects when holding the pad: the bottom face button is
Cross, the right one is Circle.

---

## Protocol notes

### USB handshake (`0x80` commands)

Sent on the interrupt OUT endpoint, in this order, each gated on the previous one
returning `CELL_OK`:

| Command | Meaning |
|---|---|
| `0x80 0x01` | Request MAC / status |
| `0x80 0x02` | Handshake 1 |
| `0x80 0x03` | Switch to 3 Mbit/s baudrate |
| `0x80 0x02` | Handshake 2 (required after the baud change) |
| `0x80 0x04` | Force HID — disables the internal USB timeout so the pad does not revert to Bluetooth |

`0x80 0x04` is mandatory: without it the Pro Controller times out and drops the USB
session after a few seconds.

### Subcommands (report `0x01`)

Full 16-byte output report:

```
[0]      0x01            report ID
[1]      counter & 0x0F  wraps 0x00..0x0F, echoed by the pad
[2..9]   rumble[8]       neutral = 00 01 40 40 00 01 40 40
[10]     subcommand
[11..]   arguments
```

Subcommands used during init: `0x03` (input mode `0x30` full), `0x40` (enable IMU),
`0x48` (enable vibration), `0x30` (player LEDs).

See [SWITCH_PRO_PROTOCOL.md](SWITCH_PRO_PROTOCOL.md) for the full reference.

### Input reports

**`0x30` / `0x21` — full report** (49 bytes on the wire):

| Byte(s) | Field |
|---|---|
| 3 | Right cluster: `Y=0x01 X=0x02 B=0x04 A=0x08 R=0x40 ZR=0x80` |
| 4 | Shared: `MINUS=0x01 PLUS=0x02 RSTICK=0x04 LSTICK=0x08 HOME=0x10 CAPTURE=0x20` |
| 5 | Left cluster: `DOWN=0x01 UP=0x02 RIGHT=0x04 LEFT=0x08 L=0x40 ZL=0x80` |
| 6..8 | Left stick, 12-bit LE |
| 9..11 | Right stick, 12-bit LE |

```c
lx =  buf[6]        | ((buf[7] & 0x0F) << 8);
ly = (buf[7] >> 4)  |  (buf[8]        << 4);
rx =  buf[9]        | ((buf[10] & 0x0F) << 8);
ry = (buf[10] >> 4) |  (buf[11]       << 4);
```

12-bit raw values are scaled to the PS3's 8-bit range with a ±140 deadzone around
the 2048 centre and ±1400 usable travel, and the Y axis is inverted:

```c
static uint8_t swpro_scale_axis_12bit(uint16_t raw, int invert) {
  int32_t d = (int32_t)raw - 2048;
  int32_t v;
  if (d > -140 && d < 140) return 0x80;          // deadzone
  v = 128 + ((d * 127) / 1400);
  if (v < 0)   v = 0;
  if (v > 255) v = 255;
  return invert ? (uint8_t)(255 - v) : (uint8_t)v;
}
```

**`0x3F` — simple HID** (12 bytes): buttons in bytes 1–2, HAT switch in byte 3,
four 16-bit LE axes in bytes 4–11. Decoded as a fallback for pads that never leave
simple-HID mode.

> **Endianness note.** All multi-byte fields are unpacked byte-by-byte with explicit
> shifts. Never cast the USB buffer to a packed struct on the PPU — it is
> big-endian, and a direct struct read silently returns byte-swapped values.

---

## Building

Requires the Sony Cell SDK (PPU toolchain) and `scetool`. The SDK is proprietary and
cannot run on a hosted CI runner, so the PRX build stays a local step. The host-side
protocol tests *do* run in CI (see `.github/workflows/ci.yml`).

```sh
CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh
```

Run the protocol tests (plain C99/C11, no PS3 hardware needed):

```sh
make -C tests test
```

`tools/build_windows.sh` compiles both plugins, then runs `scetool` from its own
directory (scetool resolves its `data/` key directory relative to the *current working
directory*, so invoking it from `src/` produces an unsigned SELF).

Verify the result:

```sh
scetool -i src/xpad.sprx
scetool -i game/xpad_game.sprx
```

For `src/xpad.sprx`, you want `Category [SELF]`, `Encrypted [YES]` on all segments, and
`Signature status: OK`.

For `game/xpad_game.sprx`, `tools/build_windows.sh` defaults to `make_fself`
(`Key Revision [DEBUG]`). To produce a `scetool -5 APP` (`Encrypted [YES]`) copy instead:

```sh
SIGN_GAME_SCETOOL=1 CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh
```

> **Authoritative binaries:** Always deploy `src/xpad.sprx` and `game/xpad_game.sprx`.
> Legacy root-level `xpad.sprx` and `xpad_game.sprx` remain in the repo untouched pending
> explicit confirmation to remove them.

### Layout

| Path | Purpose |
|---|---|
| `src/main.c` | VSH driver: LDD registration, USB pumps, report decoding, DS3 spoof |
| `src/bt_dongle.c` | Bluetooth 5.3 dongle HCI/ACL/L2CAP & RTL8761BU firmware loader |
| `src/xmb_ui.c` | In-XMB overlay UI |
| `src/libc.c` | Minimal libc shims (`memcpy`, `strlen`, …) for the PRX environment |
| `src/ControlStruct.h`, `src/xpad_rumble.h` | Controller tables and rumble encoding |
| `game/xpad_game.c` | Game-process plugin: forwards rumble via an lv2 event queue |
| `tools/build_windows.sh` | Build + sign script |

---

## Debugging

The driver writes a timestamped log to `/dev_hdd0/plugins/xpad.log`
(rotated to `xpad.log.1` and `xpad.log.2` on each boot). Useful markers:

```
Switch USB 0x80 cmd sent, result (code 0x00010000)
FIRST INPUT REPORT (16 bytes) for 057E:2009
81 01 00 03 28 E1 F7 D8 17 E4 00 00 00 00 00 00
Switch init: SET_MODE (0x30) sent
Switch init: ENABLE_IMU sent
Switch init: ENABLE_VIB sent
Switch init: DONE, player LED set to (code 0x00000001)
mem-spoof: found module /dev_flash/sys/external/libio.sprx
XPAD: DS3 Spoof Active!
```

A healthy init reaches `DONE` within ~1.5 s of attach. If it stops at
`SET_MODE`, the OUT pipe is still busy from an earlier write.

---

## Support the project

If this project is useful to you, you can support its development here: https://paypal.me/nopeman321

---

## Credits

Built on [OsirisX/ps3xpad](https://github.com/OsirisX/ps3xpad). Protocol details
cross-checked against
[dekuNukem/Nintendo_Switch_Reverse_Engineering](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering)
and BetterJoy.

## License

GPLv3 — see the original project for the full text.
