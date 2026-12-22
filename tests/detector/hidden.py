#!/usr/bin/env python3
"""Are the faces of a photo really hidden in another file? Compares the fine
detail (eyes, nose, mouth) inside each face, before and after.

A face *detector* is the wrong judge: the soft blur keeps the skin tone and the
outline of the head on purpose, so a detector may still say "a face is here".
eval_identity.py checks that a face model can no longer tell who it is.

Usage: hidden.py <faceblur> <original> <covered file>   exit 0 = every face hidden
MIT licence, SightRadar team."""
import json, subprocess, sys
from PIL import Image, ImageChops, ImageFilter, ImageStat

LIMIT = 0.2  # share of the detail that may be left
LIMIT_BLOCKS = 0.35  # pixel blocks: the edges between the blocks count as detail


def detail_left(original, covered, face):
    """Fine detail left in the middle of the face (0 = none, 1 = all)."""
    x, y, w, h = face["x"], face["y"], face["w"], face["h"]
    box = tuple(int(v) for v in (x + 0.12 * w, y + 0.15 * h, x + 0.88 * w, y + 0.9 * h))
    out = []
    for im in (original, covered):
        part = im.convert("L").crop(box)
        soft = part.filter(ImageFilter.GaussianBlur(max(1.0, 0.05 * w)))
        out.append(ImageStat.Stat(ImageChops.difference(part, soft)).mean[0])
    return out[1] / max(out[0], 1e-6)


def worst(original, covered, faces):
    a, b = Image.open(original), Image.open(covered)
    if a.size != b.size:
        return 1.0
    return max([detail_left(a, b, f) for f in faces] or [0.0])


if __name__ == "__main__":
    found = json.loads(subprocess.run([sys.argv[1], "detect", sys.argv[2], "--json"], capture_output=True, text=True).stdout)
    left = worst(sys.argv[2], sys.argv[3], found["face_list"])
    print("detail left: %.3f in %d faces" % (left, found["faces"]))
    sys.exit(0 if left < LIMIT else 1)
