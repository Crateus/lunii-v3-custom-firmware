#!/usr/bin/env python3
# Génère un WAV mono 16-bit PCM : petite mélodie reconnaissable (pas juste un bip).
import struct, math, sys

FS = 16000
notes = [  # (freq Hz, durée s)
    (523,0.25),(587,0.25),(659,0.25),(523,0.25),   # do ré mi do
    (659,0.25),(587,0.25),(523,0.5),(0,0.15),
    (659,0.25),(698,0.25),(784,0.5),                # mi fa sol
    (659,0.25),(698,0.25),(784,0.5),(0,0.2),
]
samples = []
for f,d in notes:
    n = int(FS*d)
    for i in range(n):
        if f==0:
            s=0
        else:
            env = min(1.0, i/400.0, (n-i)/400.0)  # fade in/out léger
            s = int(0.5*32767*env*math.sin(2*math.pi*f*i/FS))
        samples.append(max(-32768,min(32767,s)))

data = b''.join(struct.pack('<h', s) for s in samples)
path = sys.argv[1] if len(sys.argv)>1 else 'test.wav'
with open(path,'wb') as w:
    w.write(b'RIFF'); w.write(struct.pack('<I', 36+len(data))); w.write(b'WAVE')
    w.write(b'fmt '); w.write(struct.pack('<IHHIIHH', 16,1,1,FS,FS*2,2,16))
    w.write(b'data'); w.write(struct.pack('<I', len(data))); w.write(data)
print(f"{path}: {len(samples)} échantillons, Fs={FS} Hz, {len(data)+44} octets")
