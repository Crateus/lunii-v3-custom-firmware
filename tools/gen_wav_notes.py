#!/usr/bin/env python3
# Génère 4 WAV courts mono 16-bit distincts (s0/s1/s2/sE) pour le pack audio.
import struct, math, os, sys
FS=16000
OUT = sys.argv[1] if len(sys.argv)>1 else '.'
# chaque son : liste de (freq, duree s) ; timbres volontairement différents
songs = {
 's0.wav':[(392,0.2),(440,0.2),(494,0.2),(392,0.3),(0,0.1)],           # sol la si sol (grave)
 's1.wav':[(523,0.2),(587,0.2),(659,0.2),(698,0.3),(0,0.1)],           # do re mi fa (medium)
 's2.wav':[(784,0.18),(880,0.18),(988,0.18),(1047,0.3),(0,0.1)],       # sol la si do (aigu)
 'sE.wav':[(523,0.15),(659,0.15),(784,0.15),(1047,0.4),(0,0.1)],       # arpege final do-mi-sol-do
}
for name, notes in songs.items():
    s=[]
    for f,d in notes:
        n=int(FS*d)
        for i in range(n):
            if f==0: v=0
            else:
                env=min(1.0,i/300.0,(n-i)/300.0)
                v=int(0.5*32767*env*math.sin(2*math.pi*f*i/FS))
            s.append(max(-32768,min(32767,v)))
    data=b''.join(struct.pack('<h',x) for x in s)
    p=os.path.join(OUT,name)
    with open(p,'wb') as w:
        w.write(b'RIFF'+struct.pack('<I',36+len(data))+b'WAVE')
        w.write(b'fmt '+struct.pack('<IHHIIHH',16,1,1,FS,FS*2,2,16))
        w.write(b'data'+struct.pack('<I',len(data))+data)
    print(f"{name}: {len(s)} ech, {len(data)+44} o")
