-- Runs the export filter's real code with a stand-in for the Lightroom SDK and
-- the real detector binary. Needs FACEBLUR_BIN (path to a built faceblur) and
-- FACEBLUR_FIXTURES (folder with group.jpg, noface.jpg).
-- Run from the repo root: lua5.1 tests/lua/test_filter.lua
package.path = "FaceBlur.lrplugin/?.lua;tests/lua/?.lua;" .. package.path
local T = require "testlib"
local Mock = require "lrmock"

local bin = assert(os.getenv("FACEBLUR_BIN"), "set FACEBLUR_BIN")
local fixtures = assert(os.getenv("FACEBLUR_FIXTURES"), "set FACEBLUR_FIXTURES")
local work = os.tmpname(); os.remove(work)
os.execute("mkdir -p " .. work .. "/plugin/bin/mac " .. work .. "/out " .. work .. "/temp")
local exe = work .. "/plugin/bin/mac/faceblur"
os.execute("cp " .. Mock.sh(bin) .. " " .. exe)
Mock.tempDir = work .. "/temp"
Mock.install(work .. "/plugin", false)
local provider = require "FaceBlurFilterProvider"

local GROUP, EMPTY = fixtures .. "/group.jpg", fixtures .. "/noface.jpg"
local function read(p) local f = io.open(p, "rb"); if not f then return nil end local s = f:read("*a"); f:close(); return s end
local function lines(cmd) local h = io.popen(cmd); local t = {} for l in h:lines() do t[#t + 1] = l end h:close(); return t end
local function hidden(p, original)
  return Mock.exitCode("python3 tests/detector/hidden.py " .. Mock.sh(bin) .. " " .. Mock.sh(original or GROUP) .. " " .. Mock.sh(p) .. " >/dev/null 2>&1") == 0
end
local function out(name) return work .. "/out/" .. name end
local function reset()
  Mock.dialogs, Mock.executed, Mock.broken, Mock.onExecute, Mock.onRender = {}, {}, {}, nil, nil
  os.execute("rm -rf " .. work .. "/out/* " .. work .. "/temp/*")
end
local group = read(GROUP)
-- The rule that matters most: whatever happened, no file in the export folder shows the uncovered photo.
local function nothingLeaked()
  for _, p in ipairs(lines("find " .. work .. "/out -type f")) do
    T.ok(read(p) ~= group and (read(p) == read(EMPTY) or p:match("%.png$") or hidden(p)), "uncovered photo in the export folder: " .. p)
  end
  T.eq(#lines("ls -A " .. work .. "/temp"), 0, "temporary files left")
end
local function case(name, fn) T.case(name, function() reset(); fn() end) end

case("preset fields are prefixed and complete", function()
  T.eq(#provider.exportPresetFields, 9)
  for _, f in ipairs(provider.exportPresetFields) do T.ok(f.key:match("^faceblur_"), f.key) end
end)

case("dialog section builds", function()
  local sec = provider.sectionForFilterInDialog(Mock.viewFactory(), {})
  T.ok(sec.title:find("Face Blur", 1, true)); T.eq(sec[1]._kind, "column")
end)

case("Export button is off for TIFF, on again for JPEG or when switched off", function()
  local p = Mock.propertyTable({ faceblur_enabled = true, LR_format = "JPEG" })
  provider.startDialog(p); T.eq(p.LR_canExport, true)
  p.LR_format = "TIFF"; T.eq(p.LR_canExport, false); T.ok(p.LR_cantExportBecause:find("JPEG", 1, true))
  p.faceblur_enabled = false; T.eq(p.LR_canExport, true)
  p.faceblur_enabled = true; T.eq(p.LR_canExport, false)
  p.LR_format = "PNG"; T.eq(p.LR_canExport, true); T.eq(p.LR_cantExportBecause, nil)
  provider.endDialog(p)
end)

case("group photo is covered", function()
  local d = Mock.export(provider, { LR_jpeg_quality = 0.9 }, { { path = out("g.jpg"), source = GROUP } })
  T.eq(d[out("g.jpg")].ok, true); T.ok(hidden(out("g.jpg")))
  T.eq(#Mock.dialogs, 1); T.eq(Mock.dialogs[1].title, "Face Blur: 1 photo, 4 faces found, 4 covered.")
  nothingLeaked()
end)

case("the uncovered photo is never written to the export folder, not even for a moment", function()
  local seen
  Mock.onExecute = function(cmd)
    if cmd:find("redact", 1, true) then seen = #lines("ls -A " .. work .. "/out") end
  end
  Mock.export(provider, {}, { { path = out("g.jpg"), source = GROUP } })
  T.eq(seen, 0)
end)

case("photo without faces is byte-identical", function()
  Mock.export(provider, {}, { { path = out("n.jpg"), source = EMPTY } })
  T.eq(read(out("n.jpg")), read(EMPTY)); T.ok(Mock.dialogs[1].body:find("no faces found", 1, true))
end)

-- Every way the detector can fail.
local function failing(name, setup, expect)
  case(name .. ": photo is not exported, and the user is told", function()
    setup()
    local d = Mock.export(provider, { faceblur_summary = false }, { { path = out("a.jpg"), source = GROUP }, { path = out("b.jpg"), source = GROUP } })
    for _, f in ipairs { "a.jpg", "b.jpg" } do
      T.eq(d[out(f)].ok, false, f); T.ok(d[out(f)].msg:find("not exported", 1, true), d[out(f)].msg)
      if expect then T.ok(d[out(f)].msg:find(expect, 1, true), d[out(f)].msg) end
    end
    T.eq(#lines("ls -A " .. work .. "/out"), 0)
    T.eq(#Mock.dialogs, 1, "shown even with the summary switched off"); T.eq(Mock.dialogs[1].kind, "warning")
    T.ok(Mock.dialogs[1].body:find("2 photos failed and were NOT exported", 1, true), Mock.dialogs[1].body)
    nothingLeaked()
  end)
end
local function fake(script) return function()
  Mock.onExecute = function(cmd)
    if not cmd:find("redact", 1, true) then return nil end
    local result = cmd:match("> '([^']+)' 2>&1$"); local target = cmd:match("'redact' '[^']+' '([^']+)'"); local source = cmd:match("'redact' '([^']+)'")
    return script(result, target, source)
  end
end end
local function write(p, s) local f = io.open(p, "wb"); f:write(s); f:close() end
failing("blocked by macOS (killed)", fake(function() return 137 end), "Check the face detector")
failing("crash after printing nothing", fake(function(r) write(r, ""); return 139 end), "could not start")
failing("exit code 0 but no output", fake(function(r) write(r, ""); return 0 end))
failing("says ok but wrote no file", fake(function(r) write(r, "ok=1\nfaces=4\nredacted=4\naction=redacted\n"); return 0 end), "wrote no file")
failing("says ok but covered fewer faces than it found", fake(function(r, t, s) os.execute("cp " .. s .. " " .. t); write(r, "ok=1\nfaces=4\nredacted=0\naction=unchanged\n"); return 0 end), "not every face")
failing("output cut short", fake(function(r, t, s) os.execute("cp " .. s .. " " .. t); write(r, "ok=1\nwidth=18"); return 0 end), "incomplete")
failing("result file cannot be read (Lua error)", function() Mock.broken.read = true end)
failing("export folder cannot be written", function() Mock.broken.write = work .. "/out/" end, "could not write")
failing("unreadable render", function() Mock.onRender = function(_, to) write(to, "not a jpeg") end end, "cannot decode")

case("missing detector: not exported", function()
  os.rename(exe, exe .. ".off")
  local d = Mock.export(provider, {}, { { path = out("m.jpg"), source = GROUP } })
  os.rename(exe .. ".off", exe)
  T.eq(d[out("m.jpg")].ok, false); T.ok(d[out("m.jpg")].msg:find("missing from the plug-in folder", 1, true)); nothingLeaked()
end)

case("no temporary folder: the export stops with nothing written", function()
  Mock.broken.mkdir = true
  local _, ok, err = Mock.export(provider, {}, { { path = out("m.jpg"), source = GROUP } })
  T.eq(ok, false); T.ok(err:find("temporary folder", 1, true)); T.eq(#lines("ls -A " .. work .. "/out"), 0)
end)

case("one bad photo does not stop the others", function()
  Mock.onRender = function(it, to) if it.path == out("2.jpg") then write(to, "broken") end end
  local d = Mock.export(provider, {}, { { path = out("1.jpg"), source = GROUP }, { path = out("2.jpg"), source = GROUP }, { path = out("3.jpg"), source = GROUP } })
  T.eq(d[out("1.jpg")].ok, true); T.eq(d[out("2.jpg")].ok, false); T.eq(d[out("3.jpg")].ok, true)
  T.ok(Mock.dialogs[1].body:find("\n\n2.jpg: FAILED", 1, true), "failures are listed first")
  nothingLeaked()
end)

case("cancel half-way: finished photos stay, nothing uncovered, no leftovers", function()
  local d, ok = Mock.export(provider, {}, { { path = out("1.jpg"), source = GROUP }, { path = out("2.jpg"), source = GROUP }, { path = out("3.jpg"), source = GROUP } }, 2)
  T.eq(ok, false); T.eq(d[out("1.jpg")].ok, true); T.eq(#lines("ls -A " .. work .. "/out"), 1); nothingLeaked()
end)

case("fail-open setting: photo is exported, with a warning that cannot be switched off", function()
  fake(function() return 137 end)()
  local d = Mock.export(provider, { faceblur_summary = false, faceblur_failClosed = false }, { { path = out("o.jpg"), source = GROUP } })
  T.eq(d[out("o.jpg")].ok, true); T.eq(read(out("o.jpg")), group)
  T.eq(Mock.dialogs[1].kind, "warning"); T.ok(Mock.dialogs[1].body:find("faces NOT covered", 1, true))
end)

case("render failure is passed on", function()
  local d = Mock.export(provider, {}, { { path = out("x.jpg"), renderOk = false, message = "disk full" } })
  T.eq(d[out("x.jpg")].msg, "disk full"); nothingLeaked()
end)

case("switched off: files pass through untouched", function()
  Mock.export(provider, { faceblur_enabled = false }, { { path = out("d.jpg"), source = GROUP } })
  T.eq(read(out("d.jpg")), group); T.eq(#Mock.executed, 0)
end)

for _, x in ipairs { { "t.tif", "JPEG" }, { "t.psd", "JPEG" }, { "t.dng", "JPEG" }, { "v.mp4", "videos" } } do
  case("not exported: " .. x[1], function()
    local d = Mock.export(provider, {}, { { path = out(x[1]), source = GROUP } })
    T.eq(d[out(x[1])].ok, false); T.ok(d[out(x[1])].msg:find(x[2], 1, true), d[out(x[1])].msg); nothingLeaked()
  end)
end

case("difficult folder and file names", function()
  for i, name in ipairs { "Event Day/it's/photo 1.jpg", "Événement d'été/día ñ 1.jpg", "日本 $HOME `id` \"q\"/写真;rm -rf x.jpg", "100% & (more)/a%PATH%b.JPG" } do
    local p = out(name)
    os.execute("mkdir -p " .. Mock.sh(p:match("^(.*)/")))
    local d = Mock.export(provider, {}, { { path = p, source = GROUP } })
    T.eq(d[p].ok, true, name); T.ok(hidden(p), name)
  end
  nothingLeaked()
end)

case("overwriting an earlier export", function()
  local p = out("again.jpg")
  os.execute("cp " .. EMPTY .. " " .. p)
  Mock.export(provider, {}, { { path = p, source = GROUP } })
  T.ok(read(p) ~= read(EMPTY)); T.eq(#lines("ls -A " .. work .. "/out"), 1); nothingLeaked()
end)

case("never overwrites the original photo", function()
  local p = out("Original.JPG")
  os.execute("cp " .. GROUP .. " " .. p)
  local d = Mock.export(provider, { faceblur_failClosed = false }, { { path = p, source = EMPTY, photo = Mock.photo { path = out("original.jpg") } } })
  T.eq(d[p].ok, false); T.eq(read(p), group)
end)

case("names set in Lightroom but missing from the file: not exported", function()
  for _, people in ipairs { "tagged", "untagged" } do
    local p = out(people .. ".jpg")
    local d = Mock.export(provider, { faceblur_people = people }, { { path = p, source = GROUP, photo = Mock.photo { people = { "Ana" } } } })
    T.eq(d[p].ok, false, people); T.ok(d[p].msg:find("Remove Person Info", 1, true))
  end
  nothingLeaked()
end)

case("Mark only: summary says the faces are still visible", function()
  Mock.export(provider, { faceblur_style = "outline" }, { { path = out("m.jpg"), source = GROUP } })
  T.eq(Mock.dialogs[1].title, "Face Blur: 1 photo, 4 faces found, 4 marked."); T.ok(Mock.dialogs[1].body:find("still visible", 1, true))
end)

case("Limit File Size is respected", function()
  Mock.export(provider, { LR_jpeg_useLimitSize = true, LR_jpeg_limitSize = 150, LR_jpeg_quality = 1 }, { { path = out("s.jpg"), source = GROUP } })
  T.ok(#read(out("s.jpg")) <= 150000, #read(out("s.jpg"))); T.ok(hidden(out("s.jpg")))
end)

case("PNG export", function()
  os.execute("python3 -c 'from PIL import Image; import sys; Image.open(sys.argv[1]).save(sys.argv[2])' " .. GROUP .. " " .. work .. "/g.png")
  local d = Mock.export(provider, { LR_format = "PNG" }, { { path = out("g.png"), source = work .. "/g.png" } })
  T.eq(d[out("g.png")].ok, true); T.ok(hidden(out("g.png"), work .. "/g.png")); T.eq(read(out("g.png")):sub(2, 4), "PNG")
end)

case("work folders are unique, also when the file is loaded twice in the same second", function()
  local again = assert(loadfile("FaceBlur.lrplugin/FaceBlurRunner.lua"))()
  local first, seen = require "FaceBlurRunner", {}
  for _ = 1, 15 do
    for _, r in ipairs { first, again } do local d = r.makeWorkFolder("FaceBlur-export"); T.eq(seen[d], nil, d); seen[d] = true end
  end
end)

case("preview marks faces, and Close removes the preview files", function()
  Mock.targetPhotos = { { name = "a.jpg", source = GROUP }, { name = "b.jpg", source = EMPTY } }
  Mock.answer = "cancel"
  dofile("FaceBlur.lrplugin/PreviewFaces.lua")
  T.eq(Mock.dialogs[1].title, "Face Blur preview: 2 photos, 4 faces found."); T.eq(#lines("ls -A " .. work .. "/temp"), 0)
  Mock.answer = "ok"
  dofile("FaceBlur.lrplugin/PreviewFaces.lua"); T.ok(Mock.isFile(Mock.revealed[1]))
  dofile("FaceBlur.lrplugin/PreviewFaces.lua"); T.eq(#lines("ls -A " .. work .. "/temp"), 1, "older previews are removed")
end)

case("Check the face detector: works, and offers to clear the download flag when blocked", function()
  local info = dofile("FaceBlur.lrplugin/PluginInfoProvider.lua")
  local button
  local f = Mock.viewFactory()
  f.push_button = function(_, a) if a.title == "Check the face detector" then button = a.action end return a end
  T.eq(#info.sectionsForTopOfDialog(f, {}), 1)
  button(); T.ok(Mock.dialogs[1].body:find("works on this computer", 1, true))
  Mock.dialogs, Mock.answer = {}, "ok"
  local cleared = false
  Mock.onExecute = function(cmd)
    if cmd:find("xattr", 1, true) then cleared = true; return 0 end
    if cmd:find("selftest", 1, true) and not cleared then return 137 end
  end
  button(); T.eq(#Mock.dialogs, 2); T.ok(Mock.dialogs[2].body:find("works now", 1, true))
end)

case("versions agree", function()
  local v = dofile("FaceBlur.lrplugin/Info.lua").VERSION
  local s = string.format("%d.%d.%d", v.major, v.minor, v.revision)
  T.eq(s, require("FaceBlurCore").VERSION); T.eq(read("detector/CMakeLists.txt"):match('FACEBLUR_VERSION "([%d.]+)"'), s)
end)

os.execute("rm -rf '" .. work .. "'")
T.finish()
