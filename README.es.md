[English](README.md) | **Español** | [Português (Brasil)](README.pt-BR.md)

# ps3xpad — Soporte para Nintendo Switch Pro Controller en PS3

[![CI](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml/badge.svg)](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml)
[![Donate](https://img.shields.io/badge/Donate-PayPal-00457C?logo=paypal&logoColor=white)](https://paypal.me/nopeman321)

`xpad.sprx` es un plugin VSH para PS3 (CFW / HFW con PS3HEN / webMAN MOD) que registra
mandos USB en el sistema mediante la interfaz LDD `cellUsbd`, de modo que los juegos y el XMB los ven
como mandos originales.

Este fork añade un driver completo y no bloqueante para el **Nintendo Switch Pro Controller
(USB VID:PID `057E:2009`)** —incluidos mandos de terceros que hablan el mismo protocolo,
como el 8BitDo Ultimate C en modo Switch— y reasigna sus botones frontales a la
**disposición de PlayStation**.

---

## Por qué existe este fork

El driver `xpad` original solo admitía mandos Xbox 360 / XInput. El soporte inicial para Switch Pro
en esta rama tenía tres defectos que hacían que el mando fuera inutilizable:

1. **Inicialización bloqueante.** La secuencia de inicialización se ejecutaba dentro del hilo de sondeo de 10 ms con
   `sys_timer_usleep()`, bloqueando el bombeo de entrada USB y provocando un deadlock en el endpoint.
   El mando nunca terminaba el handshake y dejaba de enviar informes.
2. **Subcomandos prematuros.** `register_ldd_controller()` y la ruta de refresco del LED
   enviaban subcomandos (`0x01`) por el pipe OUT *antes* de que hubieran terminado el handshake `0x80` y
   el cambio de modo. Esas escrituras fallaban con `-1` y dejaban `out_busy` atascado
   en `1`, lo que bloqueaba toda transferencia OUT posterior.
3. **Falta de limpieza al descargar.** Nunca se llamaba a `swpro_detach_all()` desde
   `xpadd_thread()` ni desde el rollback de `init_usb()`. Después de descargar el plugin, el kernel seguía manteniendo
   transferencias de interrupción que apuntaban a memoria liberada, lo que provocaba el cierre inesperado de la consola al montar una ISO
   o al recargar el plugin.

Los tres están corregidos aquí.

---

## Características

| Característica | Estado |
|---|---|
| Enumeración USB HID (`057E:2009`, modo Switch de 8BitDo) | ✅ |
| Dongle Bluetooth 5.3 inalámbrico (`0BDA:A729` Realtek, `0A12:0001`, `0A5C:21E8`) | ✅ |
| Cargador de firmware en el dongle para Realtek RTL8761BU (`0xFC20`) | ✅ |
| Máquina de estados de inicialización asíncrona (`0x80` → `0x03` → IMU → vibración → LED) | ✅ |
| Pila Bluetooth L2CAP (Signaling, HID Control e Interrupt) | ✅ |
| Decodificación completa del informe `0x30` / de la respuesta de subcomando `0x21` | ✅ |
| Alternativa con informe HID simple `0x3F` | ✅ |
| Palancas analógicas de 12 bits little-endian → ejes PS3 de 8 bits | ✅ |
| Disposición de los botones frontales de PlayStation | ✅ |
| Vibración (`0x10`) y LED de jugador (`0x30`) | ✅ |
| Keepalive Bluetooth y reconexión automática con almacenamiento persistente de la MAC | ✅ |
| Desconexión limpia, sin fugas de pipes al descargar | ✅ |

---

## Instalación

### PS3HEN + webMAN MOD (carga diferida obligatoria)

En **PS3HEN + webMAN MOD**, cargar `xpad.sprx` directamente desde `boot_plugins.txt` puede competir con la inicialización de HEN / VSH. **Debes** dejar solo `webftp_server.sprx` en `/dev_hdd0/boot_plugins.txt`:

```
/dev_hdd0/plugins/webftp_server.sprx
```

Y carga `xpad.sprx` de forma diferida desde `/dev_hdd0/autoexec.bat`:

```
wait xmb
wait 5
/vshplugin.ps3mapi?prx=/dev_hdd0/plugins/xpad.sprx&load_slot=3
```

### Modo con cable (USB)
1. Copia `xpad.sprx` en `/dev_hdd0/plugins/` de tu PS3.
2. Configura `/dev_hdd0/boot_plugins.txt` y `/dev_hdd0/autoexec.bat` como se muestra arriba (o añade `/dev_hdd0/plugins/xpad.sprx` a `boot_plugins.txt` en CFW estándar).
3. Reinicia la consola (o recarga en caliente mediante webMAN / PS3MAPI).

### Modo inalámbrico (dongle Bluetooth 5.3 Realtek RTL8761BU)
1. Copia `xpad.sprx` y `rtl8761bu_fw.bin` en `/dev_hdd0/plugins/` de tu PS3.
2. Conecta el dongle USB Bluetooth Realtek RTL8761BU a cualquier puerto USB de la PS3.
3. Enciende tu 8BitDo Ultimate C / mando Switch Pro (o mantén pulsado el botón de emparejamiento para el primer emparejamiento).
4. `xpad.sprx` cargará el firmware en el dongle en ~1.3s, descubrirá el mando automáticamente y se conectará de forma inalámbrica.
5. La dirección MAC aprendida del mando se guarda de forma persistente en `/dev_hdd0/plugins/xpad_bt_mac.bin` para reconectar al instante en futuros arranques.

> **No** cargues `xpad_game.sprx` desde `boot_plugins.txt`. Es un plugin del proceso de juego
> para reenviar la vibración y debe inyectarse por juego (webMAN → *Game Plugins*),
> no cargarse globalmente en VSH. Tenerlo en `boot_plugins.txt` es lo que causaba
> los cierres inesperados al montar imágenes ISO.

### Superposición en XMB (v1.4) y suplantación con PS3MAPI (v1.5)

- **Superposición en XMB (v1.4):** Dibuja una superposición de estado dentro del XMB (estado de conexión del mando, batería/LED y modo activo) mediante primitivas de dibujo de VSH, sin interferir con el renderizado de los juegos.
- **Suplantación con `SET_PROC_MEM` de PS3MAPI (v1.5):** Usa `SET_PROC_MEM` de PS3MAPI para parchear/suplantar las estructuras del mando en la memoria del juego de destino cuando es necesario, lo que permite que los juegos que evitan los hooks VSH estándar de `cellPad` reconozcan el mando sin problemas.

### Disposición de los botones

La disposición física del Pro Controller está girada respecto a la de PlayStation, así que el
driver asigna por **posición**, no por la letra de Nintendo:

| Posición física | Etiqueta de Nintendo | Botón de PS3 |
|---|---|---|
| Izquierda | Y | **Cuadrado** |
| Arriba    | X | **Triángulo** |
| Abajo     | B | **Cruz** |
| Derecha   | A | **Círculo** |
| —         | Home | **PS** |

Esto coincide con lo que espera un jugador al sujetar el mando: el botón frontal inferior es
Cruz y el de la derecha es Círculo.

---

## Notas sobre el protocolo

### Handshake USB (comandos `0x80`)

Se envían por el endpoint OUT de interrupción, en este orden, y cada uno depende de que el anterior
devuelva `CELL_OK`:

| Comando | Significado |
|---|---|
| `0x80 0x01` | Solicitar MAC / estado |
| `0x80 0x02` | Handshake 1 |
| `0x80 0x03` | Cambiar a velocidad de 3 Mbit/s |
| `0x80 0x02` | Handshake 2 (obligatorio tras el cambio de velocidad) |
| `0x80 0x04` | Forzar HID — desactiva el tiempo de espera interno de USB para que el mando no vuelva a Bluetooth |

`0x80 0x04` es obligatorio: sin él, el Pro Controller agota el tiempo de espera y abandona la sesión USB
a los pocos segundos.

### Subcomandos (informe `0x01`)

Informe de salida completo de 16 bytes:

```
[0]      0x01            report ID
[1]      counter & 0x0F  wraps 0x00..0x0F, echoed by the pad
[2..9]   rumble[8]       neutral = 00 01 40 40 00 01 40 40
[10]     subcommand
[11..]   arguments
```

Subcomandos usados durante la inicialización: `0x03` (modo de entrada `0x30` completo), `0x40` (activar IMU),
`0x48` (activar vibración), `0x30` (LED de jugador).

Consulta [SWITCH_PRO_PROTOCOL.md](SWITCH_PRO_PROTOCOL.md) para obtener la referencia completa.

### Informes de entrada

**`0x30` / `0x21` — informe completo** (49 bytes en el cable):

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

Los valores brutos de 12 bits se escalan al rango de 8 bits de la PS3 con una zona muerta de ±140 alrededor
del centro en 2048 y un recorrido útil de ±1400, y el eje Y se invierte:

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

**`0x3F` — HID simple** (12 bytes): botones en los bytes 1–2, interruptor HAT en el byte 3,
cuatro ejes de 16 bits little-endian en los bytes 4–11. Se decodifica como alternativa para mandos que nunca salen
del modo HID simple.

> **Nota sobre el orden de bytes.** Todos los campos multibyte se desempaquetan byte a byte con
> desplazamientos explícitos. Nunca conviertas el búfer USB a una estructura empaquetada en el PPU: es
> big-endian, y una lectura directa de la estructura devuelve valores con los bytes intercambiados en silencio.

### Limitación conocida: escalado de las palancas en `0x3F`

La rama `0x3F` lee un byte por eje (`readBuf[5]`, `[7]`, `[9]`, `[11]`) en lugar
de ensamblar el valor completo de 16 bits little-endian, por lo que las palancas en HID simple tienen una resolución
gruesa y un rango comprimido. Los mandos que completan la inicialización `0x30` (la ruta normal) no se ven afectados. Corregir esto requiere verificar en hardware la disposición de los ejes de `0x3F`,
así que se deja tal cual en vez de suponerla.

---

## Compilación

Requiere el Sony Cell SDK (toolchain de PPU) y `scetool`. El SDK es propietario y no puede ejecutarse en un runner de CI alojado,
así que la compilación del PRX sigue siendo un paso local. Las pruebas del protocolo del lado del host *sí* se ejecutan en CI (consulta `.github/workflows/ci.yml`).

```sh
CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh
```

Ejecuta las pruebas del protocolo (C11 puro, sin necesidad de hardware PS3):

```sh
make -C tests test
```

`tools/build_windows.sh` compila ambos plugins y después ejecuta `scetool` desde su propio
directorio (scetool resuelve su directorio de claves `data/` en relación con el *directorio de trabajo
actual*, así que invocarlo desde `src/` produce un SELF sin firmar).

Comprueba el resultado:

```sh
scetool -i src/xpad.sprx
```

Debes obtener `Category [SELF]`, `Encrypted [YES]` en todos los segmentos y
`Signature status: OK`.

### Estructura

| Ruta | Propósito |
|---|---|
| `src/main.c` | Driver VSH: registro LDD, bombeo USB, decodificación de informes |
| `src/libc.c` | Capas mínimas de compatibilidad con libc (`memcpy`, `strlen`, …) para el entorno PRX |
| `src/ControlStruct.h`, `src/xpad_rumble.h` | Tablas de mandos y codificación de la vibración |
| `game/xpad_game.c` | Plugin del proceso de juego: reenvía la vibración mediante una cola de eventos lv2 |
| `tools/build_windows.sh` | Script de compilación + firma |

---

## Depuración

El driver escribe un registro con marca de tiempo en `/dev_hdd0/plugins/xpad.log`
(rotado a `xpad_1.log` en cada arranque). Marcadores útiles:

```
Switch USB 0x80 cmd sent, result (code 0x00010000)
FIRST INPUT REPORT (16 bytes) for 057E:2009
81 01 00 03 28 E1 F7 D8 17 E4 00 00 00 00 00 00
Switch init: SET_MODE (0x30) sent
Switch init: ENABLE_IMU sent
Switch init: ENABLE_VIB sent
Switch init: DONE, player LED set to (code 0x00000001)
```

Una inicialización correcta llega a `DONE` en ~1.5 s desde la conexión. Si se detiene en
`SET_MODE`, el pipe OUT sigue ocupado por una escritura anterior.

---

## Créditos

Basado en [OsirisX/ps3xpad](https://github.com/OsirisX/ps3xpad). Los detalles del protocolo
se contrastaron con
[dekuNukem/Nintendo_Switch_Reverse_Engineering](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering)
y BetterJoy.

## Licencia

GPLv3 — consulta el proyecto original para ver el texto completo.
