-- Runs the real command line that the plug-in builds for Windows through
-- cmd.exe, the way LrTasks.execute does. Run on Windows from the repo root:
--   lua tests/lua/test_windows.lua <faceblur.exe> <group.jpg>   (backslash paths)
-- MIT licence, SightRadar team.
package.path = "FaceBlur.lrplugin/?.lua;tests/lua/?.lua;" .. package.path
local T = require "testlib"
local Core = require "FaceBlurCore"
local bin, photo = arg[1], arg[2]
local base = os.getenv("TEMP") .. "\\FaceBlur test (1) & more"
os.execute('mkdir "' .. base .. '\\FaceBlur.lrplugin\\bin\\win" 2>nul')
local exe = Core.binaryPath(base .. "\\FaceBlur.lrplugin", true)
os.execute('copy /y "' .. bin .. '" "' .. exe .. '" >nul')

local function run(args)
  local out = base .. "\\result.txt"
  local ok, _, code = os.execute(Core.buildCommand(exe, args, out, true))
  if type(ok) == "number" then code = ok end
  local f = io.open(out, "rb"); local text = f and f:read("*a") or ""; if f then f:close() end
  return Core.parseOutput(text), code or (ok and 0 or 1)
end

T.case("self-test through cmd.exe", function()
  local r, code = run({ "selftest" }); T.eq(code, 0, r.raw); T.eq(r.ok, true); T.eq(r.version, Core.VERSION)
end)
T.case("covers a photo in a folder with spaces, brackets and &", function()
  local from, to = base .. "\\it's a photo.jpg", base .. "\\done-1.jpg"
  os.execute('copy /y "' .. photo .. '" "' .. from .. '" >nul')
  local r, code = run(Core.buildArgs({}, from, to, { quality = 90 }))
  T.eq(code, 0, r.raw); Core.verify({}, r, io.open(to, "rb") ~= nil)
  T.eq(r.ok, true, r.error); T.eq(r.redacted, 4)
  T.eq(r.action, "redacted")
end)
T.case("a missing photo gives a clear error and a non-zero code", function()
  local r, code = run(Core.buildArgs({}, base .. "\\none.jpg", base .. "\\x.jpg", {}))
  T.ok(code ~= 0); T.eq(r.ok, false); T.ok(r.error:find("cannot read", 1, true), r.error)
end)
os.execute('rmdir /s /q "' .. base .. '"')
T.finish()
