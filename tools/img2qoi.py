#!/usr/bin/env python3
# Encodeur QOI complet (RUN/INDEX/DIFF/LUMA/RGB) depuis une image PIL.
# Importable (encode_qoi(img)->bytes) ou CLI: img2qoi.py <in> <out.qoi> [WxH]
import struct, sys
from PIL import Image

def encode_qoi(img, w=320, h=240):
    img = img.convert("RGB")
    # redimensionne en couvrant WxH puis recadre au centre (pas de déformation)
    sw, sh = img.size
    scale = max(w / sw, h / sh)
    img = img.resize((max(1, round(sw * scale)), max(1, round(sh * scale))), Image.LANCZOS)
    sw, sh = img.size
    left, top = (sw - w) // 2, (sh - h) // 2
    img = img.crop((left, top, left + w, top + h))
    px = img.load()

    out = bytearray(b"qoif")
    out += struct.pack(">IIBB", w, h, 3, 0)
    index = [(0, 0, 0, 0)] * 64
    pr, pg, pb, pa = 0, 0, 0, 255
    run = 0
    def hsh(r, g, b, a): return (r * 3 + g * 5 + b * 7 + a * 11) & 63
    total = w * h
    i = 0
    for y in range(h):
        for x in range(w):
            r, g, b = px[x, y]; a = 255
            if (r, g, b, a) == (pr, pg, pb, pa):
                run += 1
                if run == 62:
                    out.append(0xC0 | (run - 1)); run = 0
            else:
                if run > 0:
                    out.append(0xC0 | (run - 1)); run = 0
                ih = hsh(r, g, b, a)
                if index[ih] == (r, g, b, a):
                    out.append(0x00 | ih)                      # OP_INDEX
                else:
                    index[ih] = (r, g, b, a)
                    dr = ((r - pr + 128) & 255) - 128
                    dg = ((g - pg + 128) & 255) - 128
                    db = ((b - pb + 128) & 255) - 128
                    dgr = ((dr - dg + 128) & 255) - 128
                    dgb = ((db - dg + 128) & 255) - 128
                    if -2 <= dr <= 1 and -2 <= dg <= 1 and -2 <= db <= 1:
                        out.append(0x40 | ((dr + 2) << 4) | ((dg + 2) << 2) | (db + 2))   # OP_DIFF
                    elif -32 <= dg <= 31 and -8 <= dgr <= 7 and -8 <= dgb <= 7:
                        out.append(0x80 | (dg + 32))
                        out.append(((dgr + 8) << 4) | (dgb + 8))                           # OP_LUMA
                    else:
                        out += bytes([0xFE, r, g, b])                                      # OP_RGB
            pr, pg, pb, pa = r, g, b, a
            i += 1
    if run > 0:
        out.append(0xC0 | (run - 1))
    out += bytes([0, 0, 0, 0, 0, 0, 0, 1])
    return bytes(out)

if __name__ == "__main__":
    inp, outp = sys.argv[1], sys.argv[2]
    w, h = 320, 240
    if len(sys.argv) > 3:
        w, h = (int(v) for v in sys.argv[3].lower().split("x"))
    data = encode_qoi(Image.open(inp), w, h)
    open(outp, "wb").write(data)
    print("%s -> %s  %dx%d  %d o" % (inp, outp, w, h, len(data)))
