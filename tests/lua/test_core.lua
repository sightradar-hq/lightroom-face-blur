-- Unit tests for FaceBlurCore.lua (no Lightroom needed).
-- Run: lua5.1 tests/lua/test_core.lua  (from the repo root)
package.path = "FaceBlur.lrplugin/?.lua;tests/lua/?.lua;" .. package.path
local T = require "testlib"
local Core = require "FaceBlurCore"

T.case("defaults", function()
  local s = Core.normalize(nil)
  T.eq(s.faceblur_style, "pixelate"); T.eq(s.faceblur_padding, 25); T.eq(s.faceblur_minFace, 16)
  T.eq(s.faceblur_people, "all"); T.eq(s.faceblur_metadata, "keep"); T.eq(s.faceblur_failClosed, true)
end)

T.case("normalize clamps and rejects bad values", function()
  local s = Core.normalize { faceblur_style = "sparkles", faceblur_padding = 500, faceblur_minFace = 1,
    faceblur_people = "x", faceblur_metadata = "y", faceblur_sensitivity = "z" }
  T.eq(s.faceblur_style, "pixelate"); T.eq(s.faceblur_padding, 100); T.eq(s.faceblur_minFace, 4)
  T.eq(s.faceblur_people, "all"); T.eq(s.faceblur_metadata, "keep"); T.eq(s.faceblur_sensitivity, "normal")
  local s2 = Core.normalize { faceblur_padding = "abc", faceblur_minFace = 33.6 }
  T.eq(s2.faceblur_padding, 25); T.eq(s2.faceblur_minFace, 34)
end)

T.case("false booleans survive normalize", function()
  local s = Core.normalize { faceblur_enabled = false, faceblur_failClosed = false, faceblur_summary = false }
  T.eq(s.faceblur_enabled, false); T.eq(s.faceblur_failClosed, false); T.eq(s.faceblur_summary, false)
end)

T.case("jpeg quality", function()
  T.eq(Core.jpegQuality(0.8), 80); T.eq(Core.jpegQuality(1), 100); T.eq(Core.jpegQuality(77), 77)
  T.eq(Core.jpegQuality(nil), 92); T.eq(Core.jpegQuality(0), 1); T.eq(Core.jpegQuality(150), 100)
end)

T.case("buildArgs redact", function()
  local a = Core.buildArgs({ faceblur_style = "blur", faceblur_padding = 30, faceblur_minFace = 20,
    faceblur_sensitivity = "high", faceblur_people = "untagged", faceblur_metadata = "strip" }, "/in.jpg", "/out.jpg", 0.9)
  T.eq(table.concat(a, " "),
    "redact /in.jpg /out.jpg --style blur --pad 0.30 --min-face 20 --score 0.45 --people untagged --metadata strip --quality 90")
end)

T.case("buildArgs detect + style override", function()
  local a = Core.buildArgs({}, "/in.jpg", nil, nil, "outline")
  T.eq(a[1], "detect"); T.eq(a[2], "/in.jpg"); T.eq(a[4], "outline")
end)

T.case("quote mac", function()
  T.eq(Core.quote("/Users/a b/it's.jpg", false), "'/Users/a b/it'\\''s.jpg'")
end)

T.case("quote windows", function()
  T.eq(Core.quote([[C:\Users\A B\x.jpg]], true), [["C:\Users\A B\x.jpg"]])
end)

T.case("command mac", function()
  local c = Core.buildCommand("/p/bin/mac/faceblur", { "redact", "/a.jpg", "/a.jpg" }, "/tmp/o.txt", false)
  T.eq(c, "'/p/bin/mac/faceblur' 'redact' '/a.jpg' '/a.jpg' > '/tmp/o.txt' 2>&1")
end)

T.case("command windows wraps the whole line", function()
  local c = Core.buildCommand([[C:\p\faceblur.exe]], { "detect", [[C:\a.jpg]] }, [[C:\t\o.txt]], true)
  T.eq(c, [[""C:\p\faceblur.exe" "detect" "C:\a.jpg" > "C:\t\o.txt" 2>&1"]])
end)

T.case("binary path", function()
  T.eq(Core.binaryPath("/x/FaceBlur.lrplugin", false), "/x/FaceBlur.lrplugin/bin/mac/faceblur")
  T.eq(Core.binaryPath([[C:\x\FaceBlur.lrplugin]], true), [[C:\x\FaceBlur.lrplugin\bin\win\faceblur.exe]])
end)

T.case("parse ok output", function()
  local r = Core.parseOutput("ok=1\nwidth=6000\nheight=4000\nfaces=2\nredacted=1\nmatched=1\naction=redacted\n" ..
    "face=10,20,30,40,0.912,0,1,0,\nface=100,200,50,60,1.000,1,0,1,Ana Lima\n")
  T.eq(r.ok, true); T.eq(r.faces, 2); T.eq(r.redacted, 1); T.eq(r.action, "redacted"); T.eq(#r.faceList, 2)
  T.eq(r.faceList[1].redacted, true); T.eq(r.faceList[2].tagged, true); T.eq(r.faceList[2].name, "Ana Lima")
  T.eq(r.faceList[2].fromRegion, true)
end)

T.case("parse windows line endings", function()
  local r = Core.parseOutput("ok=1\r\nfaces=3\r\nredacted=3\r\n")
  T.eq(r.ok, true); T.eq(r.faces, 3)
end)

T.case("parse error output", function()
  local r = Core.parseOutput("ok=0\nerror=cannot read /x.jpg\n")
  T.eq(r.ok, false); T.eq(r.error, "cannot read /x.jpg")
end)

T.case("parse empty or junk", function()
  T.eq(Core.parseOutput("").ok, false)
  T.eq(Core.parseOutput(nil).ok, false)
  local r = Core.parseOutput("Segmentation fault\n")
  T.eq(r.ok, false); T.ok(r.error)
end)

T.case("summary notes", function()
  local res = {
    { name = "a.jpg", result = { ok = true, faces = 3, redacted = 3, named_regions = 0 } },
    { name = "b.jpg", result = { ok = true, faces = 0, redacted = 0, named_regions = 0 } },
    { name = "c.jpg", result = { ok = false, error = "boom" } },
  }
  local head, notes, lines = Core.summarize(res, { faceblur_people = "untagged" })
  T.eq(head, "3 photos, 3 faces found, 3 covered.")
  T.eq(#notes, 3)
  T.ok(notes[1]:find("1 photo failed and were not exported", 1, true) or notes[1]:find("failed", 1, true))
  T.ok(notes[3]:find("Person Info", 1, true))
  T.eq(lines[3], "c.jpg: FAILED (boom)")
  T.eq(lines[1], "a.jpg: 3 faces, 3 covered")
end)

T.case("labels cover every value", function()
  local function vals(l) local t = {} for _, x in ipairs(l) do t[x.value] = true end return t end
  for _, v in ipairs(Core.STYLES) do T.ok(vals(Core.STYLE_LABELS)[v], v) end
  for _, v in ipairs(Core.PEOPLE) do T.ok(vals(Core.PEOPLE_LABELS)[v], v) end
  for _, v in ipairs(Core.METADATA) do T.ok(vals(Core.METADATA_LABELS)[v], v) end
  for v in pairs(Core.SENSITIVITY) do T.ok(vals(Core.SENSITIVITY_LABELS)[v], v) end
end)

T.case("urls carry utm tags", function()
  T.ok(Core.API_URL:find("utm_source=tool&utm_medium=lightroom-face-blur-plugin", 1, true))
  T.ok(Core.TOOL_URL:find("utm_medium=lightroom-face-blur-plugin", 1, true))
end)

T.finish()
