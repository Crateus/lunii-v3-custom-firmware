# Generateur QOI couleur unie 320x240 (QOI_OP_RGB + QOI_OP_RUN)
import struct, sys
W,H = 320,240
def qoi_solid(path, r,g,b):
    out = bytearray(b"qoif")
    out += struct.pack(">IIBB", W, H, 3, 0)      # header big-endian
    out += bytes([0xFE, r, g, b])                # 1er pixel RGB
    rem = W*H - 1
    while rem > 0:
        run = min(62, rem)
        out += bytes([0xC0 | (run-1)])           # QOI_OP_RUN (biais -1)
        rem -= run
    out += bytes([0,0,0,0,0,0,0,1])              # marqueur de fin
    open(path,"wb").write(out)
    print(path, len(out), "o")
base = sys.argv[1]
qoi_solid(base+"/red.qoi",   220, 40, 40)
qoi_solid(base+"/green.qoi",  40,180, 70)
qoi_solid(base+"/blue.qoi",   50, 90,210)
qoi_solid(base+"/end.qoi",   240,240,240)
