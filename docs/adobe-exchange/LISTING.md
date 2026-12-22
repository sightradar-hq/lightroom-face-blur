# Adobe Exchange listing kit: Face Blur on Export

Status: prepared, NOT submitted. Submission needs an Adobe Exchange producer
account (owner step, see the end).

## Basic info
- **Name:** Face Blur on Export
- **Product type:** Plugin
- **Host app:** Lightroom Classic (Lightroom Classic 13 and later; SDK 6 minimum)
- **Platforms:** macOS 11+ (Apple silicon and Intel), Windows 10/11 64-bit
- **Price:** Free
- **Category:** Workflow / Productivity (secondary: Photography)
- **Version:** 1.1.0
- **Publisher name:** SightRadar
- **Support URL:** https://github.com/sightradar-hq/lightroom-face-blur/issues
- **Website:** https://sightradar.com/tools/lightroom-face-blur-plugin?utm_source=adobe-exchange&utm_medium=lightroom-face-blur-plugin
- **Privacy policy URL:** https://sightradar.com/privacy (the plug-in itself collects nothing; see privacy text below)
- **Not yet:** submit only after somebody has tried the plug-in in a real Lightroom Classic (docs/MANUAL_TEST_CHECKLIST.md)
- **Licence:** MIT (source: https://github.com/sightradar-hq/lightroom-face-blur)

## Short description (max ~150 characters)
Hide every face when you export, with a soft blur shaped like the face. Runs on your computer. Free and open source.

## Long description
Face Blur on Export adds a post-process action to Lightroom Classic's Export dialog. After Lightroom renders each photo, the plug-in finds the faces and covers them in the exported file, so you can publish event, school and news photos without showing people who did not agree to be shown.

- A soft blur that follows the shape of the face; or a stronger, more even blur, Pixelate, a black box, or "mark only" to check what would be covered
- Margin, smallest face size and sensitivity settings
- Use the names from Lightroom's People view: cover everyone except the people you named, or only the people you named
- Keep your metadata (small copies of the photo inside the file are removed, because they would show the faces), or strip it all
- A face count per photo after every export, and a preview command
- If a photo cannot be checked, it is not exported, and you are told which one
- Runs on your computer. Photos are not uploaded. No account, no sign-in.

No face detector is perfect: small, turned or covered faces can be missed. Strong is a smoother, more even look. For a sensitive photo, use the black box or Pixelate. No cover is a promise that nobody can recognise a person: hair, clothes and the place can still give someone away. Check every photo.

## Keywords
face blur, blur faces, pixelate faces, redact, privacy, school photos, event photography, export, post-process

## Privacy text (for the listing's data section)
The plug-in processes photos only on the user's computer. It does not upload images, does not collect analytics, does not need an account and makes no network requests. Buttons in the Plug-in Manager open sightradar.com in the browser only when the user clicks them.

## Assets in this folder (to create or check before submitting)
- `icon-512.png`: product icon (the SightRadar mark), included.
- Screenshots: (1) `screenshot-1-before-after.jpg`, included (synthetic faces; resize to the size Adobe asks for), (2) the Export dialog's Face Blur section, (3) the summary dialog, (4) the preview with red boxes. Screenshots 2-4 need a real Lightroom run (manual checklist), with synthetic faces only.
- Package: the release zip from GitHub Releases (FaceBlur-1.1.0.zip).

## Owner steps
1. Create or sign in to an Adobe Exchange producer account (Adobe Developer Distribution, https://developer.adobe.com/distribute/) with the company Adobe ID.
2. Take screenshots 2-4 in Lightroom Classic during the manual checklist run.
3. New listing > Lightroom Classic plug-in > paste the text above, upload the zip and images, submit for review.
4. If Adobe asks for a signed/notarised macOS binary, finish the Apple notarisation step first (docs/SIGNING.md).
