# Flashing the Lunii v3 board

> ⚠️ **Read [the safety notes](#safety--recovery) first.** You need an ST-Link and
> a willingness to open the toy. This can soft-brick the device if interrupted —
> but because the board has **no readout protection**, a full recovery is always
> possible if you made a backup.

## Why it's unusual

The application runs **execute-in-place (XIP) from an external QUAD-SPI flash**
mapped at `0x90000000`. You cannot reliably erase/program that flash while the
CPU is fetching instructions from it, and OpenOCD's generic `stmqspi` driver
fails on this particular chip (non-standard status register, JEDEC `22 00 20`).

So flashing is a two-stage dance entirely driven over SWD:

1. Load a tiny **RAM-resident flasher** (`firmware/flasher`, 704 bytes) at
   `0x20000000`. It talks to the QUADSPI peripheral in *indirect* mode (clone of
   the original bootloader's init) to erase and program the external flash.
2. Place the payload (`player.bin`) and a few parameters at fixed RAM addresses,
   then let the flasher run. It copies the payload into QSPI slot A, re-arms
   memory-mapped mode, and signals completion.

The internal bootloader at `0x08000000` is **never touched**, so the device can
always boot back into the flasher via SWD.

## Prerequisites

- ST-Link V2 / V2-1 / V3, wired to the board's SWD pads (SWDIO, SWCLK, GND, and
  3V3 sense). Power the board normally.
- `openocd` and `arm-none-eabi-gcc` on the host (see [BUILD.md](BUILD.md)).
- Built `firmware/flasher/flasher.bin` and `firmware/player/player.bin`.

## The fixed RAM contract (set by the flasher)

| Address      | Meaning                                                      |
|--------------|--------------------------------------------------------------|
| `0x20000000` | flasher image (`flasher.bin`), entry via its vector table    |
| `0x20020000` | payload to write (`player.bin`), raw binary                  |
| `0x2003FF04` | `PARAM_OFF` — destination **offset** in QSPI, 64 KiB-aligned (`0` = slot A @ `0x90000000`) |
| `0x2003FF08` | `PARAM_LEN` — payload length in bytes                        |
| `0x2003FF00` | `RESULT` — `0` while running, `0xF1A5D09E` when done          |

Flasher entry registers: `msp = 0x2001F000`, `pc = 0x20000021`
(= reset handler, thumb bit set), `xPSR = 0x01000000`.

> The bundled flasher erases **one 64 KiB sector** at `PARAM_OFF` and programs up
> to that sector (256-byte pages). `player.bin` is ~40 KiB, so it fits in one
> sector. A larger payload would need the erase loop in `firmware/flasher/src/main.c`
> extended to cover every 64 KiB sector it spans.

## Procedure

Start OpenOCD with the plain config (no flash bank, no reset scripts):

```sh
openocd -f firmware/player/openocd/plain.cfg
```

In another terminal, `telnet localhost 4444`, then:

```tcl
# 1. Attach. If the running XIP app refuses the attach, slow down and retry:
adapter speed 240      ;# try 125 if still stubborn
init
halt

# 2. Load the flasher and the payload.
load_image /abs/path/firmware/flasher/flasher.bin 0x20000000 bin
load_image /abs/path/firmware/player/player.bin   0x20020000 bin

# 3. Parameters: destination offset 0 (slot A), length, clear result.
set LEN <size-of-player.bin-in-bytes>   ;# e.g. 40476
mww 0x2003FF04 0x00000000
mww 0x2003FF08 $LEN
mww 0x2003FF00 0x00000000

# 4. Point the core at the flasher and run.
reg msp 0x2001F000
reg pc  0x20000021
reg xPSR 0x01000000
resume

# 5. Wait ~1 s, then poll the result word until it reads F1A5D09E.
mdw 0x2003FF00

# 6. Reset into the freshly-flashed app.
halt
mww 0xE000ED0C 0x05FA0004   ;# SYSRESETREQ (AIRCR)
```

`mdw 0x2003FF00` returning `f1a5d09e` means the write succeeded. Unplug the
ST-Link and power-cycle; the board boots your firmware from QSPI.

> **Tip — reading RAM while the app runs.** A running XIP player can block the
> SWD attach. The recipe that works: power-cycle the board, re-plug the ST-Link,
> attach *connect-under-reset* at a low speed, then `init; halt` (not
> `reset halt`, which times out). A soft reset (`SYSRESETREQ`) does **not** clear
> RAM, so debug signatures left by the firmware survive a reset and can be read
> back.

## Safety & recovery

- **Back up first.** Before writing anything, dump the internal flash
  (`0x08000000`, 64 KiB) and the QSPI (`0x90000000`, 2 MiB) with your ST-Link and
  keep them somewhere safe. These dumps are the original Lunii firmware — they are
  **proprietary**, keep them private, and never commit them. This repository does
  **not** distribute them.
- The board ships with **RDP level 0** (no readout protection), so a bricked app
  is always recoverable: re-run the flasher with your QSPI backup as the payload,
  or restore the backup directly.
- Your SD card holds Lunii's encrypted DRM material (`.md`, `.pi`, `.content/`).
  The custom firmware never reads or modifies those files, and neither should you
  while testing.
