--[[----------------------------------------------------------------------------
FaceBlurCore.lua
Pure logic for the Face Blur on Export plug-in: settings, command lines and
parsing of the detector's output. It uses no Lightroom API, so it can be
unit-tested with a plain Lua 5.1 interpreter.

MIT licence, SightRadar team.
------------------------------------------------------------------------------]]

local Core = {}

Core.VERSION = "1.0.0"

Core.STYLES = { "pixelate", "blur", "box", "outline" }
Core.PEOPLE = { "all", "untagged", "tagged" }
Core.METADATA = { "keep", "strip" }
Core.SENSITIVITY = { low = 0.8, normal = 0.6, high = 0.45 }

-- Preset field keys are prefixed so they never clash with other plug-ins.
Core.DEFAULTS = {
  faceblur_enabled = true,
  faceblur_style = "pixelate",
  faceblur_padding = 25,        -- percent of the face size
  faceblur_minFace = 16,        -- pixels
  faceblur_sensitivity = "normal",
  faceblur_people = "all",
  faceblur_metadata = "keep",
  faceblur_summary = true,
  faceblur_failClosed = true,   -- skip the photo when detection fails
}

local function contains(list, v)
  for _, x in ipairs(list) do
    if x == v then return true end
  end
  return false
end

local function clamp(v, lo, hi)
  v = tonumber(v)
  if not v then return nil end
  if v < lo then return lo end
  if v > hi then return hi end
  return v
end

-- Returns a clean settings table from a property table (or any table).
function Core.normalize(props)
  props = props or {}
  local s = {}
  for k, v in pairs(Core.DEFAULTS) do
    local p = props[k]
    if p == nil then s[k] = v else s[k] = p end
  end
  if not contains(Core.STYLES, s.faceblur_style) then s.faceblur_style = Core.DEFAULTS.faceblur_style end
  if not contains(Core.PEOPLE, s.faceblur_people) then s.faceblur_people = Core.DEFAULTS.faceblur_people end
  if not contains(Core.METADATA, s.faceblur_metadata) then s.faceblur_metadata = Core.DEFAULTS.faceblur_metadata end
  if not Core.SENSITIVITY[s.faceblur_sensitivity] then s.faceblur_sensitivity = "normal" end
  s.faceblur_padding = math.floor((clamp(s.faceblur_padding, 0, 100) or Core.DEFAULTS.faceblur_padding) + 0.5)
  s.faceblur_minFace = math.floor((clamp(s.faceblur_minFace, 4, 2000) or Core.DEFAULTS.faceblur_minFace) + 0.5)
  s.faceblur_enabled = s.faceblur_enabled and true or false
  s.faceblur_summary = s.faceblur_summary and true or false
  s.faceblur_failClosed = s.faceblur_failClosed and true or false
  return s
end

-- Lightroom stores JPEG quality as 0..1 (sometimes 0..100 in old presets).
function Core.jpegQuality(q)
  q = tonumber(q)
  if not q then return 92 end
  if q <= 1 then q = q * 100 end
  q = math.floor(q + 0.5)
  if q < 1 then q = 1 end
  if q > 100 then q = 100 end
  return q
end

-- Argument list for `faceblur redact` (or `detect` when outPath is nil).
function Core.buildArgs(settings, inPath, outPath, quality, styleOverride)
  local s = Core.normalize(settings)
  local args = {}
  if outPath then
    args[#args + 1] = "redact"
    args[#args + 1] = inPath
    args[#args + 1] = outPath
  else
    args[#args + 1] = "detect"
    args[#args + 1] = inPath
  end
  local function add(k, v)
    args[#args + 1] = k
    args[#args + 1] = tostring(v)
  end
  add("--style", styleOverride or s.faceblur_style)
  add("--pad", string.format("%.2f", s.faceblur_padding / 100))
  add("--min-face", s.faceblur_minFace)
  add("--score", string.format("%.2f", Core.SENSITIVITY[s.faceblur_sensitivity]))
  add("--people", s.faceblur_people)
  add("--metadata", s.faceblur_metadata)
  add("--quality", Core.jpegQuality(quality))
  return args
end

-- Quotes one argument for the shell Lightroom uses (sh on macOS, cmd on Windows).
function Core.quote(arg, isWindows)
  arg = tostring(arg)
  if isWindows then
    -- cmd.exe: double quotes; a literal quote cannot appear in a Windows path.
    return '"' .. arg:gsub('"', '') .. '"'
  end
  return "'" .. arg:gsub("'", "'\\''") .. "'"
end

-- Full command line. Output goes to outFile because LrTasks.execute only
-- returns the exit code.
function Core.buildCommand(exe, args, outFile, isWindows)
  local parts = { Core.quote(exe, isWindows) }
  for _, a in ipairs(args) do parts[#parts + 1] = Core.quote(a, isWindows) end
  local cmd = table.concat(parts, " ") .. " > " .. Core.quote(outFile, isWindows) .. " 2>&1"
  if isWindows then
    -- LrTasks.execute passes the line to cmd.exe /c, which strips the outer
    -- pair of quotes; wrap the whole line once more.
    cmd = '"' .. cmd .. '"'
  end
  return cmd
end

function Core.binaryPath(pluginPath, isWindows)
  local sep = isWindows and "\\" or "/"
  if isWindows then
    return pluginPath .. sep .. "bin" .. sep .. "win" .. sep .. "faceblur.exe"
  end
  return pluginPath .. sep .. "bin" .. sep .. "mac" .. sep .. "faceblur"
end

-- Parses the detector's key=value output.
function Core.parseOutput(text)
  local r = { ok = false, faces = 0, redacted = 0, faceList = {}, raw = text or "" }
  if not text or text == "" then
    r.error = "the face detector printed nothing"
    return r
  end
  for line in (text .. "\n"):gmatch("([^\r\n]*)\r?\n") do
    local k, v = line:match("^([%w_]+)=(.*)$")
    if k == "face" then
      local x, y, w, h, score, tagged, redact, fromRegion, name =
        v:match("^([%d%.%-]+),([%d%.%-]+),([%d%.%-]+),([%d%.%-]+),([%d%.]+),(%d),(%d),(%d),(.*)$")
      if x then
        r.faceList[#r.faceList + 1] = {
          x = tonumber(x), y = tonumber(y), w = tonumber(w), h = tonumber(h),
          score = tonumber(score), tagged = tagged == "1", redacted = redact == "1",
          fromRegion = fromRegion == "1", name = name,
        }
      end
    elseif k then
      local n = tonumber(v)
      if n and v:match("^%-?%d+$") then r[k] = n else r[k] = v end
    end
  end
  r.ok = (r.ok == 1)
  if not r.ok and not r.error then r.error = "unexpected detector output" end
  return r
end

-- Short text for one photo, e.g. "IMG_0001.jpg: 12 faces, 12 covered".
function Core.describe(fileName, res)
  if not res.ok then
    return string.format("%s: FAILED (%s)", fileName, res.error or "unknown error")
  end
  local s = string.format("%s: %d face%s, %d covered", fileName, res.faces or 0,
    (res.faces == 1) and "" or "s", res.redacted or 0)
  if (res.matched or 0) > 0 then s = s .. string.format(", %d named", res.matched) end
  return s
end

-- Summary over many photos.
function Core.summarize(results, settings)
  local s = Core.normalize(settings)
  local photos, failed, faces, covered, zero = 0, 0, 0, 0, 0
  local lines = {}
  for _, item in ipairs(results) do
    photos = photos + 1
    local res = item.result
    if res.ok then
      faces = faces + (res.faces or 0)
      covered = covered + (res.redacted or 0)
      if (res.faces or 0) == 0 then zero = zero + 1 end
    else
      failed = failed + 1
    end
    lines[#lines + 1] = Core.describe(item.name, res)
  end
  local head = string.format("%d photo%s, %d face%s found, %d covered.", photos, photos == 1 and "" or "s",
    faces, faces == 1 and "" or "s", covered)
  local notes = {}
  if failed > 0 then
    notes[#notes + 1] = string.format("%d photo%s failed%s.", failed, failed == 1 and "" or "s",
      s.faceblur_failClosed and " and were not exported" or "")
  end
  if zero > 0 then
    notes[#notes + 1] = string.format("%d photo%s had no faces found. Check them by eye: small, turned or covered faces can be missed.",
      zero, zero == 1 and "" or "s")
  end
  if s.faceblur_people ~= "all" then
    local anyRegions = false
    for _, item in ipairs(results) do
      if item.result.ok and (item.result.named_regions or 0) > 0 then anyRegions = true end
    end
    if not anyRegions then
      notes[#notes + 1] = "No person names were found in the exported files. In the Metadata section, include Person Info (uncheck Remove Person Info), or set People to All faces."
    end
  end
  return head, notes, lines
end

-- Human labels used in the dialog.
Core.STYLE_LABELS = {
  { title = "Pixelate (large blocks)", value = "pixelate" },
  { title = "Blur", value = "blur" },
  { title = "Solid black box", value = "box" },
  { title = "Mark only (red outline, for checking)", value = "outline" },
}
Core.PEOPLE_LABELS = {
  { title = "All faces", value = "all" },
  { title = "Only faces without a person name", value = "untagged" },
  { title = "Only faces with a person name", value = "tagged" },
}
Core.METADATA_LABELS = {
  { title = "Keep metadata (embedded thumbnails removed)", value = "keep" },
  { title = "Strip all metadata (keep colour profile)", value = "strip" },
}
Core.SENSITIVITY_LABELS = {
  { title = "High (finds more faces, more false marks)", value = "high" },
  { title = "Normal", value = "normal" },
  { title = "Low (fewer false marks)", value = "low" },
}

Core.API_URL = "https://sightradar.com/?utm_source=tool&utm_medium=lightroom-face-blur-plugin"
Core.TOOL_URL = "https://sightradar.com/tools/lightroom-face-blur-plugin?utm_source=tool&utm_medium=lightroom-face-blur-plugin"

return Core
