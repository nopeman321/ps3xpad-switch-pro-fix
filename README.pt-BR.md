[English](README.md) | [Español](README.es.md) | **Português (Brasil)**

# ps3xpad — Suporte ao Nintendo Switch Pro Controller e Bluetooth para PS3

[![CI](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml/badge.svg)](https://github.com/nopeman321/ps3xpad-switch-pro-fix/actions/workflows/ci.yml)
[![Donate](https://img.shields.io/badge/Donate-PayPal-00457C?logo=paypal&logoColor=white)](https://paypal.me/nopeman321)

`xpad.sprx` é um plugin VSH para PS3 (CFW Evilnat / Cobra e HFW com PS3HEN + webMAN MOD) que registra controles USB e Bluetooth de terceiros pela interface LDD `cellUsbd` do PS3, fazendo o XMB e os jogos os reconhecerem como controles oficiais de PS3.

Este fork adiciona um driver completo e não bloqueante para o **Nintendo Switch Pro Controller (`057E:2009`)** e controles compatíveis em modo Switch (8BitDo Ultimate C, Pro 2/3, Mobapad, Voyee, etc.), **suporte sem fio via dongle Bluetooth 5.3** (carregador de firmware Realtek RTL8761BU + pilha L2CAP HID), um **overlay de configuração no XMB**, **SIXAXIS / mira por giroscópio** e **spoofing DS3 manual dentro dos jogos** — mantendo também o suporte a XInput com fio, dongles 2.4 GHz e receptor sem fio do Xbox 360.

---

## Índice

- [Novidades da v2.2](#novidades-da-v22)
- [Por que este fork existe](#por-que-este-fork-existe)
- [Recursos e hardware suportado](#recursos-e-hardware-suportado)
- [Arquivos do plugin](#arquivos-do-plugin)
- [Instalação](#instalação)
  - [PS3HEN + webMAN MOD (somente carga adiada)](#ps3hen--webman-mod-somente-carga-adiada)
  - [Evilnat 4.93 / Cobra CFW (apenas uma entrada de carga)](#evilnat-493--cobra-cfw-apenas-uma-entrada-de-carga)
  - [Modo com fio (USB)](#modo-com-fio-usb)
  - [Modo sem fio (Dongle Bluetooth 5.3)](#modo-sem-fio-dongle-bluetooth-53)
  - [Nota importante sobre `xpad_game.sprx`](#nota-importante-sobre-xpad_gamesprx)
- [Overlay no XMB](#overlay-no-xmb)
- [Spoofing DS3 manual](#spoofing-ds3-manual)
- [Controles personalizados e overrides no `xpad_devices.txt`](#controles-personalizados-e-overrides-no-xpad_devicestxt)
- [Mapeamento de botões e giroscópio / SIXAXIS](#mapeamento-de-botões-e-giroscópio--sixaxis)
- [Solução de problemas e perguntas frequentes](#solução-de-problemas-e-perguntas-frequentes)
- [Notas do protocolo](#notas-do-protocolo)
- [Compilar do código-fonte e testes](#compilar-do-código-fonte-e-testes)
- [Apoiar o projeto](#apoiar-o-projeto)
- [Créditos e licença](#créditos-e-licença)

---

## Novidades da v2.2

A v2.2 foca em **estabilidade no Evilnat 4.93 CFW e no PS3HEN**, corrigindo travamentos, pressão de memória no VSH, tabela LDD cheia e problemas de Bluetooth/vibração reportados nas issues `#4`, `#5`, `#6`, `#7` e `#8`:

- **Uso de RAM bem menor no VSH:** A seção RW `.data + .bss` caiu **~57%** (de ~22 KB para ~9,5 KB), as stacks PPU foram reduzidas de 96 KB no total para **12 KB ativos** em repouso, e os buffers temporários de busca do spoof só são alocados durante a alternância manual e liberados logo em seguida.
- **Silêncio total em repouso no XMB:** Sem controle conectado e com o overlay fechado, o plugin não chama `is_in_xmb()`, não consulta status de controle nem fila de vibração, não dispara nenhuma syscall 8 e dorme 50 ms por ciclo. Corrige o softlock no criador de Memory Card interno de PS1/PS2 (`#8`) e interferências ao montar ISOs NTFS (`#5`).
- **Spoofing DS3 apenas manual e one-shot:** O modo automático foi removido por completo para nunca haver chamadas syscall 8 em segundo plano durante o boot do jogo, montagem de ISO ou inicialização de troféus. Ao acionar manualmente no jogo, `inject_thread` roda em one-shot e encerra imediatamente.
- **Busca mais rápida de `cellPadGetInfo2` + reutilização da cave:** Usa primeiro a via rápida PS3MAPI `0x0041` + `0x0048` (`libio.sprx`) e cai automaticamente para segmentos `PT_LOAD` do `EBOOT.BIN`, espaço PRX completo, faixa baixa e assinatura relaxada verificada por OPD. Também faz cache da cave `.text` do EBOOT por PID para que alternar **ON → OFF → ON** funcione sem erro (corrige *Blur*).
- **Novos combos manuais:** Funciona segurando **Capture (~1 s)** no Switch Pro, **`Plus + Minus + R3`** no Switch Pro (`0x30`/`0x21`/`0x3F`) e **`Start + Select + R3`** em controles XInput com/sem fio.
- **Limite de 16 slots LDD integrados e overrides no `xpad_devices.txt`:** O registro integrado é limitado a 16 slots para deixar folga a outros plugins e acabar com avisos `0x801100FF` de tabela cheia. Listar um VID:PID integrado com outro `XTYPE` no `xpad_devices.txt` substitui o driver padrão (útil para 8BitDo Pro 3 `2DC8:310B` em modo Switch). `2DC8:3109` foi removido da tabela integrada para evitar attach morto.
- **Boot rápido (3 s) e diagnóstico de descarga precoce:** A espera inicial caiu de 10 s para **3 s**, erros na criação de thread são tratados corretamente e o `xpad.log` agora registra em qual fase o plugin estava caso o CFW/webMAN o descarregue cedo (`#7`).
- **Vibração sem engasgos e pilha Bluetooth reforçada:** A saída USB/BT adiada roda fora de `xpad_mutex` e fora de callbacks do `cellUsbd`, mutar a vibração não envia mais pacotes USB neutros à toa, os logs de `0x80110001` têm teto vitalício e o keepalive Bluetooth só dispara quando a fila ACL TX está livre.

---

## Por que este fork existe

O `ps3xpad` original só lidava com controles Xbox 360 / XInput. As primeiras tentativas de suporte ao Switch Pro tinham três bugs graves que tornavam o controle inutilizável:

1. **Inicialização bloqueante:** O handshake USB rodava dentro da thread de polling de 10 ms com `sys_timer_usleep()`, travando a leitura de entradas e bloqueando o endpoint antes de terminar a inicialização.
2. **Subcomandos prematuros:** `register_ldd_controller()` e o LED enviavam subcomandos `0x01` no pipe OUT *antes* de concluir o handshake `0x80` e a troca de modo. Essas escritas falhavam com `-1` e deixavam `out_busy` travado em `1`, bloqueando qualquer envio futuro.
3. **Limpeza ausente ao descarregar:** `swpro_detach_all()` nunca era chamada ao descarregar ou no rollback de `init_usb()`, deixando transferências do kernel apontando para memória liberada e travando o console ao montar ISOs ou recarregar o plugin.

Os três foram reescritos do zero aqui.

---

## Recursos e hardware suportado

| Recurso | Status |
|---|---|
| Nintendo Switch Pro USB (`057E:2009`) e controles de terceiros em modo Switch | ✅ |
| Dongles USB Bluetooth 5.3 (`0BDA:A729` Realtek, `0A12:0001` CSR, `0A5C:21E8` Broadcom) | ✅ |
| Carregador de firmware Realtek RTL8761BU (`0xFC20`, `/dev_hdd0/plugins/rtl8761bu_fw.bin`) | ✅ |
| Máquina de estados de init não bloqueante (`0x80` → `0x03` → IMU → vibração → LED) | ✅ |
| Pilha Bluetooth L2CAP (Signaling, HID Control e Interrupt) + reconexão por MAC salvo | ✅ |
| Relatório completo Switch `0x30` / resposta `0x21` + fallback HID simples `0x3F` | ✅ |
| Analógicos 12-bit little-endian → eixos PS3 de 8 bits com deadzone | ✅ |
| Movimento SIXAXIS nativo + mira opcional por giroscópio no analógico direito | ✅ |
| Layout frontal posicional PlayStation (padrão) ou layout Nintendo A/B | ✅ |
| Opção para trocar `L1/R1 <-> L2/R2` | ✅ |
| Controles XInput com fio, dongles 2.4 GHz XInput (8BitDo, GameSir, Logitech), receptor Xbox 360 | ✅ |
| Overlay de configurações no XMB (botão `Capture`) | ✅ |
| Spoofing DS3 manual one-shot (`Capture` 1 s, `Start+Select+R3`, `Plus+Minus+R3`) | ✅ |
| Cache de cave do EBOOT por PID + restauração fail-closed dos OPDs | ✅ |
| VID/PID personalizados e overrides de `XTYPE` via `xpad_devices.txt` | ✅ |
| Desconexão e descarga limpa sem vazamento de pipes USB | ✅ |

### Prioridade de registro LDD integrado (limite de 16 slots)

O `cellUsbd` do PS3 aceita apenas cerca de ~22 drivers LDD extras no sistema inteiro. Para deixar margem a outros plugins (e evitar `0x801100FF` de tabela cheia), a v2.2 limita os registros integrados a **16 slots** nesta ordem:

1. **Dongles Bluetooth (3):** `0BDA:A729` (Realtek RTL8761BU), `0A12:0001` (CSR8510), `0A5C:21E8` (Broadcom BCM20702)
2. **Switch Pro USB (1):** `057E:2009` (Nintendo Switch Pro Controller)
3. **Suas entradas em `/dev_hdd0/plugins/xpad_devices.txt`** (até 24 entradas extras; também substitui o driver integrado quando você escolhe outro `XTYPE`)
4. **Receptores sem fio Xbox 360 da Microsoft (2):** `045E:0291`, `045E:0719`
5. **Principais controles XInput com fio / 2.4 GHz (slots restantes):** Xbox 360 com fio (`045E:028E`), Logitech F310/F510/F710/Chillstream, 8BitDo Ultimate 2C/2/Pro 2/SN30 Pro (`2DC8:301C`, `3106`, `310A`, `310B`, `6001`), GameSir T4 Kaleid / Nova 2 Lite, etc.

Se um controle XInput mais antigo ficar fora dos 16 slots integrados, basta adicionar a linha dele no `xpad_devices.txt` para registrá-lo antes da lista padrão.

---

## Arquivos do plugin

Todos os arquivos ficam em `/dev_hdd0/plugins/` no PS3:

| Arquivo | Obrigatório? | Função |
|---|---|---|
| `xpad.sprx` | **Sim** | Plugin VSH principal (use sempre `src/xpad.sprx` ou o arquivo da release). |
| `rtl8761bu_fw.bin` | Só com dongle BT 5.3 Realtek | Firmware enviado automaticamente ao dongle `0BDA:A729` ao conectar (~1,3 s). |
| `xpad_devices.txt` | Opcional | Adicionar VID/PID extras ou substituir o `XTYPE` de um dispositivo integrado. |
| `xpad_bt_mac.bin` | Criado automaticamente | Salva o MAC do controle Bluetooth pareado para reconexão imediata. Apague para parear outro controle do zero. |
| `xpad_game.sprx` | Opcional (**experimental no PS3HEN**) | Plugin de processo de jogo para encaminhar vibração `cellPadSetActDirect()` a controles LDD. **Nunca** carregue em `boot_plugins.txt` ou `autoexec.bat`. |
| `xpad_auto_inject.txt` | Opcional (desligado por padrão) | Arquivo vazio que ativa a autoinjeção do `xpad_game.sprx`. Deixe apagado, a menos que queira testar no CFW. |
| `xpad.log` / `.1` / `.2` | Criados automaticamente | Log com timestamps, rotacionado a cada boot para preservar os últimos 2 boots se ocorrer travamento. |

---

## Instalação

### PS3HEN + webMAN MOD (somente carga adiada)

No **PS3HEN + webMAN MOD**, **não** coloque `xpad.sprx` no `boot_plugins.txt` — carregar cedo demais pode conflitar com a inicialização do HEN / VSH.

1. Copie `xpad.sprx` (e `rtl8761bu_fw.bin` se usar dongle BT Realtek, mais `xpad_devices.txt` se precisar) para `/dev_hdd0/plugins/`.
2. Deixe **somente** `webftp_server.sprx` em `/dev_hdd0/boot_plugins.txt`:

```text
/dev_hdd0/plugins/webftp_server.sprx
```

3. Carregue `xpad.sprx` de forma adiada via `/dev_hdd0/autoexec.bat`:

```text
wait xmb
wait 5
/vshplugin.ps3mapi?prx=/dev_hdd0/plugins/xpad.sprx&load_slot=3
```

4. Reinicie o PS3 e ative o HEN. Após ~5 s no XMB + 3 s de espera USB, o `xpad.sprx` estará ativo.

### Evilnat 4.93 / Cobra CFW (apenas uma entrada de carga)

No **Evilnat 4.93 / Cobra CFW**, carregue `xpad.sprx` em **apenas um lugar**: `/dev_hdd0/boot_plugins.txt` **ou** `/dev_hdd0/autoexec.bat`, **nunca ambos**.

Se estiver nos dois arquivos, o Cobra e o webMAN MOD disputam o slot e descarregam o `xpad.sprx` ~2,6 segundos após o boot (aparece `unload requested during phase: boot settle` no `xpad.log`).

- **Opção A (`/dev_hdd0/boot_plugins.txt`):**
  ```text
  /dev_hdd0/plugins/webftp_server.sprx
  /dev_hdd0/plugins/xpad.sprx
  ```
  *(Garanta que `/dev_hdd0/autoexec.bat` NÃO carregue o `xpad.sprx` também.)*

- **Opção B (`/dev_hdd0/autoexec.bat` via webMAN MOD):**
  Remova `xpad.sprx` do `boot_plugins.txt` e use o mesmo bloco `autoexec.bat` mostrado na seção do PS3HEN.

### Modo com fio (USB)

1. Instale `xpad.sprx` seguindo os passos de PS3HEN ou CFW acima.
2. Reinicie o console (ou carregue pelo webMAN MOD / PS3MAPI).
3. Conecte seu Switch Pro (ou controle 8BitDo / XInput) em qualquer porta USB do PS3.
4. Aguarde ~1,5 s até concluir o handshake — o LED de jogador acende e aparece uma notificação no XMB com o nome do controle e a porta.

### Modo sem fio (Dongle Bluetooth 5.3)

1. Copie `xpad.sprx` e `rtl8761bu_fw.bin` para `/dev_hdd0/plugins/`.
2. Plugue o dongle USB Bluetooth (ex.: Realtek RTL8761BU `0BDA:A729`) em uma porta USB do PS3.
3. Aguarde alguns segundos para o firmware carregar (~1,3 s).
4. **Primeira vez:** coloque seu Switch Pro / 8BitDo Ultimate C (modo Switch) em modo de pareamento (segure o botão pequeno de sync até os LEDs piscarem em sequência). O `xpad.sprx` vai encontrá-lo, conectar via L2CAP e salvar o MAC em `/dev_hdd0/plugins/xpad_bt_mac.bin`.
5. **Próximos boots:** basta ligar o controle normalmente e ele reconecta sozinho pelo MAC salvo.
6. Para parear outro controle depois, escolha **`RESCAN BT DONGLE`** no overlay do XMB ou apague `/dev_hdd0/plugins/xpad_bt_mac.bin`.

### Nota importante sobre `xpad_game.sprx`

> **Nunca** adicione `xpad_game.sprx` no `/dev_hdd0/boot_plugins.txt` nem no `/dev_hdd0/autoexec.bat`. Ele é um PRX de **processo de jogo** (serve apenas para encaminhar vibração `cellPadSetActDirect()` a controles LDD), não um plugin VSH. Carregá-lo no VSH quebra a montagem de ISOs.

`xpad_auto_inject.txt` vem **desligado por padrão**, e `xpad_game.sprx` é **experimental no PS3HEN**: injetá-lo em certos jogos (como *Blur*) pode causar crash ou tela preta no PS3HEN tanto com `make_fself` quanto com `scetool`. Se algum jogo travar ao injetar `xpad_game.sprx`, use apenas `xpad.sprx` (sem `xpad_auto_inject.txt`).

---

## Overlay no XMB

Pressione **Capture** no XMB para abrir ou fechar o overlay. Ele só desenha no XMB, pausa o menu de forma limpa enquanto aberto e fica totalmente inativo quando fechado (zero chamadas a `is_in_xmb()`).

Navegue com o **D-Pad**, altere opções com **Esquerda / Direita / Cruz (X)** e feche com **Bola (O)** ou **Capture**:

| Item do menu | Opções | O que faz |
|---|---|---|
| `CONNECTION MODE` | `[BLUETOOTH]` / `[WIRED USB]` | Alterna entre dongle Bluetooth sem fio e modo USB com fio. |
| `RESCAN BT DONGLE` | `[SCAN NOW]` / `[NO DONGLE]` | Força uma nova varredura Bluetooth para parear um controle. |
| `BUTTON LAYOUT` | `[PS3 POSITIONAL]` / `[SWITCH A/B]` | O padrão mapeia pela posição do PlayStation (baixo = Cruz, direita = Bola). `SWITCH A/B` troca A/B e X/Y seguindo as letras da Nintendo. |
| `GYRO AIM MODE` | `[OFF - SIXAXIS]` / `[HOLD L2 / ZL]` / `[ALWAYS ACTIVE]` | `OFF` envia dados SIXAXIS nativos; os outros dois mapeiam o giroscópio do Switch Pro no analógico direito. |
| `SWAP L1/R1 <-> L2/R2` | `[OFF]` / `[ON]` | Troca gatilhos e botões de ombro (útil em jogos de tiro de PS3 que miram/atiram em L1/R1). |
| `RUMBLE / VIBRATION` | `[ON]` / `[MUTED]` | Silencia a vibração sem ficar mandando pacotes USB neutros à toa. |
| `RECALIBRATE GYRO` | `[ZERO BIAS]` | Zera o desvio do giroscópio (deixe o controle parado em uma mesa ao pressionar). |
| `CLOSE OVERLAY` | `[EXIT]` | Fecha o menu e retorna ao XMB. |

---

## Spoofing DS3 manual

Alguns jogos de PS3 ignoram controles USB/LDD genéricos (ou não deixam entrar como Jogador 2) a menos que `cellPadGetInfo2()` os informe como DualShock 3 padrão.

Na **v2.2**, o spoofing DS3 é **estritamente manual**:
- Zero chamadas syscall 8 durante o boot, em repouso no XMB, na montagem de ISOs ou na inicialização de troféus.
- `inject_thread` não fica residente na memória: só é criada em one-shot quando você aciona no jogo e encerra logo depois.

### Como alternar o DS3 Spoof no jogo

Espere o jogo terminar de carregar (tela inicial ou menu) e acione com:

- **Switch Pro / controles em modo Switch:**
  - **Segure `Capture` por ~1 segundo**, **OU**
  - Pressione **`Plus + Minus + R3`** (funciona nos modos `0x30`, `0x21` e `0x3F`)
- **XInput com fio / dongle 2.4 GHz / Xbox 360 sem fio:**
  - Pressione **`Start + Select + R3`**

Aparece a notificação `XPAD: DS3 Spoof Active!`. Repita o mesmo comando para desligar (`XPAD: DS3 Spoof Disabled!`) — os OPDs originais são verificados e restaurados (fail-closed).

Como a v2.2 mantém cache do endereço da cave `.text` do EBOOT por PID, você pode alternar **ON → OFF → ON** na mesma sessão de jogo sem erro (testado no *Blur*).

### Como a busca funciona por baixo dos panos

Ao acionar, o `xpad.sprx` localiza `cellPadGetInfo2` em várias etapas automáticas:
1. **Via rápida:** PS3MAPI `0x0041` + `0x0048` nos segmentos de `libio.sprx`.
2. **Fallbacks (se `0x0048` não se aplicar ou o jogo linkar `libpad` estaticamente):** segmentos `PT_LOAD` executáveis do `EBOOT.BIN` → espaço PRX completo (`0x30000000..0x40000000`) → faixa baixa (`0x00010000..0x10000000`) → assinatura relaxada de 6 palavras verificada contra a tabela OPD (+8 MB).

---

## Controles personalizados e overrides no `xpad_devices.txt`

Copie `xpad_devices.txt` para `/dev_hdd0/plugins/xpad_devices.txt` para adicionar novos controles ou substituir o driver de um controle integrado.

Formato (um dispositivo por linha, `#` inicia comentário):

```text
VID, PID, NOME, XTYPE
```

Valores de `XTYPE` suportados:
- `XTYPE_SWITCH_PRO` — Protocolo USB do Nintendo Switch Pro (handshake `0x80`, relatórios `0x30`/`0x21`/`0x3F`).
- `XTYPE_XBOX360` — Controles XInput com fio **e** dongles 2.4 GHz XInput de terceiros (8BitDo, GameSir, etc.).
- `XTYPE_XBOX360W` — **Apenas** o receptor sem fio oficial de Xbox 360 da Microsoft (`045E:0291` / `045E:0719`). Não use para dongles 2.4 GHz 8BitDo/GameSir.
- `XTYPE_BTD` — Dongle USB Bluetooth HCI personalizado.

### Substituir um VID:PID integrado (exemplo: 8BitDo Pro 3 / Ultimate 2)

Se um VID:PID já existe na tabela integrada (por exemplo, `2DC8:310B` usa `XTYPE_XBOX360` por padrão), listá-lo no `xpad_devices.txt` com um **`XTYPE` diferente** substitui o driver integrado e o registra uma única vez com o driver escolhido:

```text
# Forçar 8BitDo Pro 3 / Ultimate 2 (dongle 2.4GHz em modo Switch) para o driver Switch Pro:
0x2dc8, 0x310b, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO
```

`2DC8:3109` foi removido da tabela integrada na v2.2 para proteger o limite LDD e evitar attach morto sem interface XInput. Se precisar dele, descomente a linha correspondente no `xpad_devices.txt`:

```text
#0x2dc8, 0x3109, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO
#0x2dc8, 0x3109, 8BitDo Ultimate Wireless (XInput), XTYPE_XBOX360
```

**Como descobrir seu VID:PID:** plugue o controle no PS3 (controles reconhecidos mostram `NOME (VID:PID) on port N`), confira no **Gerenciador de Dispositivos do Windows → Propriedades → IDs de Hardware** (`VID_xxxx&PID_xxxx`), ou rode `lsusb` no Linux.

---

## Mapeamento de botões e giroscópio / SIXAXIS

Por padrão (`[PS3 POSITIONAL]`), os botões frontais seguem a **posição física** de um DualShock 3 nas mãos:

| Posição física | Rótulo Nintendo | Padrão (`PS3 POSITIONAL`) | Modo `SWITCH A/B` |
|---|---|---|---|
| Baixo | `B` | **Cruz (X)** | **Bola (O)** |
| Direita | `A` | **Bola (O)** | **Cruz (X)** |
| Esquerda | `Y` | **Quadrado** | **Triângulo** |
| Cima | `X` | **Triângulo** | **Quadrado** |
| Ombro / Gatilhos | `L` / `R` / `ZL` / `ZR` | **L1 / R1 / L2 / R2** | *(trocados se `SWAP L1/R1 <-> L2/R2` estiver ON)* |
| Centro | `Minus` / `Plus` | **Select / Start** | **Select / Start** |
| Home | `Home` | **Botão PS** | **Botão PS** |
| Capture | `Capture` | **Overlay XMB** (no XMB) / **Segurar ~1 s: DS3 Spoof** (no jogo) | Igual |

- **Movimento SIXAXIS:** Funciona nativamente com `GYRO AIM MODE` em `[OFF - SIXAXIS]` (ótimo para jogos como *The Last of Us* e *Journey*).
- **Mira por giroscópio:** Coloque `GYRO AIM MODE` em `[HOLD L2 / ZL]` (mira com giroscópio segurando L2/ZL) ou `[ALWAYS ACTIVE]`. Se notar drift, apoie o controle numa superfície plana e pressione `RECALIBRATE GYRO`.

---

## Solução de problemas e perguntas frequentes

### `xpad.sprx` descarrega ~2–3 segundos após o boot no Evilnat 4.93
Abra `/dev_hdd0/plugins/xpad.log`. Se aparecer:
```text
unload requested during phase: boot settle
XPAD Unloaded!
```
quase sempre o `xpad.sprx` está listado nos **dois** arquivos (`/dev_hdd0/boot_plugins.txt` e `/dev_hdd0/autoexec.bat`), ou outro gerenciador está trocando o slot. Deixe em **apenas um** arquivo e reinicie. Se continuar descarregando com uma única entrada, abra uma issue anexando o `xpad.log`.

### Travamentos / tela preta ou `Switch rumble write_xpad failed (code 0x80110001)`
A v2.2 moveu a saída adiada para fora do `xpad_mutex`, parou de mandar pacotes USB neutros com vibração mutada e colocou teto no log de `0x80110001`. Se algum clone Switch ainda estranhar pacotes de vibração, silencie no Overlay do XMB (`RUMBLE / VIBRATION -> [MUTED]`) ou nas configurações do PS3.

### Erro de troféus `80022D03` ou travamentos ao abrir ISOs NTFS
A v2.2 mantém o VSH totalmente silencioso sem controle conectado, corta mais da metade da RAM RW no VSH, limita os LDDs integrados a 16 e remove o DS3 spoof automático.
- Monte e abra o jogo normalmente primeiro, e só acione o DS3 spoof **depois** de o jogo carregar.
- Se **um jogo específico** ainda der `80022D03`, tente descarregar o `xpad.sprx` temporariamente e abrir o mesmo jogo — se o `80022D03` continuar sem o plugin, é um problema local da pasta/banco de troféus desse jogo no console, não do `xpad.sprx`.

### Criador de Memory Card interno PS1/PS2 trava no XMB
Corrigido na v2.2 (RAM do VSH reduzida, `row_buf` fora do `.bss`, zero polling de `is_in_xmb()` / controle em repouso e sem `inject_thread` residente). Confirme que substituiu o `xpad.sprx` antigo pela v2.2 e reiniciou.

### 8BitDo Pro 3 (dongle 2.4 GHz) sem vibração ou detectado como XInput
Por padrão `2DC8:310B` usa XInput. Se o controle/dongle estiver em modo Switch, adicione `0x2dc8, 0x310b, 8BitDo Pro 3 (Switch mode), XTYPE_SWITCH_PRO` em `/dev_hdd0/plugins/xpad_devices.txt` e reinicie.

### Jogo trava ou fica em tela preta ao injetar `xpad_game.sprx`
Apague `/dev_hdd0/plugins/xpad_auto_inject.txt` se você criou esse arquivo, confira que `xpad_game.sprx` **não** está no `boot_plugins.txt` nem no `autoexec.bat`, e jogue só com `xpad.sprx`. O `xpad_game.sprx` é experimental no PS3HEN e pode travar alguns títulos (como *Blur*).

### Dongle Bluetooth não conecta ou não pareia controle novo
1. Confirme que `/dev_hdd0/plugins/rtl8761bu_fw.bin` está lá (necessário para Realtek `0BDA:A729`).
2. Verifique o `xpad.log` para confirmar que o dongle conectou e carregou o firmware.
3. Apague `/dev_hdd0/plugins/xpad_bt_mac.bin` (ou use `RESCAN BT DONGLE` no overlay) e segure o botão sync do controle.

### Como reportar um bug
Envie `/dev_hdd0/plugins/xpad.log` (e `xpad.log.1` se o console travou e precisou reiniciar!) informando seu firmware (versão do Evilnat / PS3HEN), versão do webMAN MOD, modelo e modo do controle (USB/BT/2.4 GHz) e qual jogo/tela deu problema.

Um boot saudável no log fica assim:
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

## Notas do protocolo

### Handshake USB (comandos `0x80`)

Enviados em sequência no endpoint interrupt OUT (cada passo aguarda `CELL_OK` antes de seguir):

| Comando | Função |
|---|---|
| `0x80 0x01` | Solicitar MAC / status |
| `0x80 0x02` | Handshake 1 |
| `0x80 0x03` | Mudar baudrate para 3 Mbit/s |
| `0x80 0x02` | Handshake 2 (obrigatório após trocar a velocidade) |
| `0x80 0x04` | Force HID (desativa o timeout interno USB para não voltar ao Bluetooth) |

### Subcomandos (relatório `0x01`)

Relatório de saída de 16 bytes:
```text
[0]      0x01            ID do relatório
[1]      counter & 0x0F  gira 0x00..0x0F, retornado pelo controle
[2..9]   rumble[8]       neutro = 00 01 40 40 00 01 40 40
[10]     subcommand      0x03 (modo completo), 0x40 (IMU), 0x48 (vibração), 0x30 (LEDs)
[11..]   argumentos
```

Consulte [SWITCH_PRO_PROTOCOL.md](SWITCH_PRO_PROTOCOL.md) para a referência byte a byte.

### Relatórios de entrada (`0x30` / `0x21` e fallback `0x3F`)

Relatório completo `0x30` / resposta `0x21` (49 bytes):

| Byte(s) | Campo |
|---|---|
| 3 | Grupo direito: `Y=0x01 X=0x02 B=0x04 A=0x08 R=0x40 ZR=0x80` |
| 4 | Compartilhados: `MINUS=0x01 PLUS=0x02 RSTICK=0x04 LSTICK=0x08 HOME=0x10 CAPTURE=0x20` |
| 5 | Grupo esquerdo: `DOWN=0x01 UP=0x02 RIGHT=0x04 LEFT=0x08 L=0x40 ZL=0x80` |
| 6..8 | Analógico esquerdo, 12-bit little-endian |
| 9..11 | Analógico direito, 12-bit little-endian |

```c
lx =  buf[6]        | ((buf[7] & 0x0F) << 8);
ly = (buf[7] >> 4)  |  (buf[8]        << 4);
rx =  buf[9]        | ((buf[10] & 0x0F) << 8);
ry = (buf[10] >> 4) |  (buf[11]       << 4);
```

Os valores de 12 bits são escalados para eixos PS3 de 8 bits com deadzone ±140 ao redor de 2048, curso útil ±1400 e eixo Y invertido:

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

O relatório HID simples `0x3F` (12 bytes) também é decodificado como fallback para controles de terceiros que ficam no modo simples.

> **Nota de endianness:** A PPU do PS3 é big-endian. Todos os campos multibyte USB/BT são desempacotados byte a byte com shifts explícitos — nunca faça cast de um buffer USB para struct packed.

---

## Compilar do código-fonte e testes

Compilar os PRX do PS3 requer o Sony Cell SDK (`ppu-lv2-gcc`), GNU `make` e `scetool` com as chaves em `data/`.

```sh
# Build de desenvolvimento (inclui data e hora no xpad.log):
CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh

# Build de release (omite data e hora):
RELEASE=1 CELL_SDK=C:/usr/local/cell sh tools/build_windows.sh

# Limpar arquivos de build:
sh tools/build_windows.sh clean
```

`tools/build_windows.sh` gera `src/xpad.sprx` (assinado com `scetool`) e `game/xpad_game.sprx` (assinado com `make_fself` por padrão; passe `SIGN_GAME_SCETOOL=1` para assinar `xpad_game.sprx` com `scetool -5 APP`).

Verificar assinaturas:
```sh
scetool -i src/xpad.sprx
scetool -i game/xpad_game.sprx
```
Em `src/xpad.sprx`, espere `Category [SELF]`, `Encrypted [YES]` e `Signature status: OK`.

> **Binários oficiais:** Sempre use `src/xpad.sprx`, `game/xpad_game.sprx` e `src/rtl8761bu_fw.bin`.

### Testes unitários no PC (sem precisar do SDK de PS3)

As 5 suítes de testes (protocolo, Bluetooth, overlay XMB, lógica de DS3 spoof e integração HEN) compilam em C99 estrito em qualquer PC e rodam no CI:

```bat
:: Windows (MSVC / MinGW)
tests\run_tests.bat
```
```sh
# Linux / macOS
make -C tests test
```

### Estrutura do repositório

| Caminho | Descrição |
|---|---|
| `src/main.c` | Driver VSH principal: limite/registro LDD, loops USB, decodificação, DS3 spoof manual |
| `src/bt_dongle.c` / `.h` | Pilha Bluetooth 5.3 HCI/ACL/L2CAP e carregador de firmware Realtek RTL8761BU |
| `src/xmb_ui.c` / `.h` | Renderizador e controle do overlay no XMB |
| `src/xpad_policy.h` | Lógica compartilhada de spoofing, cache de cave, limite LDD e validação OPD (testada em host) |
| `src/xpad_rumble.h` | Codificação de vibração e formato IPC de fila de eventos jogo → VSH |
| `src/ControlStruct.h` | Estruturas de relatórios Xbox 360 / XInput |
| `src/libc.c` | Shims mínimos de libc para PRX compilados com `-nodefaultlibs` |
| `game/xpad_game.c` | Plugin opcional de processo de jogo para encaminhar vibração (`xpad_game.sprx`) |
| `tests/` | 5 suítes independentes de testes unitários C99 |
| `tools/build_windows.sh` | Script de build e assinatura no Windows |

---

## Apoiar o projeto

Se este projeto te ajudar a usar seus controles no PS3, você pode apoiar o desenvolvimento aqui:

https://paypal.me/nopeman321

---

## Créditos e licença

- Baseado em [OsirisX/ps3xpad](https://github.com/OsirisX/ps3xpad).
- Detalhes do protocolo Switch Pro conferidos com [dekuNukem/Nintendo_Switch_Reverse_Engineering](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering) e BetterJoy.
- Obrigado a todos que testaram em consoles reais Evilnat 4.93 e PS3HEN e compartilharam logs nas issues do GitHub!

Licenciado sob **GPLv3** — veja o projeto original para o texto completo.
