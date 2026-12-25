[English](README.md) | [Español](README.es.md) | **Português (Brasil)**

# ps3xpad — Suporte ao Nintendo Switch Pro Controller no PS3

[![CI](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml/badge.svg)](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml)
[![Donate](https://img.shields.io/badge/Donate-PayPal-00457C?logo=paypal&logoColor=white)](https://paypal.me/nopeman321)

`xpad.sprx` é um plugin VSH para PS3 (CFW / HFW com PS3HEN / webMAN MOD) que registra
controles USB no sistema por meio da interface LDD `cellUsbd`, para que os jogos e o XMB os vejam
como controles originais.

Este fork adiciona um driver completo e não bloqueante para o **Nintendo Switch Pro Controller
(USB VID:PID `057E:2009`)** — incluindo controles de terceiros que falam o mesmo protocolo,
como o 8BitDo Ultimate C no modo Switch — e remapeia seus botões frontais para o
**layout do PlayStation**.

---

## Por que este fork existe

O driver `xpad` original só suportava controles Xbox 360 / XInput. O suporte inicial ao Switch Pro
nesta árvore tinha três defeitos que tornavam o controle inutilizável:

1. **Inicialização bloqueante.** A sequência de inicialização rodava dentro da thread de polling de 10 ms com
   `sys_timer_usleep()`, travando o bombeamento de entrada USB e causando deadlock no endpoint.
   O controle nunca terminava o handshake e parava de enviar relatórios.
2. **Subcomandos prematuros.** `register_ldd_controller()` e o caminho de atualização do LED
   enviavam subcomandos (`0x01`) pelo pipe OUT *antes* de o handshake `0x80` e a
   troca de modo terem sido concluídos. Essas gravações falhavam com `-1` e deixavam `out_busy` preso
   em `1`, o que bloqueava toda transferência OUT posterior.
3. **Falta de limpeza ao descarregar.** `swpro_detach_all()` nunca era chamado em
   `xpadd_thread()` nem no rollback de `init_usb()`. Depois de descarregar o plugin, o kernel continuava com
   transferências de interrupção apontando para memória liberada, o que derrubava o console ao montar uma ISO
   ou ao recarregar o plugin.

Os três estão corrigidos aqui.

---

## Recursos

| Recurso | Status |
|---|---|
| Enumeração USB HID (`057E:2009`, modo Switch do 8BitDo) | ✅ |
| Dongle Bluetooth 5.3 sem fio (`0BDA:A729` Realtek, `0A12:0001`, `0A5C:21E8`) | ✅ |
| Carregador de firmware no dongle para Realtek RTL8761BU (`0xFC20`) | ✅ |
| Máquina de estados de inicialização assíncrona (`0x80` → `0x03` → IMU → vibração → LED) | ✅ |
| Pilha Bluetooth L2CAP (Signaling, HID Control e Interrupt) | ✅ |
| Decodificação completa do relatório `0x30` / da resposta de subcomando `0x21` | ✅ |
| Fallback para relatório HID simples `0x3F` | ✅ |
| Sticks analógicos de 12 bits little-endian → eixos PS3 de 8 bits | ✅ |
| Layout dos botões frontais do PlayStation | ✅ |
| Vibração (`0x10`) e LED de jogador (`0x30`) | ✅ |
| Keepalive Bluetooth e reconexão automática com armazenamento persistente de MAC | ✅ |
| Desconexão limpa, sem pipes vazados ao descarregar | ✅ |

---

## Instalação

### PS3HEN + webMAN MOD (carregamento adiado obrigatório)

No **PS3HEN + webMAN MOD**, carregar `xpad.sprx` diretamente de `boot_plugins.txt` pode competir com a inicialização do HEN / VSH. Você **deve** manter apenas `webftp_server.sprx` em `/dev_hdd0/boot_plugins.txt`:

```
/dev_hdd0/plugins/webftp_server.sprx
```

E carregue `xpad.sprx` de forma adiada a partir de `/dev_hdd0/autoexec.bat`:

```
wait xmb
wait 5
/vshplugin.ps3mapi?prx=/dev_hdd0/plugins/xpad.sprx&load_slot=3
```

### Modo com fio (USB)
1. Copie `xpad.sprx` para `/dev_hdd0/plugins/` no seu PS3.
2. Configure `/dev_hdd0/boot_plugins.txt` e `/dev_hdd0/autoexec.bat` como mostrado acima (ou adicione `/dev_hdd0/plugins/xpad.sprx` a `boot_plugins.txt` em CFW padrão).
3. Reinicie o console (ou faça hot-reload via webMAN / PS3MAPI).

### Modo sem fio (dongle Bluetooth 5.3 Realtek RTL8761BU)
1. Copie `xpad.sprx` e `rtl8761bu_fw.bin` para `/dev_hdd0/plugins/` no seu PS3.
2. Conecte o dongle USB Bluetooth Realtek RTL8761BU a qualquer porta USB do PS3.
3. Ligue seu 8BitDo Ultimate C / controle Switch Pro (ou segure o botão de pareamento para o primeiro pareamento).
4. `xpad.sprx` enviará o firmware ao dongle em ~1.3s, descobrirá o controle automaticamente e se conectará sem fio.
5. O endereço MAC aprendido do controle é salvo de forma persistente em `/dev_hdd0/plugins/xpad_bt_mac.bin` para reconexão instantânea em inicializações futuras.

> **Não** carregue `xpad_game.sprx` em `boot_plugins.txt`. Ele é um plugin do processo do jogo
> para encaminhamento da vibração e deve ser injetado por jogo (webMAN → *Game Plugins*),
> não carregado globalmente no VSH. Tê-lo em `boot_plugins.txt` é o que causava
> os travamentos ao montar imagens ISO.

### Overlay no XMB (v1.4) e spoofing com PS3MAPI (v1.5)

- **Overlay no XMB (v1.4):** Renderiza um overlay de status dentro do XMB (estado de conexão do controle, bateria/LEDs e modo ativo) usando primitivas de desenho do VSH, sem interferir na renderização dos jogos.
- **Spoofing com `SET_PROC_MEM` do PS3MAPI (v1.5):** Usa `SET_PROC_MEM` do PS3MAPI para aplicar patch/falsificar estruturas de controle na memória do jogo de destino quando necessário, permitindo que jogos que ignoram os hooks VSH padrão de `cellPad` reconheçam o controle corretamente.

### Layout dos botões

O layout físico do Pro Controller é girado em relação ao do PlayStation, então o
driver mapeia por **posição**, não pela letra da Nintendo:

| Posição física | Rótulo da Nintendo | Botão do PS3 |
|---|---|---|
| Esquerda | Y | **Quadrado** |
| Cima     | X | **Triângulo** |
| Baixo    | B | **X** |
| Direita  | A | **Círculo** |
| —        | Home | **PS** |

Isso corresponde ao que o jogador espera ao segurar o controle: o botão frontal de baixo é
X e o da direita é Círculo.

---

## Notas sobre o protocolo

### Handshake USB (comandos `0x80`)

Enviados no endpoint OUT de interrupção, nesta ordem, cada um condicionado a que o anterior retorne `CELL_OK`:

| Comando | Significado |
|---|---|
| `0x80 0x01` | Solicitar MAC / status |
| `0x80 0x02` | Handshake 1 |
| `0x80 0x03` | Mudar para baudrate de 3 Mbit/s |
| `0x80 0x02` | Handshake 2 (obrigatório após a mudança de baudrate) |
| `0x80 0x04` | Forçar HID — desabilita o timeout USB interno para que o controle não volte para Bluetooth |

`0x80 0x04` é obrigatório: sem ele, o Pro Controller estoura o timeout e encerra a sessão USB
após alguns segundos.

### Subcomandos (relatório `0x01`)

Relatório de saída completo de 16 bytes:

```
[0]      0x01            report ID
[1]      counter & 0x0F  wraps 0x00..0x0F, echoed by the pad
[2..9]   rumble[8]       neutral = 00 01 40 40 00 01 40 40
[10]     subcommand
[11..]   arguments
```

Subcomandos usados durante a inicialização: `0x03` (modo de entrada `0x30` completo), `0x40` (habilitar IMU),
`0x48` (habilitar vibração), `0x30` (LEDs de jogador).

Consulte [SWITCH_PRO_PROTOCOL.md](SWITCH_PRO_PROTOCOL.md) para a referência completa.

### Relatórios de entrada

**`0x30` / `0x21` — relatório completo** (49 bytes no fio):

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

Os valores brutos de 12 bits são escalados para o intervalo de 8 bits do PS3 com uma zona morta de ±140 em torno
do centro em 2048 e curso útil de ±1400, e o eixo Y é invertido:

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

**`0x3F` — HID simples** (12 bytes): botões nos bytes 1–2, HAT switch no byte 3,
quatro eixos de 16 bits little-endian nos bytes 4–11. Decodificado como fallback para controles que nunca saem
do modo HID simples.

> **Observação sobre endianness.** Todos os campos multibyte são desempacotados byte a byte com
> shifts explícitos. Nunca faça cast do buffer USB para uma struct empacotada no PPU — ele é
> big-endian, e uma leitura direta da struct retorna silenciosamente valores com bytes trocados.

### Limitação conhecida: escala dos sticks em `0x3F`

O ramo `0x3F` lê um byte por eixo (`readBuf[5]`, `[7]`, `[9]`, `[11]`) em vez
de montar o valor completo de 16 bits little-endian, então os sticks em HID simples têm resolução
grosseira e intervalo comprimido. Controles que concluem a inicialização `0x30` (o caminho normal) não são afetados. Corrigir isso exige verificação em hardware do layout dos eixos de `0x3F`,
então fica como está em vez de ser adivinhado.

---

## Compilação

Requer o Sony Cell SDK (toolchain de PPU) e o `scetool`. O SDK é proprietário e não pode rodar em um runner de CI hospedado,
então a compilação do PRX continua sendo uma etapa local. Os testes de protocolo do lado host *rodam* na CI (veja `.github/workflows/ci.yml`).

```sh
CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh
```

Rode os testes de protocolo (C11 puro, sem necessidade de hardware PS3):

```sh
make -C tests test
```

`tools/build_windows.sh` compila ambos os plugins e depois executa o `scetool` a partir do próprio
diretório (o scetool resolve seu diretório de chaves `data/` em relação ao *diretório de trabalho
atual*, então invocá-lo a partir de `src/` produz um SELF não assinado).

Verifique o resultado:

```sh
scetool -i src/xpad.sprx
```

Você quer ver `Category [SELF]`, `Encrypted [YES]` em todos os segmentos e
`Signature status: OK`.

### Estrutura

| Caminho | Finalidade |
|---|---|
| `src/main.c` | Driver VSH: registro LDD, bombeamento USB, decodificação de relatórios |
| `src/libc.c` | Camadas mínimas de compatibilidade com libc (`memcpy`, `strlen`, …) para o ambiente PRX |
| `src/ControlStruct.h`, `src/xpad_rumble.h` | Tabelas de controles e codificação de vibração |
| `game/xpad_game.c` | Plugin do processo do jogo: encaminha vibração por uma fila de eventos lv2 |
| `tools/build_windows.sh` | Script de compilação + assinatura |

---

## Depuração

O driver grava um log com timestamp em `/dev_hdd0/plugins/xpad.log`
(rotacionado para `xpad_1.log` em cada inicialização). Marcadores úteis:

```
Switch USB 0x80 cmd sent, result (code 0x00010000)
FIRST INPUT REPORT (16 bytes) for 057E:2009
81 01 00 03 28 E1 F7 D8 17 E4 00 00 00 00 00 00
Switch init: SET_MODE (0x30) sent
Switch init: ENABLE_IMU sent
Switch init: ENABLE_VIB sent
Switch init: DONE, player LED set to (code 0x00000001)
```

Uma inicialização saudável chega a `DONE` em ~1.5 s após a conexão. Se parar em
`SET_MODE`, o pipe OUT ainda está ocupado por uma gravação anterior.

---

## Créditos

Baseado em [OsirisX/ps3xpad](https://github.com/OsirisX/ps3xpad). Os detalhes do protocolo
foram conferidos com
[dekuNukem/Nintendo_Switch_Reverse_Engineering](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering)
e BetterJoy.

## Licença

GPLv3 — veja o projeto original para o texto completo.
