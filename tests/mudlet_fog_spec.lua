-- The fog on the Mudlet map (Map.Known), against a fake mapper.
--
-- The package hides every room the character does not know by taking it
-- off the map and keeping it aside, and puts it back -- where the atlas
-- had it, linked both ways -- when the game says it is known. The fake
-- here keeps rooms, areas, coordinates and exits the way Mudlet does,
-- deleteRoom included: removing a room removes every exit into it.
--
-- Run as: lua tests/mudlet_fog_spec.lua <path to extracted package lua>
-- tests/test_mudlet_assets.py extracts the script and calls this.

local target = arg and arg[1]
if not target then
  io.stderr:write("usage: mudlet_fog_spec.lua <package.lua>\n")
  os.exit(2)
end

local function permissive()
  local t = {}
  return setmetatable(t, {
    __index = function() return permissive() end,
    __call = function() return permissive() end,
  })
end

setmetatable(_G, {
  __index = function(t, k)
    local v = permissive()
    rawset(t, k, v)
    return v
  end,
})

local LONG = { n = "north", e = "east", s = "south", w = "west", u = "up",
  d = "down", ne = "northeast", nw = "northwest", se = "southeast", sw = "southwest" }
local SHORT = {}
for short, long in pairs(LONG) do SHORT[long] = short end

-- The fake mapper. Its rules are Mudlet's own, read from its source
-- (src/TLuaInterpreterMapper.cpp, TRoom.cpp, TRoomDB.cpp and TMap.cpp on
-- the development branch, 2026-11-12):
--   * getRoomExits names exits "north" ... "down"; setExit and setExitStub
--     take "n" or "north", "u" or "up" (dirToNumber).
--   * Doors are keyed "n" ... "nw", "up", "down", "in", "out"
--     (dirCodeToShortString). setDoor refuses "u" and "d" (read as a
--     special exit the room lacks) and any direction with neither an exit
--     nor a stub, answering nil and a message; state 0 removes the door.
--   * deleteRoom removes every exit into the room and, unless the entering
--     room has a stub there, the door on that exit (removeExitExtras).
--   * setExitStub(id, dir, true) changes nothing where an exit already is.
--   * addAreaName refuses a name already used; getRoomAreaName answers -1
--     and a message for an unknown area id; getRoomCoordinates answers
--     nils for a room that is not there.
local rooms, areas, areaNames, nextArea = {}, {}, {}, 1
local timers = {}
local saved = {}

local DOOR_DIRECTION = { n = "n", e = "e", s = "s", w = "w", ne = "ne", nw = "nw",
  se = "se", sw = "sw", up = "u", down = "d" }
local DOOR_OF = { u = "up", d = "down" }

local function short(direction)
  direction = tostring(direction):lower()
  if direction == "up" then return "u" end
  if direction == "down" then return "d" end
  return SHORT[direction] or direction
end
local function doorOf(direction) return DOOR_OF[direction] or direction end

function roomExists(id) return rooms[tonumber(id)] ~= nil end
function addRoom(id)
  id = tonumber(id)
  if rooms[id] then return false end
  rooms[id] = { exits = {}, doors = {}, stubs = {}, x = 0, y = 0, z = 0, area = -1,
    name = "", env = 201 }
  return true
end
function deleteRoom(id)
  id = tonumber(id)
  if not id or id <= 0 or not rooms[id] then return nil, "invalid room id" end
  rooms[id] = nil
  for _, room in pairs(rooms) do
    for direction, to in pairs(room.exits) do
      if to == id then
        room.exits[direction] = nil
        if not room.stubs[direction] then room.doors[doorOf(direction)] = nil end
      end
    end
  end
  return true
end
function getRooms()
  local out = {}
  for id, room in pairs(rooms) do out[id] = room.name end
  return out
end
function getRoomExits(id)
  local out = {}
  for direction, to in pairs(rooms[id] and rooms[id].exits or {}) do out[LONG[direction]] = to end
  return out
end
function setExit(from, to, direction)
  from, to = tonumber(from), tonumber(to)
  if not rooms[from] then return false end
  if to < 1 then rooms[from].exits[short(direction)] = nil return true end
  if not rooms[to] then return false end
  rooms[from].exits[short(direction)] = to
  return true
end
function setExitStub(id, direction, status)
  local room = rooms[tonumber(id)]
  if not room then error("setExitStub: roomId doesn't exist") end
  direction = short(direction)
  if status then
    if room.exits[direction] then return end -- Mudlet logs it and changes nothing
    room.stubs[direction] = true
  else
    room.stubs[direction] = nil
  end
end
function getRoomCoordinates(id)
  local r = rooms[id]
  if not r then return nil, nil, nil end
  return r.x, r.y, r.z
end
function setRoomCoordinates(id, x, y, z) local r = rooms[id] r.x, r.y, r.z = x, y, z end
function getAreaTable() return areas end
function addAreaName(name)
  if areas[name] then return nil, "area names may not be duplicated" end
  areas[name] = nextArea
  areaNames[nextArea] = name
  nextArea = nextArea + 1
  return areas[name]
end
function setRoomArea(id, area) rooms[id].area = area end
function getRoomArea(id) return rooms[id] and rooms[id].area or nil end
function getRoomAreaName(area)
  if areaNames[area] then return areaNames[area] end
  return -1, "not a valid area id"
end
function setRoomName(id, name) rooms[id].name = name end
function getRoomName(id) return rooms[id].name end
function setRoomEnv(id, env) rooms[id].env = env end
function getRoomEnv(id) return rooms[id].env end
function setRoomChar(id, mark) rooms[id].char = mark end
function getRoomChar(id) return rooms[id].char or "" end
function setDoor(id, key, state)
  local room = rooms[tonumber(id)]
  if not room then return nil, "invalid room id" end
  local direction = DOOR_DIRECTION[key]
  if not direction then return nil, "no special exit '" .. tostring(key) .. "'" end
  if not room.exits[direction] and not room.stubs[direction] then
    return nil, "no normal exit or stub exit in direction '" .. key .. "'"
  end
  state = tonumber(state)
  if not state or state < 0 or state > 3 then return nil, "bad door type" end
  if state == 0 then
    local had = room.doors[key] ~= nil
    room.doors[key] = nil
    return had
  end
  room.doors[key] = state
  return true
end
function getDoors(id)
  local out = {}
  for key, state in pairs(rooms[id] and rooms[id].doors or {}) do out[key] = state end
  return out
end
-- Special exits, as Mudlet keeps them (TRoom::mSpecialExits, command ->
-- room); deleteRoom drops those into the deleted room too
-- (TRoomDB::__removeRoom -> removeAllSpecialExitsToRoom).
function addSpecialExit(from, to, command)
  from, to = tonumber(from), tonumber(to)
  if not rooms[from] or not rooms[to] then return false end
  rooms[from].special = rooms[from].special or {}
  rooms[from].special[command] = to
  return true
end
function getSpecialExitsSwap(id)
  local out = {}
  for command, to in pairs(rooms[tonumber(id)] and rooms[tonumber(id)].special or {}) do
    out[command] = to
  end
  return out
end
do
  local plainDelete = deleteRoom
  function deleteRoom(id)
    local ok, why = plainDelete(id)
    for _, room in pairs(rooms) do
      for command, to in pairs(room.special or {}) do
        if to == tonumber(id) then room.special[command] = nil end
      end
    end
    return ok, why
  end
end
function updateMap() end
function centerview() end
function tempTimer(_, fn) timers[#timers + 1] = fn return #timers end
function killTimer() return true end
function cecho() end
function send() end
function getMudletHomeDir() return "/nonexistent-toc-fog-spec" end
table.save = function(path, t)
  local function copy(v)
    if type(v) ~= "table" then return v end
    local c = {}
    for k, x in pairs(v) do c[k] = copy(x) end
    return c
  end
  saved[path] = copy(t)
end
table.load = function() end
gmcp = { Char = {}, Room = {} }
yajl = { to_value = function(value) return value end }
tocMudlet = { handlers = {}, ui = {} }

-- Mudlet 5's setConfig: "showUpperLowerLevels" takes a boolean
-- (TLuaInterpreter::setConfig, development and Mudlet-5.1.1).
local config = {}
function setConfig(key, value)
  if key ~= "showUpperLowerLevels" or type(value) ~= "boolean" then
    return nil, "not a valid configuration option"
  end
  config[key] = value
  return true
end
local userData = {}
function setMapUserData(key, value) userData[key] = value return true end
function getMapUserData(key) return userData[key] end

pcall(assert(loadfile(target)))
local levelsAtInstall = config.showUpperLowerLevels

local failures = 0
local function check(name, ok, detail)
  if ok then
    print("  ok   " .. name)
  else
    failures = failures + 1
    print("  FAIL " .. name .. (detail and ("  -- " .. tostring(detail)) or ""))
  end
end

-- The atlas: area A is rooms 1-6 in a line, 1 north to 2 north to 3, then
-- east 4, 5, 6; area B is room 10, up from 3. Every exit has its way back.
local function atlas()
  rooms, areas, areaNames, nextArea = {}, {}, {}, 1
  local a, b = addAreaName("Area A"), addAreaName("Area B")
  local spots = { [1] = {0, 0}, [2] = {0, 1}, [3] = {0, 2}, [4] = {1, 2}, [5] = {2, 2}, [6] = {3, 2} }
  for id, xy in pairs(spots) do
    addRoom(id) setRoomArea(id, a) setRoomCoordinates(id, xy[1], xy[2], 0)
    setRoomName(id, "Room " .. id) setRoomEnv(id, 203)
  end
  addRoom(10) setRoomArea(10, b) setRoomCoordinates(10, 5, 5, 1) setRoomName(10, "Tower")
  local function link(x, dir, y, back) setExit(x, y, dir) setExit(y, x, back) end
  link(1, "n", 2, "s") link(2, "n", 3, "s") link(3, "e", 4, "w")
  link(4, "e", 5, "w") link(5, "e", 6, "w") link(3, "u", 10, "d")
  assert(setDoor(5, "e", 2))
  assert(setDoor(2, "n", 2))
  assert(setDoor(10, "down", 3))
  assert(setDoor(3, "up", 1))
  assert(setDoor(3, "u", 1) == nil, "the fake must refuse a door keyed u, as Mudlet does")
  setRoomChar(6, "$")
  tocMudlet.fog = {}
  tocMudlet.known, tocMudlet.knownAll, tocMudlet.walked = nil, false, {}
  tocMudlet.lastRoom = nil
end

local function known(parts)
  for index, part in ipairs(parts) do
    gmcp.Map = { Known = { part = index, parts = #parts, all = part.all == true, rooms = part.rooms or {} } }
    tocMudlet.onMapKnown()
  end
end

local function present(...)
  for _, id in ipairs({...}) do if not rooms[id] then return false, id end end
  return true
end
local function absent(...)
  for _, id in ipairs({...}) do if rooms[id] then return false, id end end
  return true
end

atlas()
-- install() armed timers of its own against stubs; only the fog's are run.
timers = {}
tocMudlet.fogSaveTimer = nil

-- Nothing happens before the last part.
gmcp.Map = { Known = { part = 1, parts = 2, all = false, rooms = { {1, 2} } } }
tocMudlet.onMapKnown()
check("a part before the last changes nothing", present(1, 2, 3, 4, 5, 6, 10))
gmcp.Map = { Known = { part = 2, parts = 2, all = false, rooms = { {10, 10} } } }
tocMudlet.onMapKnown()
check("known rooms stay", present(1, 2, 10))
check("unknown rooms leave the map", absent(3, 4, 5, 6))
check("they are kept aside", tocMudlet.fog[3] and tocMudlet.fog[6] and not tocMudlet.fog[1])
check("an exit into the fog goes with it", rooms[2].exits.n == nil and rooms[10].exits.d == nil)
check("a room left on the map keeps a stub there", rooms[2].stubs.n and rooms[10].stubs.d)
check("and the door on it", rooms[2].doors.n == 2 and rooms[10].doors.down == 3,
  tostring(rooms[2].doors.n) .. "/" .. tostring(rooms[10].doors.down))
check("a fogged room's doors are kept, whichever room went first",
  tocMudlet.fog[5] and tocMudlet.fog[5].doors and tocMudlet.fog[5].doors.e == 2
  and tocMudlet.fog[3].doors and tocMudlet.fog[3].doors.up == 1)
check("the fog is kept aside to be saved", #timers > 0)
for _, fn in ipairs(timers) do if fn then fn() end end
check("and saved in the profile", saved["/nonexistent-toc-fog-spec/toc-fog.lua"] ~= nil
  and saved["/nonexistent-toc-fog-spec/toc-fog.lua"][4] ~= nil)

-- A step into a fogged room brings it back, where the atlas put it.
gmcp.Room = { Info = { num = 4, name = "Room 4", area = "Area A", environment = "field",
  exits = { w = 3, e = 5 } } }
tocMudlet.onRoomInfo()
check("the room walked into is back", rooms[4] ~= nil)
check("at its atlas square", rooms[4] and rooms[4].x == 1 and rooms[4].y == 2)
check("in its own area", rooms[4] and rooms[4].area == areas["Area A"])
check("its neighbours stay in the fog", absent(3, 5))
check("a walked room is known", tocMudlet.isKnown(4))

-- A map learned: the next Map.Known holds the whole area.
known({ { rooms = { {1, 6}, {10, 10} } } })
check("every room of the area is back", present(1, 2, 3, 4, 5, 6, 10))
check("exits are linked both ways again",
  rooms[2].exits.n == 3 and rooms[3].exits.s == 2 and rooms[3].exits.e == 4
  and rooms[4].exits.w == 3 and rooms[4].exits.e == 5 and rooms[5].exits.w == 4
  and rooms[5].exits.e == 6 and rooms[6].exits.w == 5 and rooms[3].exits.u == 10
  and rooms[10].exits.d == 3)
check("names and marks come back", rooms[6].name == "Room 6" and rooms[6].char == "$")
check("doors come back", rooms[5].doors.e == 2)
check("doors on both ends of a link come back",
  rooms[2].doors.n == 2 and rooms[10].doors.down == 3 and rooms[3].doors.up == 1)
local stubbed = nil
for id, room in pairs(rooms) do if next(room.stubs) then stubbed = id end end
check("no stub is left where a room came back", stubbed == nil, stubbed)
check("nothing is left aside", next(tocMudlet.fog) == nil)

-- Fogged in two passes, revealed in the other order: still linked. The
-- player has walked back to room 1 (the room stood in is never fogged).
tocMudlet.lastRoom = 1
known({ { rooms = { {1, 2} } } })
check("a second fog", absent(3, 4, 5, 6, 10))
gmcp.Room = { Info = { num = 5, name = "Room 5", area = "Area A", environment = "field", exits = {} } }
tocMudlet.onRoomInfo()
known({ { rooms = { {1, 3}, {5, 5} } } })
check("3 back, 4 still fogged", present(3, 5) and absent(4))
known({ { rooms = { {1, 6} } } })
check("4 between them links to both", rooms[4] and rooms[4].exits.w == 3 and rooms[4].exits.e == 5
  and rooms[3].exits.e == 4 and rooms[5].exits.w == 4)

-- Staff know everything.
known({ { rooms = { {1, 1} } } })
check("fogged again", absent(2, 3, 10))
known({ { all = true } })
check("all brings everything back", present(1, 2, 3, 4, 5, 6, 10))

-- A Hyrule plan room in the fog comes back through Hyrule.MapRoom.
known({ { rooms = { {1, 2} } } })
gmcp.Hyrule = { MapRoom = { num = 6, level = 1, name = "Room 6", area = "Area A",
  environment = "inside", x = 3, y = 2, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("a dungeon plan room leaves the fog", rooms[6] ~= nil and tocMudlet.fog[6] == nil)

-- A whole new map (TOCGUI ATLAS) starts the fog again from it.
atlas()
tocMudlet.known = { {1, 2} }
tocMudlet.fog = { [99] = { exits = {}, incoming = {} } }
tocMudlet.onMapReplaced()
check("the old fog is dropped", tocMudlet.fog[99] == nil)
check("the new map is fogged", absent(3, 4, 5, 6, 10) and present(1, 2))

-- A map taken away (staff GRANTMAP ... REVOKE): the next Map.Known is
-- smaller, and the rooms no longer known leave the map again.
atlas()
known({ { rooms = { {1, 6}, {10, 10} } } })
check("a whole area known", present(1, 2, 3, 4, 5, 6, 10))
known({ { rooms = { {1, 3} } } })
check("a map taken away fogs its rooms", present(1, 2, 3) and absent(4, 5, 6, 10))
check("with stubs where they were",
  rooms[3].stubs.e and rooms[3].stubs.u and rooms[3].doors.up == 1)

-- Room.Info's doors are "u" and "d"; Mudlet's are "up" and "down".
atlas()
tocMudlet.lastRoom, tocMudlet.lastExits = nil, nil
known({ { all = true } })
gmcp.Room = { Info = { num = 3, name = "Room 3", area = "Area A", environment = "field",
  exits = { s = 2, e = 4, u = 10 }, doors = { u = "locked", e = "closed" } } }
tocMudlet.onRoomInfo()
check("an up door from Room.Info is drawn", rooms[3].doors.up == 3, tostring(rooms[3].doors.up))
check("an east door from Room.Info is drawn", rooms[3].doors.e == 2)

-- Map.Known before any part 1 is ignored, not half-applied.
atlas()
tocMudlet.knownPending = nil
gmcp.Map = { Known = { part = 2, parts = 2, all = false, rooms = { {1, 1} } } }
tocMudlet.onMapKnown()
check("a stray last part does nothing", present(1, 2, 3, 4, 5, 6, 10))

-- Owner, 2026-11-12: "the way the layers look on the map in mudlet is
-- disorienting". A room the atlas laid out stays in its area, whatever
-- name Room.Info gives the game's area (a seasonal copy renames it).
atlas()
known({ { all = true } })
gmcp.Room = { Info = { num = 4, name = "Room 4", area = "Area A (Halloween)",
  environment = "field", exits = { w = 3, e = 5 } } }
tocMudlet.onRoomInfo()
check("an atlas room keeps its area", rooms[4].area == areas["Area A"],
  tostring(rooms[4].area))
check("and its square", rooms[4].x == 1 and rooms[4].y == 2 and rooms[4].z == 0)

-- A Hyrule dungeon room walked into goes to its dungeon's own area, on
-- its floor plan square -- and one an older package drew under the
-- overworld is moved there on the next step into it.
local eagle = "Hyrule: Level 1 (The Eagle)"
gmcp.Room = { Info = { num = 30401, name = "Level 1: Eagle Gate", area = "Area A",
  environment = "underground", exits = { u = 6 },
  map = { area = eagle, x = 2, y = 0, z = 0 } } }
tocMudlet.lastRoom, tocMudlet.lastExits = 6, { exits = { d = 30401 } }
tocMudlet.onRoomInfo()
check("a dungeon room has its own area", rooms[30401] and rooms[30401].area == areas[eagle]
  and rooms[30401].area ~= areas["Area A"])
check("at its plan square", rooms[30401].x == 2 and rooms[30401].y == 0 and rooms[30401].z == 0,
  rooms[30401].x .. "," .. rooms[30401].y .. "," .. rooms[30401].z)
setRoomArea(30401, areas["Area A"]) setRoomCoordinates(30401, 3, 2, -1)
tocMudlet.onRoomInfo()
check("a dungeon room drawn under the overworld is put right",
  rooms[30401].area == areas[eagle] and rooms[30401].x == 2 and rooms[30401].z == 0)

-- Its map's plan lands on the same squares: the floor on z 0, a cellar on
-- z -1, in the same area -- no ten-levels-down offset any more.
gmcp.Hyrule = { MapRoom = { num = 30417, level = 1, name = "Level 1: Undercroft",
  area = eagle, environment = "underground", x = 1, y = -5, z = -1, exits = {} } }
tocMudlet.onMapRoom()
check("a cellar is a level below its floor, in the dungeon's area",
  rooms[30417] and rooms[30417].area == areas[eagle] and rooms[30417].z == -1)
gmcp.Hyrule = { MapRoom = { num = 30402, level = 1, name = "Level 1: Room",
  area = "Killum Hyrule", environment = "underground", x = 3, y = 0, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("an older server's plan keeps the old offset", rooms[30402] and rooms[30402].z == -10)

-- The levels above and below are not drawn unless the player asks, and
-- the package never changes Mudlet's setting silently (owner, 2026-11-12):
-- once per profile, said aloud, the old value remembered; never again
-- once the player has chosen. At install here getConfig is a stub that
-- answers nothing, so the install could not read the setting.
check("install turns Mudlet's upper/lower levels off", levelsAtInstall == false,
  tostring(levelsAtInstall))
local SETTINGS = "/nonexistent-toc-fog-spec/toc-settings.lua"
local said = {}
cecho = function(text) said[#said + 1] = text end
local function told(fragment)
  for _, text in ipairs(said) do
    if text:find(fragment, 1, true) then return true end
  end
  return false
end
local function readable() getConfig = function(key)
  if key ~= "showUpperLowerLevels" then return nil, "not a valid configuration option" end
  return config[key]
end end

-- Readable and on: turned off, told, the old value kept.
readable()
config.showUpperLowerLevels = true
tocMudlet.settings, said = {}, {}
tocMudlet.applyLevels()
check("a readable 'on' is turned off", config.showUpperLowerLevels == false)
check("and the player is told what changed", told("was on") and told("tocgui levels on"),
  said[1])
check("that it is Mudlet's, for every profile", told("all your profiles"), said[1])
check("the value before is remembered", saved[SETTINGS] and saved[SETTINGS].levelsOriginal == true)
-- Next start: the player turned it back on in Mudlet's preferences.
config.showUpperLowerLevels = true
said = {}
tocMudlet.applyLevels()
check("the default is never applied twice", config.showUpperLowerLevels == true and #said == 0,
  said[1])

-- Readable and already off: nothing changed, but said once.
tocMudlet.settings, said = {}, {}
config.showUpperLowerLevels = false
tocMudlet.applyLevels()
check("a readable 'off' is left off and said once",
  config.showUpperLowerLevels == false and #said == 1 and told("is off"), said[1])
check("remembered as off", tocMudlet.settings.levelsOriginal == false)

-- Unreadable: says so, never guesses the old value.
getConfig = nil
config.showUpperLowerLevels = true
tocMudlet.settings, said = {}, {}
tocMudlet.applyLevels()
check("an unreadable setting is said to be unreadable",
  told("could not read") and told("unknown"), said[1])
check("and nothing is remembered as its old value", tocMudlet.settings.levelsOriginal == nil)
said = {}
tocMudlet.settings.levelsSet = nil
tocMudlet.levelsCommand("toggle")
check("toggle with nothing to read from asks for on or off",
  told("on<reset> or") and tocMudlet.settings.levelsChoice == nil, said[1])

-- The player's choice is theirs.
readable()
tocMudlet.settings = { levelsDefaultApplied = true, levelsOriginal = true }
config.showUpperLowerLevels = false
tocMudlet.levelsCommand("on")
check("tocgui levels on turns them on", config.showUpperLowerLevels == true)
check("and the choice is kept", saved[SETTINGS] and saved[SETTINGS].levelsChoice == true)
tocMudlet.levelsCommand("toggle")
check("toggle reads Mudlet's value and turns it off", config.showUpperLowerLevels == false
  and tocMudlet.settings.levelsChoice == false)
tocMudlet.levelsCommand("off")
check("off is off", config.showUpperLowerLevels == false)
tocMudlet.levelsCommand("original")
check("original puts back the value from before", config.showUpperLowerLevels == true)
tocMudlet.levelsCommand()
check("alone, it toggles", config.showUpperLowerLevels == false)
config.showUpperLowerLevels = true          -- changed in Mudlet's preferences
said = {}
tocMudlet.applyLevels()
check("a chosen setting is never overridden at start",
  config.showUpperLowerLevels == true and #said == 0)
said = {}
tocMudlet.levelsCommand("status")
check("status says what Mudlet shows and the choice",
  told("drawn") and told("Your choice: off") and told("Before this package: on"), said[1])
said = {}
tocMudlet.levelsCommand("sideways")
check("a word it does not know changes nothing", told("toggle") and config.showUpperLowerLevels == true)

-- 1.5.14 kept a toggle as showLevels: that was the player's choice.
tocMudlet.settings = { showLevels = true }
config.showUpperLowerLevels = false
said = {}
tocMudlet.applyLevels()
check("an old toggle is carried over as the choice",
  tocMudlet.settings.levelsChoice == true and tocMudlet.settings.showLevels == nil)
check("and not overridden", config.showUpperLowerLevels == false and #said == 0)
cecho = function() end

-- The strip over the map says which map and which floor.
do
  atlas()
  known({ { all = true } })
  local lines = {}
  tocMudlet.ui.floor = { echo = function(_, text) lines[#lines + 1] = text end }
  setRoomCoordinates(10, 5, 5, 1)
  config.showUpperLowerLevels = false
  tocMudlet.lastRoom = nil
  gmcp.Room = { Info = { num = 10, name = "Tower", area = "Area B", environment = "inside",
    exits = { d = 3 } } }
  tocMudlet.onRoomInfo()
  check("the floor strip names the map area", (lines[#lines] or ""):find("Area B") ~= nil,
    lines[#lines])
  check("and the floor", (lines[#lines] or ""):find("floor %+1") ~= nil, lines[#lines])
  check("and not the other floors when they are hidden",
    (lines[#lines] or ""):find("with floors") == nil, lines[#lines])
  config.showUpperLowerLevels = true
  tocMudlet.onRoomInfo()
  check("and says when they are drawn", (lines[#lines] or ""):find("with floors") ~= nil,
    lines[#lines])
  config.showUpperLowerLevels = false
  tocMudlet.ui.floor = nil
end

function getAreaRooms(area)
  local list, n = {}, 0
  for id, room in pairs(rooms) do
    if room.area == area then list[n] = id n = n + 1 end    -- 0-based, as Mudlet's
  end
  return list
end

-- Peeking at floors above/below in the current area (1.5.27):
-- ▼/▲/● buttons and `tocgui floor up|down|here|<z>` center on a room on
-- the target floor without altering lastRoom, and moving snaps back.
do
  atlas()
  known({ { all = true } })
  local areaA = areas["Area A"]
  addRoom(20) setRoomArea(20, areaA) setRoomCoordinates(20, 0, 1, 1)
  addRoom(21) setRoomArea(21, areaA) setRoomCoordinates(21, 5, 5, 1)
  addRoom(22) setRoomArea(22, areaA) setRoomCoordinates(22, 0, 1, -1)
  rooms[2].exits.up = 20
  rooms[2].exits.down = 22
  local centered = nil
  local prevCenter = centerview
  centerview = function(id) centered = id end
  local lines = {}
  tocMudlet.ui.floor = { echo = function(_, text) lines[#lines + 1] = text end }
  tocMudlet.lastRoom = 2
  tocMudlet.viewRoom = nil

  local floors = tocMudlet.areaFloors(areaA)
  check("areaFloors lists every floor in the area sorted",
    #floors == 3 and floors[1] == -1 and floors[2] == 0 and floors[3] == 1)

  local okUp, zUp = tocMudlet.stepFloor(1)
  check("stepFloor(1) moves view to floor +1 via direct up exit",
    okUp == true and zUp == 1 and centered == 20 and tocMudlet.viewRoom == 20)
  check("peeking does not overwrite lastRoom", tocMudlet.lastRoom == 2)
  check("floor strip says viewing while peeking",
    (lines[#lines] or ""):find("viewing", 1, true) ~= nil, lines[#lines])

  local okPast, errPast = tocMudlet.stepFloor(1)
  check("stepFloor(1) past the top floor reports none above",
    okPast == false and (errPast or ""):find("no floor above", 1, true) ~= nil, tostring(errPast))

  local okBack = tocMudlet.stepFloor(-1)
  check("stepping back down to player's own floor snaps to lastRoom",
    okBack == true and centered == 2 and tocMudlet.viewRoom == nil)

  local okDown, zDown = tocMudlet.stepFloor(-1)
  check("stepFloor(-1) peeks at floor -1",
    okDown == true and zDown == -1 and centered == 22 and tocMudlet.viewRoom == 22)

  tocMudlet.floorCommand("here")
  check("tocgui floor here returns to player room",
    centered == 2 and tocMudlet.viewRoom == nil)

  tocMudlet.floorCommand("1")
  check("tocgui floor <z> jumps directly to that floor",
    centered == 20 and tocMudlet.viewRoom == 20)

  gmcp.Room = { Info = { num = 1, name = "Start", area = "Area A", environment = "city",
    exits = { n = 2 } } }
  tocMudlet.onRoomInfo()
  check("moving to a new room clears peeking and centers on the player",
    tocMudlet.viewRoom == nil and centered == 1 and tocMudlet.lastRoom == 1)

  centerview = prevCenter
  tocMudlet.ui.floor = nil
end

-- TOCGUI MAPCHECK: bounded, and it finds a stacked square, a stretched
-- exit and a bent one near the player.
do
  atlas()
  known({ { all = true } })
  setRoomCoordinates(6, 9, 2, 0)         -- 5 east to 6: seven squares long
  setRoomCoordinates(3, 0, 2, 1)         -- 2 north to 3: drawn to another floor
  addRoom(7) setRoomArea(7, areas["Area A"]) setRoomCoordinates(7, 0, 0, 0)  -- on 1's square
  userData.tocAtlasLayout = tocMudlet.ATLAS_LAYOUT
  tocMudlet.settings = { levelsChoice = false, levelsOriginal = true }
  tocMudlet.lastRoom = 4
  local out = {}
  cecho = function(text) out[#out + 1] = text end
  tocMudlet.mapCheck()
  local report = table.concat(out)
  cecho = function() end
  local lineCount = select(2, report:gsub("\n", ""))
  check("mapcheck names the room, area and floor",
    report:find("room 4, map area Area A") ~= nil and report:find("floor 0") ~= nil, report)
  check("and the levels setting and choice",
    report:find("hidden; your choice is off; before this package: on") ~= nil, report)
  check("and the atlas layout", report:find("layout " .. tocMudlet.ATLAS_LAYOUT, 1, true) ~= nil,
    report)
  check("it finds two rooms on one square", report:find("sharing a square in this area: 1") ~= nil
    and (report:find("rooms 1 and 7 share 0,0,0") or report:find("rooms 7 and 1 share 0,0,0")),
    report)
  check("a stretched exit", report:find("5 east to 6: stretched, 7 squares long") ~= nil, report)
  check("a bent one", report:find("bent, drawn to floor") ~= nil, report)
  check("and counts both kinds", report:find("4 exits drawn at a wrong angle or to another " ..
    "floor, 2 stretched past 3 squares") ~= nil, report)
  check("and stays short", lineCount <= 20, lineCount)
end

-- TOCGUI ATLAS never replaces the map on one word.
do
  local downloads, savedMaps, mapSaves = 0, {}, true
  downloadFile = function() downloads = downloads + 1 end
  saveMap = function(path) if mapSaves then savedMaps[#savedMaps + 1] = path end return mapSaves end
  tocMudlet.enabled, tocMudlet.ui.mapper = true, {}
  local out = {}
  cecho = function(text) out[#out + 1] = text end
  tocMudlet.command("atlas")
  check("tocgui atlas alone loads nothing", downloads == 0 and #savedMaps == 0)
  check("and says what would be lost and how to go on",
    (out[1] or ""):find("replaces this profile's whole", 1, true) ~= nil
      and (out[1] or ""):find("tocgui atlas confirm", 1, true) ~= nil
      and (out[1] or ""):find("tocgui atlas backup", 1, true) ~= nil, out[1])
  out = {}
  tocMudlet.command("atlas", "backup")
  check("backup saves the map and loads nothing", #savedMaps == 1 and downloads == 0)
  check("into the profile's folder", savedMaps[1]:find("^/nonexistent%-toc%-fog%-spec/toc%-map%-backup%-") ~= nil,
    savedMaps[1])
  check("and says how to go back", (out[1] or ""):find("loadMap", 1, true) ~= nil, out[1])
  tocMudlet.command("atlas", "confirm")
  check("confirm saves a backup, then loads", #savedMaps == 2 and downloads == 1)
  mapSaves = false
  out = {}
  tocMudlet.command("atlas", "confirm")
  check("no backup, no load", downloads == 1)
  check("and it says so", (out[1] or ""):find("was not saved", 1, true) ~= nil, out[1])
  tocMudlet.command("atlas", "force")
  check("force loads without a backup", downloads == 2)
  cecho = function() end
  tocMudlet.atlasPending = nil
end

-- A profile holding an old layout automatically backs up and loads the new
-- atlas (unless opted out via `tocgui atlas manual` or backup fails); one
-- already on the current layout does nothing.
do
  local autoDl, autoBk, allowBk = 0, 0, true
  downloadFile = function() autoDl = autoDl + 1 end
  saveMap = function() if allowBk then autoBk = autoBk + 1 end return allowBk end
  tocMudlet.enabled, tocMudlet.ui.mapper = true, {}
  tocMudlet.settings = {}
  tocMudlet.atlasLayoutNoted = nil
  userData = {}
  local told = 0
  cecho = function(text) if text:find("tocgui atlas", 1, true) then told = told + 1 end end
  tocMudlet.noteAtlasLayout() tocMudlet.noteAtlasLayout()
  check("an old layout backs up and auto-loads once a session",
    autoBk == 1 and autoDl == 1 and told == 1, string.format("bk=%d dl=%d told=%d", autoBk, autoDl, told))

  -- Opting out via `tocgui atlas manual` only notifies without downloading.
  tocMudlet.atlasLayoutNoted = nil
  tocMudlet.atlasPending = nil
  tocMudlet.command("atlas", "manual")
  told = 0
  tocMudlet.noteAtlasLayout()
  check("manual mode notifies without auto-loading", autoDl == 1 and told == 1, told)

  -- If backup fails in auto mode, never overwrite.
  tocMudlet.command("atlas", "auto")
  tocMudlet.atlasLayoutNoted = nil
  allowBk = false
  told = 0
  tocMudlet.noteAtlasLayout()
  check("failed backup skips auto-load and notifies", autoDl == 1 and told == 1, told)

  -- Once replaced, current layout is quiet and does not re-download.
  allowBk = true
  tocMudlet.atlasLayoutNoted = nil
  told = 0
  tocMudlet.onMapReplaced()
  tocMudlet.noteAtlasLayout()
  check("the new atlas is not", told == 0 and autoDl == 1 and userData.tocAtlasLayout == tocMudlet.ATLAS_LAYOUT)
  cecho = function() end
  tocMudlet.atlasPending = nil
end

-- The review of 2026-11-13.
local function special(from, command)
  return rooms[from] and rooms[from].special and rooms[from].special[command]
end

-- The room the player stands in stays, even when a Map.Known leaves it out
-- (a built area's room, before the game listed the current room).
atlas()
timers = {}
tocMudlet.fogSaveTimer = nil
tocMudlet.lastRoom = 5
known({ { rooms = { {1, 3} } } })
check("the room stood in is never fogged", rooms[5] ~= nil)
check("the rest still is", rooms[6] == nil and rooms[4] == nil)
tocMudlet.lastRoom = nil

-- Special exits go with a fogged room and come back with it, both ways.
atlas()
timers = {}
tocMudlet.fogSaveTimer = nil
assert(addSpecialExit(1, 6, "enter portal"))
assert(addSpecialExit(6, 1, "climb rope"))
known({ { rooms = { {1, 2} } } })
check("a fogged room's special exits are gone from the map", special(1, "enter portal") == nil)
known({ { rooms = { {1, 6}, {10, 10} } } })
check("a special exit into it comes back", special(1, "enter portal") == 6)
check("its own special exit comes back", special(6, "climb rope") == 1)

-- The published links are laid again after a pass.
atlas()
timers = {}
tocMudlet.fogSaveTimer = nil
tocMudlet.links = { { from = 2, to = 10, command = "climb tower" } }
known({ { rooms = { {1, 3} } } })
known({ { rooms = { {1, 6}, {10, 10} } } })
check("a published link into a room back from the fog is laid again",
  special(2, "climb tower") == 10)
tocMudlet.links = nil

-- A fog pass's record reaches the disk when Mudlet closes, not only five
-- seconds later.
atlas()
timers = {}
tocMudlet.fogSaveTimer = nil
saved = {}
known({ { rooms = { {1, 2} } } })
check("a save is waiting", tocMudlet.fogSaveTimer ~= nil)
tocMudlet.flushFog()
local path = tocMudlet.fogPath()
check("the exit flush writes it", saved[path] ~= nil and saved[path][6] ~= nil)
check("and nothing is left waiting", tocMudlet.fogSaveTimer == nil)

-- Personal notes (1.5.17): on the room stood in, kept through the fog,
-- never named while the fog holds their room.
function setRoomUserData(id, key, value)
  if not rooms[id] then return false end
  rooms[id].data = rooms[id].data or {}
  rooms[id].data[key] = value
  return true
end
function getRoomUserData(id, key)
  return rooms[id] and rooms[id].data and rooms[id].data[key] or nil
end
atlas()
timers = {}
tocMudlet.fogSaveTimer = nil
tocMudlet.notes = {}
saved = {}
known({ { rooms = { {1, 6}, {10, 10} } } })
tocMudlet.lastRoom = 5
tocMudlet.noteCommand("  the lever is hidden here  ")
check("a note is kept for the room", tocMudlet.notes[5] == "the lever is hidden here", tocMudlet.notes[5])
check("and set on the room", getRoomUserData(5, "toc-note") == "the lever is hidden here")
local notesSaved = saved[tocMudlet.notesPath()]
check("and saved", notesSaved ~= nil and notesSaved[5] == "the lever is hidden here")
local said = {}
local realCecho = cecho
cecho = function(text) said[#said + 1] = tostring(text) end
-- Walked on: the room stood in is never fogged.
tocMudlet.lastRoom = 1
known({ { rooms = { {1, 3} } } })
check("its room goes into the fog", not roomExists(5))
said = {}
tocMudlet.noteCommand("list")
local listed = table.concat(said)
check("a fogged room's note is not named", not listed:find("lever") and not listed:find("Room 5"), listed)
check("only counted", listed:find("1 more on rooms not on your map") ~= nil, listed)
known({ { rooms = { {1, 6}, {10, 10} } } })
check("back from the fog with its note", getRoomUserData(5, "toc-note") == "the lever is hidden here")
said = {}
tocMudlet.noteCommand("list")
listed = table.concat(said)
check("and listed again", listed:find("Room 5") ~= nil and listed:find("lever") ~= nil, listed)
tocMudlet.lastRoom = 5
tocMudlet.noteCommand("clear")
check("cleared", tocMudlet.notes[5] == nil and getRoomUserData(5, "toc-note") == "")
tocMudlet.noteCommand("a\27[31mb" .. string.rep("x", 300))
check("no control characters, and at most 200", tocMudlet.notes[5] ~= nil
  and #tocMudlet.notes[5] <= 200 and not tocMudlet.notes[5]:find("\27"), tocMudlet.notes[5])
tocMudlet.lastRoom = nil
said = {}
tocMudlet.noteCommand("somewhere")
check("no room, no note", table.concat(said):find("Walk somewhere first") ~= nil)
cecho = realCecho

-- Layout 10 (1.5.36): NES First Quest Hyrule dungeon & special room colors,
-- overworld biome preservation + dungeon entrance marks (1..9), and world
-- service/flag coloring.
gmcp.Hyrule = { MapRoom = { num = 30401, level = 1, name = "Level 1: Eagle Gate",
  area = "Hyrule: Level 1 (The Eagle)", environment = "underground", x = 2, y = 0, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("L1 Eagle Gate gets NES teal env 50 and E mark",
  rooms[30401].env == 50 and rooms[30401].char == "E",
  tostring(rooms[30401].env) .. "/" .. tostring(rooms[30401].char))

gmcp.Hyrule = { MapRoom = { num = 30417, level = 1, name = "Level 1: Undercroft",
  area = "Hyrule: Level 1 (The Eagle)", environment = "underground", x = 1, y = -5, z = -1, exits = {} } }
tocMudlet.onMapRoom()
check("L1 cellar gets NES blue-brick env 66", rooms[30417].env == 66, tostring(rooms[30417].env))

gmcp.Hyrule = { MapRoom = { num = 30413, level = 1, name = "Level 1: Hall of Threefold Scorches",
  area = "Hyrule: Level 1 (The Eagle)", environment = "underground", x = 4, y = -4, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("L1 boss room gets crimson env 63 and B mark",
  rooms[30413].env == 63 and rooms[30413].char == "B")

gmcp.Hyrule = { MapRoom = { num = 30414, level = 1, name = "Level 1: Eagle's Golden Sanctum",
  area = "Hyrule: Level 1 (The Eagle)", environment = "underground", x = 5, y = -4, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("L1 Triforce room gets gold env 61 and T mark",
  rooms[30414].env == 61 and rooms[30414].char == "T")

gmcp.Hyrule = { MapRoom = { num = 30407, level = 1, name = "Level 1: Eagle's Ember Alcove",
  area = "Hyrule: Level 1 (The Eagle)", environment = "underground", x = 0, y = -3, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("Old Man hearth room gets amber-charcoal env 65", rooms[30407].env == 65)

gmcp.Hyrule = { MapRoom = { num = 30457, level = 4, name = "Level 4: Moat Crossing",
  area = "Hyrule: Level 4 (The Snake)", environment = "underground", x = 1, y = -1, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("L4 moat room gets dungeon water blue env 64", rooms[30457].env == 64)

gmcp.Hyrule = { MapRoom = { num = 30460, level = 4, name = "Level 4: Seeping Gallery",
  area = "Hyrule: Level 4 (The Snake)", environment = "underground", x = 1, y = -2, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("L4 dark room gets dark chamber env 60", rooms[30460].env == 60)

gmcp.Hyrule = { MapRoom = { num = 30588, level = 9, name = "Level 9: Chamber of Locked Doors",
  area = "Hyrule: Level 9 (Death Mountain)", environment = "underground", x = 3, y = 0, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("L9 normal room gets stone white env 58", rooms[30588].env == 58)

gmcp.Hyrule = { MapRoom = { num = 30607, level = 9, name = "Level 9: Ganon's Dark Chamber",
  area = "Hyrule: Level 9 (Death Mountain)", environment = "underground", x = 2, y = -3, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("Ganon's chamber gets pitch black env 59 and G mark",
  rooms[30607].env == 59 and rooms[30607].char == "G")

gmcp.Hyrule = { MapRoom = { num = 30615, level = 9, name = "Level 9: Princess Zelda's Chamber",
  area = "Hyrule: Level 9 (Death Mountain)", environment = "underground", x = 2, y = -4, z = 0, exits = {} } }
tocMudlet.onMapRoom()
check("Princess Zelda's chamber gets warm rose-gold env 62 and Z mark",
  rooms[30615].env == 62 and rooms[30615].char == "Z")

-- Walking onto a Hyrule Overworld entrance preserves its NES water blue color
-- AND its "1" dungeon entrance mark instead of overwriting them.
addRoom(30271)
setRoomEnv(30271, 40)
tocMudlet.applyStaticMarks()
check("applyStaticMarks stamps dungeon entrance 1 on 30271", rooms[30271].char == "1")
gmcp.Room = { Info = { num = 30271, name = "The Eagle's Gate", area = "Killum Hyrule",
  environment = "field", exits = {} } }
tocMudlet.onRoomInfo()
check("walking onto 30271 preserves NES water blue env 40 and mark 1",
  rooms[30271].env == 40 and rooms[30271].char == "1",
  tostring(rooms[30271].env) .. "/" .. tostring(rooms[30271].char))

-- World-wide special room coloring via Room.Info (hub, shop, healer, deathtrap, norecall)
gmcp.Room = { Info = { num = 2401, name = "Center of Oak Tree Square", area = "City of Dresden",
  environment = "city", flags = { "safe" }, services = {}, exits = {} } }
tocMudlet.onRoomInfo()
check("Oak Tree Square gets Recall Hub env 21 and * mark",
  rooms[2401].env == 21 and rooms[2401].char == "*")

gmcp.Room = { Info = { num = 9991, name = "Dark Pit", area = "Test",
  environment = "inside", flags = { "deathtrap" }, services = {}, exits = {} } }
tocMudlet.onRoomInfo()
check("discovered deathtrap gets danger red env 34 and X mark",
  rooms[9991].env == 34 and rooms[9991].char == "X")

gmcp.Room = { Info = { num = 9992, name = "Deep Vault", area = "Test",
  environment = "inside", flags = { "norecall" }, services = {}, exits = {} } }
tocMudlet.onRoomInfo()
check("no-recall room gets wine env 30", rooms[9992].env == 30)

if failures > 0 then
  print(failures .. " FAILED")
  os.exit(1)
end
print("ALL PASS")
