--[[----------------------------------------------------------------------------
FaceBlurRunner.lua
Runs the bundled detector (bin/mac/faceblur or bin\win\faceblur.exe) and
handles the private work folders.

MIT licence, SightRadar team.
------------------------------------------------------------------------------]]

local LrTasks = import "LrTasks"
local LrPathUtils = import "LrPathUtils"
local LrFileUtils = import "LrFileUtils"

local Core = require "FaceBlurCore"

local Runner = {}
local counter = 0
local madeExecutable = false

local function isWindows()
  return WIN_ENV == true
end

function Runner.exe()
  return Core.binaryPath(_PLUGIN.path, isWindows())
end

-- A new private folder. Several exports can run at once, and Lightroom may load
-- this file more than once, so a counter alone would not be unique.
function Runner.makeWorkFolder(label)
  local temp = LrPathUtils.getStandardFilePath("temp")
  for _ = 1, 20 do
    counter = counter + 1
    local unique = tostring({}):match("0x(%x+)") or tostring({}):match("(%x+)$") or "0"
    local dir = LrPathUtils.child(temp, string.format("%s-%d-%d-%s", label or "FaceBlur", os.time(), counter, unique))
    if not LrFileUtils.exists(dir) then
      LrFileUtils.createAllDirectories(dir)
      if LrFileUtils.exists(dir) == "directory" then return dir end
    end
  end
  return nil
end

function Runner.removeFolder(dir)
  if dir and LrFileUtils.exists(dir) then LrFileUtils.delete(dir) end
end

-- Runs the detector with an argument list; returns the parsed result.
-- workDir is a private folder for the detector's text output.
function Runner.exec(args, workDir)
  local exe = Runner.exe()
  if not LrFileUtils.exists(exe) then
    return { ok = false, error = "the face detector is missing from the plug-in folder; install the plug-in again" }
  end
  if not isWindows() and not madeExecutable then
    -- Zip tools sometimes drop the executable bit.
    LrTasks.execute("/bin/chmod +x " .. Core.quote(exe, false))
    madeExecutable = true
  end
  local own = nil
  if not workDir then
    own = Runner.makeWorkFolder("FaceBlur-run")
    workDir = own
  end
  if not workDir then
    return { ok = false, error = "could not make a temporary folder (is the disk full?)" }
  end
  counter = counter + 1
  local out = LrPathUtils.child(workDir, string.format("result-%d.txt", counter))
  local code = LrTasks.execute(Core.buildCommand(exe, args, out, isWindows()))
  local text = LrFileUtils.exists(out) and LrFileUtils.readFile(out) or ""
  LrFileUtils.delete(out)
  Runner.removeFolder(own)
  local res = Core.parseOutput(text)
  res.exitCode = code
  if code ~= 0 and res.ok then
    res.ok = false
    res.error = "detector exit code " .. tostring(code)
  elseif code ~= 0 and res.raw:match("^ok=0") == nil then
    -- The program itself never ran: blocked by the system, or damaged.
    res.error = "the face detector could not start (code " .. tostring(code) ..
      "). Open File > Plug-in Manager, select Face Blur and click \"Check the face detector\""
  end
  return res
end

-- Covers the faces of inPath and writes outPath.
function Runner.run(settings, inPath, outPath, options, workDir)
  return Runner.exec(Core.buildArgs(settings, inPath, outPath, options), workDir)
end

function Runner.selftest()
  return Runner.exec({ "selftest" })
end

return Runner
