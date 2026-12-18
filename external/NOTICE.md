# Third-party code vendored in this repository

The firmware links against a small, unmodified-except-where-noted subset of the
**Open Story Teller** project. Only the files actually compiled into our
firmware are vendored here, to keep the build self-contained and reproducible.

## Provenance

- Upstream: <https://github.com/lrq3000/open-story-teller>
- Pinned commit: `8581dbf253c607a98b1582e9f11839acf9972776`
- Layout preserved under `external/open-story-teller/software/` so the build
  paths match upstream.

## Files and licenses

| Path | Origin | License |
|------|--------|---------|
| `software/chip32/chip32_vm.*` | Open Story Teller (chip32 VM) | MIT — © 2022 Anthony Rabine, © 2018 Mario Falcao |
| `software/library/mini_qoi.*` | mini_qoi (QOI image decoder), bundled by OST | MIT |
| `software/system/ost_hal.h` | Open Story Teller HAL contract | MIT — © 2023 Anthony Rabine |
| `software/system/ff/ff.c`, `ff.h`, `ffsystem.c`, `ff_stubs.c`, `diskio.h` | FatFs R0.15 (ChaN) | BSD-1-Clause — see `software/system/ff/LICENSE.txt` |
| `software/system/ff/ffconf.h` | FatFs config — **MODIFIED by us** | BSD-1-Clause |

The full MIT license text for Open Story Teller is in
`external/open-story-teller/LICENSE`. The FatFs license is in
`external/open-story-teller/software/system/ff/LICENSE.txt`.

## Modifications

- `ffconf.h`: enabled read/write (`FF_FS_READONLY 0`), disabled RTC
  (`FF_FS_NORTC 1`), kept LFN on with code page 437 and exFAT enabled. These are
  configuration changes only; no FatFs logic was altered.

Everything outside `external/` (the `firmware/`, `tools/` and `docs/`
directories) is original work under the repository's MIT license (see
`../LICENSE`).
