-- Runs the export filter's real code with mocked Lightroom modules and the
-- real detector binary. Needs FACEBLUR_BIN (path to a built faceblur) and
-- FACEBLUR_FIXTURES (folder with group.jpg, noface.jpg).
-- Run from the repo root: lua5.1 tests/lua/test_filter.lua
package.path = "FaceBlur.lrplugin/?.lua;tests/lua/?.lua;" .. package.path
local T = require "testlib"
local Mock = require "lrmock"

local bin = assert(os.getenv("FACEBLUR_BIN"), "set FACEBLUR_BIN")
local fixtures = assert(os.getenv("FACEBLUR_FIXTURES"), "set FACEBLUR_FIXTURES")
local work = os.tmpname(); os.remove(work); os.execute("mkdir -p " .. work .. "/plugin/bin/mac")
os.execute("cp '" .. bin .. "' " .. work .. "/plugin/bin/mac/faceblur")
Mock.tempDir = work
Mock.install(work .. "/plugin", false)

local provider = require "FaceBlurFilterProvider"

local function copy(name, to)
  local dst = work .. "/" .. to
  os.execute("cp '" .. fixtures .. "/" .. name .. "' '" .. dst .. "'")
  return dst
end
local function size(p) local f = io.open(p, "rb"); if not f then return nil end local n = f:seek("end"); f:close(); return n end
local function read(p) local f = io.open(p, "rb"); local s = f:read("*a"); f:close(); return s end

T.case("preset fields are prefixed and complete", function()
  local n = 0
  for _, fld in ipairs(provider.exportPresetFields) do
    n = n + 1
    T.ok(fld.key:match("^faceblur_"), fld.key)
  end
  T.eq(n, 9)
end)

T.case("dialog section builds", function()
  local sec = provider.sectionForFilterInDialog(Mock.viewFactory(), {})
  T.ok(sec.title:find("Face Blur", 1, true))
  T.eq(sec[1]._kind, "column")
end)

T.case("export redacts a group photo in place", function()
  local p = copy("group.jpg", "g1.jpg")
  local before = read(p)
  Mock.dialogs = {}
  local ctx = Mock.filterContext({ LR_jpeg_quality = 0.9, faceblur_style = "box" }, { { path = p } })
  provider.postProcessRenderedPhotos({}, ctx)
  T.eq(ctx.done[p], nil, "rendition not failed")
  T.ok(size(p) and size(p) > 1000, "file still there")
  T.ok(read(p) ~= before, "file changed")
  T.eq(#Mock.dialogs, 1)
  T.ok(Mock.dialogs[1].title:find("faces found", 1, true), Mock.dialogs[1].title)
  T.ok(not Mock.dialogs[1].title:find(" 0 faces", 1, true), Mock.dialogs[1].title)
end)

T.case("photo without faces is left byte-identical (keep metadata)", function()
  local p = copy("noface.jpg", "n1.jpg")
  local before = read(p)
  Mock.dialogs = {}
  local ctx = Mock.filterContext({ faceblur_summary = true }, { { path = p } })
  provider.postProcessRenderedPhotos({}, ctx)
  T.eq(read(p), before, "unchanged")
  T.ok(Mock.dialogs[1].body:find("no faces found", 1, true))
end)

T.case("unreadable file fails closed: photo deleted, rendition failed", function()
  local p = work .. "/broken.jpg"
  local f = io.open(p, "wb"); f:write("not a jpeg"); f:close()
  local ctx = Mock.filterContext({ faceblur_summary = false }, { { path = p } })
  provider.postProcessRenderedPhotos({}, ctx)
  T.ok(ctx.done[p] and ctx.done[p].ok == false, "rendition failed")
  T.ok(ctx.done[p].msg:find("not exported", 1, true))
  T.eq(size(p), nil, "file deleted")
end)

T.case("fail-open setting keeps the photo", function()
  local p = work .. "/broken2.jpg"
  local f = io.open(p, "wb"); f:write("not a jpeg"); f:close()
  local ctx = Mock.filterContext({ faceblur_summary = false, faceblur_failClosed = false }, { { path = p } })
  provider.postProcessRenderedPhotos({}, ctx)
  T.eq(ctx.done[p], nil)
  T.ok(size(p))
end)

T.case("TIFF output is refused", function()
  local p = copy("group.jpg", "t1.tif")
  local ctx = Mock.filterContext({ faceblur_summary = false }, { { path = p } })
  provider.postProcessRenderedPhotos({}, ctx)
  T.ok(ctx.done[p] and ctx.done[p].ok == false)
  T.ok(ctx.done[p].msg:find("JPEG", 1, true))
end)

T.case("render failure is passed on", function()
  local ctx = Mock.filterContext({}, { { path = "/x.jpg", renderOk = false, message = "disk full" } })
  provider.postProcessRenderedPhotos({}, ctx)
  T.eq(ctx.done["/x.jpg"].msg, "disk full")
end)

T.case("disabled filter leaves files alone", function()
  local p = copy("group.jpg", "d1.jpg")
  local before = read(p)
  local ctx = Mock.filterContext({ faceblur_enabled = false }, { { path = p } })
  provider.postProcessRenderedPhotos({}, ctx)
  T.eq(read(p), before)
end)

T.case("paths with spaces and quotes", function()
  os.execute("mkdir -p \"" .. work .. "/Event Day/it's\"")
  local p = work .. "/Event Day/it's/photo 1.jpg"
  os.execute("cp '" .. fixtures .. "/group.jpg' \"" .. p .. "\"")
  local before = read(p)
  local ctx = Mock.filterContext({ faceblur_summary = false }, { { path = p } })
  provider.postProcessRenderedPhotos({}, ctx)
  T.eq(ctx.done[p], nil)
  T.ok(read(p) ~= before)
end)

T.case("missing binary fails closed", function()
  os.rename(work .. "/plugin/bin/mac/faceblur", work .. "/plugin/bin/mac/faceblur.off")
  local p = copy("group.jpg", "m1.jpg")
  local ctx = Mock.filterContext({ faceblur_summary = false }, { { path = p } })
  provider.postProcessRenderedPhotos({}, ctx)
  os.rename(work .. "/plugin/bin/mac/faceblur.off", work .. "/plugin/bin/mac/faceblur")
  T.ok(ctx.done[p] and ctx.done[p].ok == false)
  T.ok(ctx.done[p].msg:find("detector not found", 1, true))
  T.eq(size(p), nil)
end)

T.case("plug-in info panel builds", function()
  local info = dofile("FaceBlur.lrplugin/PluginInfoProvider.lua")
  local secs = info.sectionsForTopOfDialog(Mock.viewFactory(), {})
  T.eq(#secs, 1)
end)

T.case("Info.lua is valid", function()
  local info = dofile("FaceBlur.lrplugin/Info.lua")
  T.eq(info.LrExportFilterProvider.file, "FaceBlurFilterProvider.lua")
  T.ok(info.LrToolkitIdentifier:match("^com%.sightradar%."))
end)

os.execute("rm -rf '" .. work .. "'")
T.finish()
