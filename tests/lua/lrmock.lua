-- Minimal mocks of the Lightroom Classic SDK modules the plug-in uses, so the
-- plug-in's Lua files can run under a plain Lua 5.1 interpreter.
-- MIT licence, SightRadar team.
local M = { dialogs = {}, executed = {}, urls = {} }

local function shellExitCode(status)
  -- Lua 5.1 returns the raw wait status; newer Lua returns true/false, "exit", code.
  if type(status) == "number" then
    if status > 255 then return math.floor(status / 256) end
    return status
  end
  return status and 0 or 1
end

local modules = {}
modules.LrTasks = {
  execute = function(cmd)
    M.executed[#M.executed + 1] = cmd
    local a, _, c = os.execute(cmd)
    if type(a) == "boolean" or a == nil then return c or (a and 0 or 1) end
    return shellExitCode(a)
  end,
  startAsyncTask = function(fn) fn() end,
}
modules.LrPathUtils = {
  child = function(dir, name) return dir .. "/" .. name end,
  leafName = function(p) return p:match("([^/\\]+)$") end,
  extension = function(p) return p:match("%.([^./\\]+)$") or "" end,
  getStandardFilePath = function(which) return M.tempDir or "/tmp" end,
}
modules.LrFileUtils = {
  exists = function(p) local f = io.open(p, "rb"); if f then f:close(); return "file" end return false end,
  readFile = function(p) local f = io.open(p, "rb"); local s = f:read("*a"); f:close(); return s end,
  delete = function(p) os.remove(p); return true end,
  createAllDirectories = function(p) os.execute("mkdir -p '" .. p .. "'") end,
}
modules.LrDialogs = {
  message = function(title, body, kind) M.dialogs[#M.dialogs + 1] = { title = title, body = body, kind = kind } end,
  confirm = function(title, body) M.dialogs[#M.dialogs + 1] = { title = title, body = body }; return "cancel" end,
}
modules.LrHttp = { openUrlInBrowser = function(u) M.urls[#M.urls + 1] = u end }
modules.LrView = {
  bind = function(k) return { bind = k } end,
  share = function(k) return { share = k } end,
}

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

-- Builds a filterContext over a list of rendered files.
-- Each item: { path = ..., renderOk = true|false, message = ... }
function M.filterContext(props, items)
  local ctx = { propertyTable = props, done = {} }
  function ctx:renditions()
    local i = 0
    return function()
      i = i + 1
      local it = items[i]
      if not it then return nil end
      local source = { waitForRender = function()
        if it.renderOk == false then return false, it.message or "render failed" end
        return true, it.path
      end }
      local toSatisfy = { renditionIsDone = function(_, ok, msg) ctx.done[it.path] = { ok = ok, msg = msg } end }
      return source, toSatisfy
    end
  end
  return ctx
end

return M
