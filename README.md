# Face Blur on Export for Lightroom Classic

A free Lightroom Classic plug-in that finds faces in your exported photos and pixelates, blurs or covers them. It runs on your computer: photos are not uploaded anywhere.

Made for event, school and press photographers who need to hide faces of people who did not agree to be shown, such as children at a school event, bystanders in news photos or guests who opted out.

[**Download the latest release**](https://github.com/sightradar-hq/lightroom-face-blur/releases/latest) · [Plug-in page](https://sightradar.com/tools/lightroom-face-blur-plugin?utm_source=tool&utm_medium=lightroom-face-blur-plugin) · MIT licence

![Before and after: four synthetic people, faces pixelated by the plug-in](docs/images/before-after.jpg)

*The people in these pictures do not exist; the faces are synthetic.*

## What it does

- Adds a **Face Blur** post-process action to the Export dialog. After Lightroom renders each photo, a small detector bundled with the plug-in finds the faces and covers them in the exported file.
- **Styles:** pixelate (large blocks), blur, solid black box, or "mark only" (a red outline, to check what would be covered).
- **Padding:** extra margin around each face, so hair and ears are covered too (default 25%).
- **Smallest face:** faces smaller than this many pixels are left alone (default 16 px).
- **Sensitivity:** high finds more faces (and a few more false marks); low marks fewer.
- **People (optional):** use the names you gave faces in Lightroom's People view.
  - *Only faces without a person name:* cover everyone except the people you named (for example, the couple or the speakers who agreed).
  - *Only faces with a person name:* cover only the people you named (for example, a child whose parents opted out).
  - A face region you named in Lightroom is covered even if the detector missed that face.
- **Metadata:** keep the metadata Lightroom writes (the embedded EXIF thumbnail is always removed, because it would show the faces uncovered), or strip all metadata and keep only the colour profile.
- **Face count:** after the export, a summary lists how many faces were found and covered in each photo, and points out photos with no faces found so you can check them by eye.
- **Preview:** *Library > Plug-in Extras > Face Blur: preview faces in selected photos* renders smaller copies with a red box on each face it finds and shows a count per photo.
- **Fails closed:** if the check fails on a photo, that photo is not exported (you can turn this off).
- Photos where no face is covered are not re-compressed.

Everything runs on your computer. To check, watch your network monitor during an export: the plug-in makes no network requests.

## Install

1. Download `FaceBlur-<version>.zip` from [Releases](https://github.com/sightradar-hq/lightroom-face-blur/releases/latest) and unzip it.
2. Move the `FaceBlur.lrplugin` folder somewhere it can stay, for example `Documents/Lightroom Plugins`.
3. In Lightroom Classic, open **File > Plug-in Manager**, click **Add**, select `FaceBlur.lrplugin`, then **Done**.
4. In the Plug-in Manager, select Face Blur and click **Check the face detector**.

Requirements: Lightroom Classic (SDK 6 or later; tested target is the current version), macOS 11 or later (Apple silicon or Intel), or Windows 10/11 64-bit.

### macOS says the detector "cannot be opened"

The macOS detector is not yet notarised by Apple, so macOS may block it the first time because it came from the internet. Either:

- click **Check the face detector** in the Plug-in Manager and choose **Clear the flag and retry**, or
- run this once in Terminal (change the path to where you put the plug-in):

  ```sh
  xattr -d com.apple.quarantine ~/Documents/Lightroom\ Plugins/FaceBlur.lrplugin/bin/mac/faceblur
  ```

## Use

1. Select photos and choose **File > Export**.
2. Set **Image Format** to **JPEG** (PNG also works).
3. At the bottom left, under **Post-Process Actions**, expand **Face Blur**, select it and click **Insert**.
4. Choose the style and options in the new **Face Blur** section, then **Export**.

Save the export as a preset to reuse the settings.

To use person names, name the faces in Lightroom's People view first, and in the Export dialog's **Metadata** section make sure **Remove Person Info** is not ticked (the names must be in the exported file for the plug-in to read them). If you do not want names in the delivered files, choose **Strip all metadata** in the Face Blur section: the plug-in reads the names first and then removes them.

## How good is it?

No face detector finds every face. Small, blurred, turned-away or partly covered faces can be missed, so **check the photos before you publish them**, especially for child-protection or legal reasons. Use **Mark only** or the preview to see what is found, raise the sensitivity, or name the missed faces in Lightroom (named regions are covered too).

In our tests (details in [docs/TEST_REPORT.md](docs/TEST_REPORT.md)):

- a 24 MP synthetic crowd photo: all 96 faces found (22 to 420 px wide), no false marks, about 2 seconds per photo including the cover and JPEG encode;
- real event and group photos from a public research set: about 89% of faces 16 px or larger found at normal sensitivity, about 92% at high (95-96% of faces 64 px or larger).

Lightroom Classic itself was not part of the automated tests; see [docs/MANUAL_TEST_CHECKLIST.md](docs/MANUAL_TEST_CHECKLIST.md).

## How it works

- `FaceBlur.lrplugin/` is the Lua plug-in (Lightroom SDK `LrExportFilterProvider`).
- `detector/` is a small C++ command-line tool, `faceblur`, built on OpenCV's DNN module and the [YuNet](https://github.com/opencv/opencv_zoo/tree/main/models/face_detection_yunet) face detection model (MIT). The model is embedded in the binary. It runs one pass on the whole photo for large faces and a tiled pass at higher resolution for small faces in group photos, then merges the results.
- Metadata is handled at the JPEG-segment level: the image data is never touched when no face is covered.

The detector also works on its own:

```sh
faceblur detect photo.jpg            # list faces
faceblur redact in.jpg out.jpg --style pixelate --pad 0.25 --metadata strip
faceblur --help
```

## Build from source

The release binaries are built by GitHub Actions (`.github/workflows/build.yml`) on GitHub's macOS, Windows and Linux runners.

```sh
# 1. Static OpenCV with only the modules needed (about 10 minutes)
detector/scripts/build-opencv.sh "$PWD/_opencv/install"
# 2. The CLI
cmake -S detector -B build -DCMAKE_BUILD_TYPE=Release -DOpenCV_DIR="$PWD/_opencv/install/lib/cmake/opencv4"
cmake --build build
# 3. Tests (need Python 3 + Pillow, exiftool, Lua 5.1)
python3 tests/detector/make_fixtures.py build/faceblur /tmp/fx
python3 tests/detector/test_cli.py build/faceblur /tmp/fx
lua5.1 tests/lua/test_core.lua
FACEBLUR_BIN=build/faceblur FACEBLUR_FIXTURES=/tmp/fx lua5.1 tests/lua/test_filter.lua
```

Then copy the binary into `FaceBlur.lrplugin/bin/mac/faceblur` or `FaceBlur.lrplugin/bin/win/faceblur.exe`.

## Deliver event photos by selfie

This plug-in hides faces. If you shoot events and want each guest to find their own photos from a selfie, the [SightRadar face recognition API](https://sightradar.com/?utm_source=tool&utm_medium=lightroom-face-blur-plugin) does that for galleries of any size, with webhooks and batch indexing. The plug-in is free and stays free.

## Licence

MIT, © SightRadar team. Third-party components: see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
