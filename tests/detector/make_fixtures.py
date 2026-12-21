#!/usr/bin/env python3
"""Builds synthetic test photos from the synthetic faces in tests/fixtures/faces
(people who do not exist). Writes into an output folder:
  group.jpg          the 4-person sample, 1800 px, with EXIF + XMP face regions
  noface.jpg         a photo with no faces
  crowd_24mp.jpg     6000x4000 'crowd' with faces from 20 px to 700 px wide
  crowd_24mp.json    ground-truth face boxes for crowd_24mp.jpg
Usage: make_fixtures.py <faceblur-binary> <out-dir>
MIT licence, SightRadar team."""
import json, os, random, subprocess, sys
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
FACES = os.path.join(HERE, "..", "fixtures", "faces")
BIN, OUT = sys.argv[1], sys.argv[2]
os.makedirs(OUT, exist_ok=True)
random.seed(7)


def detect(path):
    r = subprocess.run([BIN, "detect", path, "--json", "--min-face", "8"], capture_output=True, text=True)
    return json.loads(r.stdout)


def background(w, h):
    img = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(img)
    for y in range(0, h, 8):
        t = y / h
        d.rectangle([0, y, w, y + 8], fill=(int(70 + 90 * t), int(90 + 60 * t), int(120 - 40 * t)))
    for _ in range(400):
        x, y = random.randrange(w), random.randrange(h)
        r = random.randrange(20, 160)
        c = tuple(random.randrange(40, 200) for _ in range(3))
        d.ellipse([x - r, y - r, x + r, y + r], fill=c)
    return img.filter(ImageFilter.GaussianBlur(6))


# 1. Single-face portraits and their face boxes.
portraits = []
tmp = os.path.join(OUT, "_p.jpg")
for name in sorted(os.listdir(FACES)):
    im = Image.open(os.path.join(FACES, name)).convert("RGB")
    im.save(tmp, quality=95)
    res = detect(tmp)
    if res.get("faces") != 1:
        print("skip (not exactly one face):", name, res.get("faces"))
        continue
    f = res["face_list"][0]
    portraits.append((name, im, (f["x"], f["y"], f["w"], f["h"])))
os.remove(tmp)
print("portraits:", len(portraits))

# 2. Crowd: rows of people, small at the back, large at the front.
W, H = 6000, 4000
crowd = background(W, H)
gt = []
rows = [(22, 34), (30, 22), (44, 16), (70, 11), (120, 7), (220, 4), (420, 2), (700, 1)]  # (face px, count)
y = 60
for face_px, count in rows:
    scale_items = []
    for i in range(count):
        name, im, (fx, fy, fw, fh) = portraits[(len(gt) + i) % len(portraits)]
        s = face_px / fw
        pw, ph = max(1, int(im.width * s)), max(1, int(im.height * s))
        scale_items.append((im.resize((pw, ph), Image.LANCZOS), (fx * s, fy * s, fw * s, fh * s), pw, ph))
    row_h = max(it[3] for it in scale_items)
    if y + row_h > H:
        break
    gap = (W - sum(it[2] for it in scale_items)) / (count + 1)
    x = gap
    for im, (fx, fy, fw, fh), pw, ph in scale_items:
        crowd.paste(im, (int(x), int(y)))
        gt.append({"x": int(x) + fx, "y": int(y) + fy, "w": fw, "h": fh, "size": face_px})
        x += pw + gap
    y += row_h + 30
crowd.save(os.path.join(OUT, "crowd_24mp.jpg"), quality=92)
json.dump({"width": W, "height": H, "faces": gt}, open(os.path.join(OUT, "crowd_24mp.json"), "w"), indent=1)
print("crowd faces:", len(gt))

# 3. Four-person sample and a no-face photo.
g = Image.open(os.path.join(HERE, "..", "fixtures", "group4.webp")).convert("RGB").resize((1800, 1800), Image.LANCZOS)
g.save(os.path.join(OUT, "group.jpg"), quality=92)
background(2400, 1600).save(os.path.join(OUT, "noface.jpg"), quality=90)
