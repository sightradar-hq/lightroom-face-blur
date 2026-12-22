# Try it in Lightroom Classic (about 20 minutes)

Our tests cover the face detector on macOS and Windows, and the plug-in's code
with a stand-in for Lightroom. They cannot open Lightroom itself. These are the
steps only a person can do. Do them once on a Mac; steps 1 to 4 also on a
Windows PC if you have one.

You need Lightroom Classic and about 10 photos with people in them, **copied to
a new folder**, and imported into a new, empty catalog (File > New Catalog).
Your real catalog is then not involved at all.

For each step write "works" or what you saw. A phone picture of the screen is
enough when something looks wrong.

1. **Install.** Download the zip from the plug-in page and open it. In Lightroom
   choose File > Plug-in Manager > Add, pick the folder `FaceBlur.lrplugin`.
   *You should see:* "Installed and running" with a green dot.
2. **Check.** In the same window click **Check the face detector**.
   *You should see:* "The face detector works on this computer." A Mac may first
   say that "faceblur" cannot be opened. Click **Done** in that message, never
   "Move to Bin" (that would delete part of the plug-in). Then choose **Clear the
   flag and retry**. On Windows, note any message from your antivirus.
3. **First export.** Select 5 photos, then File > Export. At the bottom left,
   under Post-Process Actions, open **Face Blur**, click its line and then
   **Insert**. Choose a new empty folder on the desktop, Image Format JPEG, and
   click Export.
   *You should see:* a message with the number of faces. Every face in the new
   files is blurred, and your photos inside Lightroom look the same as before.
4. **A folder with a difficult name.** Export again to a folder called
   `Été d'Ana 2026`. *You should see:* the same result.
5. **The settings panel.** Change every setting in the Face Blur section once.
   Choose Image Format TIFF. *You should see:* the Export button turns grey, with a
   reason. Choose JPEG again.
6. **Named people.** In the Library, press the letter O (People view) and name
   one person. Export that photo with People set to "Only faces without a person
   name". In the Metadata section choose All Metadata and untick Remove Person Info.
   *You should see:* only the person you named is still visible.
7. **Named person in a cropped photo.** Crop that photo and turn it by 90 degrees,
   then export it the same way. *You should see:* still the right person visible,
   nobody else. **This is the step we know least about.** If it goes wrong, tell us
   and do not use the People setting on cropped photos.
8. **Cancel.** Export all photos and click the small x next to the progress bar
   half-way. *You should see:* no photo with visible faces in the folder.
9. **Two at once.** Start two exports, one right after the other, to two folders.
   *You should see:* both finish, all faces blurred.
10. **Preview.** Select 3 photos, then Library > Plug-in Extras > Face Blur:
    preview faces in selected photos. *You should see:* a count for each photo;
    "Show marked previews" opens the folder with the pictures. Open one: there is
    a red frame on each face.

While you are in step 3 and 10, please take a screenshot of the Face Blur section,
of the message with the face count, and of the preview (only with photos you may
show in public). The Adobe Exchange listing needs them.

Send the notes to the SightRadar team, or open an issue on GitHub.
