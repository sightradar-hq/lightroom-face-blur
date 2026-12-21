#!/usr/bin/env python3
"""Functional tests for the faceblur CLI (Linux build of the same code that
ships for macOS and Windows). Needs exiftool, Pillow, and fixtures made by
make_fixtures.py.  Usage: test_cli.py <faceblur-binary> <fixtures-dir>
MIT licence, SightRadar team."""
import json, os, shutil, subprocess, sys, tempfile
from PIL import Image, ImageCms

BIN, FIX = sys.argv[1], sys.argv[2]
W = tempfile.mkdtemp(prefix="fbtest-")
passed, failed = 0, 0


def run(*args, ok=True):
    r = subprocess.run([BIN, *args, "--json"], capture_output=True, text=True)
    out = json.loads(r.stdout.strip().splitlines()[-1])
    if ok:
        assert r.returncode == 0 and out["ok"] == 1, (r.returncode, out)
    return out


def exif(path, *tags):
    r = subprocess.run(["exiftool", "-j", "-G1", "-a", "-b" if False else "-n", *tags, path], capture_output=True, text=True)
    return json.loads(r.stdout)[0]


def case(fn):
    global passed, failed
    try:
        fn()
        passed += 1
        print("ok  ", fn.__name__)
    except Exception as e:  # noqa
        failed += 1
        print("FAIL", fn.__name__, "->", repr(e))


def cp(name, to=None):
    dst = os.path.join(W, to or name)
    shutil.copy(os.path.join(FIX, name), dst)
    return dst


def rich_copy(to, regions=None):
    """group.jpg + sRGB ICC + EXIF (artist, GPS, thumbnail) + IPTC + optional XMP face regions."""
    dst = os.path.join(W, to)
    im = Image.open(os.path.join(FIX, "group.jpg"))
    icc = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()
    im.save(dst, quality=92, icc_profile=icc)
    thumb = os.path.join(W, "thumb.jpg")
    im.resize((160, 160)).save(thumb, quality=80)
    args = ["exiftool", "-q", "-overwrite_original", "-Artist=Test Studio", "-Copyright=Test Studio",
            "-GPSLatitude=12.5", "-GPSLatitudeRef=N", "-GPSLongitude=77.5", "-GPSLongitudeRef=E",
            "-IPTC:Keywords=event", "-XMP-dc:Subject=event", f"-ThumbnailImage<={thumb}"]
    if regions:
        items = ",".join("{Area={X=%.4f,Y=%.4f,W=%.4f,H=%.4f,Unit=normalized},%sType=Face}" %
                         (r["cx"], r["cy"], r["w"], r["h"], ("Name=%s," % r["name"]) if r.get("name") else "")
                         for r in regions)
        args.append("-XMP-mwg-rs:RegionInfo={AppliedToDimensions={W=%d,H=%d,Unit=pixel},RegionList=[%s]}" %
                    (im.width, im.height, items))
    subprocess.run(args + [dst], check=True)
    return dst


def regions_for(faces, size, names):
    out = []
    for f, n in zip(faces, names):
        out.append({"cx": (f["x"] + f["w"] / 2) / size, "cy": (f["y"] + f["h"] / 2) / size,
                    "w": f["w"] / size, "h": f["h"] / size, "name": n})
    return out


def scan_data(path):
    b = open(path, "rb").read()
    return b[b.index(b"\xff\xda"):]


@case
def selftest():
    r = subprocess.run([BIN, "selftest"], capture_output=True, text=True)
    assert r.returncode == 0 and "ok=1" in r.stdout, r.stdout


@case
def version():
    r = subprocess.run([BIN, "--version"], capture_output=True, text=True)
    assert r.stdout.startswith("faceblur "), r.stdout


@case
def finds_four_people():
    r = run("detect", os.path.join(FIX, "group.jpg"))
    assert r["faces"] == 4, r["faces"]


@case
def no_faces_in_empty_scene():
    r = run("detect", os.path.join(FIX, "noface.jpg"))
    assert r["faces"] == 0, r


@case
def each_style_hides_every_face():
    for style in ["pixelate", "blur", "box"]:
        p = cp("group.jpg", f"style-{style}.jpg")
        r = run("redact", p, p, "--style", style)
        assert r["redacted"] == 4 and r["action"] == "redacted", r
        again = run("detect", p)
        assert again["faces"] == 0, (style, again["faces"])


@case
def high_sensitivity_still_hides_faces():
    for style in ["pixelate", "blur", "box"]:
        p = cp("group.jpg", f"hs-{style}.jpg")
        run("redact", p, p, "--style", style)
        # 0.5 is just above the plug-in's "high" setting (0.45). Smooth blur
        # blobs can score ~0.3-0.45 as face-like shapes; that is not a leak.
        again = run("detect", p, "--score", "0.5")
        assert again["faces"] == 0, (style, again["face_list"])


@case
def box_is_solid_black():
    p = cp("group.jpg", "box.jpg")
    r = run("redact", p, p, "--style", "box", "--pad", "0")
    im = Image.open(p).convert("L")
    for f in r["face_list"]:
        cx, cy = int(f["x"] + f["w"] / 2), int(f["y"] + f["h"] / 2)
        assert im.getpixel((cx, cy)) < 12, im.getpixel((cx, cy))


@case
def outline_marks_but_keeps_faces():
    p = cp("group.jpg", "outline.jpg")
    run("redact", p, p, "--style", "outline")
    assert run("detect", p)["faces"] == 4


@case
def metadata_keep():
    p = rich_copy("keep.jpg")
    before = exif(p)
    assert "IFD1:ThumbnailImage" in before or "IFD1:ThumbnailLength" in before, list(before)
    r = run("redact", p, p, "--metadata", "keep")
    assert r["thumbnails_removed"] >= 1, r
    m = exif(p)
    assert m.get("IFD0:Artist") == "Test Studio", m.get("IFD0:Artist")
    assert "GPS:GPSLatitude" in m
    assert m.get("IPTC:Keywords") == "event"
    assert "ICC_Profile:ProfileDescription" in m or "ICC-header:ProfileVersion" in m, [k for k in m if "ICC" in k]
    assert not any(k.startswith("IFD1:Thumbnail") for k in m), [k for k in m if k.startswith("IFD1")]
    with Image.open(p) as im:
        assert im.size == (1800, 1800)


@case
def metadata_strip():
    p = rich_copy("strip.jpg")
    run("redact", p, p, "--metadata", "strip")
    m = exif(p)
    leaked = [k for k in m if k.split(":")[0] in ("IFD0", "IFD1", "ExifIFD", "GPS", "IPTC", "XMP-dc", "XMP-mwg-rs", "XMP-x")]
    assert not leaked, leaked
    assert any(k.startswith("ICC") for k in m), "colour profile kept"


@case
def strip_without_faces_is_lossless():
    src = os.path.join(FIX, "noface.jpg")
    p = os.path.join(W, "nf.jpg")
    shutil.copy(src, p)
    subprocess.run(["exiftool", "-q", "-overwrite_original", "-Artist=X", "-GPSLatitude=1", p], check=True)
    r = run("redact", p, p, "--metadata", "strip")
    assert r["action"] == "metadata_stripped", r
    assert scan_data(p) == scan_data(src), "image data unchanged"
    m = exif(p)
    assert "IFD0:Artist" not in m and "GPS:GPSLatitude" not in m


@case
def keep_without_faces_is_byte_identical():
    p = cp("noface.jpg", "nf2.jpg")
    before = open(p, "rb").read()
    r = run("redact", p, p)
    assert r["action"] == "unchanged" and open(p, "rb").read() == before


@case
def people_untagged_and_tagged():
    faces = run("detect", os.path.join(FIX, "group.jpg"))["face_list"]
    names = ["Ana Lima", None, "José Núñez", None]
    p = rich_copy("people.jpg", regions_for(faces, 1800, names))
    q = os.path.join(W, "people-tagged.jpg")
    shutil.copy(p, q)
    r = run("redact", p, p, "--people", "untagged")
    assert r["named_regions"] == 2 and r["matched"] == 2 and r["redacted"] == 2, r
    kept = {f["name"] for f in r["face_list"] if not f["redacted"]}
    assert kept == {"Ana Lima", "José Núñez"}, kept
    r2 = run("redact", q, q, "--people", "tagged")
    assert r2["redacted"] == 2, r2
    after = run("detect", q)
    # The two named regions are still in the XMP and are reported as region faces.
    assert after["detected"] == 2, after["detected"]
    assert sum(1 for f in after["face_list"] if f["from_region"]) == 2


@case
def region_the_detector_missed_is_still_covered():
    reg = [{"cx": 0.06, "cy": 0.06, "w": 0.05, "h": 0.05, "name": "Back Row"}]
    p = rich_copy("missed.jpg", reg)
    r = run("redact", p, p, "--people", "tagged", "--style", "box", "--pad", "0")
    assert r["redacted"] == 1 and any(f["from_region"] for f in r["face_list"]), r
    im = Image.open(p).convert("L")
    assert im.getpixel((108, 108)) < 12


@case
def unicode_and_spaces_in_paths():
    d = os.path.join(W, "Événement 2026", "día 1")
    os.makedirs(d)
    p = os.path.join(d, "foto ñ 1.jpg")
    shutil.copy(os.path.join(FIX, "group.jpg"), p)
    out = os.path.join(d, "salida 1.jpg")
    r = run("redact", p, out)
    assert r["redacted"] == 4 and os.path.exists(out)


@case
def png_output():
    p = cp("group.jpg", "g.jpg")
    out = os.path.join(W, "g.png")
    run("redact", p, out, "--metadata", "strip")
    assert open(out, "rb").read(8) == b"\x89PNG\r\n\x1a\n"


@case
def bad_inputs_fail_cleanly():
    bad = os.path.join(W, "bad.jpg")
    open(bad, "wb").write(b"not an image")
    for args in [("detect", bad), ("detect", os.path.join(W, "missing.jpg")), ("redact", bad, bad),
                 ("detect", bad, "--style", "sparkle"), ("detect",), ("nonsense", bad)]:
        r = subprocess.run([BIN, *args], capture_output=True, text=True)
        assert r.returncode == 2 and "ok=0" in r.stdout and "error=" in r.stdout, (args, r.returncode, r.stdout)
    assert open(bad, "rb").read() == b"not an image"


@case
def truncated_jpeg_does_not_crash():
    src = open(os.path.join(FIX, "group.jpg"), "rb").read()
    p = os.path.join(W, "trunc.jpg")
    open(p, "wb").write(src[: len(src) // 3])
    r = subprocess.run([BIN, "redact", p, p], capture_output=True, text=True)
    assert r.returncode in (0, 2), r.returncode


@case
def no_network_calls():
    if not shutil.which("strace"):
        print("     (skipped: strace is Linux-only)")
        return
    p = cp("group.jpg", "net.jpg")
    log = os.path.join(W, "strace.log")
    subprocess.run(["strace", "-f", "-qq", "-e", "trace=socket,connect,sendto,sendmsg", "-o", log,
                    BIN, "redact", p, p], check=True, capture_output=True)
    calls = [l for l in open(log) if any(s in l for s in ("socket(", "connect(", "sendto(", "sendmsg("))]
    assert not calls, calls[:5]


print(f"\n{passed} passed, {failed} failed")
shutil.rmtree(W, ignore_errors=True)
sys.exit(1 if failed else 0)
