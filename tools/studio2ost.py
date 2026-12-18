#!/usr/bin/env python3
# Convertit un pack STUdio (story.json + assets png/mp3, dans un .zip) vers le format
# "pack table" lu par le firmware (story.pack) + index.ost (UNE entrée = le pack entier,
# carrousel natif à l'intérieur). PNG->QOI, MP3->WAV 16 kHz mono 16-bit.
# Usage: studio2ost.py <pack.zip> <out_dir> [titre] [uuid]
import struct, os, sys, json, zipfile, subprocess, shutil
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from img2qoi import encode_qoi
from PIL import Image

ZIP, OUT = sys.argv[1], sys.argv[2]
TITLE = sys.argv[3] if len(sys.argv) > 3 else "Leo la licorne"
UUID  = sys.argv[4] if len(sys.argv) > 4 else "leolicorne-0000-4000-8000-000000000056"
W, H = 320, 240
WORK = os.path.join(OUT, "_work")

if os.path.isdir(OUT): shutil.rmtree(OUT)
os.makedirs(WORK)
with zipfile.ZipFile(ZIP) as z:
    z.extractall(WORK)

story = json.load(open(os.path.join(WORK, "story.json")))
stageNodes = story["stageNodes"]
actionNodes = story["actionNodes"]

uuid2idx = {s["uuid"]: i for i, s in enumerate(stageNodes)}
act2idx  = {a["id"]: i for i, a in enumerate(actionNodes)}

# --- registre d'assets (dédup par nom de fichier sha1) ---
img_map, aud_map = {}, {}
def reg_img(fn):
    if not fn: return None
    if fn not in img_map: img_map[fn] = "i%03d.qoi" % len(img_map)
    return img_map[fn]
def reg_aud(fn):
    if not fn: return None
    if fn not in aud_map: aud_map[fn] = "a%03d.wav" % len(aud_map)
    return aud_map[fn]

# --- pool de chaînes (noms courts) ---
strpool = bytearray(); stroff = {}
def intern(name):
    if name is None: return 0xFFFF
    if name not in stroff:
        stroff[name] = len(strpool); strpool.extend(name.encode("ascii") + b"\0")
    return stroff[name]

# --- options + actions ---
options = []; action_rec = []
for a in actionNodes:
    start = len(options)
    for opt in a["options"]:
        options.append(uuid2idx[opt])
    action_rec.append((start, len(a["options"])))

# --- stages ---
def tr(t):
    if not t: return (0xFFFF, 0)
    return (act2idx[t["actionNode"]], t.get("optionIndex", 0))

stage_rec = []
root = 0
for i, s in enumerate(stageNodes):
    if s.get("squareOne"): root = i
    img_off = intern(reg_img(s.get("image")))
    aud_off = intern(reg_aud(s.get("audio")))
    okA, okO = tr(s.get("okTransition"))
    hmA, hmO = tr(s.get("homeTransition"))
    cs = s.get("controlSettings", {})
    ctl = (1 if cs.get("ok") else 0) | (2 if cs.get("home") else 0) \
        | (4 if cs.get("wheel") else 0) | (8 if cs.get("autoplay") else 0)
    stage_rec.append((img_off, aud_off, okA, okO, hmA, hmO, ctl))

# --- écriture story.pack ---
story_dir = os.path.join(OUT, UUID); assets_out = os.path.join(story_dir, "assets")
os.makedirs(assets_out)
buf = bytearray()
buf += struct.pack("<IHHHHHH", 0x4B434150, 1, len(stage_rec), len(action_rec), root, len(options), len(strpool))
for (io, ao, okA, okO, hmA, hmO, ctl) in stage_rec:
    buf += struct.pack("<HHHHHHBBH", io, ao, okA, okO, hmA, hmO, ctl, 0, 0)
for (st, n) in action_rec:
    buf += struct.pack("<HH", st, n)
for idx in options:
    buf += struct.pack("<H", idx)
buf += strpool
open(os.path.join(story_dir, "story.pack"), "wb").write(buf)

# --- conversion des assets ---
print("conversion de %d images + %d audios..." % (len(img_map), len(aud_map)))
for src, short in img_map.items():
    im = Image.open(os.path.join(WORK, "assets", src))
    if im.mode == "RGBA":
        bg = Image.new("RGBA", im.size, (0, 0, 0, 255)); im = Image.alpha_composite(bg, im)
    open(os.path.join(assets_out, short), "wb").write(encode_qoi(im, W, H))
for src, short in aud_map.items():
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", os.path.join(WORK, "assets", src),
                    "-ar", "16000", "-ac", "1", "-c:a", "pcm_s16le", os.path.join(assets_out, short)],
                   check=True)

# --- index.ost : une entrée (couverture/son = stage racine) ---
root_img = reg_img(stageNodes[root].get("image"))
root_aud = reg_aud(stageNodes[root].get("audio"))
def tlv(b):
    if isinstance(b, str): b = b.encode("latin-1", "replace")
    return bytes([0x3D]) + struct.pack("<H", len(b)) + b
idx = bytes([0xAB]) + struct.pack("<H", 1)
idx += bytes([0xE7]) + struct.pack("<H", 4)
idx += tlv(UUID) + tlv(root_img or "") + tlv(root_aud or "") + tlv(TITLE)
open(os.path.join(OUT, "index.ost"), "wb").write(idx)

shutil.rmtree(WORK)
packsz = os.path.getsize(os.path.join(story_dir, "story.pack"))
print("OK : %s" % TITLE)
print("  story.pack = %d o (%d stages, %d actions, %d options, strpool %d)" %
      (packsz, len(stage_rec), len(action_rec), len(options), len(strpool)))
print("  assets : %d qoi + %d wav -> %s" % (len(img_map), len(aud_map), assets_out))
