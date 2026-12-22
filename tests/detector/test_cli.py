#!/usr/bin/env python3
"""Functional tests for the faceblur CLI (Linux build of the same code that
ships for macOS and Windows). Needs exiftool, Pillow, and fixtures made by
make_fixtures.py.  Usage: test_cli.py <faceblur-binary> <fixtures-dir>
MIT licence, SightRadar team."""
import json, os, shutil, subprocess, sys, tempfile
from PIL import Image, ImageCms
from hidden import LIMIT, LIMIT_BLOCKS, worst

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
    for style in ["pixelate", "blur", "strong", "box"]:
        p = cp("group.jpg", f"style-{style}.jpg")
        r = run("redact", p, p, "--style", style)
        assert r["redacted"] == 4 and r["action"] == "redacted", r
        left = worst(os.path.join(FIX, "group.jpg"), p, r["face_list"])
        assert left < (LIMIT_BLOCKS if style == "pixelate" else LIMIT), (style, left)


@case
def blur_is_soft_and_only_on_the_face():
    """No box: well outside the face nothing changes, and there is no hard edge."""
    from PIL import ImageChops
    src = os.path.join(W, "soft.png")
    im = Image.open(os.path.join(FIX, "group.jpg")).convert("RGB")
    im.save(src)
    out = os.path.join(W, "soft-out.png")
    r = run("redact", src, out)
    diff = ImageChops.difference(im, Image.open(out).convert("RGB")).convert("L")
    for f in r["face_list"]:
        diff.paste(0, tuple(int(v) for v in (f["x"] - 0.5 * f["w"], f["y"] - 0.5 * f["h"], f["x"] + 1.5 * f["w"], f["y"] + 1.5 * f["h"])))
    assert diff.getextrema()[1] == 0, diff.getextrema()
    # The corners stay as they are: a rectangle of the same size would change them.
    full = ImageChops.difference(im, Image.open(out).convert("RGB")).convert("L").point(lambda v: 255 if v else 0)
    for f in r["face_list"]:
        area = full.crop(tuple(int(v) for v in (f["x"] - 0.5 * f["w"], f["y"] - 0.5 * f["h"], f["x"] + 1.5 * f["w"], f["y"] + 1.5 * f["h"])))
        b = area.getbbox()
        for x, y in ((b[0], b[1]), (b[2] - 1, b[1]), (b[0], b[3] - 1), (b[2] - 1, b[3] - 1)):
            assert area.getpixel((x, y)) == 0, "square corner"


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
    src = os.path.join(FIX, "group.jpg")
    for f in r2["face_list"]:  # exactly the named ones are hidden
        assert (worst(src, q, [f]) < LIMIT) == bool(f["name"]), (f["name"], worst(src, q, [f]))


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


def pixel_info(path):
    r = subprocess.run(["identify", "-format", "%z %[channels] %[colorspace]", path], capture_output=True, text=True)
    return r.stdout


def png_with(name, bits=8, alpha=False, regions=None):
    """group.jpg as a PNG with a colour profile, EXIF, XMP (with a thumbnail inside)."""
    dst = os.path.join(W, name)
    icc = os.path.join(W, "wide.icc")
    open(icc, "wb").write(ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes())
    im = Image.open(os.path.join(FIX, "group.jpg")).convert("RGBA" if alpha else "RGB")
    if alpha:
        im.putalpha(Image.linear_gradient("L").resize(im.size))
    im.save(dst, icc_profile=open(icc, "rb").read())
    if bits == 16:
        tool = shutil.which("magick") or "convert"
        subprocess.run([tool, dst, "-depth", "16", "-evaluate", "add", "0.2%", "-profile", icc, "PNG48:" + dst], check=True)
    thumb = os.path.join(W, "thumb.jpg")
    im.convert("RGB").resize((160, 160)).save(thumb, quality=80)
    args = ["exiftool", "-q", "-overwrite_original", "-EXIF:Artist=Test Studio", "-EXIF:GPSLatitude=12.5",
            "-XMP-dc:Subject=event", f"-XMP-xmp:ThumbnailImage<={thumb}", "-XMP-xmp:ThumbnailFormat=JPEG"]
    if regions:
        items = ",".join("{Area={X=%.4f,Y=%.4f,W=%.4f,H=%.4f,Unit=normalized},Name=%s,Type=Face}" %
                         (r["cx"], r["cy"], r["w"], r["h"], r["name"]) for r in regions)
        args.append("-XMP-mwg-rs:RegionInfo={AppliedToDimensions={W=1800,H=1800,Unit=pixel},RegionList=[%s]}" % items)
    subprocess.run(args + [dst], check=True)
    return dst


@case
def png_keeps_profile_depth_and_metadata():
    p = png_with("rich16.png", bits=16)
    src = os.path.join(W, "rich16-src.png")
    shutil.copy(p, src)
    icc = Image.open(p).info.get("icc_profile")
    assert icc and pixel_info(p).startswith("16"), pixel_info(p)
    r = run("redact", p, p)
    assert r["redacted"] == 4 and r["thumbnails_removed"] >= 1, r
    assert pixel_info(p).startswith("16"), pixel_info(p)
    assert Image.open(p).info.get("icc_profile") == icc, "colour profile kept"
    m = exif(p)
    assert m.get("IFD0:Artist") == "Test Studio" and any("GPSLatitude" in k for k in m), m
    assert "XMP-dc:Subject" in m and "XMP-xmp:ThumbnailImage" not in m, [k for k in m if "XMP" in k]
    assert worst(src, p, r["face_list"]) < LIMIT


@case
def png_strip_and_transparency():
    p = png_with("alpha.png", alpha=True)
    before = Image.open(p).getchannel("A").tobytes()
    icc = Image.open(p).info.get("icc_profile")
    r = run("redact", p, p, "--metadata", "strip", "--style", "box")
    im = Image.open(p)
    assert r["redacted"] == 4 and im.mode == "RGBA" and im.info.get("icc_profile") == icc
    x = int(r["face_list"][0]["x"] + 20); y = int(r["face_list"][0]["y"] + 20)
    assert im.getpixel((x, y)) == (0, 0, 0, 255), im.getpixel((x, y))
    corner = im.getchannel("A").crop((0, 0, 20, 1800)).tobytes()
    assert corner == Image.frombytes("L", (1800, 1800), before).crop((0, 0, 20, 1800)).tobytes(), "transparency kept"
    m = exif(p)
    assert not [k for k in m if k.split(":")[0] in ("IFD0", "GPS") or k.startswith("XMP")], list(m)


@case
def png_names_are_read():
    faces = run("detect", os.path.join(FIX, "group.jpg"))["face_list"]
    p = png_with("named.png", regions=regions_for(faces[:1], 1800, ["Ana Lima"]))
    r = run("redact", p, p, "--people", "tagged")
    assert r["named_regions"] == 1 and r["redacted"] == 1, r


@case
def png_without_faces_is_not_reencoded():
    p = os.path.join(W, "plain.png")
    Image.open(os.path.join(FIX, "noface.jpg")).save(p)
    before = open(p, "rb").read()
    assert run("redact", p, p)["action"] == "unchanged" and open(p, "rb").read() == before


@case
def one_name_covers_only_one_face():
    """Two people cheek to cheek: the named region overlaps both boxes. Only the
    named person may stay visible."""
    src = Image.open(os.path.join(FIX, "group.jpg"))
    f = run("detect", os.path.join(FIX, "group.jpg"))["face_list"][0]
    m = 0.05 * f["w"]
    face = src.crop((int(f["x"] - m), int(f["y"] - m), int(f["x"] + f["w"] + m), int(f["y"] + f["h"] + m)))
    im = Image.new("RGB", (1800, 1800), (120, 130, 140))
    im.paste(face, (500, 700))
    im.paste(face.transpose(Image.FLIP_LEFT_RIGHT), (500 + face.width, 700))
    p = os.path.join(W, "cheek.jpg")
    im.save(p, quality=95)
    found = run("detect", p)["face_list"]
    assert len(found) == 2, found
    a, b = sorted(found, key=lambda q: q["x"])
    # Lightroom's regions are generous: this one reaches over a third of the neighbour.
    x0, x1 = a["x"], b["x"] + 0.45 * b["w"]
    reg = {"X": (x0 + x1) / 2 / 1800, "Y": (a["y"] + a["h"] / 2) / 1800, "W": (x1 - x0) / 1800, "H": a["h"] / 1800}
    subprocess.run(["exiftool", "-q", "-overwrite_original",
                    "-XMP-mwg-rs:RegionInfo={AppliedToDimensions={W=1800,H=1800,Unit=pixel},RegionList=[{Area={X=%(X).4f,Y=%(Y).4f,W=%(W).4f,H=%(H).4f,Unit=normalized},Name=Ana,Type=Face}]}" % reg, p], check=True)
    r = run("redact", p, p, "--people", "untagged")
    assert r["matched"] == 1 and r["redacted"] == 1, r


@case
def sideways_photos():
    """All 8 EXIF orientations: faces found, covered in the right place, tag kept even after strip."""
    undo = {1: None, 2: Image.FLIP_LEFT_RIGHT, 3: Image.ROTATE_180, 4: Image.FLIP_TOP_BOTTOM, 5: Image.TRANSPOSE,
            6: Image.ROTATE_90, 7: Image.TRANSVERSE, 8: Image.ROTATE_270}
    src = Image.open(os.path.join(FIX, "group.jpg")).crop((0, 0, 1800, 1000))
    for o, op in undo.items():
        p = os.path.join(W, "o%d.jpg" % o)
        ex = Image.Exif()
        ex[0x0112] = o
        (src.transpose(op) if op is not None else src).save(p, quality=95, exif=ex)
        want = run("detect", p)["faces"]
        assert want == 2, (o, want)
        r = run("redact", p, p, "--metadata", "strip")
        plain = os.path.join(W, "o-plain.jpg")
        (src.transpose(op) if op is not None else src).save(plain, quality=95)
        assert r["redacted"] == 2 and worst(plain, p, r["face_list"]) < LIMIT, (o, worst(plain, p, r["face_list"]))
        assert Image.open(p).getexif().get(0x0112, 1) == o, o


@case
def grey_jpeg_stays_grey():
    p = os.path.join(W, "grey.jpg")
    Image.open(os.path.join(FIX, "group.jpg")).convert("L").save(p, quality=92)
    r = run("redact", p, p)
    assert r["redacted"] == 4 and Image.open(p).mode == "L", (r["redacted"], Image.open(p).mode)


@case
def colours_outside_faces_do_not_shift():
    p = rich_copy("colour.jpg")
    before = Image.open(p).convert("RGB").resize((36, 36), Image.BOX)
    faces = run("redact", p, p, "--quality", "95")["face_list"]
    after = Image.open(p).convert("RGB").resize((36, 36), Image.BOX)
    worst, cells = 0, 0
    for cx in range(36):
        for cy in range(36):
            x, y = cx * 50, cy * 50
            if any(f["x"] - 0.4 * f["w"] < x + 50 and x < f["x"] + 1.4 * f["w"] and
                   f["y"] - 0.4 * f["h"] < y + 50 and y < f["y"] + 1.4 * f["h"] for f in faces):
                continue
            cells += 1
            worst = max([worst] + [abs(u - v) for u, v in zip(before.getpixel((cx, cy)), after.getpixel((cx, cy)))])
    assert cells > 200 and worst <= 1, (cells, worst)


@case
def rgb_coded_jpeg_keeps_its_colours():
    """A JPEG whose Adobe marker says "RGB, not YCbCr": the old marker must not be copied."""
    p = os.path.join(W, "rgbcoded.jpg")
    tool = shutil.which("magick") or "convert"
    subprocess.run([tool, os.path.join(FIX, "group.jpg"), "-colorspace", "sRGB", "-define", "jpeg:colorspace=RGB",
                    "-sampling-factor", "1x1", p], check=True)
    a = Image.open(p).convert("RGB").resize((8, 8), Image.BOX)
    run("redact", p, p, "--pad", "0", "--min-face", "100", "--quality", "95")
    b = Image.open(p).convert("RGB").resize((8, 8), Image.BOX)
    diff = sum(abs(x - y) for q, w in zip(a.getdata(), b.getdata()) for x, y in zip(q, w)) / 192
    assert diff < 12, diff


@case
def file_size_limit():
    p = cp("group.jpg", "limit.jpg")
    r = run("redact", p, p, "--quality", "92", "--max-bytes", "150000")
    assert os.path.getsize(p) <= 150000 and "over_limit" not in r and r["quality"] < 92, (os.path.getsize(p), r["quality"])
    p = cp("group.jpg", "limit2.jpg")
    assert run("redact", p, p, "--max-bytes", "3000").get("over_limit") == 1


@case
def pictures_hidden_in_xmp_are_removed():
    p = rich_copy("xmpthumb.jpg")
    thumb = os.path.join(W, "thumb.jpg")
    subprocess.run(["exiftool", "-q", "-overwrite_original", f"-XMP-xmp:ThumbnailImage<={thumb}", "-XMP-xmp:ThumbnailFormat=JPEG", p], check=True)
    assert "XMP-xmp:ThumbnailImage" in exif(p)
    run("redact", p, p)
    m = exif(p)
    assert "XMP-xmp:ThumbnailImage" not in m and m.get("XMP-dc:Subject") == "event", [k for k in m if "XMP" in k]
    assert not [k for k in m if "Preview" in k or "Thumbnail" in k], list(m)


@case
def camera_previews_in_the_maker_note_are_removed():
    """Cameras keep a small copy of the photo in their private MakerNote block."""
    import struct
    small = os.path.join(W, "mini.jpg")
    Image.open(os.path.join(FIX, "group.jpg")).resize((160, 160)).save(small, quality=70)
    mini = open(small, "rb").read()
    for end in ("<", ">"):
        def entry(tag, typ, n, val):
            return struct.pack(end + "HHI", tag, typ, n) + (val if isinstance(val, bytes) else struct.pack(end + "I", val))
        short = lambda v: struct.pack(end + "HH", v, 0)
        make = b"TestCam\0"
        note = b"TESTNOTE" + mini
        sub_at = 8 + 2 + 3 * 12 + 4
        data_at = sub_at + 2 + 3 * 12 + 4
        ifd0 = struct.pack(end + "H", 3) + entry(0x010F, 2, 8, data_at) + entry(0x0112, 3, 1, short(1)) + entry(0x8769, 4, 1, sub_at) + b"\0" * 4
        sub = struct.pack(end + "H", 3) + entry(0x8827, 3, 1, short(400)) + entry(0x927C, 7, len(note), data_at + 8) + entry(0xA402, 3, 1, short(1)) + b"\0" * 4
        tiff = (b"II" if end == "<" else b"MM") + struct.pack(end + "HI", 42, 8) + ifd0 + sub + make + note
        p = os.path.join(W, "note.jpg")
        Image.open(os.path.join(FIX, "group.jpg")).save(p, quality=92, exif=b"Exif\0\0" + tiff)
        assert mini in open(p, "rb").read()
        r = run("redact", p, p)
        b = open(p, "rb").read()
        assert r["thumbnails_removed"] == 1 and mini not in b and b.count(b"\xff\xd8\xff") == 1, r
        m = exif(p)
        assert m.get("IFD0:Make") == "TestCam" and m.get("ExifIFD:ISO") == 400 and m.get("ExifIFD:ExposureMode") == 1, m
        assert not [k for k in m if "Warning" in k], m


@case
def full_disk_is_an_error():
    if not os.path.exists("/dev/shm") or os.geteuid() != 0 and subprocess.run(["sudo", "-n", "true"], capture_output=True).returncode:
        print("     (skipped: needs a small test disk)")
        return
    d = os.path.join(W, "small")
    os.makedirs(d)
    sudo = [] if os.geteuid() == 0 else ["sudo", "-n"]
    if subprocess.run(sudo + ["mount", "-t", "tmpfs", "-o", "size=60k,mode=777", "tmpfs", d], capture_output=True).returncode:
        print("     (skipped: cannot mount)")
        return
    try:
        r = subprocess.run([BIN, "redact", os.path.join(FIX, "group.jpg"), os.path.join(d, "o.jpg")], capture_output=True, text=True)
        assert r.returncode == 2 and "ok=0" in r.stdout and not os.listdir(d), (r.returncode, r.stdout, os.listdir(d))
    finally:
        subprocess.run(sudo + ["umount", d])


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
