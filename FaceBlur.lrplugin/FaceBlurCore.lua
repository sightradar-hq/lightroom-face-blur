--[[----------------------------------------------------------------------------
FaceBlurCore.lua
Pure logic for the Face Blur on Export plug-in: settings, command lines and
parsing of the detector's output. It uses no Lightroom API, so it can be
unit-tested with a plain Lua 5.1 interpreter.

MIT licence, SightRadar team.
------------------------------------------------------------------------------]]

local Core = {}

Core.VERSION = "1.1.0"

Core.STYLES = { "blur", "strong", "pixelate", "box", "outline" }
Core.PEOPLE = { "all", "untagged", "tagged" }
Core.METADATA = { "keep", "strip" }
Core.SENSITIVITY = { low = 0.8, normal = 0.6, high = 0.5 }  -- how sure the detector must be

-- Preset field keys are prefixed so they never clash with other plug-ins.
Core.DEFAULTS = {
  faceblur_enabled = true,
  faceblur_style = "blur",
  faceblur_padding = 0,         -- extra margin, percent of the face size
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
  if not Core.SENSITIVITY[s.faceblur_sensitivity] then s.faceblur_sensitivity = Core.DEFAULTS.faceblur_sensitivity end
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

-- File types the detector can read and write back.
local FORMATS = { jpg = true, jpeg = true, png = true }
local VIDEO = { mp4 = true, mov = true, m4v = true, avi = true, mpg = true, mts = true, m2ts = true, ["3gp"] = true }

-- Why a file cannot be handled, or nil when it can.
function Core.unsupported(ext)
  ext = string.lower(ext or "")
  if FORMATS[ext] then return nil end
  if VIDEO[ext] then return "Face Blur cannot cover faces in videos" end
  return "Face Blur works on JPEG and PNG exports; set Image Format to JPEG (this file is ." .. ext .. ")"
end

-- The reason the Export button must stay off for these settings, or nil.
function Core.exportBlocked(enabled, format)
  if enabled == false or format == nil or format == "JPEG" or format == "PNG" then return nil end
  return "Face Blur works on JPEG and PNG exports. Set Image Format to JPEG, or remove the Face Blur action."
end

-- Settings of the export that matter when the photo is saved again.
function Core.saveOptions(props)
  local o = { quality = Core.jpegQuality(props.LR_jpeg_quality) }
  if props.LR_jpeg_useLimitSize then
    -- "Limit File Size To" is in kilobytes. Lightroom picks the quality itself then.
    local kb = tonumber(props.LR_jpeg_limitSize)
    o.quality = 92
    if kb and kb > 0 then o.maxBytes = math.floor(kb * 1000) end
  end
  return o
end

-- Checks that a "worked" answer really covered what it says.
function Core.verify(settings, res, outExists)
  if not res.ok then return res end
  local s = Core.normalize(settings)
  local problem
  if not outExists then
    problem = "the face detector wrote no file"
  elseif type(res.faces) ~= "number" or type(res.redacted) ~= "number" or not res.action then
    problem = "the face detector gave an incomplete answer"
  elseif s.faceblur_people == "all" and res.redacted ~= res.faces then
    problem = "not every face was covered"
  elseif res.redacted > 0 and res.action ~= "redacted" then
    problem = "the faces were not covered"
  end
  if problem then
    res.ok = false
    res.error = problem
  end
  return res
end

-- Argument list for `faceblur redact` (or `detect` when outPath is nil).
-- options: { quality = 1-100, maxBytes = n, style = override }
function Core.buildArgs(settings, inPath, outPath, options)
  options = options or {}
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
  add("--style", options.style or s.faceblur_style)
  add("--pad", string.format("%.2f", s.faceblur_padding / 100))
  add("--min-face", s.faceblur_minFace)
  add("--score", string.format("%.2f", Core.SENSITIVITY[s.faceblur_sensitivity]))
  add("--people", s.faceblur_people)
  add("--metadata", s.faceblur_metadata)
  add("--quality", Core.jpegQuality(options.quality))
  if options.maxBytes then add("--max-bytes", options.maxBytes) end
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
  local s = string.format("%s: %d face%s, %d %s", fileName, res.faces or 0,
    (res.faces == 1) and "" or "s", res.redacted or 0, res.style == "outline" and "marked" or "covered")
  if (res.matched or 0) > 0 then s = s .. string.format(", %d named", res.matched) end
  return s
end

local function plural(n, one, many)
  return string.format("%d %s", n, n == 1 and one or (many or one .. "s"))
end

-- Summary over many photos: head line, notes, one line per photo (problems
-- first), and whether something needs the user's attention.
function Core.summarize(results, settings)
  local s = Core.normalize(settings)
  local photos, failed, faces, covered, zero, nameless, lossy = 0, 0, 0, 0, 0, 0, 0
  local outline = false
  local bad, none, fine = {}, {}, {}
  for _, item in ipairs(results) do
    photos = photos + 1
    local res = item.result
    local line = Core.describe(item.name, res)
    if res.ok then
      faces = faces + (res.faces or 0)
      covered = covered + (res.redacted or 0)
      if res.style == "outline" then outline = true end
      if res.over_limit == 1 then lossy = lossy + 1 end
      if (res.named_regions or 0) == 0 then nameless = nameless + 1 end
      if (res.faces or 0) == 0 then
        zero = zero + 1
        none[#none + 1] = line
      else
        fine[#fine + 1] = line
      end
    else
      failed = failed + 1
      bad[#bad + 1] = line
    end
  end
  local lines = {}
  for _, group in ipairs({ bad, none, fine }) do
    for _, line in ipairs(group) do lines[#lines + 1] = line end
  end
  local head = string.format("%s, %s found, %d %s.", plural(photos, "photo"), plural(faces, "face"),
    covered, outline and "marked" or "covered")
  local notes = {}
  if failed > 0 then
    if s.faceblur_failClosed then
      notes[#notes + 1] = string.format("%s failed and %s NOT exported.", plural(failed, "photo"), failed == 1 and "was" or "were")
    else
      notes[#notes + 1] = string.format("WARNING: %s could not be checked and %s exported with faces NOT covered. Look at %s before you share anything.",
        plural(failed, "photo"), failed == 1 and "was" or "were", failed == 1 and "it" or "them")
    end
  end
  if outline and covered > 0 then
    notes[#notes + 1] = "The style is \"Mark only\": faces are outlined in red and are still visible."
  end
  if zero > 0 then
    notes[#notes + 1] = string.format("%s had no faces found. Check %s by eye: small, turned or covered faces can be missed.",
      plural(zero, "photo"), zero == 1 and "it" or "them")
  end
  if lossy > 0 then
    notes[#notes + 1] = string.format("%s could not be made smaller than your file size limit.", plural(lossy, "photo"))
  end
  if s.faceblur_people ~= "all" and photos > failed and nameless == photos - failed then
    notes[#notes + 1] = "No person names were found in the exported files. In the Metadata section, choose All Metadata and untick Remove Person Info, or set People to All faces."
  end
  return head, notes, lines, failed > 0
end

-- Human labels used in the dialog.
Core.STYLE_LABELS = {
  { title = "Soft blur", value = "blur" },
  { title = "Strong blur", value = "strong" },
  { title = "Pixelate", value = "pixelate" },
  { title = "Black box", value = "box" },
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
  { title = "High", value = "high" },
  { title = "Normal", value = "normal" },
  { title = "Low: only clear faces", value = "low" },
}

Core.API_URL = "https://sightradar.com/?utm_source=tool&utm_medium=lightroom-face-blur-plugin"
Core.TOOL_URL = "https://sightradar.com/tools/lightroom-face-blur-plugin?utm_source=tool&utm_medium=lightroom-face-blur-plugin"

return Core
