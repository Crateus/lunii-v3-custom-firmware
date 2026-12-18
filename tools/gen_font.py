#!/usr/bin/env python3
# Rasterise une police TTF monospace en table bitmap C (Latin-1, 0x20..0xFF).
# Usage: gen_font.py <font.ttf> <cell_w> <cell_h> <pixel_size> <out.h>
import sys
from PIL import Image, ImageFont, ImageDraw

ttf, cw, ch, px, out = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
font = ImageFont.truetype(ttf, px)
FIRST, LAST = 0x20, 0xFF
bpr = (cw + 7) // 8  # octets par ligne

# baseline : on cale sur l'ascent de la police pour un rendu régulier
asc, desc = font.getmetrics()
# position verticale pour centrer (ascent+descent) dans la cellule
y0 = (ch - (asc + desc)) // 2

def printable(code):
    # imprimables latin-1 : 0x20..0x7E et 0xA0..0xFF (0x7F + C1 0x80..0x9F = vides)
    return (0x20 <= code <= 0x7E) or (0xA0 <= code <= 0xFF)

rows = []
for code in range(FIRST, LAST + 1):
    img = Image.new("L", (cw, ch), 0)
    if printable(code) and code != 0x20:
        d = ImageDraw.Draw(img)
        ch_str = bytes([code]).decode("latin-1")
        try:
            bb = font.getbbox(ch_str)
            gw = bb[2] - bb[0]
            x = (cw - gw) // 2 - bb[0]
            d.text((x, y0), ch_str, fill=255, font=font)
        except Exception:
            d.text((1, y0), ch_str, fill=255, font=font)
    px_ = img.load()
    for yy in range(ch):
        for b in range(bpr):
            v = 0
            for bit in range(8):
                xx = b * 8 + bit
                if xx < cw and px_[xx, yy] >= 128:
                    v |= (1 << (7 - bit))
            rows.append(v)

with open(out, "w") as f:
    f.write("/* police bitmap générée par tools/gen_font.py — NE PAS ÉDITER */\n")
    f.write("/* source: %s  taille cellule %dx%d px %d */\n" % (ttf.split('/')[-1], cw, ch, px))
    f.write("#ifndef FONT_BITMAP_H\n#define FONT_BITMAP_H\n")
    f.write("#define FONT_W %d\n#define FONT_H %d\n" % (cw, ch))
    f.write("#define FONT_FIRST 0x%02X\n#define FONT_LAST 0x%02X\n" % (FIRST, LAST))
    f.write("#define FONT_BPR %d\n" % bpr)
    f.write("static const unsigned char font_data[] = {\n")
    for i in range(0, len(rows), 16):
        f.write("  " + ",".join("0x%02x" % v for v in rows[i:i+16]) + ",\n")
    f.write("};\n#endif\n")
print("écrit %s : %d glyphes, cellule %dx%d, %d octets table" % (out, LAST-FIRST+1, cw, ch, len(rows)))
