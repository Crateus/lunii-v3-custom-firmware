#!/usr/bin/env python3
# Assemble une bibliothèque OST multi-histoires : index.ost (titres inclus) + dossiers UUID.
# Bibliothèque de test : 3 histoires, couvertures dessinées, moteur/assets réutilisés.
# Usage: gen_library.py <out_dir> <testpack_assets_dir> <story.c32>
import struct, os, shutil, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image, ImageDraw
from img2qoi import encode_qoi

W, H = 320, 240

def tlv(b):
    if isinstance(b, str): b = b.encode("latin-1", "replace")
    return bytes([0x3D]) + struct.pack("<H", len(b)) + b

def vgrad(d, top, bot):
    for y in range(H):
        t = y / (H - 1)
        c = tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3))
        d.line([(0, y), (W, y)], fill=c)

def cover_foret():
    img = Image.new("RGB", (W, H)); d = ImageDraw.Draw(img)
    vgrad(d, (120, 200, 140), (20, 90, 50))
    d.ellipse([70, 30, 250, 150], fill=(40, 140, 70))      # feuillage
    d.ellipse([40, 70, 170, 170], fill=(50, 160, 80))
    d.ellipse([150, 70, 280, 170], fill=(50, 160, 80))
    d.rectangle([150, 140, 170, 210], fill=(110, 70, 40))  # tronc
    d.ellipse([120, 40, 140, 60], fill=(255, 235, 120))    # soleil
    return img

def cover_espace():
    img = Image.new("RGB", (W, H)); d = ImageDraw.Draw(img)
    vgrad(d, (10, 10, 40), (40, 20, 70))
    import random; random.seed(7)
    for _ in range(90):
        x, y = random.randint(0, W), random.randint(0, H - 40)
        d.ellipse([x, y, x + 2, y + 2], fill=(255, 255, 230))
    d.ellipse([110, 70, 210, 170], fill=(90, 130, 230))    # planète
    d.ellipse([110, 110, 210, 135], fill=(60, 90, 180))    # bande
    d.ellipse([70, 95, 250, 145], outline=(230, 220, 160), width=4)  # anneau
    return img

def cover_robot():
    img = Image.new("RGB", (W, H)); d = ImageDraw.Draw(img)
    vgrad(d, (40, 170, 180), (15, 70, 90))
    d.rectangle([110, 80, 210, 170], fill=(200, 210, 220))  # corps
    d.rectangle([125, 45, 195, 90], fill=(220, 230, 240))   # tête
    d.ellipse([137, 58, 155, 76], fill=(40, 60, 90))        # oeil g
    d.ellipse([165, 58, 183, 76], fill=(40, 60, 90))        # oeil d
    d.line([160, 30, 160, 45], fill=(255, 220, 90), width=4)
    d.ellipse([155, 24, 165, 34], fill=(255, 220, 90))      # antenne
    return img

# (titre, uuid, fonction couverture, son de couverture)
STORIES = [
    ("La Foret Enchantee",  "a1111111-0000-4000-8000-000000000001", cover_foret,  "s0.wav"),
    ("Voyage dans l'Espace", "b2222222-0000-4000-8000-000000000002", cover_espace, "s1.wav"),
    ("Le Petit Robot",      "c3333333-0000-4000-8000-000000000003", cover_robot,  "s2.wav"),
]

def build(OUT, SRC_ASSETS, STORY_C32):
    if os.path.isdir(OUT): shutil.rmtree(OUT)
    os.makedirs(OUT)
    idx = bytes([0xAB]) + struct.pack("<H", len(STORIES))
    for title, uuid, coverfn, snd in STORIES:
        # objet : count=4 (uuid, cover, sound, titre)
        idx += bytes([0xE7]) + struct.pack("<H", 4)
        idx += tlv(uuid) + tlv("cover.qoi") + tlv(snd) + tlv(title)
        story = os.path.join(OUT, uuid); assets = os.path.join(story, "assets"); os.makedirs(assets)
        shutil.copy(STORY_C32, os.path.join(story, "story.c32"))
        for f in os.listdir(SRC_ASSETS):
            shutil.copy(os.path.join(SRC_ASSETS, f), os.path.join(assets, f))
        open(os.path.join(assets, "cover.qoi"), "wb").write(encode_qoi(coverfn(), W, H))
    open(os.path.join(OUT, "index.ost"), "wb").write(idx)
    print("bibliotheque:", len(STORIES), "histoires ->", OUT)
    for dp, dn, fn in os.walk(OUT):
        for f in sorted(fn):
            p = os.path.join(dp, f); print("  ", os.path.relpath(p, OUT), os.path.getsize(p))

if __name__ == "__main__":
    build(sys.argv[1], sys.argv[2], sys.argv[3])
