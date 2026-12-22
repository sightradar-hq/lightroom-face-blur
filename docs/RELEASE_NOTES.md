Face Blur on Export for Lightroom Classic: a free plug-in that hides the faces in your exported photos, on your computer.

**Download `FaceBlur.zip` below**, unzip, and add `FaceBlur.lrplugin` in File > Plug-in Manager. Install steps: https://sightradar.com/tools/lightroom-face-blur-plugin

## 1.1.0: please update from 1.0.0

- **New look:** a soft blur that follows the shape of the face, turned with the head, instead of a box. It is the new default. Strong is a smoother, more even look. For a sensitive photo, use the black box or Pixelate.
- **An uncovered photo never reaches your export folder.** In 1.0.0 the photo was there while the faces were being covered, and it stayed there if you cancelled or something went wrong. Now each photo is covered in a private temporary folder first.
- **No hidden copy of the photo is left inside the file.** 1.0.0 removed the usual preview, but not the ones some cameras and programs keep in other places.
- **Names from the People view:** a named person no longer keeps the face next to them uncovered. If the names are missing from the exported file, the photo is not exported.
- You are always told about photos that could not be checked, also with the face count switched off. "Mark only" now says that the faces are still visible.
- PNG exports keep their colour profile, 16-bit colour, transparency and metadata.
- "Limit File Size To" is respected. TIFF, PSD, DNG and Original are refused in the Export dialog, with the reason.

Checked on macOS and Windows with the real face detector and a stand-in for Lightroom. **Not yet tried in Lightroom Classic itself:** start with a few photos.

No cover is a promise that nobody can recognise a person: hair, clothes and the place can still give someone away. Check every photo.

- macOS 11+ (Apple silicon and Intel) and Windows 10/11 x64.
- The programs are not signed with a paid certificate yet. If macOS blocks the detector, click "Check the face detector" in the Plug-in Manager. If an antivirus program stops `faceblur.exe`, allow it there.
- `FaceBlur.zip` and `FaceBlur-<version>.zip` are the same file; the `.sha256` file lets you verify it.
