-- ToC dungeon autopilot: the Mudlet side (owner, Dec 6, 2026).
-- Wires the brain (autopilot.lua, above this in the built package) to
-- Mudlet: GMCP events, every text line, a quarter-second clock and the
-- AP alias. Nothing moves until AP START. Reloading the package removes
-- the previous copy's handlers first, so they never double up.

ToCAutopilot = ToCAutopilot or {}
local M = ToCAutopilot

if M.ids then
  for _, id in ipairs(M.ids.events or {}) do killAnonymousEventHandler(id) end
  if M.ids.trigger then killTrigger(M.ids.trigger) end
  if M.ids.timer then killTimer(M.ids.timer) end
  if M.ids.alias then killAlias(M.ids.alias) end
end
M.ids = { events = {} }

local function relogin_path()
  if type(getMudletHomeDir) ~= "function" then return nil end
  return getMudletHomeDir() .. "/toc_autopilot_relogin.txt"
end

local function load_relogin_pw()
  local p = relogin_path()
  if not p then return nil end
  local f = io.open(p, "r")
  if not f then return nil end
  local pw = f:read("*l")
  f:close()
  if type(pw) == "string" and pw ~= "" then return pw end
  return nil
end

local function save_relogin_pw(pw)
  local p = relogin_path()
  if not p then return end
  if not pw or pw == "" then
    pcall(os.remove, p)
    return
  end
  local f = io.open(p, "w")
  if f then
    f:write(pw .. "\n")
    f:close()
  end
end

local function remort_plan_path()
  if type(getMudletHomeDir) ~= "function" then return nil end
  return getMudletHomeDir() .. "/toc_autopilot_remort_plan.txt"
end

local function load_remort_plan()
  local p = remort_plan_path()
  if not p then return nil end
  local f = io.open(p, "r")
  if not f then return nil end
  local line = f:read("*l")
  f:close()
  if type(line) == "string" and line ~= "" then return line end
  return nil
end

local function save_remort_plan(text)
  local p = remort_plan_path()
  if not p then return end
  if not text or text == "" then
    pcall(os.remove, p)
    return
  end
  local f = io.open(p, "w")
  if f then
    f:write(text .. "\n")
    f:close()
  end
end

local function pkg_path_file()
  if type(getMudletHomeDir) ~= "function" then return nil end
  return getMudletHomeDir() .. "/toc_autopilot_pkg.txt"
end

local function load_pkg_path()
  local p = pkg_path_file()
  if p then
    local f = io.open(p, "r")
    if f then
      local line = f:read("*l")
      f:close()
      if type(line) == "string" and line ~= "" then return line end
    end
  end
  local home = (type(os) == "table" and type(os.getenv) == "function" and os.getenv("HOME"))
      or (type(getMudletHomeDir) == "function" and getMudletHomeDir():match("^(/[^/]+/[^/]+)"))
  if home then
    for _, rel in ipairs({
      "/toc2026-live/tools/mudlet-autopilot/ToCAutopilot.xml",
      "/toc2026/tools/mudlet-autopilot/ToCAutopilot.xml",
    }) do
      local cand = home .. rel
      local f = io.open(cand, "r")
      if f then
        f:close()
        return cand
      end
    end
  end
  return nil
end

local function save_pkg_path(path)
  local p = pkg_path_file()
  if not p or not path or path == "" then return end
  local f = io.open(p, "w")
  if f then
    f:write(path .. "\n")
    f:close()
  end
end

local function subscribe_dungeon()
  if type(sendGMCP) == "function" then
    pcall(sendGMCP, 'Core.Supports.Add ["Dungeon 1"]')
  end
end

M.brain = AP.new({
  send = function(cmd) send(cmd, true) end,
  send_secret = function(cmd) send(cmd, false) end,
  log = function(msg) cecho("\n<orange>[autopilot]<reset> " .. msg .. "\n") end,
  now = function() return getEpoch() end,
  reconnect = function() if type(reconnect) == "function" then reconnect() end end,
  on_login = function() subscribe_dungeon() end,
  load_relogin = load_relogin_pw,
  save_relogin = save_relogin_pw,
  load_remort_plan = load_remort_plan,
  save_remort_plan = save_remort_plan,
})

local PACKAGES = { "Char.Status", "Char.Affects", "Char.Vitals", "Char.Target", "Char.Items",
                   "Room.Chars", "Room.Info", "Dungeon.Map", "Dungeon.Room", "Dungeon.End" }

local function lookup(name)
  local node = gmcp
  for part in name:gmatch("[^.]+") do
    if type(node) ~= "table" then return nil end
    node = node[part]
  end
  return node
end

for _, name in ipairs(PACKAGES) do
  M.ids.events[#M.ids.events + 1] = registerAnonymousEventHandler("gmcp." .. name, function()
    local ok, err = pcall(M.brain.gmcp, M.brain, name, lookup(name))
    if not ok then cecho("\n<red>[autopilot] " .. tostring(err) .. "<reset>\n") end
  end)
end
M.ids.events[#M.ids.events + 1] = registerAnonymousEventHandler("sysProtocolEnabled", function(_, proto)
  if proto == "GMCP" then subscribe_dungeon() end
end)
M.ids.events[#M.ids.events + 1] = registerAnonymousEventHandler("sysDisconnectionEvent", function()
  local ok, err = pcall(M.brain.on_disconnect, M.brain)
  if not ok then cecho("\n<red>[autopilot] " .. tostring(err) .. "<reset>\n") end
end)
M.ids.events[#M.ids.events + 1] = registerAnonymousEventHandler("sysConnectionEvent", function()
  local ok, err = pcall(M.brain.on_connect, M.brain)
  if not ok then cecho("\n<red>[autopilot] " .. tostring(err) .. "<reset>\n") end
end)
subscribe_dungeon()
local initial_status = lookup("Char.Status")
if type(initial_status) == "table" then
  pcall(M.brain.gmcp, M.brain, "Char.Status", initial_status)
end

M.ids.trigger = tempRegexTrigger("^(.*)$", function()
  local ok, err = pcall(M.brain.line, M.brain, line)
  if not ok then cecho("\n<red>[autopilot] " .. tostring(err) .. "<reset>\n") end
end)

M.ids.timer = tempTimer(0.25, function()
  local ok, err = pcall(M.brain.tick, M.brain)
  if not ok then
    M.brain:stop("error: " .. tostring(err))
  end
end, true)

-- What Mudlet already holds: Room.Info and the rest are sent on a
-- change, so a brain started in a room would otherwise never hear it.
local function prime()
  for _, name in ipairs(PACKAGES) do
    local data = lookup(name)
    if type(data) == "table" and not name:find("^Dungeon%.End") then
      pcall(M.brain.gmcp, M.brain, name, data)
    end
  end
end

M.ids.alias = tempAlias("^ap(?:\\s+(.*))?$", function()
  local arg = matches[2] or ""
  local low = arg:lower()
  local reload_arg = arg:match("^%s*[Rr][Ee][Ll][Oo][Aa][Dd]%s*(.-)%s*$")
      or arg:match("^%s*[Uu][Pp][Dd][Aa][Tt][Ee]%s*(.-)%s*$")
  if reload_arg ~= nil then
    local pkg = reload_arg ~= "" and reload_arg or load_pkg_path()
    if not pkg or pkg == "" then
      cecho("\n<orange>[autopilot]<reset> set the package path once with: AP RELOAD /path/to/ToCAutopilot.xml\n")
      return
    end
    save_pkg_path(pkg)
    M._resume_after_reload = (M.brain and M.brain.running) and (M.brain.relogin_resume_mode or "") or nil
    cecho("\n<orange>[autopilot]<reset> reloading " .. pkg .. "...\n")
    uninstallPackage("ToCAutopilot")
    tempTimer(0.3, function() installPackage(pkg) end)
    return
  end
  if low:match("^%s*gear") or low:match("^%s*start") or low:match("^%s*on") or low:match("^%s*hyrule") then
    subscribe_dungeon()
  end
  if low:match("^%s*gear") then prime() end
  M.brain:command(arg)
  if low:match("^%s*start") or low:match("^%s*on") or low:match("^%s*hyrule") then prime() end
end)

cecho("\n<orange>[autopilot]<reset> loaded v" .. tostring(AP.VERSION or "?") .. ". AP START runs this character through the dungeons; AP for the rest.\n")

if M._resume_after_reload ~= nil then
  local mode = M._resume_after_reload
  M._resume_after_reload = nil
  prime()
  M.brain:start(mode)
end
