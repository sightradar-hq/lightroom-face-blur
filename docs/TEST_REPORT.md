# Test report (v1.0.0, 21-22 Dec 2026)

## What was tested, and where

| Area | Where | Result |
| --- | --- | --- |
| Detector CLI functional tests (`tests/detector/test_cli.py`, 19 tests) | Linux x86_64 test machine (same C++ code as the macOS and Windows builds), and in CI on Linux | 19/19 pass |
| Lua logic unit tests (`tests/lua/test_core.lua`, 18 tests) | Lua 5.1 (the Lua version Lightroom uses) | 18/18 pass |
| Export filter with mocked Lightroom SDK + real detector (`tests/lua/test_filter.lua`, 13 tests) | Lua 5.1 on Linux | 13/13 pass |
| macOS universal binary (arm64 + x86_64, 16.7 MB): build, self-test, all CLI tests except the Linux-only network trace, crowd benchmark; x86_64 slice run under Rosetta | GitHub Actions macOS 15 runner | 18/18 + 96/96 crowd faces, 1.2 s detect |
| Windows x64 binary (9.9 MB, depends only on KERNEL32.dll): self-test, detect, redact to a path with an accent, crowd benchmark | GitHub Actions Windows runner | pass, 96/96 crowd faces, 1.2 s detect |
| **A real Lightroom Classic run** | **Not tested.** Lightroom does not run on our test machines. | Owner / later session: [MANUAL_TEST_CHECKLIST.md](MANUAL_TEST_CHECKLIST.md) |

What the mocked-SDK tests cover: the export filter's settings, the settings
panel building without errors, in-place redaction of a rendered file, a photo
without faces left byte-identical, fail-closed behaviour (unreadable file,
missing detector: the photo is deleted and the rendition marked failed),
fail-open when the user turns it off, TIFF refused, render failures passed on,
paths with spaces and apostrophes, and the Plug-in Manager panel. What they
cannot cover: Lightroom's real dialog layout, whether `LR_jpeg_quality` and
person-info regions arrive as expected, cropped/rotated region coordinates,
the macOS Gatekeeper prompt, and Windows quoting through `cmd.exe` (unit
tested as a string only).

## Functional checks of the detector (all pass)

- Finds the 4 faces in the synthetic sample photo; 0 in a photo with no faces.
- Pixelate, blur and box: after redaction the detector finds 0 faces at the
  default threshold and at 0.5 (just stricter than the plug-in's "high" setting).
- Box is solid black over the face centre; "mark only" keeps all 4 faces detectable.
- Keep metadata: Artist, GPS, IPTC keywords and the ICC profile survive; the
  EXIF thumbnail (which would show the faces) is removed.
- Strip metadata: no EXIF, GPS, IPTC or XMP left; ICC profile kept.
- No faces + strip: image data byte-identical (lossless strip). No faces +
  keep: file byte-identical.
- Named face regions (XMP, as Lightroom writes them): "untagged" covers only
  the 2 unnamed of 4 faces; "tagged" covers only the 2 named; a named region
  the detector missed is still covered.
- Unicode and spaces in paths, PNG output, bad/missing/truncated input fails
  with `ok=0` and exit code 2 and never modifies the input.
- **No network:** `strace` shows no `socket`, `connect`, `sendto` or `sendmsg`
  call during a redaction.

## Accuracy

### Synthetic 24 MP crowd (6000 x 4000, 96 synthetic faces from 22 to 420 px wide)

Built by `tests/detector/make_fixtures.py` from the synthetic faces in
`tests/fixtures/faces` (people who do not exist).

| Setting | Faces found | False marks |
| --- | --- | --- |
| Default (sensitivity normal, score 0.6, small-face pass at 4096 px) | 96 / 96 | 0 |
| Small-face pass at 3072 px (earlier default) | 93 / 96 (31/34 of the 22 px faces) | 0 |
| Small-face pass at 2048 px | 73 / 96 | 0 |
| Sensitivity low (score 0.8) at 3072 px | 74 / 96 | 0 |

### Real photos: a public research face set (event and group categories)

Measured on a test machine only; the photos are not in this repo. 734 photos
from the event, ceremony, group, family, party, meeting, press conference,
parade, cheering, sports fan and school categories; recall is the share of
labelled faces found (IoU 0.4 or more). These photos are about 1,000 px wide,
so many faces are tiny.

| Sensitivity | Faces 16 px or larger | 16-23 px | 24-31 px | 32-63 px | 64 px + | False marks per photo |
| --- | --- | --- | --- | --- | --- | --- |
| High (0.45) | 91.5% | 86.1% | 91.8% | 94.1% | 95.9% | 1.5 |
| Normal (0.6, default) | 88.9% | 81.9% | 88.4% | 92.6% | 95.1% | 0.5 |
| Low (0.8) | 77.7% | 60.6% | 78.8% | 86.9% | 90.5% | 0.05 |

Faces under 16 px: 59% found at normal, 69% at high. All 3,226 photos of the
set (all categories): 83.2% of faces 16 px or larger at normal.

Takeaway for users (README and plug-in page): it misses some faces in real
crowds, so check photos before publishing; use "high" sensitivity when
missing a face matters more than an occasional extra covered patch.

## Speed (Linux test machine, AMD EPYC, 4 shared vCPUs)

| Photo | Step | Time |
| --- | --- | --- |
| 24 MP crowd, 96 faces | detect, 1 thread | 1.2 s |
| 24 MP crowd, 96 faces | detect, all threads (shared machine) | 1.7 s |
| 24 MP crowd, 96 faces | detect + cover + JPEG encode (pixelate / blur / box) | 2.1 / 2.1 / 2.0 s |
| 1800 x 1800, 4 faces | detect + cover + encode | 0.8 s |
| ~1 MP research photos | detect, 1 thread, median | 0.22 s |

Peak memory on the 24 MP photo: about 240 MB.

Binary size: Linux x86_64 21.9 MB (17.7 MB stripped), macOS universal 16.7 MB, Windows x64 9.9 MB.
