[English](README.md) | **Español** | [Português (Brasil)](README.pt-BR.md)

# ps3xpad — Soporte de Nintendo Switch Pro Controller para PS3

[![CI](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml/badge.svg)](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml)

`xpad.sprx` es un plugin VSH para PS3 (CFW / HFW con PS3HEN / webMAN MOD) que registra
mandos USB en el sistema a través de la interfaz LDD `cellUsbd`, para que los juegos y el
XMB los reconozcan como mandos oficiales.

Este fork añade un driver completo y no bloqueante para el **Nintendo Switch Pro Controller
(USB VID:PID `057E:2009`)** — incluidos mandos de terceros que hablan el mismo protocolo,
como el 8BitDo Ultimate C en modo Switch — y remapea sus botones frontales al **layout de PlayStation**.

---

## Por qué existe este fork

El driver `xpad` original solo manejaba mandos Xbox 360 / XInput. El soporte inicial de
Switch Pro en este árbol tenía tres defectos que lo hacían inutilizable:

1. **Inicialización bloqueante.** La secuencia corría dentro del hilo de sondeo de 10 ms con
   `sys_timer_usleep()`, deteniendo la bomba de entrada USB y bloqueando el endpoint.
   El mando nunca completaba el handshake y dejaba de enviar reportes.
2. **Subcomandos prematuros.** `register_ldd_controller()` y el refresco de LEDs enviaban
   subcomandos (`0x01`) por el pipe OUT *antes* de terminar el handshake `0x80` y el cambio
   de modo. Esas escrituras fallaban con `-1` y dejaban `out_busy` atascado en `1`,
   bloqueando cualquier transferencia OUT posterior.
3. **Limpieza ausente al descargar.** `swpro_detach_all()` nunca se llamaba desde
   `xpadd_thread()` ni en el rollback de `init_usb()`. Tras una descarga, el kernel dejaba
   transferencias apuntando a memoria liberada, lo que colgaba la consola al montar una ISO
   o recargar el plugin.

Los tres están corregidos aquí.

---

## Características

| Característica | Estado |
|---|---|
| Enumeración USB HID (`057E:2009`, modo Switch 8BitDo) | ✅ |
| Dongle inalámbrico Bluetooth 5.3 (`0BDA:A729` Realtek, `0A12:0001`, `0A5C:21E8`) | ✅ |
| Cargador de firmware Realtek RTL8761BU en el dongle (`0xFC20`) | ✅ |
| Máquina de estados de init asíncrona (`0x80` → `0x03` → IMU → vibración → LED) | ✅ |
| Stack Bluetooth L2CAP (Signaling, HID Control e Interrupt) | ✅ |
| Decodificación de reporte completo `0x30` / respuesta `0x21` | ✅ |
| Fallback a reporte HID simple `0x3F` | ✅ |
| Sticks analógicos 12-bit little-endian → ejes PS3 de 8 bits | ✅ |
| Layout de botones frontales PlayStation | ✅ |
| Vibración (`0x10`) con backoff `0x80110001` y LED de jugador (`0x30`) | ✅ |
| Toggle manual de spoofing DS3 manteniendo Capture (`0x0041`/`0x0048` en `libio.sprx`) | ✅ |
| Keepalive Bluetooth y reconexión automática con MAC persistente | ✅ |
| Desconexión limpia sin fugas de pipes al descargar | ✅ |

---

## Instalación

### PS3HEN + webMAN MOD (carga diferida obligatoria)

En **PS3HEN + webMAN MOD**, cargar `xpad.sprx` directamente desde `boot_plugins.txt` puede
generar una condición de carrera con la inicialización de HEN / VSH. **Debes** mantener solo
`webftp_server.sprx` en `/dev_hdd0/boot_plugins.txt`:

```
/dev_hdd0/plugins/webftp_server.sprx
```

Y cargar `xpad.sprx` de forma diferida desde `/dev_hdd0/autoexec.bat`:

```
wait xmb
wait 5
/vshplugin.ps3mapi?prx=/dev_hdd0/plugins/xpad.sprx&load_slot=3
```

### Evilnat 4.93 CFW (una sola entrada de carga — evitar doble carga)

En **Evilnat 4.93 CFW**, carga `xpad.sprx` desde **un solo lugar**: `/dev_hdd0/boot_plugins.txt` **o** `/dev_hdd0/autoexec.bat`, **nunca ambos a la vez**. La doble carga provoca que Cobra/webMAN MOD descargue o reemplace el slot a mitad del arranque (~2.6 s, registrado como `unload requested during phase: boot settle` en `xpad.log`).

v2.2 arranca rápido (**3 s** de espera inicial + reintentos USBD), permanece en silencio total en el XMB cuando no hay mando conectado (evitando el error de trofeos `80022D03`, softlocks en el creador de Memory Card PS1/PS2 y congelamientos NTFS) y limita el registro integrado a **16** slots LDD en `cellUsbd`.

### Modo cableado (USB)
1. Copia `src/xpad.sprx` a `/dev_hdd0/plugins/xpad.sprx` en tu PS3.
2. Configura `/dev_hdd0/boot_plugins.txt` y `/dev_hdd0/autoexec.bat` como se indica arriba (PS3HEN: solo `autoexec.bat` diferido; CFW: **uno** de los dos, nunca ambos).
3. Reinicia la consola (o recarga en caliente vía webMAN / PS3MAPI).

### Modo inalámbrico (Dongle Bluetooth 5.3 Realtek RTL8761BU)
1. Copia `xpad.sprx` y `rtl8761bu_fw.bin` a `/dev_hdd0/plugins/` en tu PS3.
2. Conecta el dongle USB Bluetooth Realtek RTL8761BU en cualquier puerto USB de la PS3.
3. Enciende tu mando 8BitDo Ultimate C / Switch Pro (o mantén el botón de emparejamiento la primera vez).
4. `xpad.sprx` cargará el firmware en el dongle en ~1.3 s, descubrirá el mando y se conectará de forma inalámbrica.
5. La dirección MAC aprendida se guarda en `/dev_hdd0/plugins/xpad_bt_mac.bin` para reconexión instantánea en futuros arranques.

> **No** cargues `xpad_game.sprx` desde `boot_plugins.txt` ni desde `autoexec.bat`. Es un
> plugin de proceso de juego para reenviar vibración y debe inyectarse por juego
> (webMAN → *Game Plugins*), no de forma global en VSH. Tenerlo en `boot_plugins.txt` causa
> bloqueos al montar imágenes ISO.

### Overlay XMB (v1.4) y Spoofing PS3MAPI Unificado (v2.2)

- **Overlay XMB (v1.4+):** Muestra un menú superpuesto en el XMB (estado del mando, modo activo, vibración, giroscopio y `AUTO DS3 SPOOF`) usando primitivas VSH sin interferir con juegos. Pulsa **Capture** en el XMB para abrir/cerrar.
- **Spoofing DS3 unificado vía PS3MAPI `SET_PROC_MEM` (`[MANUAL]` por defecto):** El spoofing automático está **desactivado por defecto** (cero llamadas syscall 8 en arranque/montaje e `inject_thread` bajo demanda). Puedes activarlo con `AUTO DS3 SPOOF` en el overlay o creando `/dev_hdd0/plugins/xpad_auto_spoof.txt`.
- **Triggers manuales en juego:** Una vez cargado el juego, **mantén Capture ~1 segundo** (Switch Pro) **o** pulsa **`Start + Select + R3`** (XInput cableado/inalámbrico) / **`Plus + Minus + R3`** (Switch Pro `0x30`/`0x21`/`0x3F`) para **alternar ON/OFF** el spoofing DS3. Los OPDs originales se restauran de forma fail-closed y la cave de `EBOOT.BIN` se cachea por PID para poder reactivar tras desactivar (p. ej. *Blur*).
- **Pipeline de búsqueda (`v2.2`):** Vía rápida PS3MAPI `0x0041` + `0x0048` (`libio.sprx`) con fallback automático a segmentos `PT_LOAD` ejecutables de `EBOOT.BIN`, espacio PRX completo (`0x30000000..0x40000000`), rango bajo (`0x00010000..0x10000000`) y firma relajada de 6 palabras verificada con OPD.
- **Mandos personalizados y overrides en `xpad_devices.txt`:** Listar un VID/PID integrado con un **`XTYPE` distinto** en `/dev_hdd0/plugins/xpad_devices.txt` reemplaza el driver integrado (p. ej. `0x2dc8, 0x310b, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO`). `2DC8:3109` se retiró de la tabla integrada para liberar slots LDD y evitar attach sin interfaz XInput; añádelo explícitamente en `xpad_devices.txt` si lo necesitas.
- **Estado de `xpad_game.sprx` (experimental en PS3HEN):** `xpad_auto_inject.txt` está **desactivado por defecto**. `xpad_game.sprx` solo es necesario para reenviar vibración `cellPadSetActDirect()` a mandos LDD y es **experimental en PS3HEN** — inyectarlo en juegos como *Blur* puede causar crash o pantalla negra tanto con `make_fself` como con `SIGN_GAME_SCETOOL=1`. En PS3HEN, usa solo `xpad.sprx` si un juego se congela.

### Mapeo de botones

El layout físico del Pro Controller está rotado respecto al de PlayStation, por lo que el
driver mapea por **posición**, no por la letra de Nintendo:

| Posición física | Etiqueta Nintendo | Botón PS3 |
|---|---|---|
| Izquierda | Y | **Cuadrado** |
| Arriba    | X | **Triángulo** |
| Abajo     | B | **Cruz** |
| Derecha   | A | **Círculo** |
| —         | Home | **PS** |

Esto coincide con lo que espera el jugador al sostener el mando: el botón inferior es
Cruz y el derecho es Círculo.

---

## Notas del protocolo

### Handshake USB (comandos `0x80`)

Enviados por el endpoint interrupt OUT, en este orden, esperando `CELL_OK` en cada uno:

| Comando | Significado |
|---|---|
| `0x80 0x01` | Solicitar MAC / estado |
| `0x80 0x02` | Handshake 1 |
| `0x80 0x03` | Cambiar a baudrate 3 Mbit/s |
| `0x80 0x02` | Handshake 2 (obligatorio tras el cambio de velocidad) |
| `0x80 0x04` | Force HID — desactiva el timeout interno USB para no volver a Bluetooth |

`0x80 0x04` es obligatorio: sin él el Pro Controller corta la sesión USB tras unos segundos.

### Subcomandos (reporte `0x01`)

Reporte de salida completo de 16 bytes:

```
[0]      0x01            report ID
[1]      counter & 0x0F  gira 0x00..0x0F, devuelto por el mando
[2..9]   rumble[8]       neutral = 00 01 40 40 00 01 40 40
[10]     subcommand
[11..]   arguments
```

Subcomandos usados en init: `0x03` (modo completo `0x30`), `0x40` (activar IMU),
`0x48` (activar vibración), `0x30` (LEDs de jugador).

Consulta [SWITCH_PRO_PROTOCOL.md](SWITCH_PRO_PROTOCOL.md) para la referencia completa.

### Reportes de entrada

**`0x30` / `0x21` — reporte completo** (49 bytes):

| Byte(s) | Campo |
|---|---|
| 3 | Grupo derecho: `Y=0x01 X=0x02 B=0x04 A=0x08 R=0x40 ZR=0x80` |
| 4 | Compartidos: `MINUS=0x01 PLUS=0x02 RSTICK=0x04 LSTICK=0x08 HOME=0x10 CAPTURE=0x20` |
| 5 | Grupo izquierdo: `DOWN=0x01 UP=0x02 RIGHT=0x04 LEFT=0x08 L=0x40 ZL=0x80` |
| 6..8 | Stick izquierdo, 12-bit LE |
| 9..11 | Stick derecho, 12-bit LE |

```c
lx =  buf[6]        | ((buf[7] & 0x0F) << 8);
ly = (buf[7] >> 4)  |  (buf[8]        << 4);
rx =  buf[9]        | ((buf[10] & 0x0F) << 8);
ry = (buf[10] >> 4) |  (buf[11]       << 4);
```

Los valores de 12 bits se escalan a 8 bits con zona muerta ±140 alrededor del centro 2048,
recorrido útil ±1400 e inversión del eje Y:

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

**`0x3F` — HID simple** (12 bytes): botones en bytes 1–2, HAT en byte 3 y cuatro ejes
16-bit LE en bytes 4–11. Se usa como fallback para mandos que no cambian a modo completo.

> **Nota de endianness.** Todos los campos multibyte se desempaquetan byte a byte con
> desplazamientos explícitos. Nunca hagas cast del buffer USB a un struct packed en la PPU:
> es big-endian y una lectura directa devuelve los bytes invertidos.

---

## Compilación

Requiere el Sony Cell SDK (toolchain PPU) y `scetool`. El SDK es propietario y no puede
ejecutarse en runners públicos de CI, por lo que la compilación del PRX es local. Las pruebas
de protocolo del lado host *sí* corren en CI (ver `.github/workflows/ci.yml`).

```sh
CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh
```

Ejecutar las pruebas de protocolo (C99/C11 puro, sin hardware PS3):

```sh
make -C tests test
```

`tools/build_windows.sh` compila ambos plugins y luego ejecuta `scetool` desde su propio
directorio (`scetool` resuelve `data/` relativo al *directorio actual*; invocarlo desde `src/`
genera un SELF sin firmar).

Verifica el resultado:

```sh
scetool -i src/xpad.sprx
scetool -i game/xpad_game.sprx
```

Para `src/xpad.sprx`, debes ver `Category [SELF]`, `Encrypted [YES]` en todos los segmentos y `Signature status: OK`.

Para `game/xpad_game.sprx`, `tools/build_windows.sh` usa `make_fself` por defecto
(`Key Revision [DEBUG]`). Para generar una copia `scetool -5 APP` (`Encrypted [YES]`):

```sh
SIGN_GAME_SCETOOL=1 CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh
```

> **Binarios autoritativos:** Despliega siempre `src/xpad.sprx` y `game/xpad_game.sprx`.
> Los binarios legados `xpad.sprx` y `xpad_game.sprx` de la raíz permanecen intactos hasta
> confirmación explícita para eliminarlos.

### Estructura

| Ruta | Propósito |
|---|---|
| `src/main.c` | Driver VSH: registro LDD, bombas USB, decodificación, DS3 spoof |
| `src/bt_dongle.c` | Dongle Bluetooth 5.3 HCI/ACL/L2CAP y cargador RTL8761BU |
| `src/xmb_ui.c` | Interfaz overlay en XMB |
| `src/libc.c` | Shims mínimos de libc (`memcpy`, `strlen`, …) para el entorno PRX |
| `src/ControlStruct.h`, `src/xpad_rumble.h` | Tablas de mandos y codificación de vibración |
| `game/xpad_game.c` | Plugin de juego: reenvía vibración vía cola de eventos lv2 |
| `tools/build_windows.sh` | Script de compilación y firma |

---

## Depuración

El driver escribe un log con marcas de tiempo en `/dev_hdd0/plugins/xpad.log`
(rotado a `xpad.log.1` y `xpad.log.2` en cada arranque). Marcadores útiles:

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

Una inicialización correcta llega a `DONE` en ~1.5 s. Si se detiene en `SET_MODE`, el pipe
OUT sigue ocupado por una escritura anterior.

---

## Apoyar el proyecto

Si este proyecto te resulta útil, puedes apoyar su desarrollo aquí: https://paypal.me/nopeman321

---

## Créditos

Basado en [OsirisX/ps3xpad](https://github.com/OsirisX/ps3xpad). Detalles del protocolo
contrastados con
[dekuNukem/Nintendo_Switch_Reverse_Engineering](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering)
y BetterJoy.

## Licencia

GPLv3 — consulta el proyecto original para el texto completo.
