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

M.brain = AP.new({
  send = function(cmd) send(cmd, true) end,
  log = function(msg) cecho("\n<orange>[autopilot]<reset> " .. msg .. "\n") end,
  now = function() return getEpoch() end,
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

local function subscribe_dungeon()
  if type(sendGMCP) == "function" then
    pcall(sendGMCP, 'Core.Supports.Add ["Dungeon 1"]')
  end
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
subscribe_dungeon()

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
  if low:match("^%s*gear") or low:match("^%s*start") or low:match("^%s*on") then
    subscribe_dungeon()
  end
  if low:match("^%s*gear") then prime() end
  M.brain:command(arg)
  if low:match("^%s*start") or low:match("^%s*on") then prime() end
end)

cecho("\n<orange>[autopilot]<reset> loaded v" .. tostring(AP.VERSION or "?") .. ". AP START runs this character through the dungeons; AP for the rest.\n")
