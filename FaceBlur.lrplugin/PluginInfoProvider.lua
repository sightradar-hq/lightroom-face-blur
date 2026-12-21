--[[----------------------------------------------------------------------------
PluginInfoProvider.lua: the plug-in's panel in the Plug-in Manager.
MIT licence, SightRadar team.
------------------------------------------------------------------------------]]

local LrView = import "LrView"
local LrTasks = import "LrTasks"
local LrDialogs = import "LrDialogs"
local LrHttp = import "LrHttp"

local Core = require "FaceBlurCore"
local Runner = require "FaceBlurRunner"

local function checkDetector()
  LrTasks.startAsyncTask(function()
    local res = Runner.selftest()
    if res.ok then
      LrDialogs.message("Face Blur", "The face detector works on this computer (version " ..
        tostring(res.version) .. ").", "info")
      return
    end
    local msg = "The face detector could not run: " .. tostring(res.error) .. "."
    if not WIN_ENV then
      local choice = LrDialogs.confirm("Face Blur", msg .. "\n\nmacOS may be blocking the detector because it was downloaded from the internet. " ..
        "Face Blur can clear the download flag on its own detector file (bin/mac/faceblur inside the plug-in) and try again.",
        "Clear the flag and retry", "Cancel")
      if choice == "ok" then
        LrTasks.execute("/usr/bin/xattr -d com.apple.quarantine " .. Core.quote(Runner.exe(), false))
        local again = Runner.selftest()
        if again.ok then
          LrDialogs.message("Face Blur", "The face detector works now.", "info")
        else
          LrDialogs.message("Face Blur", "Still blocked: " .. tostring(again.error) ..
            ". See the README section 'macOS says the detector cannot be opened'.", "critical")
        end
      end
    else
      LrDialogs.message("Face Blur", msg, "critical")
    end
  end)
end

return {
  sectionsForTopOfDialog = function(f, propertyTable)
    return {
      {
        title = "Face Blur on Export",
        f:column {
          spacing = f:control_spacing(),
          f:static_text {
            title = "Version " .. Core.VERSION .. ". Finds faces in exported photos and blurs, pixelates or covers them.\n" ..
              "Everything runs on this computer; photos are not uploaded.\n" ..
              "Add it in the Export dialog: Post-Process Actions > Face Blur > Insert.",
            height_in_lines = 3,
          },
          f:row {
            f:push_button { title = "Check the face detector", action = checkDetector },
            f:push_button { title = "Help and updates", action = function() LrHttp.openUrlInBrowser(Core.TOOL_URL) end },
          },
          f:static_text {
            title = "Delivering event photos to guests? SightRadar's API finds each guest's photos from a selfie.",
          },
          f:push_button { title = "See the SightRadar API", action = function() LrHttp.openUrlInBrowser(Core.API_URL) end },
        },
      },
    }
  end,
}
