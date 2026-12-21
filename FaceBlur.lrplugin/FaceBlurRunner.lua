--[[----------------------------------------------------------------------------
FaceBlurRunner.lua
Runs the bundled detector (bin/mac/faceblur or bin\win\faceblur.exe).

MIT licence, SightRadar team.
------------------------------------------------------------------------------]]

local LrTasks = import "LrTasks"
local LrPathUtils = import "LrPathUtils"
local LrFileUtils = import "LrFileUtils"

local Core = require "FaceBlurCore"

local Runner = {}
local counter = 0

local function isWindows()
  return WIN_ENV == true
end

function Runner.exe()
  return Core.binaryPath(_PLUGIN.path, isWindows())
end

local function tempFile()
  counter = counter + 1
  local name = string.format("faceblur-%d-%d.txt", os.time(), counter)
  return LrPathUtils.child(LrPathUtils.getStandardFilePath("temp"), name)
end

-- Runs the detector with an argument list; returns the parsed result.
function Runner.exec(args)
  local exe = Runner.exe()
  if not LrFileUtils.exists(exe) then
    return { ok = false, error = "detector not found at " .. exe .. " (reinstall the plug-in)" }
  end
  if not isWindows() then
    -- Zip tools sometimes drop the executable bit.
    LrTasks.execute("/bin/chmod +x " .. Core.quote(exe, false))
  end
  local out = tempFile()
  local code = LrTasks.execute(Core.buildCommand(exe, args, out, isWindows()))
  local text = LrFileUtils.exists(out) and LrFileUtils.readFile(out) or ""
  LrFileUtils.delete(out)
  local res = Core.parseOutput(text)
  res.exitCode = code
  if code ~= 0 and res.ok then
    res.ok = false
    res.error = "detector exit code " .. tostring(code)
  elseif code ~= 0 and (res.error == nil or res.error == "the face detector printed nothing") then
    res.error = "the detector could not start (exit code " .. tostring(code) .. ")" ..
      (isWindows() and "" or "; see the README section about macOS security")
  end
  return res
end

-- Redacts inPath into outPath (they may be the same file).
function Runner.run(settings, inPath, outPath, quality, styleOverride)
  return Runner.exec(Core.buildArgs(settings, inPath, outPath, quality, styleOverride))
end

function Runner.selftest()
  return Runner.exec({ "selftest" })
end

return Runner
