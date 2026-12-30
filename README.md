**English** | [Español](README.es.md) | [Português (Brasil)](README.pt-BR.md)

# ps3xpad — Nintendo Switch Pro Controller & Bluetooth Support for PS3

[![CI](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml/badge.svg)](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml)
[![Donate](https://img.shields.io/badge/Donate-PayPal-00457C?logo=paypal&logoColor=white)](https://paypal.me/nopeman321)

`xpad.sprx` is a VSH plugin for PS3 (CFW Evilnat / Cobra and HFW with PS3HEN + webMAN MOD) that registers third-party USB and Bluetooth controllers through the PS3 `cellUsbd` LDD interface, so the XMB and games see them as standard PS3 pads.

This fork adds a full non-blocking driver for the **Nintendo Switch Pro Controller (`057E:2009`)** and compatible third-party pads (8BitDo Ultimate C, Pro 2/3, Mobapad, Voyee, etc.), **wireless Bluetooth 5.3 dongle support** (Realtek RTL8761BU firmware loader + L2CAP HID stack), an **in-XMB configuration overlay**, **SIXAXIS / gyro aiming**, and **manual in-game DS3 spoofing** — while keeping Xbox 360 / XInput wired, 2.4 GHz dongle, and Microsoft Wireless Receiver support working cleanly.

---

## Table of Contents

- [What's New in v2.2](#whats-new-in-v22)
- [Why This Fork Exists](#why-this-fork-exists)
- [Features & Supported Hardware](#features--supported-hardware)
- [Files Overview](#files-overview)
- [Installation](#installation)
  - [PS3HEN + webMAN MOD (Deferred Load Only)](#ps3hen--webman-mod-deferred-load-only)
  - [Evilnat 4.93 / Cobra CFW (Single Load Entry)](#evilnat-493--cobra-cfw-single-load-entry)
  - [Wired USB Mode](#wired-usb-mode)
  - [Wireless Bluetooth 5.3 Dongle Mode](#wireless-bluetooth-53-dongle-mode)
  - [Important Note on `xpad_game.sprx`](#important-note-on-xpad_gamesprx)
- [In-XMB Overlay](#in-xmb-overlay)
- [Manual DS3 Spoofing](#manual-ds3-spoofing)
- [Custom Controllers & `xpad_devices.txt` Overrides](#custom-controllers--xpad_devicestxt-overrides)
- [Button Mapping & Gyro / SIXAXIS](#button-mapping--gyro--sixaxis)
- [Troubleshooting & FAQ](#troubleshooting--faq)
- [Protocol Notes](#protocol-notes)
- [Building from Source & Tests](#building-from-source--tests)
- [Support the Project](#support-the-project)
- [Credits & License](#credits--license)

---

## What's New in v2.2

v2.2 is focused on **stability on Evilnat 4.93 CFW and PS3HEN**, fixing freezes, memory pressure in VSH, LDD table exhaustion, and Bluetooth/rumble hiccups reported in issues `#4`, `#5`, `#6`, `#7`, and `#8`:

- **Much lighter VSH memory footprint:** RW `.data + .bss` cut by **~57%** (from ~22 KB down to ~9.5 KB), PPU thread stacks slimmed from 96 KB total down to **12 KB active** while idle, and spoof scan scratch buffers are only allocated during a manual spoof toggle and freed right after.
- **Completely silent when idle on XMB:** When no controller is attached and the overlay is closed, the plugin does zero `is_in_xmb()` calls, zero pad status / rumble queue checks, zero syscall 8 calls, and sleeps 50 ms per tick. Fixes PS1/PS2 internal Memory Card creator softlocks (`#8`) and background interference while mounting NTFS ISOs (`#5`).
- **Manual-only, one-shot DS3 spoofing:** Automatic DS3 spoofing was removed completely so there are never background syscall 8 calls during game boot, ISO mounting, or trophy init. Triggering DS3 spoof in-game spawns a one-shot helper thread that exits immediately when done.
- **Faster & smarter DS3 spoof lookup + cave reuse:** Uses the fast PS3MAPI `0x0041` + `0x0048` (`libio.sprx`) path first, then falls back to EBOOT `PT_LOAD`, full PRX space, low memory, and a relaxed OPD-verified scan. Also caches the EBOOT `.text` cave per PID so toggling DS3 spoof **OFF → ON** again works cleanly (fixes *Blur*).
- **New manual combos:** Works with **Capture (hold ~1 s)** on Switch Pro, **`Plus + Minus + R3`** on Switch Pro (`0x30`/`0x21`/`0x3F`), and **`Start + Select + R3`** on XInput wired/wireless pads.
- **16-slot built-in LDD budget & `xpad_devices.txt` overrides:** Built-in LDD registrations are capped at 16 (leaving headroom for other plugins and stopping `0x801100FF` table-full warnings). Listing a built-in VID:PID with a different `XTYPE` in `xpad_devices.txt` now cleanly overrides the built-in driver (handy for 8BitDo Pro 3 `2DC8:310B` in Switch mode). `2DC8:3109` was removed from the built-in table to stop dead attaches.
- **Fast 3 s boot & unload diagnostics:** Initial boot settle wait cut from 10 s to **3 s**, thread creation errors are checked cleanly, and `xpad.log` now prints which phase the plugin was in if CFW/webMAN unloads it early (`#7`).
- **Stutter-free rumble & hardened Bluetooth stack:** Deferred USB/BT output runs outside `xpad_mutex` and outside `cellUsbd` callbacks, muted rumble no longer sends useless neutral USB packets, `0x80110001` error logs are capped, and Bluetooth keepalives only fire when the ACL TX queue is actually idle.

---

## Why This Fork Exists

The original `ps3xpad` only handled Xbox 360 / XInput controllers. Early Switch Pro attempts had three big bugs that made the pad unusable in practice:

1. **Blocking init:** The USB handshake ran inside the 10 ms poll thread with `sys_timer_usleep()`, stalling input reads and deadlocking the endpoint before the controller finished initializing.
2. **Premature subcommands:** `register_ldd_controller()` and LED updates pushed `0x01` subcommands onto the OUT pipe *before* the `0x80` handshake and mode switch finished. Those writes failed with `-1` and left `out_busy` stuck at `1`, blocking every future output report.
3. **Missing cleanup on unload:** `swpro_detach_all()` was never called on unload or `init_usb()` rollback, leaving kernel interrupt transfers pointing at freed memory and crashing the console when mounting ISOs or reloading the plugin.

All three were rewritten from the ground up here.

---

## Features & Supported Hardware

| Feature | Status |
|---|---|
| Nintendo Switch Pro USB (`057E:2009`) & compatible third-party Switch pads | ✅ |
| Bluetooth 5.3 USB dongles (`0BDA:A729` Realtek, `0A12:0001` CSR, `0A5C:21E8` Broadcom) | ✅ |
| Realtek RTL8761BU firmware loader (`0xFC20`, `/dev_hdd0/plugins/rtl8761bu_fw.bin`) | ✅ |
| Non-blocking Switch init state machine (`0x80` → `0x03` → IMU → rumble → LED) | ✅ |
| Bluetooth L2CAP stack (Signaling, HID Control & Interrupt) + persistent MAC reconnect | ✅ |
| Switch full report `0x30` / subcommand reply `0x21` + simple HID `0x3F` fallback | ✅ |
| 12-bit little-endian sticks → 8-bit PS3 axes with deadzone | ✅ |
| Native SIXAXIS motion + optional Gyro-to-Right-Stick aiming | ✅ |
| PlayStation positional face layout (default) or Nintendo A/B layout | ✅ |
| Swap `L1/R1 <-> L2/R2` option | ✅ |
| XInput wired pads, 2.4 GHz XInput dongles (8BitDo, GameSir, Logitech), Xbox 360 Wireless Receiver | ✅ |
| In-XMB settings overlay (`Capture` button) | ✅ |
| Manual-only one-shot DS3 spoofing (`Capture` 1 s hold, `Start+Select+R3`, `Plus+Minus+R3`) | ✅ |
| Per-PID EBOOT cave cache + fail-closed OPD restore | ✅ |
| Custom VID/PID & `XTYPE` overrides via `xpad_devices.txt` | ✅ |
| Clean detach and safe unload with zero leaked USB pipes | ✅ |

### Built-in LDD Registration Priority (16-Slot Budget)

PS3's `cellUsbd` only holds around ~22 extra LDD entries across the entire system. To leave room for other plugins (and avoid `0x801100FF` table-full warnings), v2.2 caps built-in registrations at **16 slots** in this order:

1. **Bluetooth dongles (3):** `0BDA:A729` (Realtek RTL8761BU), `0A12:0001` (CSR8510), `0A5C:21E8` (Broadcom BCM20702)
2. **Switch Pro USB (1):** `057E:2009` (Nintendo Switch Pro Controller)
3. **Your custom entries in `/dev_hdd0/plugins/xpad_devices.txt`** (up to 24 extra entries; also overrides built-in drivers when you set a different `XTYPE`)
4. **Microsoft Xbox 360 Wireless Receivers (2):** `045E:0291`, `045E:0719`
5. **Top wired / 2.4 GHz XInput pads (remaining built-in slots):** Microsoft Xbox 360 wired (`045E:028E`), Logitech F310/F510/F710/Chillstream, 8BitDo Ultimate 2C/2/Pro 2/SN30 Pro (`2DC8:301C`, `3106`, `310A`, `310B`, `6001`), GameSir T4 Kaleid / Nova 2 Lite, etc.

If your older wired XInput pad falls outside the top 16 built-in slots, just add its VID/PID line to `xpad_devices.txt` and it will register ahead of the built-in XInput list.

---

## Files Overview

All plugin files live in `/dev_hdd0/plugins/` on your PS3:

| File | Required? | Purpose |
|---|---|---|
| `xpad.sprx` | **Yes** | Main VSH driver plugin (always take `src/xpad.sprx` or the release asset). |
| `rtl8761bu_fw.bin` | Only for Realtek BT 5.3 dongle | Firmware uploaded automatically to `0BDA:A729` dongles on attach (~1.3 s). |
| `xpad_devices.txt` | Optional | Add extra VID/PIDs or override the `XTYPE` of a built-in device. |
| `xpad_bt_mac.bin` | Auto-created | Stores your paired Bluetooth controller's MAC for instant reconnect. Delete it to force a fresh pair. |
| `xpad_game.sprx` | Optional (**experimental on PS3HEN**) | Game-process plugin that forwards `cellPadSetActDirect()` rumble to LDD pads. **Never** load it in `boot_plugins.txt` or `autoexec.bat`. |
| `xpad_auto_inject.txt` | Optional (OFF by default) | Empty opt-in file that tells `xpad.sprx` to auto-inject `xpad_game.sprx` into games. Leave deleted unless you specifically want to test it on CFW. |
| `xpad.log` / `.1` / `.2` | Auto-created | Timestamped debug log, rotated on every plugin start so the last 2 boots are preserved if a crash happens. |

---

## Installation

### PS3HEN + webMAN MOD (Deferred Load Only)

On **PS3HEN + webMAN MOD**, do **not** put `xpad.sprx` in `boot_plugins.txt` — loading it too early can race with HEN / VSH startup.

1. Copy `xpad.sprx` (and `rtl8761bu_fw.bin` if using a Realtek BT dongle, plus `xpad_devices.txt` if needed) into `/dev_hdd0/plugins/`.
2. Keep **only** `webftp_server.sprx` in `/dev_hdd0/boot_plugins.txt`:

```text
/dev_hdd0/plugins/webftp_server.sprx
```

3. Load `xpad.sprx` deferred from `/dev_hdd0/autoexec.bat`:

```text
wait xmb
wait 5
/vshplugin.ps3mapi?prx=/dev_hdd0/plugins/xpad.sprx&load_slot=3
```

4. Reboot the PS3 and enable HEN. After ~5 s on XMB + 3 s USB settle, `xpad.sprx` will be active.

### Evilnat 4.93 / Cobra CFW (Single Load Entry)

On **Evilnat 4.93 / Cobra CFW**, load `xpad.sprx` from **one place only** — either `/dev_hdd0/boot_plugins.txt` **or** `/dev_hdd0/autoexec.bat`, **never both**.

If both files load `xpad.sprx`, Cobra and webMAN MOD fight over the plugin slot and unload `xpad.sprx` ~2.6 seconds after boot (you'll see `unload requested during phase: boot settle` in `xpad.log`).

- **Option A (`/dev_hdd0/boot_plugins.txt`):**
  ```text
  /dev_hdd0/plugins/webftp_server.sprx
  /dev_hdd0/plugins/xpad.sprx
  ```
  *(Make sure `/dev_hdd0/autoexec.bat` does NOT also load `xpad.sprx`.)*

- **Option B (`/dev_hdd0/autoexec.bat` via webMAN MOD):**
  Remove `xpad.sprx` from `boot_plugins.txt` and use the same `autoexec.bat` block shown in the PS3HEN section above.

### Wired USB Mode

1. Install `xpad.sprx` using the PS3HEN or CFW steps above.
2. Reboot (or load via webMAN MOD / PS3MAPI).
3. Plug your Switch Pro (or 8BitDo / XInput pad) into any PS3 USB port.
4. Wait ~1.5 s for the Switch handshake to complete — the player LED will light up and you'll get an XMB notification with the controller name and port.

### Wireless Bluetooth 5.3 Dongle Mode

1. Copy both `xpad.sprx` and `rtl8761bu_fw.bin` into `/dev_hdd0/plugins/`.
2. Plug the Bluetooth USB dongle (e.g. Realtek RTL8761BU `0BDA:A729`) into a PS3 USB port.
3. Wait a couple seconds for the dongle firmware to load (~1.3 s).
4. **First time:** put your Switch Pro / 8BitDo Ultimate C (Switch mode) into pairing mode (hold the small sync button until the LEDs chase). `xpad.sprx` will find it, connect over L2CAP, and save its MAC address to `/dev_hdd0/plugins/xpad_bt_mac.bin`.
5. **Next boots:** just wake the controller normally — it reconnects automatically using the saved MAC.
6. To pair a different controller later, either select **`RESCAN BT DONGLE`** in the XMB overlay or delete `/dev_hdd0/plugins/xpad_bt_mac.bin`.

### Important Note on `xpad_game.sprx`

> **Never** add `xpad_game.sprx` to `/dev_hdd0/boot_plugins.txt` or `/dev_hdd0/autoexec.bat`. It is a **game-process** PRX (only used to forward `cellPadSetActDirect()` rumble to LDD controllers), not a VSH plugin. Loading it in VSH will crash ISO mounting.

`xpad_auto_inject.txt` is **OFF by default**, and `xpad_game.sprx` is **experimental on PS3HEN**: injecting it into certain games (for example *Blur*) can cause a crash or black screen on PS3HEN with both `make_fself` and `scetool` builds. If you hit freezes or black screens when injecting `xpad_game.sprx`, just use `xpad.sprx` by itself (without `xpad_auto_inject.txt`).

---

## In-XMB Overlay

Press **Capture** on the XMB to open or close the overlay. It only renders while you are on the XMB, pauses cleanly while open, and stays completely dormant when closed (zero `is_in_xmb()` calls).

Navigate with the **D-Pad**, change values with **Left / Right / Cross**, and close with **Circle** or **Capture**:

| Menu Item | Options | What It Does |
|---|---|---|
| `CONNECTION MODE` | `[BLUETOOTH]` / `[WIRED USB]` | Switches between wireless BT dongle mode and wired USB mode. |
| `RESCAN BT DONGLE` | `[SCAN NOW]` / `[NO DONGLE]` | Forces a fresh Bluetooth scan to pair a controller. |
| `BUTTON LAYOUT` | `[PS3 POSITIONAL]` / `[SWITCH A/B]` | Default matches PlayStation positions (bottom = Cross, right = Circle). Switch A/B swaps A/B and X/Y to match Nintendo labels. |
| `GYRO AIM MODE` | `[OFF - SIXAXIS]` / `[HOLD L2 / ZL]` / `[ALWAYS ACTIVE]` | `OFF` passes standard SIXAXIS motion data; the other two map Switch Pro gyro movement onto the right analog stick. |
| `SWAP L1/R1 <-> L2/R2` | `[OFF]` / `[ON]` | Swaps shoulder buttons and triggers (useful for PS3 shooters that aim/fire on L1/R1). |
| `RUMBLE / VIBRATION` | `[ON]` / `[MUTED]` | Mutes vibration cleanly without sending unnecessary neutral USB packets. |
| `RECALIBRATE GYRO` | `[ZERO BIAS]` | Re-zeros gyro drift (leave the controller flat on a desk when pressing it). |
| `CLOSE OVERLAY` | `[EXIT]` | Closes the menu and resumes XMB cleanly. |

---

## Manual DS3 Spoofing

Some PS3 games ignore generic USB/LDD pads (or refuse to let them join as Player 2) unless `cellPadGetInfo2()` reports them as a standard DualShock 3.

In **v2.2**, DS3 spoofing is **strictly manual-only**:
- Zero syscall 8 calls during boot, XMB idle, ISO mounting, or trophy initialization.
- `inject_thread` is never resident in memory — it only spawns as a one-shot task when you press the trigger in-game and exits immediately once done.

### How to Toggle DS3 Spoof In-Game

Wait until your game has finished loading (title screen or in-game menu), then trigger it with:

- **Switch Pro / Switch-mode pads:**
  - **Hold `Capture` for ~1 second**, **OR**
  - Press **`Plus + Minus + R3`** (works in `0x30`, `0x21`, and `0x3F` report modes)
- **XInput wired / 2.4 GHz dongle / Xbox 360 wireless pads:**
  - Press **`Start + Select + R3`**

You'll see a notification (`XPAD: DS3 Spoof Active!`). Trigger the same hold/combo again to turn it **OFF** (`XPAD: DS3 Spoof Disabled!`) — original OPDs are verified and restored fail-closed.

Because v2.2 caches the EBOOT `.text` code cave address per game PID, you can toggle DS3 spoof **ON → OFF → ON** in the same game session without losing the cave (tested on *Blur*).

### How the Lookup Works Under the Hood

When triggered, `xpad.sprx` locates `cellPadGetInfo2` automatically using a multi-stage pipeline:
1. **Fast path:** PS3MAPI `0x0041` + `0x0048` segment lookup for `libio.sprx`.
2. **Fallbacks (if `0x0048` isn't available or the game links `libpad` statically):** EBOOT `PT_LOAD` executable segments → full PRX range (`0x30000000..0x40000000`) → low memory (`0x00010000..0x10000000`) → relaxed 6-word signature scan verified against the OPD table (+8 MB window).

---

## Custom Controllers & `xpad_devices.txt` Overrides

Copy `xpad_devices.txt` to `/dev_hdd0/plugins/xpad_devices.txt` to add extra controllers or override a built-in driver.

Format (one device per line, `#` starts a comment):

```text
VID, PID, NAME, XTYPE
```

Supported `XTYPE` values:
- `XTYPE_SWITCH_PRO` — Nintendo Switch Pro USB protocol (`0x80` handshake, `0x30`/`0x21`/`0x3F` reports).
- `XTYPE_XBOX360` — Wired XInput pads **and** third-party 2.4 GHz XInput dongles (8BitDo, GameSir, etc.).
- `XTYPE_XBOX360W` — **Only** the official Microsoft Xbox 360 4-pad Wireless Receiver (`045E:0291` / `045E:0719`). Do not use this for 8BitDo/GameSir 2.4 GHz dongles.
- `XTYPE_BTD` — Custom USB Bluetooth HCI dongle.

### Overriding a Built-in VID:PID (Example: 8BitDo Pro 3 / Ultimate 2)

If a VID:PID is already in the built-in table (for example, `2DC8:310B` defaults to `XTYPE_XBOX360`), adding it in `xpad_devices.txt` with a **different `XTYPE`** overrides the built-in entry so it registers once under your chosen driver:

```text
# Force 8BitDo Pro 3 / Ultimate 2 (2.4GHz dongle in Switch mode) to use Switch Pro driver:
0x2dc8, 0x310b, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO
```

`2DC8:3109` was removed from the built-in table in v2.2 to save LDD slots and stop dead non-XInput attaches. If you specifically need it, uncomment one of these lines in `xpad_devices.txt`:

```text
#0x2dc8, 0x3109, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO
#0x2dc8, 0x3109, 8BitDo Ultimate Wireless (XInput), XTYPE_XBOX360
```

**How to find your VID:PID:** plug the pad into the PS3 (recognized pads show `NAME (VID:PID) on port N`), or check **Windows Device Manager → Properties → Hardware IDs** (`VID_xxxx&PID_xxxx`), or run `lsusb` on Linux.

---

## Button Mapping & Gyro / SIXAXIS

By default (`[PS3 POSITIONAL]`), face buttons are mapped by **physical position** so they match a DualShock 3 in your hands:

| Physical Position | Nintendo Label | Default (`PS3 POSITIONAL`) | `SWITCH A/B` Mode |
|---|---|---|---|
| Bottom | `B` | **Cross (X)** | **Circle (O)** |
| Right | `A` | **Circle (O)** | **Cross (X)** |
| Left | `Y` | **Square** | **Triangle** |
| Top | `X` | **Triangle** | **Square** |
| Shoulder / Trigger | `L` / `R` / `ZL` / `ZR` | **L1 / R1 / L2 / R2** | *(swapped if `SWAP L1/R1 <-> L2/R2` is ON)* |
| Center | `Minus` / `Plus` | **Select / Start** | **Select / Start** |
| Home | `Home` | **PS Button** | **PS Button** |
| Capture | `Capture` | **XMB Overlay** (in XMB) / **Hold ~1 s: DS3 Spoof** (in-game) | Same |

- **SIXAXIS Motion:** Works natively out of the box when `GYRO AIM MODE` is `[OFF - SIXAXIS]` (great for games like *The Last of Us* and *Journey*).
- **Gyro Aiming:** Set `GYRO AIM MODE` to `[HOLD L2 / ZL]` (aims with gyro while holding L2/ZL) or `[ALWAYS ACTIVE]`. If you notice drift, set the pad on a flat surface and press `RECALIBRATE GYRO`.

---

## Troubleshooting & FAQ

### `xpad.sprx` unloads ~2–3 seconds after boot on Evilnat 4.93
Check `/dev_hdd0/plugins/xpad.log`. If you see:
```text
unload requested during phase: boot settle
XPAD Unloaded!
```
you almost certainly have `xpad.sprx` listed in **both** `/dev_hdd0/boot_plugins.txt` and `/dev_hdd0/autoexec.bat` (or another plugin manager is replacing the slot). Keep it in **only one** file and reboot. If it still unloads with only one entry, open an issue and attach `xpad.log`.

### Console freezes / black screens or `Switch rumble write_xpad failed (code 0x80110001)`
v2.2 moved deferred output outside `xpad_mutex`, stopped sending neutral USB packets when rumble is muted, and capped `0x80110001` logging. If a specific third-party Switch clone still dislikes rumble packets, mute vibration in the XMB Overlay (`RUMBLE / VIBRATION -> [MUTED]`) or in PS3 System Settings.

### Trophy error `80022D03` or crashes launching NTFS ISOs
v2.2 keeps VSH completely silent when no pad is attached, cuts VSH RAM usage by more than half, caps built-in LDDs at 16, and removes automatic DS3 spoofing.
- Always mount/launch your game normally first, and only trigger DS3 spoof **after** the game has loaded.
- If **one specific game** still throws `80022D03`, try unloading `xpad.sprx` temporarily and launching that same game — if `80022D03` still happens without `xpad.sprx`, it's a local trophy database/folder issue on the console for that title, not the plugin.

### PS1/PS2 internal Memory Card creator softlocks on XMB
Fixed in v2.2 (slimmed VSH RAM, `row_buf` moved off `.bss`, zero idle `is_in_xmb()` / pad polling, and no resident `inject_thread`). Make sure you replaced the old `xpad.sprx` with v2.2 and rebooted.

### 8BitDo Pro 3 (2.4 GHz dongle) has no rumble or attaches as XInput
By default `2DC8:310B` uses XInput. If your controller/dongle is running in Switch mode, add `0x2dc8, 0x310b, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO` to `/dev_hdd0/plugins/xpad_devices.txt` and reboot.

### Game crashes or black-screens after injecting `xpad_game.sprx`
Delete `/dev_hdd0/plugins/xpad_auto_inject.txt` if you created it, double-check `xpad_game.sprx` is **not** in `boot_plugins.txt` or `autoexec.bat`, and run with `xpad.sprx` alone. `xpad_game.sprx` is experimental on PS3HEN and known to hang/crash in some titles (e.g. *Blur*).

### Bluetooth dongle won't connect or won't pair a new pad
1. Confirm `/dev_hdd0/plugins/rtl8761bu_fw.bin` exists (needed for Realtek `0BDA:A729`).
2. Check `xpad.log` to verify the dongle attached and firmware loaded.
3. Delete `/dev_hdd0/plugins/xpad_bt_mac.bin` (or run `RESCAN BT DONGLE` in the XMB overlay) and hold the controller's sync button.

### Reporting a bug
Grab `/dev_hdd0/plugins/xpad.log` (and `xpad.log.1` if the console froze and you had to reboot!) and include your PS3 firmware (CFW Evilnat / PS3HEN version), webMAN MOD version, controller model + mode (USB/BT/2.4 GHz), and what game/screen triggered it.

Healthy log markers look like this:
```text
Switch USB 0x80 cmd sent, result (code 0x00010000)
FIRST INPUT REPORT (16 bytes) for 057E:2009
Switch init: SET_MODE (0x30) sent
Switch init: ENABLE_IMU sent
Switch init: ENABLE_VIB sent
Switch init: DONE, player LED set to (code 0x00000001)
mem-spoof: found module /dev_flash/sys/external/libio.sprx
XPAD: DS3 Spoof Active!
```

---

## Protocol Notes

### USB Handshake (`0x80` Commands)

Sent sequentially on the interrupt OUT endpoint (each waits for `CELL_OK` before advancing):

| Command | Purpose |
|---|---|
| `0x80 0x01` | Request MAC / status |
| `0x80 0x02` | Handshake 1 |
| `0x80 0x03` | Switch to 3 Mbit/s baudrate |
| `0x80 0x02` | Handshake 2 (required after baudrate switch) |
| `0x80 0x04` | Force HID (disables internal USB timeout so the pad won't drop back to BT) |

### Subcommands (Report `0x01`)

16-byte output report:
```text
[0]      0x01            report ID
[1]      counter & 0x0F  wraps 0x00..0x0F, echoed back by the pad
[2..9]   rumble[8]       neutral = 00 01 40 40 00 01 40 40
[10]     subcommand      0x03 (full mode), 0x40 (IMU), 0x48 (rumble), 0x30 (LEDs)
[11..]   arguments
```

See [SWITCH_PRO_PROTOCOL.md](SWITCH_PRO_PROTOCOL.md) for the full byte-level reference.

### Input Reports (`0x30` / `0x21` and `0x3F` Fallback)

Full report `0x30` / subcommand reply `0x21` (49 bytes):

| Byte(s) | Field |
|---|---|
| 3 | Right cluster: `Y=0x01 X=0x02 B=0x04 A=0x08 R=0x40 ZR=0x80` |
| 4 | Shared: `MINUS=0x01 PLUS=0x02 RSTICK=0x04 LSTICK=0x08 HOME=0x10 CAPTURE=0x20` |
| 5 | Left cluster: `DOWN=0x01 UP=0x02 RIGHT=0x04 LEFT=0x08 L=0x40 ZL=0x80` |
| 6..8 | Left stick, 12-bit little-endian |
| 9..11 | Right stick, 12-bit little-endian |

```c
lx =  buf[6]        | ((buf[7] & 0x0F) << 8);
ly = (buf[7] >> 4)  |  (buf[8]        << 4);
rx =  buf[9]        | ((buf[10] & 0x0F) << 8);
ry = (buf[10] >> 4) |  (buf[11]       << 4);
```

12-bit stick values scale to 8-bit PS3 axes with a ±140 deadzone around 2048, ±1400 usable travel, and inverted Y:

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

Simple HID report `0x3F` (12 bytes) is also decoded as a fallback for third-party pads that stay in simple-HID mode.

> **Endianness note:** PS3's PPU is big-endian. Every multi-byte USB/BT field is unpacked byte-by-byte with explicit shifts — never cast a USB buffer to a packed struct.

---

## Building from Source & Tests

Building the PS3 PRX binaries requires the Sony Cell SDK (`ppu-lv2-gcc`), GNU `make`, and `scetool` with keys in `data/`.

```sh
# Development build (includes build date/time in xpad.log):
CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh

# Release build (omits build date/time):
RELEASE=1 CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh

# Clean build artifacts:
sh tools/build_windows.sh clean
```

`tools/build_windows.sh` builds `src/xpad.sprx` (signed with `scetool`) and `game/xpad_game.sprx` (signed with `make_fself` by default; pass `SIGN_GAME_SCETOOL=1` to sign `xpad_game.sprx` with `scetool -5 APP` instead).

Verify signatures:
```sh
scetool -i src/xpad.sprx
scetool -i game/xpad_game.sprx
```
For `src/xpad.sprx`, expect `Category [SELF]`, `Encrypted [YES]`, and `Signature status: OK`.

> **Authoritative binaries:** Always deploy `src/xpad.sprx`, `game/xpad_game.sprx`, and `src/rtl8761bu_fw.bin`.

### Host-Side Unit Tests (No PS3 SDK Needed)

The protocol, Bluetooth stack, XMB UI, DS3 spoof logic, and HEN integration tests compile as strict C99 on any PC and run automatically in CI:

```bat
:: Windows (MSVC / MinGW)
tests\run_tests.bat
```
```sh
# Linux / macOS
make -C tests test
```

### Repository Layout

| Path | Description |
|---|---|
| `src/main.c` | Main VSH driver: LDD budget/registration, USB pumps, report decoding, manual DS3 spoof |
| `src/bt_dongle.c` / `.h` | Bluetooth 5.3 HCI/ACL/L2CAP stack & Realtek RTL8761BU firmware loader |
| `src/xmb_ui.c` / `.h` | In-XMB settings overlay renderer and input handler |
| `src/xpad_policy.h` | Shared spoofing, cave cache, LDD budget, and OPD validation logic (tested on host) |
| `src/xpad_rumble.h` | Rumble encoding & game-to-VSH event queue IPC format |
| `src/ControlStruct.h` | Xbox 360 / XInput report structures |
| `src/libc.c` | Minimal libc shims for `-nodefaultlibs` PRX builds |
| `game/xpad_game.c` | Optional game-process rumble forwarder (`xpad_game.sprx`) |
| `tests/` | 5 standalone C99 host test suites |
| `tools/build_windows.sh` | Windows Cell SDK build & signing script |

---

## Support the Project

If this project helps you play with your controllers on PS3, you can support its development here:

https://paypal.me/nopeman321

---

## Credits & License

- Built on [OsirisX/ps3xpad](https://github.com/OsirisX/ps3xpad).
- Switch Pro protocol cross-checked against [dekuNukem/Nintendo_Switch_Reverse_Engineering](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering) and BetterJoy.
- Thanks to everyone who tested on real Evilnat 4.93 and PS3HEN consoles and shared logs in the GitHub issues!

Licensed under **GPLv3** — see the original project for the full license text.
