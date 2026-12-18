import struct, os, shutil, sys
# ROOT=dest pack, SP=dir story.c32, IMG=dir *.qoi, WAV=dir *.wav
ROOT, SP, IMG, WAV = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
UUID = "12345678-90ab-cdef-1234-567890abcdef"
def tlv(b):
    if isinstance(b,str): b=b.encode()
    return bytes([0x3D])+struct.pack("<H",len(b))+b
idx  = bytes([0xAB])+struct.pack("<H",1)
idx += bytes([0xE7])+struct.pack("<H",0)
idx += tlv(UUID)+tlv("red.qoi")+tlv("")
if os.path.isdir(ROOT): shutil.rmtree(ROOT)
story=os.path.join(ROOT,UUID); assets=os.path.join(story,"assets"); os.makedirs(assets)
open(os.path.join(ROOT,"index.ost"),"wb").write(idx)
shutil.copy(os.path.join(SP,"story.c32"), os.path.join(story,"story.c32"))
for n in ("red","green","blue","end"):
    shutil.copy(os.path.join(IMG,n+".qoi"), os.path.join(assets,n+".qoi"))
for n in ("s0","s1","s2","sE"):
    shutil.copy(os.path.join(WAV,n+".wav"), os.path.join(assets,n+".wav"))
print("pack audio genere :")
for dp,dn,fn in os.walk(ROOT):
    for f in sorted(fn): print("  ", os.path.relpath(os.path.join(dp,f),ROOT), os.path.getsize(os.path.join(dp,f)))
