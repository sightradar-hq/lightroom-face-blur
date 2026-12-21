--[[----------------------------------------------------------------------------
FaceBlurFilterProvider.lua
Export post-process action: after Lightroom renders each photo, the bundled
detector finds the faces and blurs, pixelates or covers them in the file.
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
        f:static_text { title = "Padding:", width = LrView.share "fb_label" },
        f:slider { value = bind "faceblur_padding", min = 0, max = 100, integral = true, width = 160,
                   enabled = bind "faceblur_enabled" },
        f:edit_field { value = bind "faceblur_padding", width_in_digits = 3, min = 0, max = 100, precision = 0,
                       enabled = bind "faceblur_enabled" },
        f:static_text { title = "% of face size" },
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
      },
      f:row {
        f:static_text { title = "People:", width = LrView.share "fb_label" },
        f:popup_menu { items = Core.PEOPLE_LABELS, value = bind "faceblur_people", enabled = bind "faceblur_enabled" },
      },
      f:row {
        f:static_text { title = "", width = LrView.share "fb_label" },
        f:static_text {
          title = "Person names come from Lightroom's People view. Include Person Info in the Metadata section.",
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
        f:checkbox { title = "If the face check fails on a photo, do not export that photo", value = bind "faceblur_failClosed",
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
        f:static_text { title = "Runs on this computer; photos are not uploaded." },
        f:push_button {
          title = "Deliver event photos by selfie…",
          action = function() LrHttp.openUrlInBrowser(Core.API_URL) end,
        },
      },
    },
  }
end

function provider.postProcessRenderedPhotos(functionContext, filterContext)
  local props = filterContext.propertyTable
  local settings = Core.normalize(props)
  local results = {}

  for sourceRendition, renditionToSatisfy in filterContext:renditions() do
    local success, pathOrMessage = sourceRendition:waitForRender()
    if success and settings.faceblur_enabled then
      local path = pathOrMessage
      local ext = string.lower(LrPathUtils.extension(path) or "")
      local res
      if ext ~= "jpg" and ext ~= "jpeg" and ext ~= "png" then
        res = { ok = false, error = "Face Blur needs JPEG or PNG output (this file is ." .. ext .. ")" }
      else
        res = Runner.run(settings, path, path, props.LR_jpeg_quality)
      end
      results[#results + 1] = { name = LrPathUtils.leafName(path), result = res }
      if not res.ok then
        if settings.faceblur_failClosed then
          -- Never hand on a photo whose faces were not covered.
          LrFileUtils.delete(path)
          renditionToSatisfy:renditionIsDone(false, "Face Blur: " .. (res.error or "failed") ..
            ". The photo was not exported.")
        end
      end
    elseif not success then
      renditionToSatisfy:renditionIsDone(false, pathOrMessage)
    end
  end

  if settings.faceblur_enabled and settings.faceblur_summary and #results > 0 then
    local head, notes, lines = Core.summarize(results, settings)
    local shown = {}
    for i = 1, math.min(#lines, 40) do shown[#shown + 1] = lines[i] end
    if #lines > 40 then shown[#shown + 1] = string.format("… and %d more", #lines - 40) end
    local body = table.concat(notes, "\n")
    if body ~= "" then body = body .. "\n\n" end
    body = body .. table.concat(shown, "\n")
    LrDialogs.message("Face Blur: " .. head, body, "info")
  end
end

return provider
