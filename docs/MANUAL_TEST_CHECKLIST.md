# Manual test checklist: a real Lightroom Classic run

Lightroom Classic cannot run on our Linux test machines, so these steps need a
person (or a later session) on a Mac and a Windows PC with Lightroom Classic.
Use only synthetic faces or your own photos with consent; never customer photos.

Test photos: build them with `python3 tests/detector/make_fixtures.py <faceblur> <dir>`
(group.jpg, noface.jpg, crowd_24mp.jpg) and import that folder into a test catalog.

Record for each step: pass / fail, Lightroom version, OS version, notes.

## A. Install
1. [ ] Download the release zip in a browser (so macOS adds its download flag). Unzip.
2. [ ] File > Plug-in Manager > Add > FaceBlur.lrplugin. Status shows "Installed and running", no errors.
3. [ ] Click "Check the face detector".
   - macOS: if blocked, the dialog offers "Clear the flag and retry"; after it, the check says it works.
   - Windows: works at once. If SmartScreen or antivirus blocks `faceblur.exe`, note the exact message.
4. [ ] "Help and updates" and "See the SightRadar API" open the browser on sightradar.com with `utm_source=tool&utm_medium=lightroom-face-blur-plugin`.

## B. Export dialog
5. [ ] File > Export. Under Post-Process Actions, "Face Blur on Export > Face Blur" is listed. Insert it. A "Face Blur (on this computer)" section appears.
6. [ ] All controls show and change: style, padding slider + field, smallest face, sensitivity, people, metadata, two checkboxes.
7. [ ] Choose People = "Only faces without a person name": the hint about Person Info appears.
8. [ ] Set Image Format to TIFF: the "works on JPEG and PNG" note appears. Set back to JPEG.
9. [ ] Save as a preset, close, reopen the preset: every Face Blur setting is restored.

## C. Export results (JPEG, quality 90, 6000 px long edge)
10. [ ] group.jpg, style Pixelate: 4 faces covered; summary says "1 photo, 4 faces found, 4 covered".
11. [ ] Same with Blur, Solid box, Mark only (red boxes, faces still visible).
12. [ ] crowd_24mp.jpg: note the count in the summary and the time per photo (Lightroom's own render time + ours). Compare with docs/TEST_REPORT.md.
13. [ ] noface.jpg: summary lists it under "no faces found"; file is not re-compressed (same file size as an export without the plug-in).
14. [ ] Export 50 photos at once: no hang, Lightroom stays responsive, summary lists them all (first 40, then "... and N more").
15. [ ] Cancel an export half-way: no error dialogs, no leftover `.faceblur-tmp` files in the destination.

## D. Metadata
16. [ ] Metadata = Keep: open the result in Finder Get Info / Windows Properties or `exiftool`: camera, copyright, keywords still there; no "ThumbnailImage".
17. [ ] Metadata = Strip: `exiftool -a -G1 out.jpg` shows no EXIF, GPS, IPTC or XMP; colours look the same as the Keep version (ICC kept).
18. [ ] Lightroom's own "Remove Location Info" still works together with Keep.

## E. People (named faces)
19. [ ] In the People view, name two of the four faces in group.jpg. Export with Metadata section "Remove Person Info" OFF and People = "Only faces without a person name": the 2 named faces stay visible, the other 2 are covered; summary says "2 named".
20. [ ] People = "Only faces with a person name": only the 2 named faces are covered.
21. [ ] Same as 19 but "Remove Person Info" ON: summary warns that no person names were found.
22. [ ] Draw a face region by hand on a face the detector misses (or on a background area), name it, export with "Only faces with a person name": that area is covered.
23. [ ] Check whether Lightroom writes region coordinates correctly for cropped and rotated photos: crop group.jpg tightly and rotate it 90 degrees, name a face, export with People = tagged; the covered area must sit on the named face. (Not testable without Lightroom; report the result.)

## F. Failure handling
24. [ ] Rename `bin/mac/faceblur` (or `bin\win\faceblur.exe`) inside the plug-in folder and export: the photo is NOT exported and the error says "detector not found". Untick "do not export that photo": the photo is exported uncovered. Rename back.
25. [ ] Export to a folder whose path has spaces, accents and an apostrophe (e.g. `Événement d'été 2026`): works on both systems.
26. [ ] Windows: a user account name with non-ASCII letters (Lightroom's temp folder is under it): works.

## G. Preview command
27. [ ] Select 5 photos, Library > Plug-in Extras > "Face Blur: preview faces in selected photos": progress bar, then a dialog with a count per photo; "Show marked previews" opens the temp folder with red boxes on the faces.
28. [ ] Select 60 photos: the dialog says only the first 50 are previewed.

## H. Privacy
29. [ ] With Little Snitch / LuLu (macOS) or Resource Monitor > Network (Windows) open, run an export: `faceblur` makes no network connections.

Send the filled checklist (and any screenshots of the dialogs, with synthetic faces only) to the SightRadar team, or open an issue on GitHub.
