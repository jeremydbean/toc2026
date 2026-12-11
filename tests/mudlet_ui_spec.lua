-- Drive the package's behaviour against a stubbed Mudlet API.
--
-- The package is written for globals Mudlet provides (send, cecho,
-- tempTimer, the mapper functions), so the harness supplies a
-- permissive stand-in for anything it does not care about and real
-- recording versions of the three that matter: what was sent, what
-- was echoed, and what timer was armed.
--
-- Run as: lua tests/mudlet_ui_spec.lua <path to extracted package lua>
-- tests/test_mudlet_assets.py extracts the script and calls this.

local target = arg and arg[1]
if not target then
  io.stderr:write("usage: mudlet_walk_spec.lua <package.lua>\n")
  os.exit(2)
end

-- A value that can be called, indexed, and compared without blowing
-- up, so tocMudlet.install() can run its UI construction against
-- nothing at all and still reach the bottom of the file.
local function permissive()
  local t = {}
  return setmetatable(t, {
    __index = function() return permissive() end,
    __call = function() return permissive() end,
  })
end

local sent, echoed, timers = {}, {}, {}

setmetatable(_G, {
  __index = function(t, k)
    local v = permissive()
    rawset(t, k, v)
    return v
  end,
})

send = function(command) sent[#sent + 1] = command end
cecho = function(text) echoed[#echoed + 1] = text end
tempTimer = function(_, fn) timers[#timers + 1] = fn; return #timers end
killTimer = function(id) timers[id] = false; return true end
roomExists = function() return true end
gotoRoom = function() end
gmcp = { Char = {}, Room = {} }

-- Real, not permissive: ipairs over a stub that answers every
-- index with another stub never terminates.
yajl = { to_value = function(value) return value end }

-- The package opens with `tocMudlet = tocMudlet or {}`, which reads
-- the global before assigning it. Left to the metatable above, that
-- read returns a stub, the stub is truthy, and the package adopts it
-- as its own table -- after which every tocMudlet.x is another stub.
-- Hand it a plain table to find.
tocMudlet = { handlers = {}, ui = {} }

-- install() at the bottom of the package builds a UI; it may well
-- fail against stubs, and it does not matter. Everything under test
-- is defined above that call.
pcall(assert(loadfile(target)))

local failures = 0
local function check(name, ok, detail)
  if ok then
    print("  ok   " .. name)
  else
    failures = failures + 1
    print("  FAIL " .. name .. (detail and ("  -- " .. tostring(detail)) or ""))
  end
end

local function reset()
  sent, echoed, timers = {}, {}, {}
  if tocMudlet.walk.active then tocMudlet.walkCommand("stop") end
  sent, echoed, timers = {}, {}, {}
end

local function startWalk(dirs, rooms)
  reset()
  speedWalkDir, speedWalkPath = dirs, rooms
  doSpeedWalk()
end

-- ------------------------------------------------ one step per arrival
startWalk({ "n", "e", "e", "u" }, { 100, 101, 102, 103 })
check("the first step goes out at once", sent[1] == "north", sent[1])
check("and only the first", #sent == 1, #sent)

tocMudlet.onWalkArrival(100)
check("arriving sends the next step", sent[2] == "east", sent[2])
tocMudlet.onWalkArrival(101)
tocMudlet.onWalkArrival(102)
check("short names become long ones", sent[4] == "up", sent[4])

tocMudlet.onWalkArrival(103)
check("the last arrival sends nothing more", #sent == 4, #sent)
check("and the walk is over", tocMudlet.walk.active == false)

-- ------------------------------------------------ pushed off the route
startWalk({ "n", "e" }, { 200, 201 })
tocMudlet.onWalkArrival(999)
check("a room off the route stops the walk",
  tocMudlet.walk.active == false)
check("and sends nothing further", #sent == 1, #sent)

-- ------------------------------------------------ a special exit
startWalk({ "enter portal" }, { 300 })
check("a special exit is sent as it stands",
  sent[1] == "enter portal", sent[1])

-- ------------------------------------------------ a shut door
startWalk({ "n", "e" }, { 400, 401 })
local armed = timers[#timers]
check("a step arms a watchdog", type(armed) == "function")
armed()
check("the watchdog tries the door", sent[2] == "open north", sent[2])
check("and repeats the step", sent[3] == "north", sent[3])
check("the walk is still going", tocMudlet.walk.active == true)

local again = timers[#timers]
again()
check("a second failure gives up", tocMudlet.walk.active == false)
check("without sending anything more", #sent == 3, #sent)

-- ------------------------------------------------ nowhere to go
reset()
speedWalkDir, speedWalkPath = {}, {}
doSpeedWalk()
check("an empty route walks nowhere", #sent == 0, #sent)
check("and says so", (echoed[1] or ""):match("No route") ~= nil, echoed[1])

-- ------------------------------------------------ stopping by hand
startWalk({ "n", "n", "n" }, { 500, 501, 502 })
tocMudlet.walkCommand("stop")
check("walk stop ends it", tocMudlet.walk.active == false)
tocMudlet.onWalkArrival(500)
check("and a late arrival does not restart it", #sent == 1, #sent)

-- ------------------------------------------------ a door on the way
-- Room.Info said the door north is shut, so it should be opened
-- before walking into it rather than after a four second timeout.
tocMudlet.lastExits = { doors = { n = "closed" } }
startWalk({ "n", "e" }, { 600, 601 })
check("a door known to be shut is opened first",
  sent[1] == "open north", sent[1])
check("and then walked through", sent[2] == "north", sent[2])

tocMudlet.lastExits = { doors = { n = "open" } }
startWalk({ "n" }, { 700 })
check("an open door is not opened again", sent[1] == "north", sent[1])
tocMudlet.lastExits = nil

-- ------------------------------------------------ the chat window
local chat = {}
tocMudlet.ui.chat = { decho = function(_, line) chat[#chat + 1] = line end }

gmcp.Comm = { Channel = { channel = "gossip", speaker = "Alaric",
                          text = "hello", time = 0 } }
tocMudlet.onChannel()
check("a channel line reaches the chat window", #chat == 1, #chat)
check("naming who said it", (chat[1] or ""):find("Alaric") ~= nil, chat[1])
check("in a colour tag decho can read, decimal and not hex",
  (chat[1] or ""):match("<%d+,%d+,%d+>") ~= nil, chat[1])

-- The pane filters now, and the Chat tab leaves tells out, so the
-- tell has to be asked for by tab rather than assumed.
gmcp.Comm.Channel = { channel = "tell", speaker = "",
                      text = "You tell Bob 'hi'", time = 0 }
tocMudlet.onChannel()
check("a tell is not in the Chat tab",
  (chat[2] or ""):find("You tell Bob") == nil, chat[2])
check("but it is kept", #tocMudlet.chatLog >= 2, #tocMudlet.chatLog)

-- ------------------------------------------------ the player's own colours
tocMudlet.chatLog = {}
gmcp.Comm.Channel = { channel = "gossip", speaker = "Alaric", text = "hi",
                      time = 0, color = "bright_magenta" }
tocMudlet.onChannel()
local coloured = tocMudlet.chatLog[#tocMudlet.chatLog].line
check("a chosen colour is drawn as Mudlet draws it",
  coloured:find("<255,0,255>Alaric: hi") ~= nil, coloured)

gmcp.Comm.Channel = { channel = "gossip", speaker = "Alaric", text = "hi",
                      time = 0, color = "orange" }
tocMudlet.onChannel()
local orange = tocMudlet.chatLog[#tocMudlet.chatLog].line
check("a 256-colour choice is drawn at xterm's value",
  orange:find("<255,135,0>Alaric: hi") ~= nil, orange)

gmcp.Comm.Channel = { channel = "gossip", speaker = "Alaric", text = "hi",
                      time = 0 }
tocMudlet.onChannel()
local plain = tocMudlet.chatLog[#tocMudlet.chatLog].line
check("no colour sent keeps the package's own",
  plain:find("<138,180,255>Alaric: hi") ~= nil, plain)

gmcp.Comm.Channel = { channel = "say", speaker = "Alaric", text = "hi",
                      time = 0, color = "not-a-colour" }
tocMudlet.onChannel()
local unknown = tocMudlet.chatLog[#tocMudlet.chatLog].line
check("an unknown name falls back rather than breaking the line",
  unknown:find("Alaric: hi") ~= nil, unknown)

-- ------------------------------------------------ the affects panel
local shown = {}
tocMudlet.ui.affects = { echo = function(_, text) shown[#shown + 1] = text end }
gmcp.Char = { Affects = { affects = {
  { name = "armor", duration = 40 },
  { name = "bless", duration = 3 },
  { name = "shadowmeld", duration = -1 },
} } }
tocMudlet.onAffects()

local panel = shown[#shown] or ""
check("every affect is listed",
  panel:find("bless") and panel:find("armor") and panel:find("shadowmeld"),
  panel)
check("the one about to lapse is first",
  (panel:find("bless") or 0) < (panel:find("armor") or 0), panel)
check("one that never lapses is last",
  (panel:find("shadowmeld") or 0) > (panel:find("armor") or 0), panel)

gmcp.Char.Affects = { affects = {} }
tocMudlet.onAffects()
check("an empty list says so",
  (shown[#shown] or ""):find("No spells") ~= nil, shown[#shown])

-- ------------------------------------------------ a console stub
local function console()
  local lines = {}
  return {
    lines = lines,
    clear = function() for i = #lines, 1, -1 do lines[i] = nil end end,
    decho = function(_, line) lines[#lines + 1] = line end,
    echo = function(_, line) lines[#lines + 1] = line end,
    show = function(self) self.shown = true end,
    hide = function(self) self.shown = false end,
    setStyleSheet = function() end,
    setClickCallback = function(self, fn) self.click = fn end,
  }
end

local function text(pane)
  return table.concat(pane.lines, "")
end

-- ------------------------------------------------ the quest panel
tocMudlet.ui.quest = console()
gmcp.Char = gmcp.Char or {}

gmcp.Char.Quest = { active = false, wait = 7 }
tocMudlet.onQuest()
check("a waiting quest says how long", text(tocMudlet.ui.quest):find("7 min") ~= nil,
  text(tocMudlet.ui.quest))

tocMudlet.ui.quest = console()
gmcp.Char.Quest = { active = true, kind = "emergency", countdown = 1,
                    target = "a cooshee", kill = true }
tocMudlet.onQuest()
local questText = text(tocMudlet.ui.quest)
check("an emergency says so", questText:find("EMERGENCY") ~= nil, questText)
check("and names the target", questText:find("cooshee") ~= nil, questText)
check("and says Kill for a kill quest", questText:find("Kill") ~= nil, questText)
check("an old server's quest has no last-seen line",
  questText:find("last seen") == nil, questText)

tocMudlet.ui.quest = console()
gmcp.Char.Quest = { active = true, kind = "normal", countdown = 12,
                    target = "a cooshee", kill = true,
                    room = "The Edge of the Forest", area = "Dresden" }
tocMudlet.onQuest()
local whereText = text(tocMudlet.ui.quest)
check("the quest says where it was last seen",
  whereText:find("last seen near The Edge of the Forest, Dresden") ~= nil, whereText)
check("on its own line", whereText:find("<br>") ~= nil, whereText)

-- ------------------------------------------------ the target strip
tocMudlet.ui.target = console()
gmcp.Char.Target = { fighting = false }
tocMudlet.onTarget()
check("not fighting says so",
  text(tocMudlet.ui.target):find("Not fighting") ~= nil,
  text(tocMudlet.ui.target))

tocMudlet.ui.target = console()
gmcp.Char.Target = { fighting = true, name = "a fido", percent = 30 }
tocMudlet.onTarget()
local targetText = text(tocMudlet.ui.target)
check("a target is named", targetText:find("fido") ~= nil, targetText)
check("with its percentage", targetText:find("30%%") ~= nil, targetText)
check("an old server with no meter adds no meter line",
  targetText:find("a round") == nil, targetText)

-- ------------------------------------------------ the fight meter
tocMudlet.ui.target = console()
gmcp.Char.Target = { fighting = true, name = "a fido", percent = 60,
                     rounds = 9, damage = 1926, per_round = 214 }
tocMudlet.onTarget()
local meterNow = text(tocMudlet.ui.target)
check("the running fight's average shows", meterNow:find("214 a round") ~= nil, meterNow)
check("with its rounds", meterNow:find("9 rounds") ~= nil, meterNow)
check("and its total, with commas", meterNow:find("1,926 damage") ~= nil, meterNow)
check("still naming the target", meterNow:find("fido") ~= nil, meterNow)

tocMudlet.ui.target = console()
gmcp.Char.Target = { fighting = false,
                     last = { rounds = 1, damage = 88, per_round = 88 } }
tocMudlet.onTarget()
local meterLast = text(tocMudlet.ui.target)
check("between fights it says so", meterLast:find("Not fighting") ~= nil, meterLast)
check("and gives the last fight", meterLast:find("Last fight") ~= nil, meterLast)
check("with one round singular", meterLast:find("1 round ") ~= nil, meterLast)

tocMudlet.ui.target = console()
gmcp.Char.Target = { fighting = false }
tocMudlet.onTarget()
check("no last fight, no last-fight line",
  text(tocMudlet.ui.target):find("Last fight") == nil, text(tocMudlet.ui.target))

-- ------------------------------------------------ who else is on
tocMudlet.ui.online = console()
gmcp.Char.Online = { count = 0, players = {} }
tocMudlet.onOnline()
check("an empty roster says so",
  text(tocMudlet.ui.online):find("nobody else") ~= nil, text(tocMudlet.ui.online))

tocMudlet.ui.online = console()
gmcp.Char.Online = { count = 2, players = { "Alaric", "Misery" } }
tocMudlet.onOnline()
local roster = text(tocMudlet.ui.online)
check("the roster names them", roster:find("Alaric, Misery") ~= nil, roster)
check("and counts them", roster:find("Online %(2%)") ~= nil, roster)

local many = {}
for i = 1, 14 do many[i] = "Player" .. string.char(64 + i) end
tocMudlet.ui.online = console()
gmcp.Char.Online = { count = #many, players = many }
tocMudlet.onOnline()
local crowded = text(tocMudlet.ui.online)
check("a long roster says how many more", crowded:find("more") ~= nil, crowded)
check("and still counts everybody", crowded:find("Online %(14%)") ~= nil, crowded)

-- ------------------------------------------------ who is here
tocMudlet.ui.here = console()
gmcp.Room = gmcp.Room or {}
gmcp.Room.Chars = { chars = {} }
tocMudlet.onChars()
check("an empty room says so",
  text(tocMudlet.ui.here):find("Nobody else") ~= nil, text(tocMudlet.ui.here))

tocMudlet.ui.here = console()
gmcp.Room.Chars = { chars = {
  { name = "a guard", npc = true, aggressive = true },
  { name = "Alaric", npc = false },
} }
tocMudlet.onChars()
local hereText = text(tocMudlet.ui.here)
check("everyone is listed",
  hereText:find("guard") and hereText:find("Alaric"), hereText)
check("an aggressive is marked", hereText:find("aggressive") ~= nil, hereText)

-- ------------------------------------------------ carried and worn
tocMudlet.ui.items = console()
gmcp.Char.Items = {
  equipment = { { name = "a sub issue sword", slot = 16 } },
  inventory = { { name = "a loaf of bread" } },
}
tocMudlet.onItems()
local itemText = text(tocMudlet.ui.items)
check("the wear slot is named", itemText:find("wielded") ~= nil, itemText)
check("carried items are listed", itemText:find("bread") ~= nil, itemText)

-- ------------------------------------------------ the toast
tocMudlet.ui.toast = console()
gmcp.Char.Achievement = { title = "Rush Delivery", description = "Fast.",
                          points = 15 }
tocMudlet.onAchievement()
check("an achievement is shown", tocMudlet.ui.toast.shown == true)
check("with its title",
  text(tocMudlet.ui.toast):find("Rush Delivery") ~= nil,
  text(tocMudlet.ui.toast))

-- ------------------------------------------------ clickable exits
tocMudlet.exitButtons = {}
for i = 1, 10 do tocMudlet.exitButtons[i] = console() end
tocMudlet.showExits({ n = 100, e = 101 })
check("one button per exit",
  tocMudlet.exitButtons[1].shown == true
    and tocMudlet.exitButtons[2].shown == true
    and tocMudlet.exitButtons[3].shown == false)
check("a button walks that way", type(tocMudlet.exitButtons[1].click) == "function")

sent = {}
tocMudlet.exitButtons[1].click()
check("and sends the long direction", sent[1] == "north", sent[1])

tocMudlet.showExits({})
check("a room with no exits shows no buttons",
  tocMudlet.exitButtons[1].shown == false)

-- ------------------------------------------------ the chat tabs
tocMudlet.chatLog = {}
tocMudlet.ui.chat = console()
tocMudlet.ui.here = console()
tocMudlet.ui.items = console()
tocMudlet.ui.tabs = {}

gmcp.Comm = { Channel = { channel = "gossip", speaker = "A", text = "one",
                          time = 0 } }
tocMudlet.onChannel()
gmcp.Comm.Channel = { channel = "tell", speaker = "", text = "two", time = 0 }
tocMudlet.onChannel()

tocMudlet.showPane("tells")
local tellsOnly = text(tocMudlet.ui.chat)
check("the Tells tab shows only tells",
  tellsOnly:find("two") ~= nil and tellsOnly:find("one") == nil, tellsOnly)

tocMudlet.showPane("chat")
local chatOnly = text(tocMudlet.ui.chat)
check("the Chat tab leaves tells out",
  chatOnly:find("one") ~= nil and chatOnly:find("two") == nil, chatOnly)

tocMudlet.showPane("here")
check("the Here tab swaps the console",
  tocMudlet.ui.here.shown == true and tocMudlet.ui.chat.shown == false)

-- --------------------------------- ways through that are not directions
-- Hyrule is entered with "enter cabinet", which no compass direction
-- describes, so without these the map has the rooms and no way in.
local special = {}
addSpecialExit = function(from, to, command)
  special[#special + 1] = { from = from, to = to, command = command }
end
roomExists = function(id) return id ~= 99999 end

tocMudlet.routesQuiet = true
tocMudlet.onRoutes({
  routes = {},
  links = {
    { from = 15068, command = "enter cabinet", to = 30200 },
    { from = 1, command = "climb rope", to = 2 },
    { from = 3, command = "enter portal", to = 99999 },
  },
})

check("a special exit is installed for each known link",
  #special == 2, #special)
check("with its command", special[1].command == "enter cabinet",
  special[1] and special[1].command)
check("and its direction", special[1].from == 15068 and special[1].to == 30200)
check("a link to a room not on the map is skipped",
  special[2].to == 2, special[2] and special[2].to)

-- ------------------------------------------------ the lag bar
do
  local vals = {}
  tocMudlet.ui.lag = { setValue = function(_, cur, max) vals[#vals + 1] = { cur, max } end }
  gmcp.Char = gmcp.Char or {}
  gmcp.Char.Lag = { ms = 2000 }
  tocMudlet.onLag()
  check("a fresh lag fills the bar",
    vals[#vals] and vals[#vals][1] == 2000, vals[#vals] and vals[#vals][1])
  gmcp.Char.Lag = { ms = 0 }
  tocMudlet.onLag()
  check("zero lag empties the bar",
    vals[#vals] and vals[#vals][1] == 0, vals[#vals] and vals[#vals][1])
end

-- ------------------------------------------------ the group panel
do
  local g = console()
  tocMudlet.ui.group = g
  gmcp.Char.Group = { members = {
    { name = "Tyrant", level = 50, hp = 90, mana = 80, move = 70,
      leader = true, here = true, you = true },
    { name = "Milenko", level = 52, hp = 20, mana = 50, move = 60,
      leader = false, here = false },
  } }
  tocMudlet.onGroup()
  local gt = text(g)
  check("the group lists each member",
    gt:find("Tyrant") and gt:find("Milenko"), gt)
  check("the leader is marked", gt:find("%*Tyrant") ~= nil, gt)
  gmcp.Char.Group = { members = {} }
  tocMudlet.onGroup()
  check("a solo player sees no group",
    text(g):find("Not in a group") ~= nil, text(g))
end

-- ------------------------------------------- the target strip's health
do
  tocMudlet.ui.target = console()
  gmcp.Char.Target = { fighting = true, name = "a cityguard",
                       level = 10, percent = 40 }
  tocMudlet.onTarget()
  local t = text(tocMudlet.ui.target)
  check("the target strip shows the enemy and its health",
    t:find("cityguard") ~= nil and t:find("40%%") ~= nil, t)
  gmcp.Char.Target = { fighting = false }
  tocMudlet.onTarget()
  check("not fighting says so",
    text(tocMudlet.ui.target):find("Not fighting") ~= nil,
    text(tocMudlet.ui.target))
end

-- ------------------------------------------------ the exp bar fills per level
do
  local ev = {}
  tocMudlet.ui.exp = { setValue = function(_, cur, max, lbl)
    ev = { cur = cur, max = max, lbl = lbl } end }
  gmcp.Char = gmcp.Char or {}
  gmcp.Char.Vitals = { hp = 1, maxhp = 1, mana = 1, maxmana = 1,
    move = 1, maxmove = 1, exp = 123, maxexp = 456, tnl = 333,
    level = 10, exp_pct = 37 }
  tocMudlet.onVitals()
  check("the exp bar uses the per-level percent", ev.cur == 37 and ev.max == 100,
    tostring(ev.cur) .. "/" .. tostring(ev.max))
  check("and labels the exp to level", (ev.lbl or ""):find("333 to level") ~= nil,
    ev.lbl)
end

-- ------------------------------------------------ the HP gauge's danger colour
-- (1.5.23: onVitals once called styleGauge before it was declared, so every
-- Char.Vitals with an HP gauge threw "attempt to call global 'styleGauge'".)
do
  local sheets = {}
  local part = function(key) return { setStyleSheet = function(_, css)
    sheets[key] = css end } end
  tocMudlet.ui.hp = { front = part("front"), back = part("back"), text = part("text"),
    setValue = function() end }
  gmcp.Char.Vitals = { hp = 10, maxhp = 100, mana = 1, maxmana = 1,
    move = 1, maxmove = 1, exp = 1, maxexp = 2, tnl = 1, level = 10, exp_pct = 1 }
  local ok, err = pcall(tocMudlet.onVitals)
  check("vitals with an HP gauge restyle it without an error", ok, tostring(err))
  check("and a quarter or less turns it red", (sheets.front or ""):find("#ff3b3b") ~= nil,
    sheets.front)
  tocMudlet.ui.hp = nil
end

-- ------------------------------------------------ the buffs pane
do
  local b = console()
  tocMudlet.ui.buffs = b
  tocMudlet.ui.affects = { echo = function() end }
  gmcp.Char.Affects = { affects = {
    { name = "bless", duration = 10 },
    { name = "sanctuary", duration = 4 },
    { name = "shadowmeld", duration = -1 },
  } }
  tocMudlet.onAffects()
  local bt = text(b)
  check("the buffs pane lists each spell",
    bt:find("bless") and bt:find("sanctuary"), bt)
  check("a permanent affect reads on",
    bt:find("shadowmeld") ~= nil and bt:find("on") ~= nil, bt)
end

-- ------------------------------------------------ a door on the route
-- The walker opens a door Room.Info says is shut; the game answers the
-- OPEN with a fresh Room.Info for the room you are still in (its doors
-- changed). That is not an arrival: it used to read as "not where the
-- route expected you" and stop the walk one step before the door.
local function roomInfo(info)
  gmcp.Room = gmcp.Room or {}
  gmcp.Room.Info = info
  tocMudlet.onRoomInfo()
end

do
  reset()
  tocMudlet.lastRoom = 800
  tocMudlet.lastExits = { num = 800, exits = { n = 801 }, doors = { n = "closed" } }
  startWalk({ "n", "e" }, { 801, 802 })
  check("a closed door on the route is opened, then walked",
    sent[1] == "open north" and sent[2] == "north" and #sent == 2,
    table.concat(sent, ";"))
  roomInfo({ num = 800, name = "Hall", area = "A", exits = { n = 801 },
             doors = { n = "open" } })
  check("the door opening is not an arrival", tocMudlet.walk.active == true)
  check("and sends nothing", #sent == 2, table.concat(sent, ";"))
  check("but the room's doors are updated",
    tocMudlet.lastExits.doors and tocMudlet.lastExits.doors.n == "open")
  roomInfo({ num = 800, name = "Hall", area = "A", exits = { n = 801 },
             doors = { n = "open" }, services = { "shop" } })
  check("a service change in the same room leaves the walk alone",
    tocMudlet.walk.active == true and #sent == 2, table.concat(sent, ";"))
  roomInfo({ num = 801, name = "Beyond", area = "A", exits = { s = 800, e = 802 } })
  check("the real arrival sends the next step", sent[3] == "east", sent[3])
  roomInfo({ num = 802, name = "End", area = "A", exits = { w = 801 } })
  check("and the route finishes", tocMudlet.walk.active == false)
  check("saying so", (echoed[#echoed] or ""):find("Arrived") ~= nil, echoed[#echoed])
end

do
  reset()
  tocMudlet.lastRoom = 810
  tocMudlet.lastExits = { num = 810, exits = { n = 811 } }
  startWalk({ "n", "n" }, { 811, 812 })
  roomInfo({ num = 999, name = "Elsewhere", area = "A", exits = {} })
  check("a genuine wrong room still stops the walk", tocMudlet.walk.active == false)
  check("and says why", (echoed[#echoed] or ""):find("not where the route") ~= nil,
    echoed[#echoed])
end

-- ------------------------------------------------ the watchdog
do
  -- A step that landed with no Room.Info to say so: the watchdog finds
  -- you already in the step's room and goes on, rather than retrying.
  reset()
  tocMudlet.lastRoom = 820
  tocMudlet.lastExits = { num = 820, exits = { n = 821 } }
  startWalk({ "n", "e" }, { 821, 822 })
  tocMudlet.lastRoom = 821
  timers[#timers]()
  check("a step already landed is taken as an arrival",
    sent[2] == "east" and #sent == 2, table.concat(sent, ";"))
  timers[#timers]()
  check("a step that did not land tries the door once",
    sent[3] == "open east" and sent[4] == "east", table.concat(sent, ";"))
  timers[#timers]()
  check("and then gives up", tocMudlet.walk.active == false and #sent == 4,
    table.concat(sent, ";"))

  reset()
  tocMudlet.lastRoom = 830
  tocMudlet.lastExits = { num = 830, exits = {} }
  startWalk({ "enter portal" }, { 831 })
  timers[#timers]()
  check("a special exit is retried without opening a door",
    sent[2] == "enter portal" and #sent == 2, table.concat(sent, ";"))
  tocMudlet.walkCommand("stop")
end

-- ------------------------------------------------ exit buttons and doors
do
  reset()
  tocMudlet.exitButtons = {}
  for i = 1, 10 do tocMudlet.exitButtons[i] = console() end
  tocMudlet.lastRoom = 840
  tocMudlet.lastExits = { num = 840, exits = { n = 841, e = 842, s = 843 },
                          doors = { n = "closed", e = "locked", s = "open" } }
  tocMudlet.showExits(tocMudlet.lastExits.exits, tocMudlet.lastExits.doors)
  local north, east, south = tocMudlet.exitButtons[1], tocMudlet.exitButtons[2],
                             tocMudlet.exitButtons[3]
  check("a closed door's button is marked", text(north):find("N%+") ~= nil, text(north))
  check("a locked door's button is marked", text(east):find("E#") ~= nil, text(east))
  check("an open door's button is plain", text(south):find(">S<") ~= nil, text(south))

  sent, echoed = {}, {}
  north.click()
  check("a closed door's button opens it, then steps",
    sent[1] == "open north" and sent[2] == "north" and #sent == 2, table.concat(sent, ";"))
  sent, echoed = {}, {}
  east.click()
  check("a locked door's button tries it, as a walk does",
    sent[1] == "open east" and sent[2] == "east", table.concat(sent, ";"))
  check("and says it is locked and how to pass",
    (echoed[1] or ""):find("locked") ~= nil and (echoed[1] or ""):find("unlock east") ~= nil,
    echoed[1])
  sent = {}
  south.click()
  check("an open door's button just steps", sent[1] == "south" and #sent == 1,
    table.concat(sent, ";"))

  -- The door is read when the button is pressed, not when it was drawn.
  tocMudlet.lastExits.doors.n = "open"
  sent = {}
  north.click()
  check("a door opened since is not opened again", sent[1] == "north" and #sent == 1,
    table.concat(sent, ";"))

  -- A click during a walk ends the walk, saying so.
  startWalk({ "w", "w" }, { 850, 851 })
  sent, echoed = {}, {}
  south.click()
  check("a step taken by hand ends a walk", tocMudlet.walk.active == false)
  check("and is still taken", sent[#sent] == "south", sent[#sent])
  tocMudlet.lastExits = nil
end

-- ------------------------------------------------ a list cut short
do
  tocMudlet.ui.items = console()
  gmcp.Char.Items = { equipment = {}, inventory = { { name = "a rock" }, { name = "a stick" } },
                      inventory_total = 5, truncated = 3 }
  tocMudlet.onItems()
  local cut = text(tocMudlet.ui.items)
  check("a cut list counts every item", cut:find("CARRIED %(5%)") ~= nil, cut)
  check("and says how many are not shown", cut:find("3 more not shown") ~= nil, cut)

  tocMudlet.ui.items = console()
  gmcp.Char.Items = { equipment = {}, inventory = { { name = "a rock" } } }
  tocMudlet.onItems()
  local whole = text(tocMudlet.ui.items)
  check("an older server's list reads as whole", whole:find("not shown") == nil
    and whole:find("CARRIED %(1%)") ~= nil, whole)

  tocMudlet.ui.items = console()
  gmcp.Char.Items = { equipment = {}, inventory = {}, inventory_total = 0, truncated = 0 }
  tocMudlet.onItems()
  check("an empty pack says nothing", text(tocMudlet.ui.items):find("nothing") ~= nil,
    text(tocMudlet.ui.items))
end

-- Reader mode (1.5.17): only the main window, kept per profile.
do
  local tornDown, built = 0, 0
  local realTeardown, realBuild, realRefresh = tocMudlet.teardownUI, tocMudlet.buildUI, tocMudlet.refresh
  local realSave = tocMudlet.saveSettings
  tocMudlet.teardownUI = function() tornDown = tornDown + 1 end
  tocMudlet.buildUI = function() built = built + 1 end
  tocMudlet.refresh = function() end
  tocMudlet.saveSettings = function() end
  tocMudlet.settings = tocMudlet.settings or {}
  tocMudlet.enabled = true
  tocMudlet.readerCommand("on")
  check("reader on hides the interface", tornDown == 1 and tocMudlet.enabled == false)
  check("and is kept in the settings", tocMudlet.settings.reader == true)
  tocMudlet.readerCommand("off")
  check("reader off builds it again", built == 1 and tocMudlet.enabled == true)
  check("and is kept off", tocMudlet.settings.reader == false)
  tocMudlet.teardownUI, tocMudlet.buildUI, tocMudlet.refresh = realTeardown, realBuild, realRefresh
  tocMudlet.saveSettings = realSave
end

-- ------------------------------------------------ 1.5.33 UI & lifecycle fixes
do
  -- 1. Unread Tells badge: lights up from non-chat tabs (even after viewing Tells)
  --    and clears the &bull; dot when switching back to Tells.
  local chatPane, herePane = console(), console()
  local chatTab, tellsTab, hereTab = console(), console(), console()
  tocMudlet.ui.chat = chatPane
  tocMudlet.ui.here = herePane
  tocMudlet.ui.tabs = { chat = chatTab, tells = tellsTab, here = hereTab }
  tocMudlet.chatLog = {}
  tocMudlet.showPane("tells")
  tocMudlet.showPane("here") -- chatFilter is still "tells", activePane is "here"
  gmcp.Comm = { Channel = { channel = "tell", speaker = "Bob", text = "hey", time = 0 } }
  tocMudlet.onChannel()
  check("tell while on Here tab lights up Tells dot",
    tocMudlet.unreadTells == true and (tellsTab.lines[#tellsTab.lines] or ""):find("bull") ~= nil,
    tellsTab.lines[#tellsTab.lines])
  tocMudlet.showPane("tells")
  check("opening Tells clears unread flag and removes dot",
    tocMudlet.unreadTells == false and (tellsTab.lines[#tellsTab.lines] or ""):find("bull") == nil
    and (tellsTab.lines[#tellsTab.lines] or ""):find("Tells") ~= nil,
    tellsTab.lines[#tellsTab.lines])

  -- 2. onQuest clears its click callback when the quest ends.
  local qPane = console()
  local resetCalls = 0
  qPane.resetClickCallback = function() resetCalls = resetCalls + 1 end
  tocMudlet.ui.quest = qPane
  gmcp.Char.Quest = { active = true, kind = "normal", countdown = 5, target = "a fido",
                      kill = true, room = "Square", area = "Dresden" }
  tocMudlet.onQuest()
  check("active quest sets click callback", type(qPane.click) == "function")
  gmcp.Char.Quest = { active = false, wait = 0 }
  tocMudlet.onQuest()
  check("ended quest resets click callback", resetCalls == 1, resetCalls)

  -- 3. teardownUI hides and deletes tabBar, exitBar, nested tabs, and exitButtons.
  local deleted = {}
  local function tracked(name)
    return {
      hide = function() deleted[name .. ":hide"] = true end,
      delete = function() deleted[name .. ":del"] = true end,
    }
  end
  tocMudlet.ui = {
    location = tracked("location"),
    tabBar = tracked("tabBar"),
    exitBar = tracked("exitBar"),
    tabs = { chat = tracked("tab.chat"), tells = tracked("tab.tells") },
  }
  tocMudlet.exitButtons = { tracked("exit1"), tracked("exit2") }
  tocMudlet.teardownUI()
  check("teardownUI destroys tabBar, exitBar, nested tabs, and exitButtons",
    deleted["tabBar:del"] and deleted["exitBar:del"]
    and deleted["tab.chat:del"] and deleted["tab.tells:del"]
    and deleted["exit1:del"] and deleted["exit2:del"]
    and #tocMudlet.exitButtons == 0)

  -- 4. refresh() redraws Quest, Target, Online, Items, and Chars too.
  tocMudlet.ui.quest = console()
  tocMudlet.ui.target = console()
  tocMudlet.ui.online = console()
  tocMudlet.ui.items = console()
  tocMudlet.ui.here = console()
  tocMudlet.ui.location = console()
  gmcp.Char.Quest = { active = false, wait = 3 }
  gmcp.Char.Target = { fighting = false }
  gmcp.Char.Online = { players = { "Zalpha" } }
  gmcp.Char.Items = { equipment = {}, inventory = { { name = "a lantern" } } }
  gmcp.Room.Chars = { chars = { { name = "A guard", npc = true } } }
  gmcp.Room.Info = { num = 2401, name = "Oak Tree Square", area = "Drakk   City of Dresden",
                     environment = "city", exits = {} }
  tocMudlet.refresh()
  check("refresh redraws quest, online, items, and here panes",
    text(tocMudlet.ui.quest):find("3 min") ~= nil
    and text(tocMudlet.ui.online):find("Zalpha") ~= nil
    and text(tocMudlet.ui.items):find("lantern") ~= nil
    and text(tocMudlet.ui.here):find("guard") ~= nil)
  check("location bar strips double-space author credit",
    text(tocMudlet.ui.location):find("City of Dresden") ~= nil
    and text(tocMudlet.ui.location):find("Drakk") == nil,
    text(tocMudlet.ui.location))

  -- 5. walk corpse outside a dungeon forwards to WALKTO CORPSE.
  reset()
  tocMudlet.corpse = nil
  tocMudlet.walkCommand("corpse")
  check("walk corpse outside dungeon sends walkto corpse",
    sent[1] == "walkto corpse", sent[1])

  -- 6. Windows backslash path in sysDownloadDone still matches atlasPending.
  local loadedPath = nil
  local realLoadMap = loadMap
  loadMap = function(p) loadedPath = p; return true end
  tocMudlet.atlasPending = "C:/Users/player/toc-world-map.xml"
  tocMudlet.onDownloadDone("C:\\Users\\player\\toc-world-map.xml")
  check("Windows backslash atlas path matches pending download",
    loadedPath == "C:\\Users\\player\\toc-world-map.xml" and tocMudlet.atlasPending == nil,
    loadedPath)
  loadMap = realLoadMap

  -- 7. teardown() kills active lag, cooldown, walk, and atlasLayout timers.
  timers = {}
  tocMudlet.lag.timer = tempTimer(1, function() end)
  tocMudlet.cooldownTimer = tempTimer(1, function() end)
  tocMudlet.walk.timer = tempTimer(1, function() end)
  tocMudlet.walk.active = true
  tocMudlet.atlasLayoutTimer = tempTimer(5, function() end)
  tocMudlet.teardown()
  check("teardown kills all active timers",
    tocMudlet.lag.timer == nil and tocMudlet.cooldownTimer == nil
    and tocMudlet.walk.timer == nil and tocMudlet.walk.active == false
    and tocMudlet.atlasLayoutTimer == nil)

  -- 8. Walking into a known-locked door does not retry a second time on watchdog.
  reset()
  tocMudlet.lastRoom = 30413
  tocMudlet.lastExits = { num = 30413, exits = { s = 30414 }, doors = { s = "locked" } }
  startWalk({ "s", "s" }, { 30414, 30415 })
  check("locked door tries open+step once",
    sent[1] == "open south" and sent[2] == "south" and #sent == 2, table.concat(sent, ";"))
  timers[#timers]()
  check("watchdog stops immediately without hammering locked door twice",
    tocMudlet.walk.active == false and #sent == 2, table.concat(sent, ";"))
  tocMudlet.lastExits = nil
end

print(failures == 0 and "ALL PASS" or (failures .. " FAILED"))
os.exit(failures == 0 and 0 or 1)
