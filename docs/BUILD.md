# Building

## Toolchain

- `arm-none-eabi-gcc` (tested with 16.2.0; anything recent works). Needs the
  bundled `libgcc` for the 64-bit math exFAT pulls in — that's automatic with a
  standard arm-none-eabi toolchain.
- GNU `make`.
- For the host-side tools: Python 3 with `Pillow` (image encoding) and `ffmpeg`
  on `PATH` (audio conversion). The chip32 assembler needs a C++17 compiler.

No vendor HAL, no CubeMX, no RTOS — everything is bare-metal and `-nostdlib`.

## Firmware

```sh
# The player (the real firmware you flash)
cd firmware/player
make                 # -> player.bin  (~40 KiB)

# The RAM flasher used to program the QSPI
cd ../flasher
make                 # -> flasher.bin (~700 B)
```

`firmware/player/Makefile` is the one that matters. It compiles our sources plus
the vendored FatFs / mini_qoi / chip32 under `external/`, and defines
`-DMSC_WRITABLE` so the USB drive mounts read/write. Remove that define to make
the USB drive read-only.

Then follow [FLASHING.md](FLASHING.md).

## Bring-up / validation firmwares (optional)

During the port each subsystem was proven in isolation with a tiny standalone
firmware before being folded into the player. They are kept as the **evidence
behind the findings** and as minimal, readable examples. Each has its own
`Makefile.<name>` in `firmware/player/`:

| Makefile | Builds | Proves |
|----------|--------|--------|
| `Makefile.clktest`  | `clktest.bin`  | 16→96 MHz PLL switch survives live XIP |
| `Makefile.audio`    | `audio.bin`    | DAC + DMA + TIM6 → a 400 Hz tone on the speaker |
| `Makefile.audiowav` | `audiowav.bin` | streaming a WAV from SD through the DAC |
| `Makefile.sdfile`   | `sdfile.bin`   | FatFs read/write round-trip on the card |
| `Makefile.sdwrite`  | `sdwrite.bin`  | raw block write with a safety guard |
| `Makefile.usbtest`  | `usbtest.bin`  | USB HS enumeration + MSC/SCSI |
| `Makefile.ram`      | `ramusb.bin`   | all-RAM build (no XIP) for clock/USB experiments |
| `Makefile.esptest`  | `esptest.bin`  | ESP32 ESP-AT modem over UART8 |

Build one with e.g. `make -f Makefile.audio`. They flash the same way as the
player (payload at `0x20020000`); watch their result signatures in RAM as
described in [FLASHING.md](FLASHING.md).

## Host tools

See [PACK_FORMAT.md](PACK_FORMAT.md). The important one is
`tools/studio2ost.py`, which converts a STUdio story pack into the on-card format
this firmware reads.

> Run the Python tools with `python3 -I` and pass input paths as arguments,
> especially when the input is an untrusted downloaded pack.
