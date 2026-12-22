#!/usr/bin/env python3
"""Can a face model still tell who a covered face is? For every portrait: covers
the face, then compares it with the uncovered one, as saved and after sharpening.
Needs python3-opencv or opencv-python (4.5.4+) and the SFace model from OpenCV Zoo.
Usage: eval_identity.py <faceblur> <sface.onnx> <image>...     MIT licence, SightRadar team."""
import json, os, subprocess, sys, tempfile
import cv2, numpy as np

BIN, MODEL, FILES = sys.argv[1], sys.argv[2], sys.argv[3:]
MATCH = 0.363  # OpenCV's "same person" limit for this model
sf = cv2.FaceRecognizerSF.create(MODEL, "")
W = tempfile.mkdtemp()


def feature(img, f):
    row = np.array([f["x"], f["y"], f["w"], f["h"], *[v for p in f["points"] for v in p], 1], np.float32)
    return sf.feature(sf.alignCrop(img, row)).copy()


def sharpen(img, side):
    s = max(1.0, 0.08 * side)
    return cv2.addWeighted(img, 4, cv2.GaussianBlur(img, (0, 0), s), -3, 0)


base, scores = [], {}
for path in FILES:
    img = cv2.imread(path)
    if img is None:
        continue
    src = os.path.join(W, "a.png")
    cv2.imwrite(src, img)
    faces = json.loads(subprocess.run([BIN, "detect", src, "--json"], capture_output=True, text=True).stdout)["face_list"]
    if not faces:
        continue
    f = max(faces, key=lambda q: q["w"] * q["h"])
    who = feature(img, f)
    base.append(who)
    for style in ("blur", "strong", "pixelate", "box"):
        out = os.path.join(W, "b.jpg")
        subprocess.run([BIN, "redact", src, out, "--style", style], check=True, capture_output=True)
        hid = cv2.imread(out)
        for name, im in ((style, hid), (style + ", sharpened", sharpen(hid, f["w"]))):
            scores.setdefault(name, []).append(sf.match(who, feature(im, f), cv2.FaceRecognizerSF_FR_COSINE))
other = [sf.match(base[i], base[j], cv2.FaceRecognizerSF_FR_COSINE) for i in range(len(base)) for j in range(i)]
print("portraits %d; different people score up to %.2f (mean %.2f); limit for a match %.3f" % (len(base), max(other or [0]), np.mean(other or [0]), MATCH))
bad = 0
for name, v in scores.items():
    n = sum(s >= MATCH for s in v)
    bad += n
    print("%-22s mean %.2f, highest %.2f, still matched: %d of %d" % (name, np.mean(v), max(v), n, len(v)))
sys.exit(1 if bad else 0)
