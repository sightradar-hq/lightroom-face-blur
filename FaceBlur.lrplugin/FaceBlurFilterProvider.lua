--[[----------------------------------------------------------------------------
FaceBlurFilterProvider.lua
Export post-process action. Lightroom renders each photo into a private
temporary folder; the bundled detector finds the faces and covers them there;
only the finished file is moved to where the export wants it. Whatever goes
wrong (detector blocked, disk full, export cancelled, an error in this code),
an unblurred photo is never left in the export folder.
Nothing is uploaded; the detector runs on this computer.

MIT licence, SightRadar team.
------------------------------------------------------------------------------]]

local LrView = import "LrView"
local LrTasks = import "LrTasks"
local LrPathUtils = import "LrPathUtils"
local LrFileUtils = import "LrFileUtils"
local LrDialogs = import "LrDialogs"
local LrHttp = import "LrHttp"

local Core = require "FaceBlurCore"
local Runner = require "FaceBlurRunner"

local bind = LrView.bind

local provider = {}

provider.exportPresetFields = {}
for k, v in pairs(Core.DEFAULTS) do
  provider.exportPresetFields[#provider.exportPresetFields + 1] = { key = k, default = v }
end
table.sort(provider.exportPresetFields, function(a, b) return a.key < b.key end)

-- Turn the Export button off while the image format cannot be handled.
local function updateStatus(propertyTable)
  local reason = Core.exportBlocked(propertyTable.faceblur_enabled, propertyTable.LR_format)
  propertyTable.LR_canExport = reason == nil
  propertyTable.LR_cantExportBecause = reason
end

function provider.startDialog(propertyTable)
  propertyTable:addObserver("faceblur_enabled", updateStatus)
  propertyTable:addObserver("LR_format", updateStatus)
  updateStatus(propertyTable)
end

function provider.endDialog(propertyTable)
  propertyTable.LR_canExport = true
  propertyTable.LR_cantExportBecause = nil
end

function provider.sectionForFilterInDialog(f, propertyTable)
  return {
    title = "Face Blur (on this computer)",
    f:column {
      spacing = f:control_spacing(),
      f:row {
        f:checkbox { title = "Cover faces in exported photos", value = bind "faceblur_enabled" },
      },
      f:row {
        f:static_text { title = "Style:", width = LrView.share "fb_label" },
        f:popup_menu { items = Core.STYLE_LABELS, value = bind "faceblur_style", enabled = bind "faceblur_enabled" },
      },
      f:row {
        f:static_text { title = "Extra margin:", width = LrView.share "fb_label" },
        f:slider { value = bind "faceblur_padding", min = 0, max = 100, integral = true, width = 160,
                   enabled = bind "faceblur_enabled" },
        f:edit_field { value = bind "faceblur_padding", width_in_digits = 3, min = 0, max = 100, precision = 0,
                       enabled = bind "faceblur_enabled" },
        f:static_text { title = "% (0 covers the face; 25 also covers the hair)" },
      },
      f:row {
        f:static_text { title = "Smallest face:", width = LrView.share "fb_label" },
        f:edit_field { value = bind "faceblur_minFace", width_in_digits = 4, min = 4, max = 2000, precision = 0,
                       enabled = bind "faceblur_enabled" },
        f:static_text { title = "pixels (smaller faces are left alone)" },
      },
      f:row {
        f:static_text { title = "Sensitivity:", width = LrView.share "fb_label" },
        f:popup_menu { items = Core.SENSITIVITY_LABELS, value = bind "faceblur_sensitivity",
                       enabled = bind "faceblur_enabled" },
        f:static_text { title = "High finds more faces, but may also blur a hand or some cloth." },
      },
      f:row {
        f:static_text { title = "People:", width = LrView.share "fb_label" },
        f:popup_menu { items = Core.PEOPLE_LABELS, value = bind "faceblur_people", enabled = bind "faceblur_enabled" },
      },
      f:row {
        f:static_text { title = "", width = LrView.share "fb_label" },
        f:static_text {
          title = "Person names come from Lightroom's People view. In the Metadata section, choose All Metadata and untick Remove Person Info.",
          visible = bind {
            key = "faceblur_people",
            transform = function(v) return v ~= "all" end,
          },
        },
      },
      f:row {
        f:static_text { title = "Metadata:", width = LrView.share "fb_label" },
        f:popup_menu { items = Core.METADATA_LABELS, value = bind "faceblur_metadata", enabled = bind "faceblur_enabled" },
      },
      f:row {
        f:checkbox { title = "Show a face count for each photo when the export ends", value = bind "faceblur_summary",
                     enabled = bind "faceblur_enabled" },
      },
      f:row {
        f:checkbox { title = "If a photo cannot be checked, do not export it (recommended)", value = bind "faceblur_failClosed",
                     enabled = bind "faceblur_enabled" },
      },
      f:row {
        f:static_text {
          title = "Face Blur works on JPEG and PNG exports. Set Image Format to JPEG.",
          visible = bind {
            key = "LR_format",
            transform = function(v) return v ~= nil and v ~= "JPEG" and v ~= "PNG" end,
          },
        },
      },
      f:row {
        f:static_text {
          title = "Strong is a smoother, more even look. For a sensitive photo, use the black box or Pixelate.\n" ..
            "No cover is a promise that nobody can recognise a person: hair, clothes and the place\n" ..
            "can still give someone away. Check every photo.",
          height_in_lines = 3,
        },
      },
      f:row {
        f:static_text { title = "Runs on this computer; photos are not uploaded." },
        f:push_button {
          title = "Deliver event photos by selfie…",
          action = function() LrHttp.openUrlInBrowser(Core.API_URL) end,
        },
      },
    },
  }
end

-- Puts the finished file where the export wants it. A file that is already there
-- (the user chose to overwrite) is set aside first and comes back if this fails.
local function deliver(from, to)
  local aside
  if LrFileUtils.exists(to) then
    aside = LrFileUtils.chooseUniqueFileName(to .. ".faceblur-old")
    if not LrFileUtils.move(to, aside) then return false end
  end
  local done = LrFileUtils.move(from, to)
  if not (done and LrFileUtils.exists(to)) then
    done = LrFileUtils.copy(from, to) and LrFileUtils.exists(to)
  end
  if done then
    if aside then LrFileUtils.delete(aside) end
    return true
  end
  if aside then
    if LrFileUtils.exists(to) then LrFileUtils.delete(to) end
    LrFileUtils.move(aside, to)
  end
  return false
end

-- Lightroom refuses to export over the original photo. The render goes to our
-- folder, so check it here as well.
local function isOriginal(photo, path)
  local original = photo and photo:getRawMetadata("path")
  return original ~= nil and string.lower(original) == string.lower(path)
end

-- True when the photo has people named in Lightroom's People view.
local function hasNamedPeople(photo)
  for _, keyword in ipairs((photo and photo:getRawMetadata("keywords")) or {}) do
    if (keyword:getAttributes() or {}).keywordType == "person" then return true end
  end
  return false
end

function provider.postProcessRenderedPhotos(functionContext, filterContext)
  local props = filterContext.propertyTable
  local settings = Core.normalize(props)

  if not settings.faceblur_enabled then
    for sourceRendition, renditionToSatisfy in filterContext:renditions() do
      local success, message = sourceRendition:waitForRender()
      if not success then renditionToSatisfy:renditionIsDone(false, message) end
    end
    return
  end

  local work = Runner.makeWorkFolder("FaceBlur-export")
  if not work then
    error("Face Blur could not make a temporary folder. Is the disk full?")
  end
  -- Runs after success, an error, or a cancelled export.
  functionContext:addCleanupHandler(function() Runner.removeFolder(work) end)

  local save = Core.saveOptions(props)
  local results = {}
  local count = 0

  local options = {
    filterSettings = function(renditionToSatisfy, exportSettings)
      count = count + 1
      local ext = LrPathUtils.extension(renditionToSatisfy.destinationPath) or ""
      return LrPathUtils.child(work, string.format("photo-%d.%s", count, ext))
    end,
  }

  local function cover(sourceRendition, target, rendered)
    local ext = string.lower(LrPathUtils.extension(rendered) or "")
    local problem = Core.unsupported(ext)
    if problem then return { ok = false, error = problem } end
    if isOriginal(sourceRendition.photo, target) then
      return { ok = false, refuse = true, error = "the export would overwrite the original photo" }
    end
    local finished = LrPathUtils.child(work, "done-" .. LrPathUtils.leafName(rendered))
    local res = Runner.run(settings, rendered, finished, save, work)
    Core.verify(settings, res, LrFileUtils.exists(finished) == "file")
    if res.ok and settings.faceblur_people ~= "all" and (res.named_regions or 0) == 0
      and hasNamedPeople(sourceRendition.photo) then
      -- The user named people here, but the names are not in the exported file.
      res.ok = false
      res.error = "the names of the people are missing from the exported file. In the Metadata section, choose All Metadata and untick Remove Person Info"
    end
    if res.ok and not deliver(finished, target) then
      res.ok = false
      res.refuse = true
      res.error = "could not write to the export folder (is the disk full, or the file open in another program?)"
    end
    return res
  end

  for sourceRendition, renditionToSatisfy in filterContext:renditions(options) do
    local success, pathOrMessage = sourceRendition:waitForRender()
    if not success then
      renditionToSatisfy:renditionIsDone(false, pathOrMessage)
    else
      local rendered = pathOrMessage
      local target = renditionToSatisfy.destinationPath
      -- LrTasks.pcall: an error on one photo must not stop the others.
      local fine, res = LrTasks.pcall(cover, sourceRendition, target, rendered)
      if not fine then res = { ok = false, error = tostring(res) } end
      results[#results + 1] = { name = LrPathUtils.leafName(target), result = res }

      if res.ok then
        renditionToSatisfy:renditionIsDone(true)
      elseif settings.faceblur_failClosed or res.refuse or not deliver(rendered, target) then
        renditionToSatisfy:renditionIsDone(false, "Face Blur: " .. (res.error or "failed") ..
          ". The photo was not exported.")
      else
        -- The user chose to get photos that could not be checked. The summary warns about them.
        renditionToSatisfy:renditionIsDone(true)
      end
      if LrFileUtils.exists(rendered) then LrFileUtils.delete(rendered) end
    end
  end

  if #results > 0 then
    local head, notes, lines, problems = Core.summarize(results, settings)
    -- Problems are always shown, even with the face count switched off.
    if settings.faceblur_summary or problems then
      local shown = {}
      for i = 1, math.min(#lines, 40) do shown[#shown + 1] = lines[i] end
      if #lines > 40 then shown[#shown + 1] = string.format("… and %d more", #lines - 40) end
      local body = table.concat(notes, "\n")
      if body ~= "" then body = body .. "\n\n" end
      body = body .. table.concat(shown, "\n")
      LrDialogs.message("Face Blur: " .. head, body, problems and "warning" or "info")
    end
  end
end

return provider
