-- The random dungeons' floor maps (package 1.5.21), against a fake mapper.
--
-- Each floor of a run is a map area of its own, "Dungeon <run>-<floor>",
-- drawn as the game reveals it (Dungeon.Map, Dungeon.Room) and deleted
-- whole on Dungeon.End or when another floor's map comes, so a dungeon
-- never stays in the profile's saved map. Runtime rooms (40000-59999) are
-- never taken into the fog, and any left over -- an older package placed
-- them near the room walked from, in the game's area -- are swept at
-- start, at connect and at exit. Nothing is printed.
--
-- Run as: lua tests/mudlet_dungeon_spec.lua <path to extracted package lua>
-- tests/test_dungeon_mudlet_map.py extracts the script and calls this.

local target = arg and arg[1]
if not target then
  io.stderr:write("usage: mudlet_dungeon_spec.lua <package.lua>\n")
  os.exit(2)
end

local function permissive()
  return setmetatable({}, {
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
for s, l in pairs(LONG) do SHORT[l] = s end
local function short(direction)
  direction = tostring(direction):lower()
  return SHORT[direction] or direction
end

-- The fake mapper: Mudlet's rules as tests/mudlet_fog_spec.lua keeps them,
-- plus areas (deleteArea takes an id or a name and every room in it;
-- getAreaRooms answers a 0-based list, as Mudlet does).
local rooms, areas, areaNames, nextArea = {}, {}, {}, 1
local printed, centred = {}, nil

function roomExists(id) return rooms[tonumber(id)] ~= nil end
function addRoom(id)
  id = tonumber(id)
  if rooms[id] then return false end
  rooms[id] = { exits = {}, doors = {}, stubs = {}, x = 0, y = 0, z = 0, area = -1,
    name = "", env = 201, char = "" }
  return true
end
function deleteRoom(id)
  id = tonumber(id)
  if not rooms[id] then return nil, "invalid room id" end
  rooms[id] = nil
  for _, room in pairs(rooms) do
    for direction, to in pairs(room.exits) do
      if to == id then room.exits[direction] = nil end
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
  rooms[from].stubs[short(direction)] = nil
  return true
end
function setExitStub(id, direction, status)
  local room = rooms[tonumber(id)]
  if not room then error("setExitStub: roomId doesn't exist") end
  direction = short(direction)
  if status then
    if room.exits[direction] then return end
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
function getRoomsByPosition(area, x, y, z)
  local out, n = {}, 0
  for id, r in pairs(rooms) do
    if r.area == area and r.x == x and r.y == y and r.z == z then out[n] = id n = n + 1 end
  end
  return out
end
function getAreaTable()
  local out = {}
  for name, id in pairs(areas) do out[name] = id end
  return out
end
function addAreaName(name)
  if areas[name] then return nil, "area names may not be duplicated" end
  areas[name] = nextArea
  areaNames[nextArea] = name
  nextArea = nextArea + 1
  return areas[name]
end
function deleteArea(which)
  local id = tonumber(which) or areas[which]
  if not id or not areaNames[id] then return nil, "no such area" end
  for rid, r in pairs(rooms) do if r.area == id then deleteRoom(rid) end end
  areas[areaNames[id]] = nil
  areaNames[id] = nil
  return true
end
function getAreaRooms(id)
  local out, n = {}, 0
  for rid, r in pairs(rooms) do if r.area == id then out[n] = rid n = n + 1 end end
  return out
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
  if tonumber(state) == 0 then room.doors[key] = nil return true end
  room.doors[key] = tonumber(state)
  return true
end
function getDoors(id) return rooms[id] and rooms[id].doors or {} end
function getSpecialExitsSwap() return {} end
function updateMap() end
function centerview(id) centred = id end
function tempTimer() return 1 end
function killTimer() return true end
function cecho(text) printed[#printed + 1] = tostring(text) end
function send() end
function sendGMCP() end
function getMudletHomeDir() return "/nonexistent-toc-dungeon-spec" end
table.save = function() end
table.load = function() end
gmcp = { Char = {}, Room = {} }
tocMudlet = { handlers = {}, ui = {}, fog = {} }

local failures = 0
local function check(name, ok, detail)
  if ok then
    print("  ok   " .. name)
  else
    failures = failures + 1
    print("  FAIL " .. name .. (detail and ("  -- " .. tostring(detail)) or ""))
  end
end

-- What a profile holds before the package starts: the world (room 1 in
-- "Dresden", the warden's hall 39800 in "The Dungeons"), a floor left from
-- a run Mudlet closed in, and a runtime room an older package put in the
-- game's area, with the fog keeping one aside.
local dresden = addAreaName("Dresden")
local dungeons = addAreaName("The Dungeons")
addRoom(1) setRoomArea(1, dresden) setRoomName(1, "The square")
addRoom(39800) setRoomArea(39800, dungeons) setRoomName(39800, "The warden's hall")
setExit(1, 39800, "e")
local stale = addAreaName("Dungeon 3-1")
addRoom(40480) setRoomArea(40480, stale)
addRoom(40005) setRoomArea(40005, dungeons) setExit(39800, 40005, "d")
tocMudlet.fog = { [40007] = { area = "The Dungeons", x = 0, y = 0, z = 0 } }

pcall(assert(loadfile(target)))
-- install() ran as the package loaded.
check("a stale floor's area is swept at start", areas["Dungeon 3-1"] == nil and rooms[40480] == nil)
check("a runtime room an older package mapped is swept", rooms[40005] == nil)
check("and the fog keeps none aside", tocMudlet.fog[40007] == nil)
check("the world stays", rooms[1] ~= nil and rooms[39800] ~= nil and areas["Dresden"] == dresden
  and rooms[1].exits.e == 39800)
check("the package asks for the maps", (function()
  local sent = {}
  sendGMCP = function(text) sent[#sent + 1] = text end
  tocMudlet.subscribe()
  sendGMCP = function() end
  return table.concat(sent, "\n"):find('"Dungeon 1"', 1, true) ~= nil
end)())
printed = {}

-- Arrival: Room.Info puts the entry on its square in the floor's area,
-- then Dungeon.Map holds only it.
gmcp.Room = { Info = { num = 40160, name = "A cold landing", area = "The Dungeons",
  environment = "inside", exits = { e = 40161, n = 40163 }, doors = {},
  map = { area = "Dungeon 7-1", x = 2, y = -3, z = 0 } } }
tocMudlet.onRoomInfo()
gmcp.Dungeon = { Map = { run = 7, floor = 1, floors = 4, name = "The Sunken Crypt",
  area = "Dungeon 7-1", here = 40160, rooms = {
    { num = 40160, name = "A cold landing", x = 2, y = -3, z = 0, environment = "inside",
      kind = "entry", visited = true, exits = { e = 40161, n = 40163 }, doors = {} } } } }
tocMudlet.onDungeonMap()
local floor1 = areas["Dungeon 7-1"]
check("the floor is an area of its own", floor1 ~= nil)
check("the entry is on its square in it", rooms[40160] and rooms[40160].area == floor1
  and rooms[40160].x == 2 and rooms[40160].y == -3)
check("marked as the entry", rooms[40160] and rooms[40160].char == "E")
check("its ways out are unexplored stubs", rooms[40160] and rooms[40160].stubs.e
  and rooms[40160].stubs.n and rooms[40160].exits.e == nil)
check("only the entry is drawn", rooms[40161] == nil and rooms[40163] == nil)
check("the map centres on you", centred == 40160)

-- A step east: the room entered, and the vault its locked door shows.
gmcp.Room = { Info = { num = 40161, name = "A narrow hall", area = "The Dungeons",
  environment = "inside", exits = { w = 40160, s = 40162 }, doors = { s = "locked" },
  map = { area = "Dungeon 7-1", x = 3, y = -3, z = 0 } } }
tocMudlet.onRoomInfo()
gmcp.Dungeon = { Room = { run = 7, floor = 1, area = "Dungeon 7-1", here = 40161, rooms = {
  { num = 40161, name = "A narrow hall", x = 3, y = -3, z = 0, environment = "inside",
    kind = "room", visited = true, exits = { w = 40160, s = 40162 }, doors = { s = "locked" } },
  { num = 40162, name = "A sealed vault", x = 3, y = -4, z = 0, environment = "inside",
    kind = "vault", visited = false } } } }
tocMudlet.onDungeonRoom()
check("the room entered is drawn", rooms[40161] and rooms[40161].area == floor1
  and rooms[40161].x == 3)
check("linked both ways", rooms[40160].exits.e == 40161 and rooms[40161].exits.w == 40160)
check("the vault seen through its door is drawn and marked", rooms[40162]
  and rooms[40162].char == "V" and rooms[40162].area == floor1)
check("entry and vault get distinct special dungeon colors",
  rooms[40160].env == 35 and rooms[40162].env == 37,
  tostring(rooms[40160].env) .. "/" .. tostring(rooms[40162].env))
check("its door is locked on the map", rooms[40161].doors.s == 3)
check("and the way to it linked", rooms[40161].exits.s == 40162)
check("a room seen is not given exits", rooms[40162] and next(rooms[40162].exits) == nil)
check("the north stub stays unexplored", rooms[40160].stubs.n and rooms[40163] == nil)

-- A later message that has the hall as not entered (a room seen, sent only
-- its ways back to rooms entered): it stays entered, with the exits and
-- doors mapped on entering, not the partial set (review, Dec 4, 2026).
gmcp.Dungeon = { Room = { run = 7, floor = 1, area = "Dungeon 7-1", here = 40160, rooms = {
  { num = 40161, name = "A narrow hall", x = 3, y = -3, z = 0, environment = "inside",
    kind = "room", visited = false, exits = { w = 40160 } } } } }
tocMudlet.onDungeonRoom()
local hall = tocMudlet.dungeon.rooms[40161]
check("a room entered stays entered", hall and hall.visited == true)
check("and keeps the exits mapped on entering", hall and hall.exits.s == 40162
  and rooms[40161].exits.s == 40162 and rooms[40161].exits.w == 40160)
check("and its doors", hall and hall.doors.s == "locked" and rooms[40161].doors.s == 3)

-- The fog never takes a dungeon room, whatever Map.Known leaves out.
gmcp.Map = { Known = { part = 1, parts = 1, all = false, rooms = { {1, 1}, {39800, 39800} } } }
tocMudlet.lastRoom = 1
tocMudlet.onMapKnown()
check("dungeon rooms stay through a fog pass", rooms[40160] and rooms[40161] and rooms[40162])
local fogged = false
for id in pairs(tocMudlet.fog) do if id >= 40000 and id <= 59999 then fogged = true end end
check("and none is kept aside", not fogged)
tocMudlet.lastRoom = 40161

-- Notes are refused on a dungeon room: the room is another run's next time.
printed = {}
tocMudlet.noteCommand("treasure here")
check("no note on a dungeon room", (tocMudlet.notes or {})[40161] == nil
  and table.concat(printed):find("made anew", 1, true) ~= nil)
printed = {}

-- Down the stair: floor 1 ends, floor 2 begins.
gmcp.Dungeon = { End = { run = 7, floor = 1, area = "Dungeon 7-1", reason = "floor" } }
tocMudlet.onDungeonEnd()
check("the floor left is deleted whole", areas["Dungeon 7-1"] == nil
  and rooms[40160] == nil and rooms[40161] == nil and rooms[40162] == nil)
check("the world stays", rooms[1] ~= nil and rooms[39800] ~= nil)
check("no floor is held", tocMudlet.dungeon == nil)

gmcp.Dungeon = { Map = { run = 7, floor = 2, floors = 4, name = "The Sunken Crypt",
  area = "Dungeon 7-2", here = 40190, rooms = {
    { num = 40190, name = "Foot of the stair", x = 0, y = 0, z = 0, kind = "entry",
      visited = true, exits = { w = 40191 }, doors = {} } } } }
tocMudlet.onDungeonMap()
check("the next floor is drawn", areas["Dungeon 7-2"] ~= nil and rooms[40190] ~= nil)

-- A map of another floor without an End (a link lost on the stair): the
-- old floor goes.
gmcp.Dungeon = { Map = { run = 8, floor = 1, floors = 4, name = "The Sunken Crypt",
  area = "Dungeon 8-1", here = 40320, rooms = {
    { num = 40320, name = "A cold landing", x = 0, y = 0, z = 0, kind = "entry",
      visited = true, exits = {}, doors = {} } } } }
tocMudlet.onDungeonMap()
check("another floor's map replaces the one held", areas["Dungeon 7-2"] == nil
  and rooms[40190] == nil and areas["Dungeon 8-1"] ~= nil and rooms[40320] ~= nil)

-- The whole floor again (a reconnect): a room the map no longer names goes.
addRoom(40333) setRoomArea(40333, areas["Dungeon 8-1"])
tocMudlet.onDungeonMap()
check("a whole map drops rooms it does not name", rooms[40333] == nil and rooms[40320] ~= nil)

-- A message for an area that is not a dungeon's is ignored.
gmcp.Dungeon = { End = { area = "Dresden" } }
tocMudlet.onDungeonEnd()
check("an End never deletes a world area", areas["Dresden"] == dresden and rooms[1] ~= nil)

-- Closing Mudlet mid-run: the floor never reaches the saved map.
tocMudlet.dungeonSweep(nil, true)
check("the exit sweep leaves no dungeon room", rooms[40320] == nil and areas["Dungeon 8-1"] == nil)
check("and the world", rooms[1] ~= nil and rooms[39800] ~= nil)

check("nothing was printed by the maps", #printed == 0, table.concat(printed))

-- Dungeon.Status (1.5.25): the floor's progress on the strip over the map.
local floorText = ""
tocMudlet.ui.floor = { echo = function(_, text) floorText = text end }
gmcp.Room = { Info = { num = 40401, name = "A bone-strewn hall", area = "The Dungeons",
  environment = "inside", exits = { w = 40400 }, doors = {},
  map = { area = "Dungeon 9-1", x = 1, y = 0, z = 0 } } }
local function floor9()
  gmcp.Dungeon = { Map = { run = 9, floor = 1, floors = 4, name = "The Sunken Crypt",
    area = "Dungeon 9-1", here = 40401, rooms = {
      { num = 40400, name = "A cold landing", x = 0, y = 0, z = 0, kind = "entry",
        visited = true, exits = { e = 40401 }, doors = {} },
      { num = 40401, name = "A bone-strewn hall", x = 1, y = 0, z = 0, kind = "room",
        visited = true, exits = { w = 40400 }, doors = {} } } } }
  tocMudlet.onDungeonMap()
end
floor9()
tocMudlet.onRoomInfo()
gmcp.Dungeon = { Status = { run = 9, floor = 1, floors = 4, level = 12, cleared = 3, total = 11,
  left = 38, stairs = false, complete = false, inside = true } }
tocMudlet.onDungeonStatus()
check("the strip shows the floor's progress", floorText:find("Floor 1/4", 1, true)
  and floorText:find("3/11 cleared", 1, true) and floorText:find("38 min left", 1, true), floorText)
gmcp.Dungeon.Status.stairs = true
tocMudlet.onDungeonStatus()
check("and the stair once open", floorText:find("stair open", 1, true), floorText)

-- A death there: the corpse's room, marked once the floor is back.
local lit, walkedTo = {}, nil
function highlightRoom(id) lit[id] = true end
function unHighlightRoom(id) lit[id] = nil end
function gotoRoom(id) walkedTo = id end
printed = {}
tocMudlet.onDeath()
check("a death says where the corpse lies", table.concat(printed):find("walk corpse", 1, true),
  table.concat(printed))
gmcp.Dungeon = { End = { run = 9, floor = 1, area = "Dungeon 9-1", reason = "left" } }
tocMudlet.onDungeonEnd()
printed = {}
tocMudlet.walkCommand("corpse")
check("walk corpse off the floor says to return", table.concat(printed):find("dungeon return", 1,
  true) and walkedTo == nil, table.concat(printed))
floor9()
check("back on the floor the corpse's room is marked", lit[40401] == true)
tocMudlet.walkCommand("corpse")
check("and walk corpse goes there", walkedTo == 40401)
gmcp.Room.Info = { num = 40400, name = "A cold landing", area = "The Dungeons",
  environment = "inside", exits = { e = 40401 }, doors = {},
  map = { area = "Dungeon 9-1", x = 0, y = 0, z = 0 } }
tocMudlet.onRoomInfo()
gmcp.Room.Info = { num = 40401, name = "A bone-strewn hall", area = "The Dungeons",
  environment = "inside", exits = { w = 40400 }, doors = {},
  map = { area = "Dungeon 9-1", x = 1, y = 0, z = 0 } }
printed = {}
tocMudlet.onRoomInfo()
check("standing on it ends the errand", tocMudlet.corpse == nil and lit[40401] == nil
  and table.concat(printed):find("get all corpse", 1, true), table.concat(printed))
gmcp.Dungeon = { Status = { run = 0, cooldown = 20 } }
tocMudlet.onDungeonStatus()
check("out of the run the strip drops the progress", not floorText:find("cleared", 1, true),
  floorText)
tocMudlet.ui.floor = nil
gmcp.Dungeon = { End = { run = 9, floor = 1, area = "Dungeon 9-1", reason = "ended" } }
tocMudlet.onDungeonEnd()

if failures > 0 then
  print(failures .. " FAILED")
  os.exit(1)
end
print("ALL PASS")
