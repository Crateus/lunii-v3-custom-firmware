# Story formats on the card

The firmware reads **unencrypted** stories only. It never touches Lunii's
encrypted DRM packs (`.md`, `.pi`, `.content/`) — those stay on the card,
untouched, next to your own content.

Layout on the SD card (FAT32 root):

```
/index.ost                      ← library index (all stories)
/<uuid>/story.pack              ← our compact graph format (preferred), or
/<uuid>/story.c32               ← legacy Open Story Teller chip32 bytecode
/<uuid>/assets/i000.qoi …       ← images (QOI)
/<uuid>/assets/a000.wav …       ← audio (16 kHz mono PCM WAV)
```

## `/index.ost` — the library index

A small TLV blob listing every story shown in the carousel menu.

```
[0xAB][u16 story_count]
  per story:
    [0xE7][u16 string_count]
      string_count × [0x3D][u16 len][bytes]
```

Open Story Teller's original index uses **3 strings** per story
(uuid, cover-image name, cover-sound name). We **extend** it to **4** by adding a
**title** string, used as the label under the cover in the menu. The parser reads
`string_count` strings; a legacy `string_count` of 0 is treated as 3 (no title).

## `/<uuid>/story.pack` — compact graph format

A Lunii story is a graph of "stage" screens connected by OK/HOME transitions and
option lists. Expressing a 294-node graph as chip32 bytecode would not fit the
VM's 16 KiB ROM buffer, so we store the graph as **plain data** and walk it with a
small interpreter in the firmware. chip32 is kept only for legacy `story.c32`.

All little-endian. Header:

```
struct <IHHHHHH:
  u32  magic        = 0x4B434150  ("PACK")
  u16  version      = 1
  u16  n_stages
  u16  n_actions
  u16  root_stage           # index of the entry stage
  u16  n_options
  u16  strpool_len
```

Then three arrays and a string pool:

```
n_stages  × struct <HHHHHHBBH:
  u16 img_off     # offset into strpool of image name, 0xFFFF = none
  u16 aud_off     # offset into strpool of audio name, 0xFFFF = none
  u16 ok_action   # action index taken on OK   (0xFFFF = none)
  u16 ok_opt      # option index within that action
  u16 home_action # action index taken on HOME (0xFFFF = none)
  u16 home_opt
  u8  ctl         # enabled controls, bit flags (see below)
  u8  pad
  u16 pad

n_actions × struct <HH:
  u16 stage_start # first option's index in the options array
  u16 count       # number of options

n_options × struct <H:
  u16 stage_idx   # target stage for this option

strpool: strpool_len bytes of NUL-terminated short asset names
```

`ctl` control bits (from STUdio's `controlSettings`):

| bit | meaning |
|-----|---------|
| `0x01` | OK enabled |
| `0x02` | HOME enabled |
| `0x04` | wheel enabled |
| `0x08` | autoplay (advance when audio ends) |

Navigation events inside the firmware use a separate bit layout: OK `0x01`,
HOME `0x10`, wheel-left `0x20`, wheel-right `0x40`, autoplay `0x80`.

Asset names are short and deduplicated (`i%03d.qoi`, `a%03d.wav`) and resolved as
`/<uuid>/assets/<name>`.

## How a pack gets onto the card

`tools/studio2ost.py` converts a [STUdio](https://github.com/marian-m12l/studio)
story pack (as produced by e.g. **story-studio**) — which is plain, **no DRM** —
into the on-card format:

```sh
python3 -I tools/studio2ost.py <pack.zip> <out_dir> ["Title"] [uuid]
```

It parses `story.json` (`stageNodes`, `actionNodes`, `squareOne` root,
`controlSettings`), writes `story.pack`, converts every image PNG → QOI
(`tools/img2qoi.py`, a pixel-exact QOI encoder) and every audio MP3 → 16 kHz mono
WAV (via `ffmpeg`), and emits a one-entry `index.ost`. Copy `out_dir/index.ost`
and `out_dir/<uuid>/` to the **root** of the card (either via a card reader, or
over the firmware's own USB drive mode).

> One menu entry per pack. Opening it shows the pack's own episode carousel, just
> like an original Lunii: wheel to browse, OK to play, autoplay to advance, HOME
> to go back or exit.

### Other `tools/` helpers

- `img2qoi.py` — standalone QOI encoder (full RUN/INDEX/DIFF/LUMA/RGB ops).
- `gen_font.py` — rasterizes a TTF into `font_bitmap.h` (Latin-1 bitmap font used
  for the menu titles).
- `gen_library.py` — builds a multi-story `index.ost` with drawn placeholder
  covers (handy for testing the menu without real packs).
- `asm2c32.cpp`, `gen_pack*.py`, `story*.asm`, `gen_wav*.py`, `gen_qoi.py` — the
  minimal chip32 toolchain and sample packs used during bring-up.
