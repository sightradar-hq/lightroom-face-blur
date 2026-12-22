-- Stand-in for the Lightroom Classic SDK, so the plug-in's Lua files can run
-- under a plain Lua 5.1 interpreter. It follows the documented behaviour that
-- matters here (SDK guide, "Adding an export post-process action"):
--   * filterSettings may return another path to render to;
--   * the render is written when waitForRender() is called;
--   * when the filter did not call renditionIsDone(), the iterator does: the
--     photo succeeded if a file exists at the requested path;
--   * LrFileUtils.move/copy fail when the target exists or its folder does not;
--   * a cancelled export stops the loop with an error; cleanup handlers run.
-- MIT licence, SightRadar team.
local M = { dialogs = {}, executed = {}, urls = {}, revealed = {}, broken = {}, answer = "cancel" }

local function sh(s) return "'" .. s:gsub("'", "'\\''") .. "'" end
local function shellExitCode(a, _, c)
  if type(a) == "number" then return a > 255 and math.floor(a / 256) or a end
  return c or (a and 0 or 1)
end
function M.exitCode(cmd) return shellExitCode(os.execute(cmd)) end
local function isDir(p) return shellExitCode(os.execute("test -d " .. sh(p))) == 0 end
local function isFile(p) return shellExitCode(os.execute("test -f " .. sh(p))) == 0 end
M.isFile, M.isDir, M.sh = isFile, isDir, sh

local function transfer(command)
  return function(from, to)
    if M.broken.write and to:find(M.broken.write, 1, true) then return false, "disk full" end
    if not isFile(from) or isFile(to) or isDir(to) then return false, "exists" end
    return shellExitCode(os.execute(command .. " " .. sh(from) .. " " .. sh(to) .. " 2>/dev/null")) == 0
  end
end

local modules = {}
modules.LrTasks = {
  execute = function(cmd)
    M.executed[#M.executed + 1] = cmd
    if M.onExecute then
      local code = M.onExecute(cmd)
      if code then return code end
    end
    return shellExitCode(os.execute(cmd))
  end,
  startAsyncTask = function(fn) fn() end,
  pcall = pcall,
}
modules.LrPathUtils = {
  child = function(dir, name) return dir .. "/" .. name end,
  leafName = function(p) return p:match("([^/\\]+)$") end,
  extension = function(p) return p:match("%.([^./\\]+)$") or "" end,
  getStandardFilePath = function() return M.tempDir or "/tmp" end,
}
modules.LrFileUtils = {
  exists = function(p) return isFile(p) and "file" or (isDir(p) and "directory") or false end,
  readFile = function(p)
    if M.broken.read then error("cannot read " .. p) end
    local f = io.open(p, "rb"); local s = f:read("*a"); f:close(); return s
  end,
  delete = function(p) return shellExitCode(os.execute("rm -rf " .. sh(p))) == 0 end,
  move = transfer("mv"),
  copy = transfer("cp"),
  createAllDirectories = function(p) if M.broken.mkdir then return false end return shellExitCode(os.execute("mkdir -p " .. sh(p))) == 0 end,
  chooseUniqueFileName = function(p)
    local i, q = 1, p
    while isFile(q) or isDir(q) do i = i + 1; q = p .. "-" .. i end
    return q
  end,
  directoryEntries = function(p)
    local h = io.popen("ls -1A " .. sh(p)); local all = {}
    for l in h:lines() do all[#all + 1] = p .. "/" .. l end
    h:close()
    local i = 0
    return function() i = i + 1; return all[i] end
  end,
}
modules.LrDialogs = {
  message = function(title, body, kind) M.dialogs[#M.dialogs + 1] = { title = title, body = body, kind = kind } end,
  confirm = function(title, body) M.dialogs[#M.dialogs + 1] = { title = title, body = body }; return M.answer end,
}
modules.LrHttp = { openUrlInBrowser = function(u) M.urls[#M.urls + 1] = u end }
modules.LrShell = { revealInShell = function(p) M.revealed[#M.revealed + 1] = p end }
modules.LrView = {
  bind = function(k) return { bind = k } end,
  share = function(k) return { share = k } end,
}
modules.LrFunctionContext = { callWithContext = function(_, fn, ...) return M.withContext(fn, ...) end }
modules.LrProgressScope = function() return { setPortionComplete = function() end, done = function() end } end
modules.LrApplication = { activeCatalog = function() return { getTargetPhotos = function() return M.targetPhotos or {} end } end }
modules.LrExportSession = function(args)
  local files, i = args.photosToExport, 0
  M.lastExport = args.exportSettings
  return {
    countRenditions = function() return #files end,
    renditions = function()
      return function()
        i = i + 1
        local photo = files[i]
        if not photo then return nil end
        return i, { photo = photo, waitForRender = function()
          local to = args.exportSettings.LR_export_destinationPathPrefix .. "/" .. photo.name
          os.execute("cp " .. sh(photo.source) .. " " .. sh(to))
          return true, to
        end }
      end
    end,
  }
end

-- Runs fn with a function context; cleanup handlers run whatever happens.
function M.withContext(fn, ...)
  local cleanup, failure = {}, {}
  local context = {
    addCleanupHandler = function(_, f) cleanup[#cleanup + 1] = f end,
    addFailureHandler = function(_, f) failure[#failure + 1] = f end,
  }
  local ok, err = pcall(fn, context, ...)
  if not ok then for _, f in ipairs(failure) do f() end end
  for _, f in ipairs(cleanup) do f() end
  if not ok then error(err, 0) end
end

function M.install(pluginPath, isWindows)
  _G.import = function(name)
    local m = modules[name]
    if not m then error("mock missing for " .. name) end
    return m
  end
  _G._PLUGIN = { path = pluginPath }
  _G.WIN_ENV = isWindows and true or false
  _G.MAC_ENV = not isWindows
end

-- A view factory whose every control just records its arguments.
function M.viewFactory()
  local f = {}
  setmetatable(f, { __index = function(_, kind)
    return function(_, args) args = args or {}; args._kind = kind; return args end
  end })
  f.control_spacing = function() return 8 end
  return f
end

-- An observable property table, as the Export dialog passes it.
function M.propertyTable(values)
  local observers = {}
  local t = { _v = values }
  return setmetatable(t, {
    __index = function(_, k)
      if k == "addObserver" then return function(_, key, fn) observers[key] = fn end end
      return values[k]
    end,
    __newindex = function(self, k, v) values[k] = v; if observers[k] then observers[k](self, k, v) end end,
  })
end

-- A photo in the catalog: { path = original file, people = { "Ana" } }
function M.photo(p)
  return {
    getRawMetadata = function(_, key)
      if key == "path" then return p.path end
      if key == "keywords" then
        local out = {}
        for _, n in ipairs(p.people or {}) do out[#out + 1] = { getName = function() return n end, getAttributes = function() return { keywordType = "person" } end } end
        out[#out + 1] = { getName = function() return "event" end, getAttributes = function() return {} end }
        return out
      end
    end,
    getFormattedMetadata = function() return "photo" end,
  }
end

-- One export. items: { path = destination, source = file Lightroom "renders",
-- renderOk, message, photo }. cancelAt = n: the export is cancelled at photo n.
-- Returns what the next step (the export service) sees for every destination.
function M.export(provider, props, items, cancelAt)
  local done = {}
  local context = { propertyTable = props }
  function context:renditions(options)
    options = options or {}
    local i, current = 0, nil
    local function finish()
      if current and not done[current.path] then
        local there = isFile(current.path)
        done[current.path] = { ok = there, msg = there and nil or "an unknown error occurred" }
      end
    end
    return function()
      finish()
      i = i + 1
      if cancelAt == i then error("canceled", 0) end
      current = items[i]
      if not current then return nil end
      local it = current
      local toSatisfy = { destinationPath = it.path, photo = it.photo,
        renditionIsDone = function(_, ok, msg) if not done[it.path] then done[it.path] = { ok = ok, msg = msg } end end }
      local to = options.filterSettings and options.filterSettings(toSatisfy, { LR_format = props.LR_format }) or it.path
      return { destinationPath = to, photo = it.photo or M.photo({}), waitForRender = function()
        if it.renderOk == false then return false, it.message or "render failed" end
        os.execute("cp " .. sh(it.source) .. " " .. sh(to))
        if M.onRender then M.onRender(it, to) end
        return true, to
      end }, toSatisfy
    end
  end
  local ok, err = pcall(M.withContext, provider.postProcessRenderedPhotos, context)
  return done, ok, err
end

return M
