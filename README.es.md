[English](README.md) | **Español** | [Português (Brasil)](README.pt-BR.md)

# ps3xpad — Soporte de Nintendo Switch Pro Controller y Bluetooth para PS3

[![CI](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml/badge.svg)](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml)
[![Donate](https://img.shields.io/badge/Donate-PayPal-00457C?logo=paypal&logoColor=white)](https://paypal.me/nopeman321)

`xpad.sprx` es un plugin VSH para PS3 (CFW Evilnat / Cobra y HFW con PS3HEN + webMAN MOD) que registra mandos USB y Bluetooth de terceros a través de la interfaz LDD `cellUsbd` de PS3, para que el XMB y los juegos los vean como mandos oficiales de PS3.

Este fork añade un driver completo y no bloqueante para el **Nintendo Switch Pro Controller (`057E:2009`)** y mandos compatibles en modo Switch (8BitDo Ultimate C, Pro 2/3, Mobapad, Voyee, etc.), **soporte inalámbrico por dongle Bluetooth 5.3** (cargador de firmware Realtek RTL8761BU + stack L2CAP HID), un **menú overlay dentro del XMB**, **SIXAXIS / apuntado por giroscopio** y **spoofing DS3 manual en juego** — manteniendo además el soporte cableado XInput, dongles 2.4 GHz y receptor inalámbrico de Xbox 360.

---

## Índice

- [Novedades de v2.2](#novedades-de-v22)
- [Por qué existe este fork](#por-qué-existe-este-fork)
- [Características y hardware compatible](#características-y-hardware-compatible)
- [Archivos del plugin](#archivos-del-plugin)
- [Instalación](#instalación)
  - [PS3HEN + webMAN MOD (solo carga diferida)](#ps3hen--webman-mod-solo-carga-diferida)
  - [Evilnat 4.93 / Cobra CFW (una sola entrada de carga)](#evilnat-493--cobra-cfw-una-sola-entrada-de-carga)
  - [Modo cableado (USB)](#modo-cableado-usb)
  - [Modo inalámbrico (Dongle Bluetooth 5.3)](#modo-inalámbrico-dongle-bluetooth-53)
  - [Nota importante sobre `xpad_game.sprx`](#nota-importante-sobre-xpad_gamesprx)
- [Overlay en el XMB](#overlay-en-el-xmb)
- [Spoofing DS3 manual](#spoofing-ds3-manual)
- [Mandos personalizados y overrides en `xpad_devices.txt`](#mandos-personalizados-y-overrides-en-xpad_devicestxt)
- [Mapeo de botones y giroscopio / SIXAXIS](#mapeo-de-botones-y-giroscopio--sixaxis)
- [Solución de problemas y preguntas frecuentes](#solución-de-problemas-y-preguntas-frecuentes)
- [Notas del protocolo](#notas-del-protocolo)
- [Compilar desde el código fuente y tests](#compilar-desde-el-código-fuente-y-tests)
- [Apoyar el proyecto](#apoyar-el-proyecto)
- [Créditos y licencia](#créditos-y-licencia)

---

## Novedades de v2.2

v2.2 se centra en la **estabilidad en Evilnat 4.93 CFW y PS3HEN**, corrigiendo congelamientos, consumo de memoria en VSH, tabla LDD llena y problemas de Bluetooth/vibración reportados en los issues `#4`, `#5`, `#6`, `#7` y `#8`:

- **Mucho menos consumo de RAM en VSH:** La sección RW `.data + .bss` bajó un **~57%** (de ~22 KB a ~9.5 KB), los stacks PPU pasaron de 96 KB totales a solo **12 KB activos** en reposo, y los buffers de escaneo del spoof solo se reservan durante un toggle manual y se liberan al instante.
- **Silencio total en el XMB en reposo:** Cuando no hay mando conectado y el overlay está cerrado, el plugin no llama a `is_in_xmb()`, no sondea estado de mandos ni cola de vibración, no hace ninguna syscall 8 y duerme 50 ms por ciclo. Corrige el softlock en el creador de Memory Card interna PS1/PS2 (`#8`) y las interferencias al montar ISOs NTFS (`#5`).
- **Spoofing DS3 solo manual y one-shot:** Se eliminó por completo el modo automático para que nunca haya llamadas syscall 8 de fondo durante el arranque de juegos, montaje de ISOs o inicialización de trofeos. Al activar el spoof manualmente en juego, `inject_thread` se lanza como tarea one-shot y termina de inmediato.
- **Búsqueda de `cellPadGetInfo2` más rápida y reutilización de cave:** Usa primero la vía rápida PS3MAPI `0x0041` + `0x0048` (`libio.sprx`) y cae automáticamente a segmentos `PT_LOAD` de `EBOOT.BIN`, espacio PRX completo, rango bajo y firma relajada verificada con OPD. Además cachea la cave `.text` del EBOOT por PID para poder alternar **ON → OFF → ON** sin fallos (arregla *Blur*).
- **Nuevos combos manuales:** Funciona con **Capture (mantener ~1 s)** en Switch Pro, **`Plus + Minus + R3`** en Switch Pro (`0x30`/`0x21`/`0x3F`) y **`Start + Select + R3`** en mandos XInput cableados/inalámbricos.
- **Presupuesto de 16 slots LDD y overrides en `xpad_devices.txt`:** El registro integrado se limita a 16 slots para dejar margen a otros plugins y evitar avisos `0x801100FF` de tabla llena. Poner un VID:PID integrado con otro `XTYPE` en `xpad_devices.txt` reemplaza limpiamente el driver integrado (útil para 8BitDo Pro 3 `2DC8:310B` en modo Switch). Se retiró `2DC8:3109` de la tabla integrada para evitar attachs muertos.
- **Arranque rápido (3 s) y diagnóstico de descarga temprana:** La espera inicial de arranque bajó de 10 s a **3 s**, se verifica la creación del hilo al iniciar y `xpad.log` registra en qué fase estaba el plugin si CFW/webMAN lo descarga antes de tiempo (`#7`).
- **Vibración sin tirones y stack Bluetooth reforzado:** La salida USB/BT diferida corre fuera de `xpad_mutex` y fuera de callbacks de `cellUsbd`, silenciar vibración ya no envía paquetes USB neutros innecesarios, el log de `0x80110001` tiene tope vitalicio y el keepalive Bluetooth solo se envía cuando la cola ACL TX está libre.

---

## Por qué existe este fork

El `ps3xpad` original solo manejaba mandos Xbox 360 / XInput. Los primeros intentos de soporte Switch Pro tenían tres fallos graves que hacían el mando inutilizable:

1. **Inicialización bloqueante:** El handshake USB corría dentro del hilo de sondeo de 10 ms con `sys_timer_usleep()`, congelando las lecturas de entrada y bloqueando el endpoint antes de terminar la inicialización.
2. **Subcomandos prematuros:** `register_ldd_controller()` y el refresco de LEDs mandaban subcomandos `0x01` por el pipe OUT *antes* de terminar el handshake `0x80` y el cambio de modo. Esas escrituras fallaban con `-1` y dejaban `out_busy` clavado en `1`, bloqueando cualquier envío posterior.
3. **Limpieza ausente al descargar:** `swpro_detach_all()` nunca se llamaba al descargar el plugin ni en el rollback de `init_usb()`, dejando transferencias del kernel apuntando a memoria liberada y colgando la consola al montar ISOs o recargar el plugin.

Los tres problemas se reescribieron por completo aquí.

---

## Características y hardware compatible

| Característica | Estado |
|---|---|
| Nintendo Switch Pro USB (`057E:2009`) y mandos de terceros en modo Switch | ✅ |
| Dongles USB Bluetooth 5.3 (`0BDA:A729` Realtek, `0A12:0001` CSR, `0A5C:21E8` Broadcom) | ✅ |
| Cargador de firmware Realtek RTL8761BU (`0xFC20`, `/dev_hdd0/plugins/rtl8761bu_fw.bin`) | ✅ |
| Máquina de estados de init no bloqueante (`0x80` → `0x03` → IMU → vibración → LED) | ✅ |
| Stack Bluetooth L2CAP (Signaling, HID Control e Interrupt) + reconexión por MAC guardada | ✅ |
| Reporte completo Switch `0x30` / respuesta `0x21` + fallback HID simple `0x3F` | ✅ |
| Sticks 12-bit little-endian → ejes PS3 de 8 bits con zona muerta | ✅ |
| Movimiento SIXAXIS nativo + apuntado opcional con giroscopio en stick derecho | ✅ |
| Layout frontal posicional de PlayStation (por defecto) o layout Nintendo A/B | ✅ |
| Opción para intercambiar `L1/R1 <-> L2/R2` | ✅ |
| Mandos XInput cableados, dongles 2.4 GHz XInput (8BitDo, GameSir, Logitech), receptor Xbox 360 | ✅ |
| Overlay de configuración dentro del XMB (botón `Capture`) | ✅ |
| Spoofing DS3 manual one-shot (`Capture` 1 s, `Start+Select+R3`, `Plus+Minus+R3`) | ✅ |
| Caché de cave EBOOT por PID + restauración fail-closed de OPDs | ✅ |
| VID/PID personalizados y overrides de `XTYPE` mediante `xpad_devices.txt` | ✅ |
| Desconexión y descarga limpia sin fugas de pipes USB | ✅ |

### Prioridad de registro LDD integrada (presupuesto de 16 slots)

`cellUsbd` en PS3 solo acepta unos ~22 drivers LDD extra en todo el sistema. Para dejar espacio a otros plugins (y evitar el aviso `0x801100FF` de tabla llena), v2.2 limita los registros integrados a **16 slots** en este orden:

1. **Dongles Bluetooth (3):** `0BDA:A729` (Realtek RTL8761BU), `0A12:0001` (CSR8510), `0A5C:21E8` (Broadcom BCM20702)
2. **Switch Pro USB (1):** `057E:2009` (Nintendo Switch Pro Controller)
3. **Tus dispositivos en `/dev_hdd0/plugins/xpad_devices.txt`** (hasta 24 entradas extra; además reemplaza el driver integrado si eliges un `XTYPE` distinto)
4. **Receptores inalámbricos Xbox 360 de Microsoft (2):** `045E:0291`, `045E:0719`
5. **Principales mandos XInput cableados / 2.4 GHz (slots restantes):** Xbox 360 cableado (`045E:028E`), Logitech F310/F510/F710/Chillstream, 8BitDo Ultimate 2C/2/Pro 2/SN30 Pro (`2DC8:301C`, `3106`, `310A`, `310B`, `6001`), GameSir T4 Kaleid / Nova 2 Lite, etc.

Si tu mando XInput más antiguo queda fuera del tope de 16 slots integrados, basta con añadir su línea VID/PID en `xpad_devices.txt` para que se registre primero.

---

## Archivos del plugin

Todos los archivos van dentro de `/dev_hdd0/plugins/` en la PS3:

| Archivo | ¿Obligatorio? | Para qué sirve |
|---|---|---|
| `xpad.sprx` | **Sí** | Plugin VSH principal (usa siempre `src/xpad.sprx` o el archivo del release). |
| `rtl8761bu_fw.bin` | Solo con dongle BT 5.3 Realtek | Firmware que se sube automáticamente al dongle `0BDA:A729` al conectarlo (~1.3 s). |
| `xpad_devices.txt` | Opcional | Añadir VID/PID extra o cambiar el `XTYPE` de un dispositivo integrado. |
| `xpad_bt_mac.bin` | Se crea solo | Guarda la MAC de tu mando Bluetooth para reconectar al instante. Bórralo si quieres emparejar otro mando desde cero. |
| `xpad_game.sprx` | Opcional (**experimental en PS3HEN**) | Plugin de proceso de juego para reenviar vibración `cellPadSetActDirect()` a mandos LDD. **Nunca** lo cargues en `boot_plugins.txt` ni `autoexec.bat`. |
| `xpad_auto_inject.txt` | Opcional (desactivado por defecto) | Archivo vacío que activa la autoinyección de `xpad_game.sprx`. Déjalo borrado salvo que quieras probarlo expresamente en CFW. |
| `xpad.log` / `.1` / `.2` | Se crean solos | Log con marcas de tiempo, rotado en cada arranque para conservar los 2 arranques anteriores si hubo un cuelgue. |

---

## Instalación

### PS3HEN + webMAN MOD (solo carga diferida)

En **PS3HEN + webMAN MOD**, **no** pongas `xpad.sprx` en `boot_plugins.txt`, porque cargarlo demasiado pronto puede chocar con el inicio de HEN / VSH.

1. Copia `xpad.sprx` (y `rtl8761bu_fw.bin` si usas dongle BT Realtek, más `xpad_devices.txt` si lo necesitas) en `/dev_hdd0/plugins/`.
2. Deja **solo** `webftp_server.sprx` en `/dev_hdd0/boot_plugins.txt`:

```text
/dev_hdd0/plugins/webftp_server.sprx
```

3. Carga `xpad.sprx` de forma diferida desde `/dev_hdd0/autoexec.bat`:

```text
wait xmb
wait 5
/vshplugin.ps3mapi?prx=/dev_hdd0/plugins/xpad.sprx&load_slot=3
```

4. Reinicia la PS3 y activa HEN. Tras ~5 s en el XMB + 3 s de espera USB, `xpad.sprx` quedará activo.

### Evilnat 4.93 / Cobra CFW (una sola entrada de carga)

En **Evilnat 4.93 / Cobra CFW**, carga `xpad.sprx` desde **un solo sitio**: `/dev_hdd0/boot_plugins.txt` **o** `/dev_hdd0/autoexec.bat`, **nunca ambos a la vez**.

Si lo cargas desde los dos archivos, Cobra y webMAN MOD pelean por el slot y descargan `xpad.sprx` a los ~2.6 segundos de arrancar (en `xpad.log` verás `unload requested during phase: boot settle`).

- **Opción A (`/dev_hdd0/boot_plugins.txt`):**
  ```text
  /dev_hdd0/plugins/webftp_server.sprx
  /dev_hdd0/plugins/xpad.sprx
  ```
  *(Asegúrate de que `/dev_hdd0/autoexec.bat` NO cargue también `xpad.sprx`.)*

- **Opción B (`/dev_hdd0/autoexec.bat` vía webMAN MOD):**
  Quita `xpad.sprx` de `boot_plugins.txt` y usa exactamente el bloque `autoexec.bat` de la sección de PS3HEN.

### Modo cableado (USB)

1. Instala `xpad.sprx` siguiendo los pasos de PS3HEN o CFW de arriba.
2. Reinicia la consola (o carga el plugin desde webMAN MOD / PS3MAPI).
3. Conecta tu Switch Pro (o mando 8BitDo / XInput) en cualquier puerto USB de la PS3.
4. Espera ~1.5 s a que termine el handshake — se encenderá el LED de jugador y verás una notificación en el XMB con el nombre del mando y el puerto.

### Modo inalámbrico (Dongle Bluetooth 5.3)

1. Copia tanto `xpad.sprx` como `rtl8761bu_fw.bin` en `/dev_hdd0/plugins/`.
2. Conecta el dongle USB Bluetooth (p. ej. Realtek RTL8761BU `0BDA:A729`) en un puerto USB de la PS3.
3. Espera un par de segundos a que cargue el firmware (~1.3 s).
4. **Primera vez:** pon tu mando Switch Pro / 8BitDo Ultimate C (modo Switch) en modo emparejamiento (mantén el botón pequeño de sync hasta que parpadeen los LEDs). `xpad.sprx` lo encontrará, conectará por L2CAP y guardará su MAC en `/dev_hdd0/plugins/xpad_bt_mac.bin`.
5. **Siguientes arranques:** solo enciende el mando normalmente y se reconectará solo usando la MAC guardada.
6. Para emparejar otro mando más adelante, usa **`RESCAN BT DONGLE`** en el overlay del XMB o borra `/dev_hdd0/plugins/xpad_bt_mac.bin`.

### Nota importante sobre `xpad_game.sprx`

> **Nunca** pongas `xpad_game.sprx` en `/dev_hdd0/boot_plugins.txt` ni en `/dev_hdd0/autoexec.bat`. Es un PRX de **proceso de juego** (solo sirve para reenviar vibración `cellPadSetActDirect()` a mandos LDD), no un plugin VSH. Cargarlo en VSH rompe el montaje de ISOs.

`xpad_auto_inject.txt` viene **desactivado por defecto**, y `xpad_game.sprx` es **experimental en PS3HEN**: inyectarlo en algunos juegos (por ejemplo *Blur*) puede provocar crash o pantalla negra en PS3HEN tanto con `make_fself` como con `scetool`. Si algún juego se congela al inyectar `xpad_game.sprx`, usa solo `xpad.sprx` (sin `xpad_auto_inject.txt`).

---

## Overlay en el XMB

Pulsa **Capture** en el XMB para abrir o cerrar el overlay. Solo dibuja en el XMB, pausa el menú limpio mientras está abierto y cuando está cerrado no hace nada (cero llamadas a `is_in_xmb()`).

Muévete con la **cruceta (D-Pad)**, cambia opciones con **Izquierda / Derecha / Cruz** y sal con **Círculo** o **Capture**:

| Opción | Valores | Qué hace |
|---|---|---|
| `CONNECTION MODE` | `[BLUETOOTH]` / `[WIRED USB]` | Alterna entre dongle Bluetooth inalámbrico y modo USB cableado. |
| `RESCAN BT DONGLE` | `[SCAN NOW]` / `[NO DONGLE]` | Fuerza un nuevo escaneo Bluetooth para emparejar un mando. |
| `BUTTON LAYOUT` | `[PS3 POSITIONAL]` / `[SWITCH A/B]` | Por defecto mapea por posición de PlayStation (abajo = Cruz, derecha = Círculo). `SWITCH A/B` intercambia A/B y X/Y según las letras de Nintendo. |
| `GYRO AIM MODE` | `[OFF - SIXAXIS]` / `[HOLD L2 / ZL]` / `[ALWAYS ACTIVE]` | `OFF` pasa datos SIXAXIS normales; los otros dos mapean el giroscopio del Switch Pro al stick derecho. |
| `SWAP L1/R1 <-> L2/R2` | `[OFF]` / `[ON]` | Intercambia gatillos y botones superiores (muy útil en shooters de PS3 que apuntan/disparan con L1/R1). |
| `RUMBLE / VIBRATION` | `[ON]` / `[MUTED]` | Silencia la vibración limpiamente sin mandar paquetes USB neutros innecesarios. |
| `RECALIBRATE GYRO` | `[ZERO BIAS]` | Recalibra el giroscopio a cero (deja el mando quieto sobre una mesa al pulsarlo). |
| `CLOSE OVERLAY` | `[EXIT]` | Cierra el menú y vuelve al XMB. |

---

## Spoofing DS3 manual

Algunos juegos de PS3 ignoran mandos USB/LDD genéricos (o no los dejan entrar como Jugador 2) salvo que `cellPadGetInfo2()` los reporte como DualShock 3 estándar.

En **v2.2**, el spoofing DS3 es **estrictamente manual**:
- Cero llamadas syscall 8 durante el arranque, en reposo en el XMB, montando ISOs o inicializando trofeos.
- `inject_thread` no se queda residente en memoria: solo se crea en modo one-shot cuando lo activas en juego y se cierra al terminar.

### Cómo activar/desactivar el DS3 Spoof en juego

Espera a que el juego termine de cargar (pantalla de título o menú) y activa el spoof con:

- **Switch Pro / mandos en modo Switch:**
  - **Mantén `Capture` ~1 segundo**, **O**
  - Pulsa **`Plus + Minus + R3`** (funciona en modos `0x30`, `0x21` y `0x3F`)
- **XInput cableados / dongles 2.4 GHz / Xbox 360 inalámbricos:**
  - Pulsa **`Start + Select + R3`**

Verás la notificación `XPAD: DS3 Spoof Active!`. Repite el mismo gesto/combo para apagarlo (`XPAD: DS3 Spoof Disabled!`) — los OPDs originales se verifican y restauran de forma fail-closed.

Como v2.2 guarda en caché la dirección de la cave `.text` del EBOOT por PID, puedes alternar **ON → OFF → ON** dentro del mismo juego sin problemas (probado en *Blur*).

### Cómo funciona la búsqueda por debajo

Al activarlo, `xpad.sprx` busca `cellPadGetInfo2` automáticamente en varias etapas:
1. **Vía rápida:** PS3MAPI `0x0041` + `0x0048` sobre los segmentos de `libio.sprx`.
2. **Fallbacks (si `0x0048` no aplica o el juego enlaza `libpad` de forma estática):** segmentos `PT_LOAD` ejecutables del `EBOOT.BIN` → espacio PRX completo (`0x30000000..0x40000000`) → rango bajo (`0x00010000..0x10000000`) → firma relajada de 6 palabras verificada contra la tabla OPD (+8 MB).

---

## Mandos personalizados y overrides en `xpad_devices.txt`

Copia `xpad_devices.txt` a `/dev_hdd0/plugins/xpad_devices.txt` para añadir mandos nuevos o cambiar el driver de un mando integrado.

Formato (un dispositivo por línea, `#` inicia comentario):

```text
VID, PID, NOMBRE, XTYPE
```

Valores de `XTYPE` soportados:
- `XTYPE_SWITCH_PRO` — Protocolo USB de Nintendo Switch Pro (handshake `0x80`, reportes `0x30`/`0x21`/`0x3F`).
- `XTYPE_XBOX360` — Mandos XInput cableados **y** dongles 2.4 GHz XInput de terceros (8BitDo, GameSir, etc.).
- `XTYPE_XBOX360W` — **Solo** el receptor inalámbrico oficial de Xbox 360 de Microsoft (`045E:0291` / `045E:0719`). No lo uses para dongles 2.4 GHz de 8BitDo o GameSir.
- `XTYPE_BTD` — Dongle USB Bluetooth HCI personalizado.

### Reemplazar un VID:PID integrado (ejemplo: 8BitDo Pro 3 / Ultimate 2)

Si un VID:PID ya viene en la tabla integrada (por ejemplo, `2DC8:310B` viene como `XTYPE_XBOX360`), añadirlo en `xpad_devices.txt` con un **`XTYPE` diferente** sobrescribe el driver integrado y lo registra una sola vez con tu tipo:

```text
# Forzar 8BitDo Pro 3 / Ultimate 2 (dongle 2.4GHz en modo Switch) al driver Switch Pro:
0x2dc8, 0x310b, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO
```

`2DC8:3109` se retiró de la tabla integrada en v2.2 para proteger el presupuesto LDD y evitar attachs muertos sin interfaz XInput. Si lo necesitas específicamente, descomenta la línea que corresponda en `xpad_devices.txt`:

```text
#0x2dc8, 0x3109, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO
#0x2dc8, 0x3109, 8BitDo Ultimate Wireless (XInput), XTYPE_XBOX360
```

**Cómo averiguar tu VID:PID:** enchufa el mando en la PS3 (los mandos reconocidos muestran `NOMBRE (VID:PID) on port N`), revisa en **Administrador de dispositivos de Windows → Propiedades → Id. de hardware** (`VID_xxxx&PID_xxxx`), o ejecuta `lsusb` en Linux.

---

## Mapeo de botones y giroscopio / SIXAXIS

Por defecto (`[PS3 POSITIONAL]`), los botones frontales se mapean por **posición física**, igual que un DualShock 3 en las manos:

| Posición física | Etiqueta Nintendo | Por defecto (`PS3 POSITIONAL`) | Modo `SWITCH A/B` |
|---|---|---|---|
| Abajo | `B` | **Cruz (X)** | **Círculo (O)** |
| Derecha | `A` | **Círculo (O)** | **Cruz (X)** |
| Izquierda | `Y` | **Cuadrado** | **Triángulo** |
| Arriba | `X` | **Triángulo** | **Cuadrado** |
| Superiores / Gatillos | `L` / `R` / `ZL` / `ZR` | **L1 / R1 / L2 / R2** | *(invertidos si `SWAP L1/R1 <-> L2/R2` está en ON)* |
| Centro | `Minus` / `Plus` | **Select / Start** | **Select / Start** |
| Home | `Home` | **Botón PS** | **Botón PS** |
| Capture | `Capture` | **Overlay XMB** (en XMB) / **Mantener ~1 s: DS3 Spoof** (en juego) | Igual |

- **Movimiento SIXAXIS:** Funciona de forma nativa cuando `GYRO AIM MODE` está en `[OFF - SIXAXIS]` (ideal para juegos como *The Last of Us* o *Journey*).
- **Apuntado por giroscopio:** Pon `GYRO AIM MODE` en `[HOLD L2 / ZL]` (apunta con giroscopio mientras mantienes L2/ZL) o `[ALWAYS ACTIVE]`. Si notas deriva, apoya el mando plano sobre una mesa y pulsa `RECALIBRATE GYRO`.

---

## Solución de problemas y preguntas frecuentes

### `xpad.sprx` se descarga a los ~2–3 segundos de arrancar en Evilnat 4.93
Revisa `/dev_hdd0/plugins/xpad.log`. Si aparece:
```text
unload requested during phase: boot settle
XPAD Unloaded!
```
lo más probable es que tengas `xpad.sprx` puesto en **ambos** archivos (`/dev_hdd0/boot_plugins.txt` y `/dev_hdd0/autoexec.bat`), o que otro gestor esté reemplazando el slot. Déjalo en **uno solo** y reinicia. Si sigue descargándose con una sola entrada, abre un issue adjuntando `xpad.log`.

### Congelamientos / pantallas negras o `Switch rumble write_xpad failed (code 0x80110001)`
v2.2 movió la salida diferida fuera de `xpad_mutex`, dejó de enviar paquetes USB neutros cuando la vibración está silenciada y puso tope al log de `0x80110001`. Si algún clon de Switch sigue quejándose con la vibración, silénciala desde el Overlay del XMB (`RUMBLE / VIBRATION -> [MUTED]`) o desde los ajustes de PS3.

### Error de trofeos `80022D03` o cuelgues al lanzar ISOs NTFS
v2.2 mantiene el VSH en silencio total sin mando conectado, reduce a menos de la mitad la RAM RW en VSH, limita los LDD integrados a 16 y elimina el DS3 spoof automático.
- Monta y abre tu juego normalmente primero, y activa el DS3 spoof solo **después** de que el juego haya cargado.
- Si **un juego en concreto** sigue tirando `80022D03`, prueba a descargar `xpad.sprx` temporalmente y lanzar ese mismo juego — si `80022D03` sigue saliendo sin `xpad.sprx`, es un problema local de la carpeta/base de datos de trofeos de ese título en la consola, no del plugin.

### El creador de Memory Card interna PS1/PS2 se queda bloqueado en el XMB
Corregido en v2.2 (RAM de VSH adelgazada, `row_buf` fuera de `.bss`, cero sondeo `is_in_xmb()` / pad en reposo y sin `inject_thread` residente). Asegúrate de haber sustituido el `xpad.sprx` viejo por v2.2 y reiniciado.

### 8BitDo Pro 3 (dongle 2.4 GHz) sin vibración o detectado como XInput
Por defecto `2DC8:310B` usa XInput. Si tu mando/dongle está en modo Switch, añade `0x2dc8, 0x310b, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO` en `/dev_hdd0/plugins/xpad_devices.txt` y reinicia.

### Un juego crashea o se queda en pantalla negra al inyectar `xpad_game.sprx`
Borra `/dev_hdd0/plugins/xpad_auto_inject.txt` si lo creaste, verifica que `xpad_game.sprx` **no** esté en `boot_plugins.txt` ni `autoexec.bat`, y juega solo con `xpad.sprx`. `xpad_game.sprx` es experimental en PS3HEN y en algunos títulos (como *Blur*) puede colgar la consola.

### El dongle Bluetooth no conecta o no empareja un mando nuevo
1. Comprueba que `/dev_hdd0/plugins/rtl8761bu_fw.bin` existe (necesario para Realtek `0BDA:A729`).
2. Revisa `xpad.log` para confirmar que el dongle se detectó y cargó el firmware.
3. Borra `/dev_hdd0/plugins/xpad_bt_mac.bin` (o usa `RESCAN BT DONGLE` en el overlay) y mantén el botón de sync del mando.

### Cómo reportar un fallo
Sube `/dev_hdd0/plugins/xpad.log` (¡y `xpad.log.1` si la consola se congeló y tuviste que reiniciar!) indicando tu firmware (versión de Evilnat / PS3HEN), versión de webMAN MOD, modelo de mando y modo (USB/BT/2.4 GHz), y en qué juego o pantalla ocurrió.

Un arranque sano en el log se ve así:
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

## Notas del protocolo

### Handshake USB (comandos `0x80`)

Enviados en secuencia por el endpoint interrupt OUT (cada paso espera `CELL_OK` antes de avanzar):

| Comando | Propósito |
|---|---|
| `0x80 0x01` | Pedir MAC / estado |
| `0x80 0x02` | Handshake 1 |
| `0x80 0x03` | Cambiar baudrate a 3 Mbit/s |
| `0x80 0x02` | Handshake 2 (obligatorio tras cambiar velocidad) |
| `0x80 0x04` | Force HID (desactiva el timeout USB interno para que no vuelva a Bluetooth) |

### Subcomandos (reporte `0x01`)

Reporte de salida de 16 bytes:
```text
[0]      0x01            ID de reporte
[1]      counter & 0x0F  gira 0x00..0x0F, el mando lo devuelve en la respuesta
[2..9]   rumble[8]       neutro = 00 01 40 40 00 01 40 40
[10]     subcommand      0x03 (modo completo), 0x40 (IMU), 0x48 (vibración), 0x30 (LEDs)
[11..]   argumentos
```

Consulta [SWITCH_PRO_PROTOCOL.md](SWITCH_PRO_PROTOCOL.md) para la referencia byte a byte.

### Reportes de entrada (`0x30` / `0x21` y fallback `0x3F`)

Reporte completo `0x30` / respuesta `0x21` (49 bytes):

| Byte(s) | Campo |
|---|---|
| 3 | Grupo derecho: `Y=0x01 X=0x02 B=0x04 A=0x08 R=0x40 ZR=0x80` |
| 4 | Compartidos: `MINUS=0x01 PLUS=0x02 RSTICK=0x04 LSTICK=0x08 HOME=0x10 CAPTURE=0x20` |
| 5 | Grupo izquierdo: `DOWN=0x01 UP=0x02 RIGHT=0x04 LEFT=0x08 L=0x40 ZL=0x80` |
| 6..8 | Stick izquierdo, 12-bit little-endian |
| 9..11 | Stick derecho, 12-bit little-endian |

```c
lx =  buf[6]        | ((buf[7] & 0x0F) << 8);
ly = (buf[7] >> 4)  |  (buf[8]        << 4);
rx =  buf[9]        | ((buf[10] & 0x0F) << 8);
ry = (buf[10] >> 4) |  (buf[11]       << 4);
```

Los ejes de 12 bits se escalan a 8 bits con zona muerta ±140 sobre el centro 2048, recorrido útil ±1400 e inversión en Y:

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

También se decodifica el reporte HID simple `0x3F` (12 bytes) como fallback para mandos de terceros que no salen del modo simple.

> **Nota de endianness:** La PPU de PS3 es big-endian. Todos los campos multibyte USB/BT se desempaquetan byte a byte con shifts explícitos — nunca hagas cast de un buffer USB a un struct packed.

---

## Compilar desde el código fuente y tests

Compilar los PRX de PS3 requiere el Sony Cell SDK (`ppu-lv2-gcc`), GNU `make` y `scetool` con sus llaves en `data/`.

```sh
# Compilación de desarrollo (incluye fecha y hora en xpad.log):
CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh

# Compilación de release (omite fecha y hora):
RELEASE=1 CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh

# Limpiar archivos de compilación:
sh tools/build_windows.sh clean
```

`tools/build_windows.sh` compila `src/xpad.sprx` (firmado con `scetool`) y `game/xpad_game.sprx` (firmado con `make_fself` por defecto; pasa `SIGN_GAME_SCETOOL=1` si quieres firmar `xpad_game.sprx` con `scetool -5 APP`).

Comprobar firmas:
```sh
scetool -i src/xpad.sprx
scetool -i game/xpad_game.sprx
```
En `src/xpad.sprx` debes ver `Category [SELF]`, `Encrypted [YES]` y `Signature status: OK`.

> **Binarios oficiales:** Despliega siempre `src/xpad.sprx`, `game/xpad_game.sprx` y `src/rtl8761bu_fw.bin`.

### Tests unitarios en PC (sin necesidad de SDK de PS3)

Las 5 suites de tests (protocolo, Bluetooth, overlay XMB, lógica de DS3 spoof e integración HEN) compilan en C99 estricto en cualquier PC y corren en CI:

```bat
:: Windows (MSVC / MinGW)
tests\run_tests.bat
```
```sh
# Linux / macOS
make -C tests test
```

### Estructura del repositorio

| Ruta | Descripción |
|---|---|
| `src/main.c` | Driver VSH principal: presupuesto/registro LDD, bombas USB, decodificación, DS3 spoof manual |
| `src/bt_dongle.c` / `.h` | Stack Bluetooth 5.3 HCI/ACL/L2CAP y cargador de firmware Realtek RTL8761BU |
| `src/xmb_ui.c` / `.h` | Renderizador y control del overlay en el XMB |
| `src/xpad_policy.h` | Lógica compartida de spoofing, caché de cave, presupuesto LDD y validación OPD (testeada en host) |
| `src/xpad_rumble.h` | Codificación de vibración y formato IPC de cola de eventos juego → VSH |
| `src/ControlStruct.h` | Estructuras de reportes Xbox 360 / XInput |
| `src/libc.c` | Funciones libc mínimas para PRX compilados con `-nodefaultlibs` |
| `game/xpad_game.c` | Plugin opcional de proceso de juego para reenviar vibración (`xpad_game.sprx`) |
| `tests/` | 5 suites independientes de tests unitarios C99 |
| `tools/build_windows.sh` | Script de compilación y firma en Windows |

---

## Apoyar el proyecto

Si este proyecto te resulta útil, puedes apoyar su desarrollo aquí:

https://paypal.me/nopeman321

---

## Créditos y licencia

- Basado en [OsirisX/ps3xpad](https://github.com/OsirisX/ps3xpad).
- Detalles del protocolo Switch Pro contrastados con [dekuNukem/Nintendo_Switch_Reverse_Engineering](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering) y BetterJoy.
- ¡Gracias a todos los que probaron en consolas reales Evilnat 4.93 y PS3HEN y compartieron logs en los issues de GitHub!

Bajo licencia **GPLv3** — consulta el proyecto original para el texto completo.
