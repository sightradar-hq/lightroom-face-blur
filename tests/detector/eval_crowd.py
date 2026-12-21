#!/usr/bin/env python3
"""Recall, false marks and speed on crowd_24mp.jpg.
Usage: eval_crowd.py <faceblur-binary> <fixtures-dir> [extra faceblur args...]
MIT licence, SightRadar team."""
import json, subprocess, sys, time

BIN, DIR, extra = sys.argv[1], sys.argv[2], sys.argv[3:]
gt = json.load(open(f"{DIR}/crowd_24mp.json"))["faces"]


def iou(a, b):
    ax2, ay2, bx2, by2 = a["x"] + a["w"], a["y"] + a["h"], b["x"] + b["w"], b["y"] + b["h"]
    iw = max(0, min(ax2, bx2) - max(a["x"], b["x"]))
    ih = max(0, min(ay2, by2) - max(a["y"], b["y"]))
    inter = iw * ih
    return inter / (a["w"] * a["h"] + b["w"] * b["h"] - inter)


runs = []
for _ in range(3):
    t = time.time()
    r = subprocess.run([BIN, "detect", f"{DIR}/crowd_24mp.jpg", "--json", "--min-face", "8"] + extra,
                       capture_output=True, text=True)
    runs.append(time.time() - t)
out = json.loads(r.stdout)
dets = out["face_list"]
used = set()
by_size = {}
for g in gt:
    best, bi = 0, -1
    for i, d in enumerate(dets):
        v = iou(g, d)
        if v > best:
            best, bi = v, i
    hit = best >= 0.3
    if hit:
        used.add(bi)
    s = by_size.setdefault(g["size"], [0, 0])
    s[0] += hit
    s[1] += 1
fp = len(dets) - len(used)
print(json.dumps({
    "args": extra, "faces_true": len(gt), "found": sum(v[0] for v in by_size.values()),
    "false_marks": fp, "recall_by_face_px": {k: f"{v[0]}/{v[1]}" for k, v in sorted(by_size.items())},
    "wall_s_runs": [round(x, 2) for x in runs], "detect_ms": out["detect_ms"], "total_ms": out["total_ms"],
}))
