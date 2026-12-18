# lunii-v3-custom-firmware

Open, from-scratch firmware for the **Lunii v3** audio storyteller
(STM32F730Z8T6, Cortex-M7), porting [Open Story Teller](https://github.com/lrq3000/open-story-teller)
to the device. It turns a Lunii you own into a hackable player you fully control:
it reads **unencrypted** stories, draws a Lunii-style **cover carousel menu**, and
doubles as a **USB mass-storage drive** so you can copy stories over the cable —
all in a **single firmware image** that switches between *player* and *USB drive*
automatically depending on whether the cable is plugged in.

> ⚠️ **This is unofficial, not affiliated with Lunii, and comes with no warranty.**
> Flashing custom firmware requires opening the toy and using an ST-Link, and can
> temporarily brick it. It is meant for **hardware you own**, in the spirit of
> right-to-repair. See [Legal & safety](#legal--safety).

## Why this exists

The Lunii is a lovely, durable device, but its software is locked down: stories
are DRM-encrypted and tied to an account/backend, and there's no way to run your
own content or keep the toy useful independently of the vendor's services. We own
the hardware, the MCU has **no readout protection**, and Open Story Teller already
provides a clean, open player core. So this project does the missing part: a
complete, documented **port of OST to the real Lunii v3 board**, built bare-metal,
with everything reverse-engineered from our own units and written up so **others
can do the same on their own Lunii v3**.

## What it does

- **Plays your own stories** — images + audio + branching navigation — from the SD
  card, in an unencrypted format (either our compact `story.pack` graph format or
  legacy OST chip32 bytecode).
- **Cover carousel menu** with real titles rendered in a bitmap font (accents
  included): one entry per story pack; opening a pack shows its own episode
  carousel, exactly like an original Lunii.
- **USB drive mode** — plug the cable and the device appears as a 7.4 GB
  read/write USB stick (`LABEL=LUNII`), so you copy stories with a file manager. A
  drawn USB "trident" screen shows while it's mounted.
- **One image, auto-switching** — cable in at power-on → USB drive; cable out →
  player. Same binary, like the original.
- Never reads or writes Lunii's encrypted DRM files; your purchased content and
  device key are left completely untouched.

Every subsystem — display, SD, audio, buttons/wheel, USB high-speed — was brought
up and **validated on real hardware**.

## How we got there (the interesting findings)

This was mostly a reverse-engineering project. The highlights, each documented in
`docs/`:

- The app runs **execute-in-place from external QSPI flash** at `0x90000000`; the
  internal bootloader is left alone. Flashing is a two-stage SWD dance via a tiny
  RAM-resident flasher → [docs/FLASHING.md](docs/FLASHING.md).
- The board runs at **96 MHz off a 25 MHz HSE crystal**, not the 16 MHz HSI the
  bootloader leaves behind — and the XIP core survives switching clocks live.
- **USB is high-speed (480 Mbit/s) through the internal HS PHY**, not the embedded
  full-speed PHY. We only figured this out by reading the original app's registers
  *while it was enumerating on a host*. The full saga, the dead ends, and the
  exact register recipe are in [docs/USB.md](docs/USB.md) — probably the most
  useful page if you're doing your own STM32F730 USB bring-up.
- The audio amplifier (PAM8019) is **always on, no enable pin**: feeding the
  internal DAC via DMA+TIM6 is all it takes.
- Full hardware map (pinouts, clocks, memory map) → [docs/HARDWARE.md](docs/HARDWARE.md).

## Repository layout

```
firmware/
  player/       the firmware you flash (player + USB drive), bare-metal
    src/        our C sources + a bitmap font + bring-up/test firmwares
    Makefile    builds player.bin; Makefile.* build the validation firmwares
    openocd/    plain.cfg for ST-Link SWD
  flasher/      704-byte RAM flasher that programs the external QSPI
tools/          host-side Python/C++: STUdio→card converter, QOI/WAV/font tools
external/       vendored, permissively-licensed deps we compile (FatFs, mini_qoi,
                chip32) — see external/NOTICE.md
docs/           hardware, build, flashing, USB, and pack-format documentation
```

## Quick start

```sh
# 1. Build
cd firmware/flasher && make          # flasher.bin
cd ../player        && make           # player.bin

# 2. Back up your device first (ST-Link), then flash player.bin into QSPI.
#    Full, exact procedure:
#    -> docs/FLASHING.md

# 3. Put stories on the card. Convert a STUdio pack:
python3 -I tools/studio2ost.py mypack.zip out/ "My Story"
#    copy out/index.ost and out/<uuid>/ to the card root
#    (via a card reader, or over the firmware's own USB drive mode)
#    -> docs/PACK_FORMAT.md
```

See [docs/BUILD.md](docs/BUILD.md) for the toolchain and the optional per-subsystem
bring-up firmwares.

## Legal & safety

- **Not affiliated with, or endorsed by, Lunii.** "Lunii" is used only to identify
  the hardware this runs on.
- Use on **hardware you own**. This is a right-to-repair / interoperability
  project.
- **No DRM circumvention.** This firmware plays only unencrypted content you
  provide. It does **not** decrypt, read, or redistribute Lunii's protected packs,
  and this repository ships **no** Lunii firmware, keys, or copyrighted content.
- **Back up before flashing.** Dump your internal flash and QSPI with the ST-Link
  and keep them private. Because the MCU has no readout protection, a bad flash is
  always recoverable from your backup. There is still risk — proceed only if you're
  comfortable with it. No warranty; you do this at your own risk.

## Credits & licenses

- Built on [Open Story Teller](https://github.com/lrq3000/open-story-teller) by
  Anthony Rabine and contributors (MIT).
- Vendored dependencies (FatFs by ChaN, mini_qoi, chip32) retain their own
  permissive licenses — see [external/NOTICE.md](external/NOTICE.md).
- Original code in `firmware/`, `tools/` and `docs/` is MIT — see [LICENSE](LICENSE).
