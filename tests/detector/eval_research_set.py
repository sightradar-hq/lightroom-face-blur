#!/usr/bin/env python3
"""Accuracy on a public research face set in the common "bbx_gt.txt" format
(file name, count, then x y w h blur expression illumination invalid occlusion pose).
Used on test machines only: the photos are never committed or shipped, and
published numbers do not name the set.
Usage: eval_research_set.py <faceblur> <images-dir> <gt.txt> [--only cat1,cat2] [faceblur args...]
MIT licence, SightRadar team."""
import json, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor

BIN, IMG, GT = sys.argv[1:4]
rest = sys.argv[4:]
only = None
if rest[:1] == ["--only"]:
    only = set(rest[1].split(","))
    rest = rest[2:]

items = []
lines = open(GT).read().split("\n")
i = 0
while i < len(lines) and lines[i].strip():
    name = lines[i].strip(); n = int(lines[i + 1]); boxes = []
    for k in range(max(n, 1)):
        v = list(map(int, lines[i + 2 + k].split()[:10]))
        if n:
            boxes.append(v)
    i += 2 + max(n, 1)
    cat = name.split("/")[0]
    if only and not any(cat.endswith(o) for o in only):
        continue
    items.append((name, boxes))


def iou(a, b):
    ax2, ay2, bx2, by2 = a[0] + a[2], a[1] + a[3], b[0] + b[2], b[1] + b[3]
    iw = max(0, min(ax2, bx2) - max(a[0], b[0])); ih = max(0, min(ay2, by2) - max(a[1], b[1]))
    inter = iw * ih
    u = a[2] * a[3] + b[2] * b[3] - inter
    return inter / u if u else 0


def run(item):
    name, boxes = item
    t = time.time()
    r = subprocess.run([BIN, "detect", f"{IMG}/{name}", "--json", "--min-face", "1", "--threads", "1"] + rest,
                       capture_output=True, text=True)
    return name, boxes, json.loads(r.stdout), time.time() - t


buckets = {"8-15": [0, 0], "16-23": [0, 0], "24-31": [0, 0], "32-63": [0, 0], "64+": [0, 0]}
fp = 0; dets_total = 0; secs = []
with ThreadPoolExecutor(4) as ex:
    for name, boxes, out, dt in ex.map(run, items):
        secs.append(dt)
        dets = [(d["x"], d["y"], d["w"], d["h"]) for d in out.get("face_list", [])]
        dets_total += len(dets)
        used = set()
        for b in boxes:
            x, y, w, h, blur, expr, ill, invalid, occ, pose = b
            best, bi = 0, -1
            for j, d in enumerate(dets):
                v = iou((x, y, w, h), d)
                if v > best:
                    best, bi = v, j
            if best >= 0.4:
                used.add(bi)
            s = min(w, h)
            if invalid or s < 8:
                continue
            key = "8-15" if s < 16 else "16-23" if s < 24 else "24-31" if s < 32 else "32-63" if s < 64 else "64+"
            buckets[key][1] += 1
            buckets[key][0] += best >= 0.4
        # A detection that overlaps no labelled face at all counts as a false mark.
        for j, d in enumerate(dets):
            if j in used:
                continue
            if max((iou((b[0], b[1], b[2], b[3]), d) for b in boxes), default=0) < 0.1:
                fp += 1
secs.sort()
print(json.dumps({
    "args": rest, "only": sorted(only) if only else "all", "images": len(items), "detections": dets_total,
    "false_marks": fp, "false_marks_per_image": round(fp / max(1, len(items)), 3),
    "recall_by_min_side_px": {k: f"{v[0]}/{v[1]} = {100 * v[0] / max(1, v[1]):.1f}%" for k, v in buckets.items()},
    "recall_16px_plus": f"{100 * sum(v[0] for k, v in buckets.items() if k != '8-15') / max(1, sum(v[1] for k, v in buckets.items() if k != '8-15')):.1f}%",
    "median_s_per_image_1thread": round(secs[len(secs) // 2], 3),
}))
