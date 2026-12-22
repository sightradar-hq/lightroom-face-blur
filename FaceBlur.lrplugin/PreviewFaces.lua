--[[----------------------------------------------------------------------------
PreviewFaces.lua
Library > Plug-in Extras > "Face Blur: preview faces in selected photos".
Renders smaller copies of the selected photos to a temporary folder, marks
every face it finds with a red box, and shows a count per photo. Use it to
check sensitivity and minimum face size before a real export.

MIT licence, SightRadar team.
------------------------------------------------------------------------------]]

local LrApplication = import "LrApplication"
local LrDialogs = import "LrDialogs"
local LrExportSession = import "LrExportSession"
local LrFileUtils = import "LrFileUtils"
local LrFunctionContext = import "LrFunctionContext"
local LrPathUtils = import "LrPathUtils"
local LrProgressScope = import "LrProgressScope"
local LrShell = import "LrShell"
local LrTasks = import "LrTasks"

local Core = require "FaceBlurCore"
local Runner = require "FaceBlurRunner"

local MAX_PHOTOS = 50
local PREVIEW_EDGE = 3000

-- Previews show uncovered faces, so do not leave old ones behind.
local function removeOldPreviews()
  local old = {}
  for path in LrFileUtils.directoryEntries(LrPathUtils.getStandardFilePath("temp")) do
    if LrPathUtils.leafName(path):match("^FaceBlur%-preview%-") then old[#old + 1] = path end
  end
  for _, path in ipairs(old) do Runner.removeFolder(path) end
end

LrTasks.startAsyncTask(function()
  LrFunctionContext.callWithContext("FaceBlurPreview", function(context)
    local catalog = LrApplication.activeCatalog()
    local photos = catalog:getTargetPhotos()
    if #photos == 0 then return end
    if #photos > MAX_PHOTOS then
      LrDialogs.message("Face Blur", string.format("Previewing the first %d of %d selected photos.", MAX_PHOTOS, #photos), "info")
      local first = {}
      for i = 1, MAX_PHOTOS do first[i] = photos[i] end
      photos = first
    end

    removeOldPreviews()
    local folder = Runner.makeWorkFolder("FaceBlur-preview")
    if not folder then
      LrDialogs.message("Face Blur", "Could not make a temporary folder. Is the disk full?", "critical")
      return
    end
    context:addFailureHandler(function() Runner.removeFolder(folder) end)

    local progress = LrProgressScope { title = "Face Blur preview", functionContext = context }
    local session = LrExportSession {
      photosToExport = photos,
      exportSettings = {
        LR_format = "JPEG",
        LR_jpeg_quality = 0.85,
        LR_export_colorSpace = "sRGB",
        LR_size_doConstrain = true,
        LR_size_doNotEnlarge = true,
        LR_size_resizeType = "longEdge",
        LR_size_maxHeight = PREVIEW_EDGE,
        LR_size_maxWidth = PREVIEW_EDGE,
        LR_size_units = "pixels",
        LR_export_destinationType = "specificFolder",
        LR_export_destinationPathPrefix = folder,
        LR_export_useSubfolder = false,
        LR_collisionHandling = "rename",
        LR_reimportExportedPhoto = false,
        LR_embeddedMetadataOption = "all",
        LR_removeFaceMetadata = false,
        LR_outputSharpeningOn = false,
        LR_includeVideoFiles = false,
      },
    }

    local settings = Core.normalize({})
    local results = {}
    local firstPath
    local n = session:countRenditions()
    local i = 0
    for _, rendition in session:renditions { progressScope = progress, stopIfCanceled = true } do
      i = i + 1
      local ok, path = rendition:waitForRender()
      if ok then
        firstPath = firstPath or path
        local res = Runner.run(settings, path, path, { quality = 0.85, style = "outline" })
        results[#results + 1] = { name = LrPathUtils.leafName(path), result = res }
      else
        results[#results + 1] = { name = rendition.photo:getFormattedMetadata("fileName") or "photo",
          result = { ok = false, error = tostring(path) } }
      end
      progress:setPortionComplete(i, n)
    end
    progress:done()

    local head, notes, lines = Core.summarize(results, settings)
    if #results == 0 then
      Runner.removeFolder(folder)
      return
    end
    for k, line in ipairs(lines) do lines[k] = line:gsub(", %d+ marked", "") end
    local body = table.concat(notes, "\n")
    if body ~= "" then body = body .. "\n\n" end
    body = body .. table.concat(lines, "\n") ..
      "\n\nThe preview uses default settings on copies up to " .. PREVIEW_EDGE .. " px. Faces are marked with red boxes."
    local choice = LrDialogs.confirm("Face Blur preview: " .. (head:gsub(", %d+ marked", "")), body,
      "Show marked previews", "Close")
    if choice == "ok" and firstPath then
      LrShell.revealInShell(firstPath)
    else
      Runner.removeFolder(folder)
    end
  end)
end)
