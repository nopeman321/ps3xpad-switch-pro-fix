[English](README.md) | [Español](README.es.md) | **Português (Brasil)**

# ps3xpad — Suporte ao Nintendo Switch Pro Controller para PS3

[![CI](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml/badge.svg)](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml)

`xpad.sprx` é um plugin VSH para PS3 (CFW / HFW com PS3HEN / webMAN MOD) que registra
controles USB no sistema por meio da interface LDD `cellUsbd`, para que jogos e o XMB os
reconheçam como controles oficiais.

Este fork adiciona um driver completo e não bloqueante para o **Nintendo Switch Pro Controller
(USB VID:PID `057E:2009`)** — incluindo controles de terceiros que falam o mesmo protocolo,
como o 8BitDo Ultimate C no modo Switch — e remapeia seus botões frontais para o **layout PlayStation**.

---

## Por que este fork existe

O driver `xpad` original suportava apenas controles Xbox 360 / XInput. O suporte inicial ao
Switch Pro nesta árvore tinha três defeitos que tornavam o controle inutilizável:

1. **Inicialização bloqueante.** A sequência rodava dentro da thread de polling de 10 ms com
   `sys_timer_usleep()`, travando o loop USB e bloqueando o endpoint. O controle nunca
   concluía o handshake e parava de enviar relatórios.
2. **Subcomandos prematuros.** `register_ldd_controller()` e a atualização de LEDs enviavam
   subcomandos (`0x01`) no pipe OUT *antes* de o handshake `0x80` e a troca de modo
   terminarem. Essas escritas falhavam com `-1` e deixavam `out_busy` preso em `1`,
   bloqueando todas as transferências OUT seguintes.
3. **Limpeza ausente ao descarregar.** `swpro_detach_all()` nunca era chamada por
   `xpadd_thread()` nem no rollback de `init_usb()`. Após descarregar, o kernel mantinha
   transferências apontando para memória liberada, travando o console ao montar uma ISO ou
   recarregar o plugin.

Todos os três estão corrigidos aqui.

---

## Recursos

| Recurso | Status |
|---|---|
| Enumeração USB HID (`057E:2009`, modo Switch 8BitDo) | ✅ |
| Dongle sem fio Bluetooth 5.3 (`0BDA:A729` Realtek, `0A12:0001`, `0A5C:21E8`) | ✅ |
| Carregador de firmware Realtek RTL8761BU no dongle (`0xFC20`) | ✅ |
| Máquina de estados de init assíncrona (`0x80` → `0x03` → IMU → vibração → LED) | ✅ |
| Pilha Bluetooth L2CAP (Signaling, HID Control e Interrupt) | ✅ |
| Decodificação de relatório completo `0x30` / resposta `0x21` | ✅ |
| Fallback para relatório HID simples `0x3F` | ✅ |
| Analógicos 12-bit little-endian → eixos PS3 de 8 bits | ✅ |
| Layout de botões frontais PlayStation | ✅ |
| Vibração (`0x10`) com backoff `0x80110001` e LED de jogador (`0x30`) | ✅ |
| Alternância manual de spoofing DS3 segurando Capture (`0x0041`/`0x0048` em `libio.sprx`) | ✅ |
| Keepalive Bluetooth e reconexão automática com MAC persistente | ✅ |
| Desconexão limpa sem vazamento de pipes ao descarregar | ✅ |

---

## Instalação

### PS3HEN + webMAN MOD (carregamento adiado obrigatório)

No **PS3HEN + webMAN MOD**, carregar `xpad.sprx` diretamente em `boot_plugins.txt` pode
causar condição de corrida com a inicialização do HEN / VSH. **Mantenha apenas**
`webftp_server.sprx` em `/dev_hdd0/boot_plugins.txt`:

```
/dev_hdd0/plugins/webftp_server.sprx
```

E carregue `xpad.sprx` de forma adiada via `/dev_hdd0/autoexec.bat`:

```
wait xmb
wait 5
/vshplugin.ps3mapi?prx=/dev_hdd0/plugins/xpad.sprx&load_slot=3
```

### Evilnat 4.93 CFW (apenas uma entrada de carga — evitar dupla carga)

No **Evilnat 4.93 CFW**, carregue `xpad.sprx` de **apenas um lugar**: `/dev_hdd0/boot_plugins.txt` **ou** `/dev_hdd0/autoexec.bat`, **nunca ambos ao mesmo tempo**. A carga dupla faz o Cobra/webMAN MOD descarregar ou substituir o slot no boot (~2,6 s, registrado como `unload requested during phase: boot settle` no `xpad.log`).

A v2.2 inicia rápido (**3 s** de espera inicial + novas tentativas USBD), fica em silêncio total no XMB sem controle conectado (evitando erro de troféus `80022D03`, softlocks no criador de Memory Card PS1/PS2 e travamentos NTFS) e limita o registro integrado a **16** slots LDD no `cellUsbd`.

### Modo com fio (USB)
1. Copie `src/xpad.sprx` para `/dev_hdd0/plugins/xpad.sprx` no PS3.
2. Configure `/dev_hdd0/boot_plugins.txt` e `/dev_hdd0/autoexec.bat` conforme acima (PS3HEN: apenas `autoexec.bat` adiado; CFW: **um** dos dois, nunca ambos).
3. Reinicie o console (ou recarregue via webMAN / PS3MAPI).

### Modo sem fio (Dongle Bluetooth 5.3 Realtek RTL8761BU)
1. Copie `xpad.sprx` e `rtl8761bu_fw.bin` para `/dev_hdd0/plugins/` no PS3.
2. Conecte o dongle USB Bluetooth Realtek RTL8761BU em qualquer porta USB do PS3.
3. Ligue o controle 8BitDo Ultimate C / Switch Pro (ou segure o botão de pareamento na primeira vez).
4. O `xpad.sprx` enviará o firmware ao dongle em ~1,3 s, descobrirá o controle e conectará sem fio.
5. O endereço MAC aprendido é salvo em `/dev_hdd0/plugins/xpad_bt_mac.bin` para reconexão instantânea nas próximas inicializações.

> **Não** carregue `xpad_game.sprx` em `boot_plugins.txt` nem em `autoexec.bat`. Ele é um
> plugin de processo de jogo para encaminhar vibração e deve ser injetado por jogo
> (webMAN → *Game Plugins*), nunca globalmente no VSH. Colocá-lo em `boot_plugins.txt` causa
> travamentos ao montar imagens ISO.

### Overlay XMB (v1.4) e Spoofing PS3MAPI Unificado (v2.2)

- **Overlay XMB (v1.4+):** Exibe um menu sobreposto no XMB (estado do controle, modo ativo, vibração, giroscópio e `AUTO DS3 SPOOF`) usando primitivas VSH sem interferir nos jogos. Pressione **Capture** no XMB para abrir/fechar.
- **Spoofing DS3 unificado via PS3MAPI `SET_PROC_MEM` (`[MANUAL]` por padrão):** O spoofing automático vem **desativado por padrão** (zero chamadas syscall 8 no boot/montagem e `inject_thread` sob demanda). Você pode ativá-lo em `AUTO DS3 SPOOF` no overlay ou criando `/dev_hdd0/plugins/xpad_auto_spoof.txt`.
- **Atalhos manuais no jogo:** Após o jogo carregar, **segure Capture por ~1 segundo** (Switch Pro) **ou** pressione **`Start + Select + R3`** (XInput com/sem fio) / **`Plus + Minus + R3`** (Switch Pro `0x30`/`0x21`/`0x3F`) para **alternar ON/OFF** o spoofing DS3. Os OPDs originais são restaurados (fail-closed) e a cave do `EBOOT.BIN` fica em cache por PID para permitir reativação limpa (ex.: *Blur*).
- **Pipeline de busca (`v2.2`):** Via rápida PS3MAPI `0x0041` + `0x0048` (`libio.sprx`), com fallback automático para segmentos `PT_LOAD` executáveis do `EBOOT.BIN`, espaço PRX completo (`0x30000000..0x40000000`), faixa baixa (`0x00010000..0x10000000`) e assinatura relaxada de 6 palavras verificada por OPD.
- **Controles personalizados e overrides no `xpad_devices.txt`:** Listar um VID/PID integrado com um **`XTYPE` diferente** em `/dev_hdd0/plugins/xpad_devices.txt` substitui o driver integrado (ex.: `0x2dc8, 0x310b, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO`). `2DC8:3109` foi removido da tabela integrada para poupar slots LDD e evitar attach sem interface XInput; adicione-o explicitamente no `xpad_devices.txt` se necessário.
- **Status do `xpad_game.sprx` (experimental no PS3HEN):** `xpad_auto_inject.txt` vem **desativado por padrão**. `xpad_game.sprx` é necessário apenas para encaminhar vibração `cellPadSetActDirect()` a controles LDD e é **experimental no PS3HEN** — injetá-lo em jogos como *Blur* pode causar crash ou tela preta tanto com `make_fself` quanto com `SIGN_GAME_SCETOOL=1`. No PS3HEN, prefira `xpad.sprx` sem `xpad_game.sprx` se algum jogo travar.

### Mapeamento de botões

O layout físico do Pro Controller é rotacionado em relação ao do PlayStation, então o driver
mapeia por **posição**, não pela letra da Nintendo:

| Posição física | Rótulo Nintendo | Botão PS3 |
|---|---|---|
| Esquerda | Y | **Quadrado** |
| Cima     | X | **Triângulo** |
| Baixo    | B | **X (Cruz)** |
| Direita  | A | **Bola (Círculo)** |
| —        | Home | **PS** |

Isso corresponde ao que o jogador espera ao segurar o controle: o botão inferior é Cruz e o
direito é Círculo.

---

## Notas do protocolo

### Handshake USB (comandos `0x80`)

Enviados pelo endpoint interrupt OUT, nesta ordem, aguardando `CELL_OK` em cada um:

| Comando | Significado |
|---|---|
| `0x80 0x01` | Solicitar MAC / status |
| `0x80 0x02` | Handshake 1 |
| `0x80 0x03` | Mudar para baudrate 3 Mbit/s |
| `0x80 0x02` | Handshake 2 (obrigatório após a mudança de velocidade) |
| `0x80 0x04` | Force HID — desativa o timeout interno USB para não voltar ao Bluetooth |

`0x80 0x04` é obrigatório: sem ele o Pro Controller encerra a sessão USB após alguns segundos.

### Subcomandos (relatório `0x01`)

Relatório de saída completo de 16 bytes:

```
[0]      0x01            report ID
[1]      counter & 0x0F  gira 0x00..0x0F, retornado pelo controle
[2..9]   rumble[8]       neutral = 00 01 40 40 00 01 40 40
[10]     subcommand
[11..]   arguments
```

Subcomandos usados no init: `0x03` (modo completo `0x30`), `0x40` (ativar IMU),
`0x48` (ativar vibração), `0x30` (LEDs de jogador).

Consulte [SWITCH_PRO_PROTOCOL.md](SWITCH_PRO_PROTOCOL.md) para a referência completa.

### Relatórios de entrada

**`0x30` / `0x21` — relatório completo** (49 bytes):

| Byte(s) | Campo |
|---|---|
| 3 | Grupo direito: `Y=0x01 X=0x02 B=0x04 A=0x08 R=0x40 ZR=0x80` |
| 4 | Compartilhados: `MINUS=0x01 PLUS=0x02 RSTICK=0x04 LSTICK=0x08 HOME=0x10 CAPTURE=0x20` |
| 5 | Grupo esquerdo: `DOWN=0x01 UP=0x02 RIGHT=0x04 LEFT=0x08 L=0x40 ZL=0x80` |
| 6..8 | Analógico esquerdo, 12-bit LE |
| 9..11 | Analógico direito, 12-bit LE |

```c
lx =  buf[6]        | ((buf[7] & 0x0F) << 8);
ly = (buf[7] >> 4)  |  (buf[8]        << 4);
rx =  buf[9]        | ((buf[10] & 0x0F) << 8);
ry = (buf[10] >> 4) |  (buf[11]       << 4);
```

Os valores de 12 bits são escalados para 8 bits com deadzone ±140 ao redor de 2048, curso útil
±1400 e inversão do eixo Y:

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

**`0x3F` — HID simples** (12 bytes): botões nos bytes 1–2, HAT no byte 3 e quatro eixos
16-bit LE nos bytes 4–11. Usado como fallback para controles que permanecem no modo simples.

> **Nota de endianness.** Todos os campos multibyte são desempacotados byte a byte com shifts
> explícitos. Nunca faça cast do buffer USB para um struct packed na PPU: ela é big-endian e
> uma leitura direta retorna bytes invertidos.

---

## Compilação

Requer o Sony Cell SDK (toolchain PPU) e `scetool`. Como o SDK é proprietário e não pode rodar
no CI público, a compilação do PRX é local. Os testes de protocolo no host rodam no CI (veja
`.github/workflows/ci.yml`).

```sh
CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh
```

Execute os testes de protocolo (C99/C11 puro, sem precisar do PS3):

```sh
make -C tests test
```

`tools/build_windows.sh` compila ambos os plugins e executa `scetool` a partir de seu próprio
diretório (o `scetool` resolve `data/` relativo ao *diretório atual*; chamá-lo de `src/` gera
um SELF sem assinatura).

Verifique o resultado:

```sh
scetool -i src/xpad.sprx
scetool -i game/xpad_game.sprx
```

Para `src/xpad.sprx`, você deve ver `Category [SELF]`, `Encrypted [YES]` em todos os segmentos e
`Signature status: OK`.

Para `game/xpad_game.sprx`, `tools/build_windows.sh` usa `make_fself` por padrão
(`Key Revision [DEBUG]`). Para gerar uma cópia `scetool -5 APP` (`Encrypted [YES]`):

```sh
SIGN_GAME_SCETOOL=1 CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh
```

> **Binários autoritativos:** Use sempre `src/xpad.sprx` e `game/xpad_game.sprx`.
> Os binários legados `xpad.sprx` e `xpad_game.sprx` na raiz permanecem intactos até
> confirmação explícita para removê-los.

### Estrutura

| Caminho | Finalidade |
|---|---|
| `src/main.c` | Driver VSH: registro LDD, loops USB, decodificação, DS3 spoof |
| `src/bt_dongle.c` | Dongle Bluetooth 5.3 HCI/ACL/L2CAP e carregador RTL8761BU |
| `src/xmb_ui.c` | Interface overlay no XMB |
| `src/libc.c` | Shims mínimos de libc (`memcpy`, `strlen`, …) para o ambiente PRX |
| `src/ControlStruct.h`, `src/xpad_rumble.h` | Tabelas de controles e codificação de vibração |
| `game/xpad_game.c` | Plugin de jogo: encaminha vibração via fila de eventos lv2 |
| `tools/build_windows.sh` | Script de compilação e assinatura |

---

## Depuração

O driver grava um log com timestamps em `/dev_hdd0/plugins/xpad.log` (rotacionado para
`xpad.log.1` e `xpad.log.2` a cada boot). Marcadores úteis:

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

Uma inicialização saudável chega a `DONE` em ~1,5 s. Se parar em `SET_MODE`, o pipe OUT ainda
está ocupado por uma escrita anterior.

---

## Apoiar o projeto

Se este projeto for útil para você, pode apoiar seu desenvolvimento aqui: https://paypal.me/nopeman321

---

## Créditos

Baseado em [OsirisX/ps3xpad](https://github.com/OsirisX/ps3xpad). Detalhes do protocolo
conferidos em
[dekuNukem/Nintendo_Switch_Reverse_Engineering](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering)
e BetterJoy.

## Licença

GPLv3 — consulte o projeto original para o texto completo.
