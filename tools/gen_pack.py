import struct, os, shutil, sys
ROOT = sys.argv[1]                 # dossier de sortie (testpack/)
SP   = sys.argv[2]                 # scratchpad (story.c32)
QOI  = sys.argv[3]                 # test.qoi source
UUID = "12345678-90ab-cdef-1234-567890abcdef"   # 36 caracteres
assert len(UUID) == 36

def tlv_str(b):                    # 0x3D + u16 len + bytes
    if isinstance(b, str): b = b.encode()
    return bytes([0x3D]) + struct.pack("<H", len(b)) + b

# index.ost : array(0xAB,u16 count) + par histoire objet(0xE7,u16) + uuid/image/sound
idx  = bytes([0xAB]) + struct.pack("<H", 1)
idx += bytes([0xE7]) + struct.pack("<H", 0)
idx += tlv_str(UUID) + tlv_str("bars.qoi") + tlv_str("")

if os.path.isdir(ROOT): shutil.rmtree(ROOT)
story = os.path.join(ROOT, UUID); assets = os.path.join(story, "assets")
os.makedirs(assets)
open(os.path.join(ROOT, "index.ost"), "wb").write(idx)
shutil.copy(os.path.join(SP, "story.c32"), os.path.join(story, "story.c32"))
shutil.copy(QOI, os.path.join(assets, "bars.qoi"))
print("index.ost =", len(idx), "octets")
print("arborescence :")
for dp, dn, fn in os.walk(ROOT):
    for f in sorted(fn):
        p = os.path.join(dp, f)
        print("  ", os.path.relpath(p, ROOT), os.path.getsize(p), "o")
