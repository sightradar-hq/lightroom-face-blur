# Face Blur on Export for Lightroom Classic

A free Lightroom Classic plug-in that finds the faces in your exported photos and hides them with a soft blur that follows the shape of the face. It runs on your computer: photos are not uploaded anywhere.

Made for event, school and press photographers who need to hide faces of people who did not agree to be shown, such as children at a school event, bystanders in news photos or guests who opted out.

[**Download the latest release**](https://github.com/sightradar-hq/lightroom-face-blur/releases/latest) · [Plug-in page](https://sightradar.com/tools/lightroom-face-blur-plugin?utm_source=tool&utm_medium=lightroom-face-blur-plugin) · MIT licence

![Before and after: four synthetic people, faces softly blurred by the plug-in](docs/images/before-after.jpg)

*The people in these pictures do not exist; the faces are synthetic.*

## What it does

- Adds a **Face Blur** post-process action to the Export dialog. After Lightroom renders each photo, a small detector bundled with the plug-in finds the faces and covers them in the exported file.
- **Styles:** a soft blur shaped like the face and turned with the head (default), a stronger, more even blur, Pixelate (large blocks cut to the face), a black box, or "mark only" (a red outline, to check what would be covered). The soft blur stays on the face and reaches a little further when the head is turned.
- **Extra margin:** 0% covers the face (default); 25% also covers the hair.
- **Smallest face:** faces smaller than this many pixels are left alone (default 16 px).
- **Sensitivity:** normal (default), low (only clear faces) or high. High finds more faces, but may also blur a hand or some cloth.
- **People (optional):** use the names you gave faces in Lightroom's People view.
  - *Only faces without a person name:* cover everyone except the people you named (for example, the couple or the speakers who agreed).
  - *Only faces with a person name:* cover only the people you named (for example, a child whose parents opted out).
  - A face region you named in Lightroom is covered even if the detector missed that face.
- **Metadata:** keep the metadata Lightroom writes (small copies of the photo inside the file are always removed, because they would show the faces; this includes the camera maker's private data block, where many cameras keep one), or strip all metadata and keep only the colour profile.
- **Face count:** after the export, a summary lists how many faces were found and covered in each photo, and points out photos with no faces found so you can check them by eye.
- **Preview:** *Library > Plug-in Extras > Face Blur: preview faces in selected photos* renders smaller copies with a red box on each face it finds and shows a count per photo.
- **Safe when something goes wrong:** each photo is rendered and covered in a private temporary folder, and only the finished file is moved to your export folder. If the detector is blocked, the disk is full or you cancel, no uncovered photo is left there, and a message says which photos were not exported. (You can choose to get those photos anyway; the message then warns you.)
- Photos where no face is covered are not re-compressed.

Everything runs on your computer. To check, watch your network monitor during an export: the plug-in makes no network requests.

## Install

1. Download `FaceBlur-<version>.zip` from [Releases](https://github.com/sightradar-hq/lightroom-face-blur/releases/latest) and unzip it.
2. Move the `FaceBlur.lrplugin` folder somewhere it can stay, for example `Documents/Lightroom Plugins`.
3. In Lightroom Classic, open **File > Plug-in Manager**, click **Add**, select `FaceBlur.lrplugin`, then **Done**.
4. In the Plug-in Manager, select Face Blur and click **Check the face detector**.

Requirements: Lightroom Classic (SDK 6 or later; tested target is the current version), macOS 11 or later (Apple silicon or Intel), or Windows 10/11 64-bit.

### Windows

The Windows detector is not signed with a paid certificate. SmartScreen normally checks programs you open yourself, not ones Lightroom starts, but an antivirus program may stop or remove a new unsigned file. If **Check the face detector** fails, look in your antivirus history for `faceblur.exe` and allow it.

### macOS says the detector "cannot be opened"

The macOS detector is not yet notarised by Apple, so macOS may block it the first time because it came from the internet. Either:

- click **Check the face detector** in the Plug-in Manager and choose **Clear the flag and retry**, or
- run this once in Terminal (change the path to where you put the plug-in):

  ```sh
  xattr -d com.apple.quarantine ~/Documents/Lightroom\ Plugins/FaceBlur.lrplugin/bin/mac/faceblur
  ```

## Use

1. Select photos and choose **File > Export**.
2. Set **Image Format** to **JPEG** or PNG. Other formats (TIFF, PSD, DNG, Original) and videos are not supported; the Export button stays off, or the photo is not exported.
3. At the bottom left, under **Post-Process Actions**, expand **Face Blur**, select it and click **Insert**.
4. Choose the style and options in the new **Face Blur** section, then **Export**.

Save the export as a preset to reuse the settings.

To use person names, name the faces in Lightroom's People view first, and in the Export dialog's **Metadata** section choose **All Metadata** and make sure **Remove Person Info** is not ticked (the names must be in the exported file for the plug-in to read them; if they are missing, the photo is not exported). If you do not want names in the delivered files, choose **Strip all metadata** in the Face Blur section: the plug-in reads the names first and then removes them.

## How good is it?

**No cover is a promise that nobody can recognise a person.** Hair, clothes and the place can still give someone away. Strong is a smoother, more even look. For a sensitive photo, use the black box or Pixelate. The black box keeps nothing of the face area. Check every photo.

No face detector finds every face. Small, blurred, turned-away or partly covered faces can be missed, so **check the photos before you publish them**, especially for child-protection or legal reasons. Use **Mark only** or the preview to see what is found, set the sensitivity to High, or name the missed faces in Lightroom (named regions are covered too).

On a synthetic crowd photo it finds every face. Real event photos are harder: it misses some, mostly small ones. How it is tested: [docs/TEST_REPORT.md](docs/TEST_REPORT.md).

**Not yet tried in Lightroom itself.** The detector is tested on macOS, Windows and Linux, and the plug-in code runs against a stand-in for the Lightroom SDK. Nobody has yet clicked through it in a real Lightroom Classic. Try it on a few photos first, and tell us what you see; the steps are in [docs/MANUAL_TEST_CHECKLIST.md](docs/MANUAL_TEST_CHECKLIST.md).

## How it works

- `FaceBlur.lrplugin/` is the Lua plug-in (Lightroom SDK `LrExportFilterProvider`).
- `detector/` is a small C++ command-line tool, `faceblur`, built on OpenCV's DNN module and the [YuNet](https://github.com/opencv/opencv_zoo/tree/main/models/face_detection_yunet) face detection model (MIT). The model is embedded in the binary. It runs one pass on the whole photo for large faces and a tiled pass at higher resolution for small faces in group photos, then merges the results.
- PNG keeps its 16-bit colour, transparency and colour profile. Metadata is handled without decoding the image, so a photo in which no face is covered is passed on unchanged.
- With **Limit File Size To**, the JPEG quality is lowered until the file fits.

The detector also works on its own:

```sh
faceblur detect photo.jpg            # list faces
faceblur redact in.jpg out.jpg --style blur --metadata strip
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

On Windows, `tests/lua/test_windows.lua` runs the plug-in's command line through `cmd.exe`.

Then copy the binary into `FaceBlur.lrplugin/bin/mac/faceblur` or `FaceBlur.lrplugin/bin/win/faceblur.exe`.

## Deliver event photos by selfie

This plug-in hides faces. If you shoot events and want each guest to find their own photos from a selfie, the [SightRadar face recognition API](https://sightradar.com/?utm_source=tool&utm_medium=lightroom-face-blur-plugin) does that for galleries of any size, with webhooks and batch indexing. The plug-in is free and stays free.

## Licence

MIT, © SightRadar team. Third-party components: see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
