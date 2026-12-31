-- The dungeon autopilot's brain against made-up GMCP and text
-- (tools/mudlet-autopilot/autopilot.lua). Run: lua tests/autopilot_spec.lua
local root = (arg and arg[0] or ""):match("^(.*)/tests/[^/]*$") or "."
package.path = root .. "/tools/mudlet-autopilot/?.lua;" .. package.path
local AP = require("autopilot")

local failures, count = 0, 0
local function test(name, fn)
  count = count + 1
  local ok, err = pcall(fn)
  if not ok then failures = failures + 1; print("FAIL " .. name .. ": " .. tostring(err)) end
end

local function bot()
  local b = { sent = {}, logs = {}, clock = 1000 }
  b.ap = AP.new({
    send = function(c) b.sent[#b.sent + 1] = c end,
    log = function(m) b.logs[#b.logs + 1] = m end,
    now = function() return b.clock end,
  })
  b.ap.cfg.step_delay = 0
  function b.tick(s) b.clock = b.clock + (s or 1); b.ap:tick() end
  function b.take() local s = b.sent; b.sent = {}; return s end
  function b.room(num, exits, doors)
    b.ap:gmcp("Room.Info", { num = num, exits = exits or {}, doors = doors or {} })
  end
  return b
end

local function has(list, want)
  for _, v in ipairs(list) do if v == want then return true end end
  return false
end
local function eq(a, b, what)
  if a ~= b then error((what or "") .. ": expected " .. tostring(b) .. ", got " .. tostring(a), 2) end
end
local function yes(v, what) if not v then error(what or "expected true", 2) end end

test("walks to the hall from the altar and the death room, recalling when lost", function()
  local b = bot()
  b.ap:command("start")
  b.take()
  b.room(999999)
  b.tick(3)
  yes(has(b.take(), "recall"), "recall when not on the path")
  for _, start in ipairs({ 4207, 4216 }) do
    b.room(start); b.tick(5)
    eq(b.take()[1], b.ap.cfg.to_hall[start], "the table's step from " .. start)
  end
  yes(b.ap.cfg.to_hall[4207] and b.ap.cfg.to_hall[4216], "altar and death room covered")
end)

test("a death whose run-left message comes first still finds the corpse", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 3, floor = 1, floors = 4, rooms = {} })
  b.ap.shrine_done = true
  b.room(40001, { e = 40002 })
  b.room(40002, { w = 40001 })
  b.ap:gmcp("Dungeon.End", { run = 3, floor = 1, reason = "left" })
  b.room(4216)
  b.ap:line("You have been KILLED!!")
  b.take()
  b.tick(4)
  local s = b.take()
  eq(s[1], "stand"); eq(s[2], "dungeon return")
  b.ap:line("Stand up and stop fighting first.")
  yes(has(b.take(), "stand"), "stands when told to")
  b.tick(6)
  yes(has(b.take(), "dungeon return"), "tries again")
  b.ap:gmcp("Dungeon.Map", { run = 3, floor = 1, floors = 4, rooms = {} })
  b.room(40001, { e = 40002 })
  b.tick(6)
  eq(b.take()[1], "e", "back toward the corpse")
end)

test("a run that really ended is forgotten outside", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 4, floor = 1, floors = 4, rooms = {} })
  b.room(40001, {})
  b.ap:gmcp("Dungeon.End", { run = 4, floor = 1, reason = "ended" })
  b.room(39800)
  b.take()
  b.tick(6)
  eq(b.ap.in_run, false); eq(next(b.ap.rooms), nil, "floor forgotten")
  yes(has(b.take(), "dungeon"), "asks DUNGEON in the hall")
end)

test("gives up after recall never lands on the path", function()
  local b = bot()
  b.ap:command("start")
  b.room(999999)
  for _ = 1, 6 do b.tick(5) end
  eq(b.ap.running, false, "stopped")
end)

test("asks DUNGEON, waits out the cooldown asleep, then starts", function()
  local b = bot()
  b.ap:command("start")
  b.room(39800)
  b.take()
  b.tick(5)
  yes(has(b.take(), "dungeon"), "asks first")
  b.ap:line("You are not in a dungeon.  You may start another in 3 minutes.")
  b.tick(5)
  yes(has(b.take(), "sleep"), "sleeps while waiting")
  b.ap:gmcp("Char.Vitals", { hp = 100, maxhp = 100, mana = 50, maxmana = 50 })
  b.tick(60)
  yes(not has(b.take(), "wake"), "stays asleep through the cooldown")
  b.tick(200)
  yes(has(b.take(), "wake"), "wakes when the wait is over")
  b.tick(5)
  yes(has(b.take(), "dungeon"), "asks again")
  b.ap:line("You are not in a dungeon.  DUNGEON START in Hollis Vane's hall begins one (HELP DUNGEON).")
  b.tick(2)
  yes(has(b.take(), "dungeon start"), "starts")
end)

test("explores breadth-first, opens closed doors, skips locked ones and stairs", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 1, floors = 4, rooms = {
    { num = 40001, kind = "entry" } } })
  b.ap:line("There is no shrine here.")
  b.room(40001, { e = 40002, s = 40003, d = 40009 }, { s = "locked" })
  b.take()
  b.tick(2)
  eq(b.take()[1], "e", "the only open way that is not locked or down")
  b.room(40002, { w = 40001, n = 40004 }, { n = "closed" })
  b.tick(2)
  local s = b.take()
  eq(s[1], "open north"); eq(s[2], "n")
end)

test("attacks FOE, and leaves a room of friends alone", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 1, floors = 4, rooms = {} })
  b.ap.shrine_done = true
  b.room(40001, { e = 40002 })
  b.ap:gmcp("Room.Chars", { chars = { { name = "a ghoul", npc = true } } })
  b.take()
  b.tick(2)
  eq(b.take()[1], "kill foe")
  b.ap:line("They aren't here.")
  b.tick(2)
  eq(b.take()[1], "e", "moves on once the room answers not here")
end)

test("rests in the Healing Room and wakes mended", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 1, floors = 4, rooms = {
    { num = 40002, kind = "healing" } } })
  b.ap.shrine_done = true
  b.room(40002, { w = 40001 })
  b.room(40001, { e = 40002 })
  b.ap:gmcp("Char.Vitals", { hp = 30, maxhp = 100, mana = 80, maxmana = 100 })
  b.take()
  b.tick(2)
  eq(b.take()[1], "e", "to the healing room")
  b.room(40002, { w = 40001 })
  b.tick(2)
  yes(has(b.take(), "sleep"), "sleeps there")
  b.ap:gmcp("Char.Vitals", { hp = 99, maxhp = 100, mana = 99, maxmana = 100 })
  b.tick(3)
  yes(has(b.take(), "wake"), "wakes mended")
end)

test("hurt with no Healing Room found: looks near the entry, then sleeps there", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 1, floors = 4, rooms = {
    { num = 40000, kind = "entry" } } })
  b.ap.shrine_done = true
  -- Entry 40000 (unentered rooms east and north of it); we stand two rooms
  -- away, at 40005, whose own way on (40006) is far from the entry.
  b.room(40000, { e = 40001, n = 40003, s = 40004 })
  b.room(40004, { n = 40000, s = 40005 })
  b.room(40005, { n = 40004, s = 40006 })
  b.ap:gmcp("Char.Vitals", { hp = 45, maxhp = 100, mana = 80, maxmana = 100 })
  b.take()
  b.tick(2)
  eq(b.take()[1], "n", "back toward the entry, not on to 40006")
  b.room(40004, { n = 40000, s = 40005 })
  b.tick(2)
  eq(b.take()[1], "n")
  b.room(40000, { e = 40001, n = 40003, s = 40004 })
  b.tick(2)
  eq(b.take()[1], "e", "into the nearest room unentered")
  b.ap:gmcp("Dungeon.Room", { run = 1, floor = 1, rooms = { { num = 40001, kind = "healing" } } })
  b.room(40001, { w = 40000 })
  b.tick(2)
  yes(has(b.take(), "sleep"), "sleeps in the Healing Room found")
end)

test("too hurt to look: sleeps where it stands", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 1, floors = 4, rooms = {
    { num = 40000, kind = "entry" } } })
  b.ap.shrine_done = true
  b.room(40000, { e = 40001 })
  b.ap:gmcp("Char.Vitals", { hp = 25, maxhp = 100, mana = 80, maxmana = 100 })
  b.take()
  b.tick(2)
  yes(has(b.take(), "sleep"), "sleeps on the spot")
end)

test("a death: DUNGEON RETURN, back to the corpse, loot and wear", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 7, floor = 2, floors = 4, rooms = {} })
  b.ap.shrine_done = true
  b.room(40001, { e = 40002 })
  b.room(40002, { w = 40001 })
  b.ap:line("You have been KILLED!!")
  b.ap:gmcp("Dungeon.End", { run = 7, floor = 2, reason = "left" })
  b.room(4207)
  b.take()
  b.tick(4)
  yes(has(b.take(), "dungeon return"), "returns")
  b.ap:gmcp("Dungeon.Map", { run = 7, floor = 2, floors = 4, rooms = {} })
  b.room(40001, { e = 40002 })
  b.tick(5)
  eq(b.take()[1], "e", "walks back to where it fell")
  b.room(40002, { w = 40001 })
  b.tick(2)
  local s = b.take()
  yes(has(s, "get all corpse") and has(s, "wear all"), "loots the corpse")
end)

test("floor walked: to the stair and down; the boss slain: leave", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 1, floors = 2, rooms = {
    { num = 40002, kind = "stairs" } } })
  b.ap.shrine_done = true
  b.room(40002, { w = 40001, d = 40100 })
  b.room(40001, { e = 40002 })
  b.take()
  b.tick(2)
  eq(b.take()[1], "e", "to the stair")
  b.room(40002, { w = 40001, d = 40100 })
  b.tick(2)
  eq(b.take()[1], "d", "down")
  b.ap:gmcp("Dungeon.End", { run = 1, floor = 1, reason = "floor" })
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 2, floors = 2, rooms = {} })
  b.room(40100, {})
  b.ap:gmcp("Char.Target", { fighting = true })
  b.ap:gmcp("Char.Target", { fighting = false })
  yes(has(b.take(), "dungeon"), "asks after a fight on the boss's floor")
  b.ap:line("The boss is slain: DUNGEON LEAVE goes home.")
  b.tick(2)
  yes(has(b.take(), "dungeon leave"), "leaves")
  b.ap:gmcp("Dungeon.End", { run = 1, floor = 2, reason = "left" })
  eq(b.ap.runs, 1, "a run counted")
end)

test("wears a dungeon upgrade it is told about", function()
  local b = bot()
  b.ap:command("start")
  b.take()
  b.ap:line("Found for you: Hollowbite, a broadsword.")
  b.ap:line("You get 2 copper coins from the corpse of a ghoul.")
  b.ap:line("Upgrade: +118% damage per round over a sub issue sword.")
  eq(b.take()[1], "wear 'hollowbite broadsword'", "coins between the piece and its line")
  b.ap:line("You get a pair of iron greaves from the corpse of a bandit.")
  b.ap:line("Upgrade: +3 armor over nothing.")
  eq(b.take()[1], "wear 'iron greaves'")
  b.ap:line("You get a pair of grim gauntlets of the bear from the corpse of a boss.")
  b.ap:line("Upgrade: +12% armor over fine gauntlets.")
  eq(b.take()[1], "wear 'grim gauntlets bear'", "uses full keywords, not just trailing 'bear'")
end)

test("stops rather than spamming when it never hears where it is", function()
  local b = bot()
  b.ap:command("start")
  for _ = 1, 5 do b.tick(4) end
  eq(b.ap.running, false)
  local looks = 0
  for _, c in ipairs(b.sent) do if c == "look" then looks = looks + 1 end end
  eq(looks, 0, "no LOOK spam")
end)

test("a new floor in the game's order: Room.Info, then Dungeon.End, then Dungeon.Map", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 2, floor = 1, floors = 4, rooms = { { num = 40002, kind = "stairs" } } })
  b.ap.shrine_done = true
  b.room(40002, { d = 40100 })
  b.room(40100, { e = 40101 })
  b.ap:gmcp("Dungeon.End", { run = 2, floor = 1, reason = "floor" })
  b.ap:gmcp("Dungeon.Map", { run = 2, floor = 2, floors = 4, rooms = { { num = 40100, kind = "entry" } } })
  b.ap.shrine_done = true
  yes(b.ap.rooms[40100] and not b.ap.rooms[40002], "the arrival room kept, the old floor gone")
  b.take()
  b.tick(2)
  eq(b.take()[1], "e", "explores the new floor")
end)

test("flees when hurt badly in a fight", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Char.Vitals", { hp = 10, maxhp = 100 })
  b.ap:gmcp("Char.Target", { fighting = true })
  b.take()
  b.tick(2)
  eq(b.take()[1], "flee")
end)

test("a thief opens with backstab, and falls back to KILL FOE when refused", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Char.Status", { name = "Zthief", class = "Thief" })
  b.ap:gmcp("Dungeon.Map", { run = 5, floor = 1, floors = 4, rooms = {} })
  b.ap.shrine_done = true
  b.room(40001, {})
  b.ap:gmcp("Room.Chars", { chars = { { name = "a ghoul", npc = true } } })
  b.take()
  b.tick(2)
  eq(b.take()[1], "backstab foe", "the opener")
  b.ap:line("You need to wield a weapon to backstab.")
  b.tick(0.25)
  eq(b.take()[1], "kill foe", "plain attack once refused")
  b.ap:command("opener none")
  b.ap:gmcp("Room.Chars", { chars = { { name = "a wight", npc = true } } })
  b.tick(5)
  eq(b.take()[1], "kill foe", "AP OPENER NONE")
  b.ap:command("opener bash")
  b.ap:gmcp("Room.Chars", { chars = { { name = "a wraith", npc = true } } })
  b.tick(5)
  eq(b.take()[1], "bash foe", "AP OPENER <command>")
end)

test("a warrior attacks with KILL FOE by default", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Char.Status", { name = "Zwar", class = "warrior" })
  b.ap:gmcp("Dungeon.Map", { run = 5, floor = 1, floors = 4, rooms = {} })
  b.ap.shrine_done = true
  b.room(40001, {})
  b.ap:gmcp("Room.Chars", { chars = { { name = "a ghoul", npc = true } } })
  b.take()
  b.tick(2)
  eq(b.take()[1], "kill foe")
end)

test("DUNGEON SHRINE first on a new floor, before Dungeon.Map; never in Hard", function()
  for _, mode in ipairs({ "", "hard" }) do
    local b = bot()
    b.ap:command("start " .. mode)
    b.ap:gmcp("Dungeon.Map", { run = 6, floor = 1, floors = 4, rooms = { { num = 40002, kind = "stairs" } } })
    b.ap.shrine_done = true
    b.room(40002, { d = 40100 })
    b.room(40100, { e = 40101 })
    b.ap:gmcp("Dungeon.End", { run = 6, floor = 1, reason = "floor" })
    b.take()
    b.tick(2)
    local first = b.take()[1]
    if mode == "" then
      eq(first, "dungeon shrine", "Normal: the ward before the first move")
      b.ap:line("There is no shrine here.")
      b.tick(2)
      eq(b.take()[1], "e", "then explores")
    else
      eq(first, "e", "Hard has no ward")
    end
  end
end)

test("a cleared floor goes straight to the stair, and a sweep keeps the map", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 7, floor = 1, floors = 4, rooms = { { num = 40002, kind = "stairs" } } })
  b.ap.shrine_done = true
  -- 40002 (stair) - 40001 - 40003 - 40004, and 40004 has an unwalked exit.
  b.room(40002, { e = 40001, d = 40100 })
  b.room(40001, { w = 40002, e = 40003 })
  b.room(40003, { w = 40001, e = 40004 })
  b.room(40004, { w = 40003, n = 40009 })
  b.take()
  b.tick(2)
  eq(b.take()[1], "n", "explores while foes are left")
  b.ap.waiting = nil
  b.ap:line("The Echoing Deep, floor 1 of 4 at level 12 (6/6 cleared), 90 min left.")
  b.tick(2)
  eq(b.take()[1], "w", "cleared: back toward the stair, not the unwalked exit")
  -- A guardian still stands: after a short wait the floor is walked again,
  -- with the map kept, so the stair stays a known way off.
  local c = bot()
  c.ap:command("start")
  c.ap:gmcp("Dungeon.Map", { run = 8, floor = 1, floors = 4, rooms = { { num = 40002, kind = "stairs" } } })
  c.ap.shrine_done = true
  c.room(40001, { e = 40002 })
  c.room(40002, { w = 40001, d = 40100 })
  c.take()
  c.tick(2)
  eq(c.take()[1], "d", "tries the stair")
  c.ap:line("The stair's guardian still stands.")
  c.tick(2); c.tick(11)
  local s = c.take()
  yes(has(s, "dungeon"), "asks DUNGEON when it sweeps")
  yes(c.ap.rooms[40001] and c.ap.swept == 1, "map kept through the sweep")
  c.tick(2)
  eq(c.take()[1], "w", "walks the floor again")
end)

test("turns AUTOLOOT and AUTOGOLD on only when AUTOLIST says they are off", function()
  local b = bot()
  b.ap:command("start")
  local s = b.take()
  yes(has(s, "autolist") and not has(s, "autoloot") and not has(s, "autogold"), "asks first")
  b.ap:line("autogold       ON")
  b.ap:line("autoloot       OFF")
  s = b.take()
  eq(#s, 1); eq(s[1], "autoloot")
  b.ap:line("Autolooting removed.")
  eq(#b.take(), 0, "never toggles back on its own")
end)

test("two foes at once below 35% hp (with no draught): flees, then rests", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 9, floor = 2, floors = 4, rooms = {} })
  b.ap.shrine_done = true
  b.room(40016, { w = 40015 })
  b.ap:gmcp("Char.Vitals", { hp = 30, maxhp = 100, mana = 100, maxmana = 100 })
  b.ap:gmcp("Room.Chars", { chars = { { name = "a swashbuckler", npc = true, fighting = true },
                                     { name = "a goblin captain", npc = true, fighting = true } } })
  b.ap:gmcp("Char.Target", { fighting = true })
  b.take()
  b.tick(2)
  eq(b.take()[1], "flee")
  b.ap:gmcp("Char.Target", { fighting = false })
  b.room(40015, { e = 40016 })
  b.ap:gmcp("Room.Chars", { chars = {} })
  b.tick(3)
  yes(has(b.take(), "sleep"), "rests after the retreat")
  b.ap:gmcp("Char.Vitals", { hp = 99, maxhp = 100 })
  b.tick(3)
  yes(has(b.take(), "wake"), "wakes mended")
  eq(b.ap.need_rest, false)
end)

-- SPELLS' rows as skills.c writes them: "%-18s  %3d mana  ", two a row.
local function spell_rows(b, rows)
  for _, r in ipairs(rows) do
    local line = r.level and string.format("Level %2d: ", r.level) or "          "
    for _, sp in ipairs(r) do
      line = line .. string.format("%-18s  ", sp[1])
          .. (sp[2] and string.format("%3d mana  ", sp[2]) or "n/a      ")
    end
    b.ap:line(line)
  end
end

local function mage()
  local b = bot()
  b.ap:command("start")
  yes(has(b.take(), "spells"), "AP START reads SPELLS")
  b.ap:gmcp("Char.Status", { name = "Zmage", class = "mage" })
  spell_rows(b, {
    { level = 1, { "magic missile", 15 }, { "ventriloquate", 15 } },
    { level = 2, { "cure light", 10 } },
    { level = 3, { "armor", 10 } },
    { level = 7, { "burning hands", 20 } },
    { { "chill touch", 14 } },                  -- a second row of level 7
    { level = 20, { "shield", nil } },          -- not reached: n/a
  })
  b.ap:gmcp("Char.Vitals", { hp = 100, maxhp = 100, mana = 100, maxmana = 100 })
  b.ap:gmcp("Dungeon.Map", { run = 7, floor = 1, floors = 4, rooms = {} })
  b.ap.shrine_done = true
  b.room(40001, {})
  return b
end

test("SPELLS rows: names, costs and levels, n/a skipped, other text left alone", function()
  local b = mage()
  eq(b.ap.spells["magic missile"].mana, 15, "cost")
  eq(b.ap.spells["chill touch"].level, 7, "a second row keeps its level")
  eq(b.ap.spells["shield"], nil, "n/a is not castable")
  eq(b.ap.spells["ventriloquate"].level, 1)
  local b2 = bot()
  b2.ap:command("start")
  b2.ap:line("You are hungry.")
  yes(b2.ap.hungry, "a line during SPELLS still reaches the rest")
end)

test("a mage opens with its best spell, casts in the fight, and melees when dry", function()
  local b = mage()
  b.ap:gmcp("Char.Affects", { affects = { { name = "armor" } } })
  b.ap:gmcp("Room.Chars", { chars = { { name = "a ghoul", npc = true } } })
  b.take()
  b.tick(2)
  eq(b.take()[1], "cast 'burning hands' foe", "the highest level affordable")
  b.ap:gmcp("Char.Target", { fighting = true })
  b.ap:gmcp("Char.Vitals", { hp = 90, maxhp = 100, mana = 16, maxmana = 100 })
  b.tick(3)
  eq(b.take()[1], "cast 'chill touch'", "a cheaper one when short")
  b.ap:gmcp("Char.Vitals", { hp = 40, maxhp = 100, mana = 16, maxmana = 100 })
  b.tick(3)
  eq(b.take()[1], "cast 'cure light'", "a cure when hurt")
  b.ap:gmcp("Char.Vitals", { hp = 90, maxhp = 100, mana = 5, maxmana = 100 })
  b.tick(3)
  eq(#b.take(), 0, "out of mana: plain attacks")
  b.ap:gmcp("Char.Target", { fighting = false })
  b.ap:gmcp("Room.Chars", { chars = { { name = "a wight", npc = true } } })
  b.take()
  b.tick(3)
  eq(b.take()[1], "kill foe", "no opener without mana")
end)

test("a refused cast falls back to KILL FOE; AP CAST OFF stops casting", function()
  local b = mage()
  b.ap:gmcp("Char.Affects", { affects = { { name = "armor" } } })
  b.ap:gmcp("Room.Chars", { chars = { { name = "a ghoul", npc = true } } })
  b.take()
  b.tick(2)
  eq(b.take()[1], "cast 'burning hands' foe")
  b.ap:line("You don't have enough mana.")
  b.tick(0.25)
  eq(b.take()[1], "kill foe", "refused: plain attack")
  b.clock = b.clock + 20
  b.ap:command("cast off")
  b.ap:gmcp("Room.Chars", { chars = { { name = "a wight", npc = true } } })
  b.take()
  b.tick(5)
  eq(b.take()[1], "kill foe", "AP CAST OFF")
end)

test("between fights a mage puts a worn-off buff back up, once", function()
  local b = mage()
  b.room(40001, { e = 40002 })
  b.ap:gmcp("Room.Chars", { chars = {} })
  b.ap:gmcp("Char.Affects", { affects = {} })
  b.take()
  b.tick(2)
  eq(b.take()[1], "cast 'armor'", "armor gone: cast it")
  b.tick(3)
  yes(not has(b.take(), "cast 'armor'"), "not again straight away")
  b.ap:gmcp("Char.Affects", { affects = { { name = "armor" } } })
  b.clock = b.clock + 60
  b.tick(3)
  yes(not has(b.take(), "cast 'armor'"), "not while it holds")
  b.ap:line("You raise a level!!  Your gain is: 10/110 hp")
  yes(has(b.take(), "spells"), "a new level reads SPELLS again")
end)

test("a big ADVANCE reads SPELLS once while running, and never when stopped", function()
  local b = bot()
  for _ = 1, 68 do b.ap:line("You raise a level!!  Your gain is: 10/110 hp") end
  yes(not has(b.take(), "spells"), "stopped: no SPELLS at all")
  b.ap:start()
  b.take()
  local n = 0
  for _ = 1, 68 do b.ap:line("You raise a level!!  Your gain is: 10/110 hp") end
  for _, c in ipairs(b.take()) do if c == "spells" then n = n + 1 end end
  eq(n, 0, "start just read SPELLS: none until that read is done")
  b.clock = b.clock + 10
  for _ = 1, 68 do b.ap:line("You raise a level!!  Your gain is: 10/110 hp") end
  n = 0
  for _, c in ipairs(b.take()) do if c == "spells" then n = n + 1 end end
  eq(n, 1, "later: one SPELLS for the lot")
end)

test("picks the most damaging spell rather than the highest learned level", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { class = "Mage", level = 35 })
  b.ap:gmcp("Char.Vitals", { hp = 300, maxhp = 300, mana = 400, maxmana = 400 })
  spell_rows(b, {
    { level = 20, { "lightning bolt", 15 } },
    { level = 28, { "acid blast", 20 } },
    { level = 32, { "geyser", 25 }, { "blizzard", 30 } },
    { level = 35, { "water burst", 18 }, { "vortex", 25 } },
  })
  eq(b.ap:attack_spell(), "acid blast", "acid blast beats higher-level water burst / vortex / geyser")
  -- Drop mana below acid blast (20): should pick lightning bolt (15) over water burst (18).
  b.ap:gmcp("Char.Vitals", { hp = 300, maxhp = 300, mana = 18, maxmana = 400 })
  eq(b.ap:attack_spell(), "lightning bolt", "mage lightning bolt beats water burst")

  -- Cleric: flamestrike (cleric full dice) beats higher-level harm (capped at 100).
  local c = bot()
  c.ap:start()
  c.ap:gmcp("Char.Status", { class = "Cleric", level = 35 })
  c.ap:gmcp("Char.Vitals", { hp = 300, maxhp = 300, mana = 400, maxmana = 400 })
  spell_rows(c, {
    { level = 20, { "flamestrike", 20 } },
    { level = 23, { "harm", 35 } },
    { level = 30, { "spiritual hammer", 20 } },
  })
  eq(c.ap:attack_spell(), "flamestrike", "cleric flamestrike beats harm at level 35")
end)

test("missing water, daylight, or hammer blocks that spell and falls back immediately", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { class = "Cleric", level = 20 })
  b.ap:gmcp("Char.Vitals", { hp = 200, maxhp = 200, mana = 200, maxmana = 200 })
  b.ap:gmcp("Char.Target", { fighting = true })
  spell_rows(b, {
    { level = 10, { "water burst", 15 }, { "cause serious", 12 } },
    { level = 18, { "sunray", 20 }, { "geyser", 25 } },
  })
  b.take()
  eq(b.ap:attack_spell(), "geyser", "geyser highest at lv20")
  b.tick(2)
  eq(b.take()[1], "cast 'geyser'")
  b.ap:line("You need a carried water container holding at least 45 units.")
  eq(b.ap:attack_spell(), "sunray", "geyser blocked: falls back to sunray")
  b.tick(0.25)
  eq(b.take()[1], "cast 'sunray'", "immediate fallback cast without waiting full combat_every")
  b.ap:line("There isn't enough light to use this spell.")
  eq(b.ap:attack_spell(), "water burst", "sunray blocked: tries water burst")
  b.tick(0.25)
  eq(b.take()[1], "cast 'water burst'")
  b.ap:line("You need a carried water container holding at least 20 units.")
  eq(b.ap:attack_spell(), "cause serious", "water burst blocked: falls back to cause serious")
end)

test("prefers prerequisite-free spells on a damage tie (vortex over geyser)", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { class = "Mage", level = 25 })
  b.ap:gmcp("Char.Vitals", { hp = 200, maxhp = 200, mana = 200, maxmana = 200 })
  spell_rows(b, {
    { level = 25, { "geyser", 25 }, { "vortex", 25 } },
  })
  eq(b.ap:attack_spell(), "vortex", "vortex ties geyser on damage with no water requirement")
end)

test("eats endless snack pack and drinks endless water jug when hungry, thirsty, or refused sleep", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Items", {
    inventory = {
      { name = "an endless snack pack" },
      { name = "an endless water jug" },
    },
  })
  b.room(39800, {})
  b.ap:gmcp("Char.Vitals", { hp = 50, maxhp = 100, mana = 100, maxmana = 100 })
  b.ap:line("You may start another in 10 minutes.")
  b.take()
  b.tick(2)
  yes(has(b.take(), "sleep"), "sleeps in the hall during cooldown")
  b.ap:line("You are too hungry to sleep. Eat something first.")
  yes(not b.ap.sleeping, "sleep refusal clears sleeping flag")
  b.tick(0.25)
  local cmds = b.take()
  yes(has(cmds, "eat snack"), "eats endless snack pack")
  b.tick(1.5)
  yes(has(b.take(), "sleep"), "retries sleep after eating")
  b.ap:line("You are too thirsty to sleep. Drink something first.")
  yes(not b.ap.sleeping, "thirst sleep refusal clears sleeping flag")
  b.tick(0.25)
  cmds = b.take()
  yes(has(cmds, "drink jug"), "drinks endless water jug")
  b.tick(1.5)
  yes(has(b.take(), "sleep"), "retries sleep after drinking")

  -- Combined starvation/thirst tick waking the sleeper up.
  b.ap:line("Your stomach cramps with hunger -- you need to eat. Your mouth is dry with thirst -- you need to drink.")
  b.ap:line("Hunger gnaws you awake.")
  yes(not b.ap.sleeping, "hunger wake clears sleeping flag")
  yes(b.ap.hungry and b.ap.thirsty, "detects both hunger and thirst on the same line")
  b.tick(0.25)
  cmds = b.take()
  yes(has(cmds, "eat snack") and has(cmds, "drink jug"), "eats snack and drinks jug immediately")
end)

test("quaffs healing and mana draughts instead of sleeping when low", function()
  local b = mage()
  b.ap:gmcp("Char.Items", {
    inventory = {
      { name = "a strong healing draught" },
      { name = "a mana draught" },
    },
  })
  b.ap:gmcp("Char.Vitals", { hp = 40, maxhp = 100, mana = 100, maxmana = 100 })
  b.take()
  b.tick(2)
  local cmds = b.take()
  yes(has(cmds, "quaff healing"), "quaffs healing draught instead of sleeping")
  yes(not has(cmds, "sleep"), "does not sleep while a healing draught is available")

  b.ap:gmcp("Char.Vitals", { hp = 100, maxhp = 100, mana = 15, maxmana = 100 })
  b.tick(2)
  cmds = b.take()
  yes(has(cmds, "quaff mana"), "quaffs mana draught instead of sleeping")
  yes(not has(cmds, "sleep"), "does not sleep while a mana draught is available")

  -- With draughts spent and still low on mana, falls back to sleeping.
  b.tick(2)
  yes(has(b.take(), "sleep"), "sleeps once draughts are gone")
end)

test("picks up vault key, unlocks locked vault doors, and loots dungeon chests", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 2, floor = 1, floors = 4, rooms = {
    { num = 40001, kind = "entry" },
  } })
  b.ap:line("There is no shrine here.")
  b.ap:gmcp("Char.Vitals", { hp = 100, maxhp = 100, mana = 100, maxmana = 100 })
  b.room(40001, { e = 40002 }, { e = "locked" })
  b.ap:line("A tarnished vault key lies here.")
  b.take()

  -- First picks up the vault key from the floor.
  b.tick(2)
  eq(b.take()[1], "get key", "picks up tarnished vault key")
  b.ap:line("You get a tarnished vault key.")

  -- Now unlocks, opens, and enters the locked vault door.
  b.tick(2)
  local cmds = b.take()
  eq(cmds[1], "unlock east", "unlocks locked vault door")
  eq(cmds[2], "open east", "opens vault door")
  eq(cmds[3], "e", "steps into the vault")

  -- Inside the vault, unlocks, opens, and loots the iron-bound chest.
  b.room(40002, { w = 40001 })
  b.ap:line("An iron-bound chest sits in the middle of the floor.")
  b.tick(2)
  cmds = b.take()
  eq(cmds[1], "unlock chest", "unlocks dungeon chest")
  eq(cmds[2], "open chest", "opens dungeon chest")
  eq(cmds[3], "get all chest", "loots dungeon chest")
end)

test("remembers the healing room from room text or Dungeon.Room and walks back to sleep there", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 3, floor = 1, floors = 4, rooms = {
    { num = 40001, kind = "entry" },
  } })
  b.ap:line("There is no shrine here.")
  b.ap:gmcp("Char.Vitals", { hp = 100, maxhp = 100, mana = 100, maxmana = 100 })
  -- Walk entry -> healing room (spotted via text) -> deeper room.
  b.room(40001, { e = 40002 })
  b.room(40002, { w = 40001, e = 40003 })
  b.ap:line("This is a healing room.  Nothing is placed to hunt here.")
  b.room(40003, { w = 40002, e = 40004 })
  b.room(40004, { w = 40003 })
  b.take()

  -- Now hurt with no draughts: walks west -> west back to 40002, then sleeps there.
  b.ap:gmcp("Char.Vitals", { hp = 35, maxhp = 100, mana = 100, maxmana = 100 })
  b.tick(2)
  eq(b.take()[1], "w", "step 1 back toward healing room")
  b.room(40003, { w = 40002, e = 40004 })
  b.tick(2)
  eq(b.take()[1], "w", "step 2 into healing room")
  b.room(40002, { w = 40001, e = 40003 })
  b.tick(2)
  yes(has(b.take(), "sleep"), "sleeps once back in the healing room")
end)

test("picks up loose floor gear and draughts and wears floor upgrades", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 4, floor = 1, floors = 4, rooms = {
    { num = 40001, kind = "entry" },
  } })
  b.ap:line("There is no shrine here.")
  b.ap:gmcp("Char.Vitals", { hp = 100, maxhp = 100, mana = 100, maxmana = 100 })
  b.room(40001, { e = 40002 })
  b.ap:line("     A strong healing draught lies here.")
  b.ap:line("     A rare iron helm lies here.")
  b.take()

  b.tick(2)
  eq(b.take()[1], "get all", "picks up loose floor loot")
  b.ap:line("You get a rare iron helm.")
  b.ap:line("Upgrade: a rare iron helm (+3 armor).")
  yes(has(b.take(), "wear 'rare iron helm'"), "wears upgrade picked up from the floor")

  -- Does not loop get all in the same room.
  b.tick(2)
  eq(b.take()[1], "e", "moves on after looting the floor once")
end)

test("salvages unworn magic-or-lower gear in the hall before starting and after finishing", function()
  local b = bot()
  b.ap:command("start")
  b.room(39800)
  b.take()
  b.tick(5)
  local cmds = b.take()
  yes(has(cmds, "salvage magic all"), "salvages magic and lower in the hall before starting")

  -- Second tick in the same hall visit does not spam salvage.
  b.tick(5)
  yes(not has(b.take(), "salvage magic all"), "only salvages once per hall visit")

  -- After finishing a run and returning to the hall, salvages again.
  b.ap:gmcp("Dungeon.Map", { run = 5, floor = 4, floors = 4, rooms = {} })
  b.room(40010, {})
  b.ap:line("The boss is slain: DUNGEON LEAVE goes home.")
  b.ap:gmcp("Dungeon.End", { run = 5, floor = 4, reason = "leave" })
  b.room(39800)
  b.take()
  b.tick(5)
  yes(has(b.take(), "salvage magic all"), "salvages again after finishing a dungeon")
end)

test("recognizes shaft of pale light immediately and leaves the dungeon", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Dungeon.Map", { run = 9, floor = 4, floors = 4, rooms = {} })
  b.room(40050, { n = 40051 })
  b.take()
  b.ap:line("A shaft of pale light falls from far above: the way home is open.  DUNGEON LEAVE.")
  b.tick(1)
  yes(has(b.take(), "dungeon leave"), "immediately leaves when pale light appears")
end)

test("climb mode steps up on win, steps back on 2 deaths, and retries after leveling", function()
  local b = bot()
  b.ap:command("start climb")
  b.ap:gmcp("Char.Status", { level = 10, class = "warrior" })
  eq(b.ap.cfg.start_cmd, "dungeon start", "starts at normal")

  -- Beat Normal -> steps up to Hard.
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 4, floors = 4, rooms = {} })
  b.room(40010, {})
  b.ap:line("A shaft of pale light falls from far above: the way home is open.  DUNGEON LEAVE.")
  b.ap:gmcp("Dungeon.End", { run = 1, floor = 4, reason = "leave" })
  eq(b.ap.cfg.start_cmd, "dungeon start hard", "beat normal -> hard")
  eq(b.ap.best_beaten, 1, "best beaten = normal")

  -- Beat Hard -> steps up to Nightmare 1.
  b.ap:gmcp("Dungeon.Map", { run = 2, floor = 5, floors = 5, rooms = {} })
  b.room(40020, {})
  b.ap:line("A shaft of pale light falls from far above: the way home is open.  DUNGEON LEAVE.")
  b.ap:gmcp("Dungeon.End", { run = 2, floor = 5, reason = "leave" })
  eq(b.ap.cfg.start_cmd, "dungeon start nightmare 1", "beat hard -> nightmare 1")
  eq(b.ap.best_beaten, 2, "best beaten = hard")

  -- Nightmare 1 too hard: 2 deaths -> recovers corpse then leaves and steps back to Hard.
  b.ap:gmcp("Dungeon.Map", { run = 3, floor = 1, floors = 5, rooms = {} })
  b.room(40030, {})
  b.ap:line("You have been KILLED!!")
  eq(b.ap.abandon_run, false, "1 death keeps trying")
  b.ap.dead = false
  b.ap.corpse_room = nil
  b.ap:line("You have been KILLED!!")
  eq(b.ap.abandon_run, true, "2nd death flags abandon_run")
  b.ap.dead = false
  b.ap.corpse_room = nil
  b.take()
  b.tick(5)
  yes(has(b.take(), "dungeon leave"), "leaves too-hard dungeon after corpse recovered")
  b.ap:gmcp("Dungeon.End", { run = 3, floor = 1, reason = "leave" })
  b.room(39800, {})
  b.tick(5)
  eq(b.ap.cfg.start_cmd, "dungeon start hard", "steps back to last beaten (hard)")

  -- After gaining 2 levels and beating Hard, retries Nightmare 1.
  b.ap:gmcp("Char.Status", { level = 12, class = "warrior" })
  b.ap:gmcp("Dungeon.Map", { run = 4, floor = 5, floors = 5, rooms = {} })
  b.room(40040, {})
  b.ap:line("A shaft of pale light falls from far above: the way home is open.  DUNGEON LEAVE.")
  b.ap:gmcp("Dungeon.End", { run = 4, floor = 5, reason = "leave" })
  eq(b.ap.cfg.start_cmd, "dungeon start nightmare 1", "retries nightmare 1 after leveling + win")
end)

test("fallback food, drink, and regular potions work when endless items are absent", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Items", {
    inventory = {
      { name = "a loaf of bread" },
      { name = "a leather waterskin" },
      { name = "a potion of healing" },
      { name = "a mana elixir" },
    },
  })
  b.ap:gmcp("Char.Vitals", { hp = 40, maxhp = 100, mana = 20, maxmana = 100 })
  b.room(39800, {})
  b.ap:line("You are hungry.")
  b.ap:line("You are thirsty.")
  b.take()
  b.tick(5)
  local sent = b.take()
  yes(has(sent, "eat bread"), "eats carried bread when no endless snack")
  yes(has(sent, "drink waterskin"), "drinks carried waterskin when no endless jug")

  -- Regular healing potion works in combat even without dungeon draughts.
  b.ap:gmcp("Char.Target", { fighting = true })
  b.tick(5)
  yes(has(b.take(), "quaff healing"), "quaffs regular healing potion in combat")
end)

test("ap salvage rare sets salvage tier to rare", function()
  local b = bot()
  b.ap:start()
  b.ap:command("salvage rare")
  b.room(39800, {})
  b.take()
  b.tick(5)
  yes(has(b.take(), "salvage rare all"), "salvages up to rare when configured")
end)

test("arriving in the hall after boss slain finishes the run even without Dungeon.End", function()
  local b = bot()
  b.ap:command("start climb")
  b.ap:gmcp("Dungeon.Map", { run = 37, floor = 4, floors = 4, rooms = {} })
  b.room(40116, {})
  b.take()
  b.ap:line("A shaft of pale light falls from far above: the way home is open.  DUNGEON LEAVE.")
  b.tick(1)
  yes(has(b.take(), "dungeon leave"), "sends dungeon leave once inside dungeon")

  -- Arrive in Hollis Vane's hall (39800) with NO Dungeon.End GMCP:
  b.room(39800, {})
  eq(b.ap.in_run, false, "in_run cleared on arriving outside dungeon")
  eq(b.ap.runs, 1, "win counted without Dungeon.End")
  eq(b.ap.cfg.start_cmd, "dungeon start hard", "stepped up to hard")

  -- Next ticks in the hall must NOT send dungeon leave again.
  b.take()
  b.tick(5)
  local sent = b.take()
  yes(not has(sent, "dungeon leave"), "never spams dungeon leave in the hall")
  yes(has(sent, "salvage magic all"), "salvages in the hall instead")
end)

test("uses mid-floor blessing shrines in both Normal and Hard/Nightmare", function()
  -- 1) Normal mode: entry shrine used first, then mid-floor shrine spotted by text.
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Dungeon.Map", { run = 10, floor = 1, floors = 4, rooms = {
    { num = 40001, kind = "entry" },
    { num = 40002, kind = "shrine" },
  } })
  b.room(40001, { n = 40002 })
  b.take()
  b.tick(5)
  yes(has(b.take(), "dungeon shrine"), "uses entry warding shrine in Normal")

  -- Move to mid-floor shrine room: must use dungeon shrine again!
  b.room(40002, { s = 40001 })
  b.ap:line("A shrine of pale stone glows here (DUNGEON SHRINE).")
  b.take()
  b.tick(5)
  yes(has(b.take(), "dungeon shrine"), "uses mid-floor shrine in Normal after entry shrine")

  -- Re-entering the same shrine room must NOT spam dungeon shrine.
  b.room(40001, { n = 40002 })
  b.room(40002, { s = 40001 })
  b.take()
  b.tick(5)
  yes(not has(b.take(), "dungeon shrine"), "does not re-use an already-tried shrine")

  -- 2) Hard mode: no entry shrine, but mid-floor shrine still gets used.
  local h = bot()
  h.ap:start("hard")
  h.ap:gmcp("Dungeon.Map", { run = 11, floor = 1, floors = 5, rooms = {
    { num = 40101, kind = "entry" },
  } })
  h.room(40101, { n = 40102 })
  h.take()
  h.tick(5)
  yes(not has(h.take(), "dungeon shrine"), "skips entry warding shrine in Hard")

  h.room(40102, { s = 40101 })
  h.ap:line("A shrine of pale stone glows here (DUNGEON SHRINE).")
  h.take()
  h.tick(5)
  yes(has(h.take(), "dungeon shrine"), "uses mid-floor blessing shrine in Hard")
end)

test("ap start climbs by default and continues without resetting if already running", function()
  local b = bot()
  b.ap:command("start")
  eq(b.ap.cfg.climb, true, "ap start enables climb by default")
  eq(b.ap.cfg.start_cmd, "dungeon start", "starts at normal")

  -- Enter a dungeon floor and record some state.
  b.ap:gmcp("Dungeon.Map", { run = 20, floor = 2, floors = 4, rooms = {} })
  b.room(40200, { n = 40201 })
  b.ap.runs = 3
  b.take()

  -- Running `ap start` again while already running must NOT wipe state.
  b.ap:command("start")
  eq(b.ap.running, true, "still running")
  eq(b.ap.in_run, true, "still in run")
  eq(b.ap.floor, 2, "kept floor number")
  eq(b.ap.runs, 3, "kept run count")
  eq(b.ap.room, 40200, "kept current room")
  eq(#b.take(), 0, "does not spam autolist/spells/dungeon when already running")
end)

test("splits crowded rooms by stepping back to lure, shooting with a bow, or shoving", function()
  -- 1) Lure pull from adjacent safe room.
  local b = bot()
  b.ap:start("hard")
  b.ap:gmcp("Char.Status", { level = 15, class = "warrior" })
  b.ap:gmcp("Char.Vitals", { hp = 200, maxhp = 200, mana = 200, maxmana = 200 })
  b.ap.spells = { lure = { level = 8, mana = 20 } }
  b.ap:gmcp("Dungeon.Map", { run = 30, floor = 1, floors = 5, rooms = {} })
  b.room(40300, { n = 40301 })
  b.room(40301, { s = 40300 })
  b.ap:gmcp("Room.Chars", { chars = { { name = "orc", npc = true }, { name = "goblin", npc = true } } })
  b.take()
  b.tick(5)
  yes(has(b.take(), "s"), "steps back to safe visited room to pull")
  b.room(40300, { n = 40301 })
  b.ap:gmcp("Room.Chars", { chars = {} })
  b.tick(5)
  yes(has(b.take(), "cast 'lure' north"), "casts lure toward crowded room")

  -- 2) Bow pull when wielding a bow (no lure spell).
  local a = bot()
  a.ap:start("hard")
  a.ap:gmcp("Char.Items", { equipment = { { name = "a recurve longbow" } } })
  a.ap:gmcp("Dungeon.Map", { run = 31, floor = 1, floors = 5, rooms = {} })
  a.room(40400, { e = 40401 })
  a.room(40401, { w = 40400 })
  a.ap:gmcp("Room.Chars", { chars = { { name = "orc", npc = true }, { name = "troll", npc = true } } })
  a.take()
  a.tick(5)
  yes(has(a.take(), "w"), "steps back with bow to pull")
  a.room(40400, { e = 40401 })
  a.ap:gmcp("Room.Chars", { chars = {} })
  a.tick(5)
  yes(has(a.take(), "shoot foe"), "shoots foe from adjacent room")

  -- 3) Shove fallback when no lure/bow, and falls back to kill foe if aggressive.
  local s = bot()
  s.ap:start("hard")
  s.ap:gmcp("Dungeon.Map", { run = 32, floor = 1, floors = 5, rooms = {} })
  s.room(40500, { n = 40501 })
  s.room(40501, { s = 40500 })
  s.ap:gmcp("Room.Chars", { chars = { { name = "orc", npc = true }, { name = "troll", npc = true } } })
  s.take()
  s.tick(5)
  yes(has(s.take(), "shove foe south"), "shoves extra mob out of crowded room")
  s.ap:line("Aggresive monsters can't be shoved around.")
  s.tick(5)
  yes(has(s.take(), "kill foe"), "falls back cleanly to kill foe when shove is refused")
end)

test("remembers stair room from room name or [Exits: ... down] even without exits.d or Dungeon.Map kind", function()
  local b = bot()
  b.ap:start("hard")
  b.ap:gmcp("Dungeon.Map", { run = 40, floor = 1, floors = 5, rooms = {} })
  b.ap:gmcp("Room.Info", { num = 40201, name = "A crooked stair landing", exits = { n = 40202, s = 40197 }, doors = {} })
  -- Visit the stair room BEFORE clearing (no exits.d, no kind="stairs"):
  b.ap:gmcp("Room.Info", { num = 40202, name = "A stair of floating stones", exits = { s = 40201 }, doors = {} })
  -- Dungeon.Room arriving 1ms later with generic kind="room" must NOT overwrite "stairs":
  b.ap:gmcp("Dungeon.Room", { num = 40202, kind = "room" })
  eq(b.ap.kinds[40202], "stairs", "keeps stairs kind even when Dungeon.Room sends room")
  -- Walk back to 40201 and kill guardian -> stair opens!
  b.ap:gmcp("Room.Info", { num = 40201, name = "A crooked stair landing", exits = { n = 40202, s = 40197 }, doors = {} })
  b.ap:line("With the guardian fallen, the stair down lies open.")
  eq(b.ap.cleared, true, "guardian death line marks floor cleared")
  b.take()
  b.tick(5)
  yes(has(b.take(), "n"), "walks straight back north to the remembered stair room")
  b.ap:gmcp("Room.Info", { num = 40202, name = "A stair going down", exits = { s = 40201 }, doors = {} })
  b.tick(5)
  yes(has(b.take(), "d"), "goes down the stair immediately")
end)

test("returns to the boss room after fleeing and healing instead of idling on dungeon", function()
  local b = bot()
  b.ap:start("hard")
  b.ap:gmcp("Dungeon.Map", { run = 41, floor = 5, floors = 5, rooms = {
    { num = 40291, kind = "room" },
    { num = 40292, kind = "boss" },
  } })
  b.room(40291, { s = 40292 })
  b.room(40292, { n = 40291 })
  b.ap:gmcp("Char.Target", { fighting = true })
  b.ap:gmcp("Char.Vitals", { hp = 10, maxhp = 100, mana = 100, maxmana = 100 })
  b.take()
  b.tick(5)
  yes(has(b.take(), "flee"), "flees when low hp")
  eq(b.ap.visited[40292], nil, "unmarks fled boss room so it will be revisited")

  -- Fled to 40291 and healed back up: must walk straight back south to 40292.
  b.room(40291, { s = 40292 })
  b.ap:gmcp("Char.Target", { fighting = false })
  b.ap:gmcp("Char.Vitals", { hp = 100, maxhp = 100, mana = 100, maxmana = 100 })
  b.ap.need_rest = false
  b.take()
  b.tick(5)
  yes(has(b.take(), "s"), "walks straight back to the boss room after healing")
end)

test("failed lure pull immediately returns to unfinished room instead of wandering off", function()
  local b = bot()
  b.ap:start("hard")
  b.ap:gmcp("Char.Status", { level = 15, class = "warrior" })
  b.ap:gmcp("Char.Vitals", { hp = 200, maxhp = 200, mana = 200, maxmana = 200 })
  b.ap.spells = { lure = { level = 8, mana = 20 } }
  b.ap:gmcp("Dungeon.Map", { run = 42, floor = 5, floors = 5, rooms = {} })
  b.room(40293, { n = 40292 })
  b.room(40292, { s = 40293 })
  b.ap:gmcp("Room.Chars", { chars = { { name = "boss", npc = true }, { name = "add", npc = true } } })
  b.take()
  b.tick(5)
  yes(has(b.take(), "s"), "steps back south to lure")
  eq(b.ap.visited[40292], nil, "unmarks 40292 so failed pull revisits it")
  eq(b.ap.unfinished_rooms[40292], true, "tracks 40292 as unfinished")

  b.room(40293, { n = 40292 })
  b.ap:gmcp("Room.Chars", { chars = {} })
  b.tick(5)
  yes(has(b.take(), "cast 'lure' north"), "tries lure north")
  b.ap:line("Nothing to the north would come at a noise.")
  b.tick(5)
  yes(has(b.take(), "n"), "walks straight back north to 40292 after lure fails")
end)

test("hits Return periodically while sleeping to refresh hp and mana", function()
  local b = bot()
  b.ap:start("hard")
  b.ap:gmcp("Dungeon.Map", { run = 43, floor = 1, floors = 5, rooms = {} })
  b.room(40310, {})
  b.ap.sleeping = true
  b.ap:gmcp("Char.Vitals", { hp = 50, maxhp = 100, mana = 50, maxmana = 100 })
  b.take()
  b.tick(6)
  yes(has(b.take(), ""), "sends empty line (Return) while sleeping to refresh vitals")
  b.tick(2)
  yes(not has(b.take(), ""), "does not spam Return faster than every 5s")
  b.tick(5)
  yes(has(b.take(), ""), "sends Return again after 5s")
end)

test("resets stale floor state on descending to a new floor even without Dungeon.End", function()
  local b = bot()
  b.ap:start("hard")
  b.ap:gmcp("Dungeon.Map", { run = 42, floor = 3, floors = 5, rooms = {} })
  -- Floor 3: enter stair room 40232.
  b.ap:gmcp("Room.Info", { num = 40232, name = "A stair of floating stones", exits = { s = 40230, d = 40232 }, doors = {} })
  eq(b.ap.kinds[40232], "stairs", "floor 3 stair recorded")

  -- Descend to floor 4 (room 40250, disconnected from 40232) with NO Dungeon.End:
  b.ap:gmcp("Room.Info", { num = 40250, name = "The edge of the rift", exits = { e = 40269 }, doors = {} })
  eq(b.ap.kinds[40232], nil, "floor 3 stair cleared on descending to floor 4")
  b.ap:gmcp("Room.Info", { num = 40269, name = "A stair of floating stones", exits = { w = 40250 }, doors = {} })
  eq(b.ap:stairs_room(), 40269, "stairs_room returns floor 4's stair (40269), not floor 3's")
end)

test("identifies hidden-affix gear with scroll of plain sight or identify, compares, and wears upgrades", function()
  local b = bot()
  b.ap:start("hard")
  b.room(39800, {})
  b.ap:gmcp("Char.Items", {
    inventory = {
      { name = "a scroll of plain sight" },
      { name = "a pair of grim gauntlets of the bear", dungeon = { quality = "rare", hidden = true } },
      { name = "a keen breastplate of oak", dungeon = { quality = "magic", hidden = false } },
    },
  })
  b.take()

  -- 1) First identifies the hidden item with scroll of plain sight.
  b.tick(5)
  yes(has(b.take(), "recite sight 'grim gauntlets bear'"), "recites scroll of plain sight on hidden item")

  -- 2) Next compares the newly identified item, and wears it when Upgrade: arrives.
  b.tick(5)
  yes(has(b.take(), "compare 'grim gauntlets bear'"), "compares newly identified item")
  b.ap:line("Upgrade: +15% armor over fine gauntlets.")
  yes(has(b.take(), "wear 'grim gauntlets bear'"), "wears exact upgraded item after compare")

  -- 3) Compares remaining uncompared dungeon gear before salvaging in the hall.
  b.tick(5)
  yes(has(b.take(), "compare 'keen breastplate oak'"), "compares carried dungeon gear in hall")
  b.ap:line("Not an upgrade: -5% armor over grim breastplate.")
  b.take()
  b.tick(5)
  yes(has(b.take(), "salvage magic all"), "salvages only after checking inventory for upgrades")

  -- 4) Without scrolls, falls back to cast 'identify' when known.
  local m = bot()
  m.ap:start("hard")
  m.ap:gmcp("Char.Status", { level = 20, class = "mage" })
  m.ap:gmcp("Char.Vitals", { hp = 200, maxhp = 200, mana = 200, maxmana = 200 })
  m.ap.spells = { identify = { level = 15, mana = 12 } }
  m.room(39800, {})
  m.ap:gmcp("Char.Items", {
    inventory = {
      { name = "Gravewarden's greaves", dungeon = { quality = "legendary", hidden = true } },
    },
  })
  m.take()
  m.tick(5)
  yes(has(m.take(), "cast 'identify' 'gravewardens greaves'"), "casts identify when no plain sight scroll")
end)

test("hall routine identifies worn hidden gear, combines 3+ gems, and sockets empty worn sockets", function()
  local b = bot()
  b.ap:start("hard")
  b.room(39800, {})
  b.ap:gmcp("Char.Items", {
    equipment = {
      { name = "the Starless Helm", dungeon = { quality = "legendary", hidden = true, sockets = { "" } } },
    },
    inventory = {
      { name = "a scroll of plain sight" },
      { name = "a chipped ruby", dungeon = { gem = "chipped ruby", type = "ruby", grade = "chipped", level = 1 } },
      { name = "a chipped ruby", dungeon = { gem = "chipped ruby", type = "ruby", grade = "chipped", level = 1 } },
      { name = "a chipped ruby", dungeon = { gem = "chipped ruby", type = "ruby", grade = "chipped", level = 1 } },
    },
  })
  b.take()

  -- 1) Identifies worn hidden piece first.
  b.tick(5)
  yes(has(b.take(), "recite sight 'starless helm'"), "identifies worn hidden item")

  -- 2) Skips compare for already-worn item, then salvages and combines 3 chipped rubies.
  b.tick(5)
  local hall_cmds = b.take()
  yes(has(hall_cmds, "salvage magic all"), "salvages unworn gear")
  yes(has(hall_cmds, "combine all ruby"), "combines 3+ same-grade gems first")

  -- Server updates Char.Items with the combined flawed ruby -> removes, sockets, re-wears!
  b.ap:gmcp("Char.Items", {
    equipment = {
      { name = "the Starless Helm", dungeon = { quality = "legendary", hidden = false, sockets = { "" } } },
    },
    inventory = {
      { name = "a flawed ruby", dungeon = { gem = "flawed ruby", type = "ruby", grade = "flawed", level = 6 } },
    },
  })
  b.tick(5)
  local sock_cmds = b.take()
  yes(has(sock_cmds, "remove 'starless helm'"), "removes worn piece for Mirabel before socketing")
  yes(has(sock_cmds, "socket 'flawed ruby' 'starless helm'"), "sockets combined gem into worn gear")
  yes(has(sock_cmds, "wear 'starless helm'"), "re-wears piece immediately after socketing")
end)

test("dark room or dark floor casts infravision (or continual light) and looks", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Vitals", { hp = 500, maxhp = 500, mana = 500, maxmana = 500 })
  b.ap:gmcp("Char.Affects", { affects = {} })
  b.ap.spells = { ["infravision"] = { level = 10, mana = 5 }, ["continual light"] = { level = 10, mana = 7 } }
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 2, floors = 3, rooms = { { num = 40030, kind = "entry" } } })
  b.ap:gmcp("Room.Info", { num = 40030, name = "The foot of the scree", exits = { n = 40031 } })
  b.ap:gmcp("Room.Chars", { chars = {} })
  b.ap.shrine_done = true
  b.ap.shrine_pending = false
  b.take()

  b.ap:line("Darkness swallows this floor: without a light or infravision you will see little.")
  b.ap:line("It is pitch black ... ")
  b.tick(10)
  local cmds = b.take()
  yes(has(cmds, "cast 'infravision'"), "casts infravision on dark floor")
  yes(has(cmds, "look"), "looks after casting infravision")

  -- Without infravision, falls back to continual light -> get ball / wear ball / look.
  b.ap.spells = { ["continual light"] = { level = 10, mana = 7 } }
  b.ap:line("It is pitch black ... ")
  b.tick(10)
  yes(has(b.take(), "cast 'continual light'"), "casts continual light when no infravision")
  b.ap:line("You twiddle your thumbs and a bright ball of light appears.")
  b.tick(3)
  local ball_cmds = b.take()
  yes(has(ball_cmds, "get ball"), "picks up conjured ball of light")
  yes(has(ball_cmds, "wear ball"), "wears conjured ball of light")
  yes(has(ball_cmds, "look"), "looks after equipping light")
end)

test("blinded casts cure blindness or waits for vision to return instead of walking", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Vitals", { hp = 500, maxhp = 500, mana = 500, maxmana = 500 })
  b.ap:gmcp("Char.Affects", { affects = {} })
  b.ap.spells = { ["cure blindness"] = { level = 10, mana = 5 } }
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 1, floors = 3, rooms = { { num = 40010, kind = "room" } } })
  b.ap:gmcp("Room.Info", { num = 40010, name = "A corridor", exits = { n = 40011 } })
  b.ap:gmcp("Room.Chars", { chars = {} })
  b.ap.shrine_done = true
  b.ap.shrine_pending = false
  b.take()

  b.ap:line("You are blinded!")
  b.tick(2)
  yes(has(b.take(), "cast 'cure blindness'"), "casts cure blindness when known")

  -- Without cure blindness (e.g. warrior with dirt in eyes): waits instead of walking off.
  b.ap.spells = {}
  b.ap:line("You can't see a thing!")
  b.tick(3)
  local waited = b.take()
  yes(#waited == 0, "waits in place while blinded with no cure")

  -- Once vision returns, resumes exploring.
  b.ap:line("You rub the dirt out of your eyes.")
  b.tick(4)
  yes(has(b.take(), "n"), "resumes exploring once dirt wears off")
end)

test("mispronounced scroll falls back to identify and retries; rejected gem steps down", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Vitals", { hp = 500, maxhp = 500, mana = 500, maxmana = 500 })
  b.ap:gmcp("Char.Status", { level = 45, class = "cleric" })
  b.ap.spells = { ["identify"] = { level = 15, mana = 12 } }
  b.ap:gmcp("Room.Info", { num = 39800, name = "Hollis Vane's Hall", exits = {} })
  b.ap.hall_salvaged = true
  b.ap:gmcp("Char.Items", {
    equipment = {
      { name = "a sash of Draga", slot = 13, dungeon = { quality = "rare", hidden = true, sockets = { "" } } },
    },
    inventory = {
      { name = "a scroll of plain sight" },
      { name = "a radiant amethyst", dungeon = { gem = "radiant amethyst", type = "amethyst", grade = "radiant", level = 38 } },
      { name = "a flawed ruby", dungeon = { gem = "flawed ruby", type = "ruby", grade = "flawed", level = 6 } },
    },
  })
  b.take()

  -- 1) Tries recite sight -> mispronounces -> immediately falls back to cast 'identify'.
  b.tick(5)
  yes(has(b.take(), "recite sight 'sash draga'"), "first tries scroll")
  b.ap:line("You mispronounce a syllable.")
  b.tick(5)
  yes(has(b.take(), "cast 'identify' 'sash draga'"), "falls back to identify after mispronounce")

  -- 2) Identify fizzles -> retries cast 'identify'.
  b.ap:line("You lost your concentration.")
  b.tick(5)
  yes(has(b.take(), "cast 'identify' 'sash draga'"), "retries identify on concentration loss")

  -- 3) Item identified -> tries radiant amethyst -> Mirabel says too fine -> steps down to flawed ruby!
  b.ap:gmcp("Char.Items", {
    equipment = {
      { name = "a sash of Draga", slot = 13, dungeon = { quality = "rare", hidden = false, sockets = { "" } } },
    },
    inventory = {
      { name = "a radiant amethyst", dungeon = { gem = "radiant amethyst", type = "amethyst", grade = "radiant", level = 38 } },
      { name = "a flawed ruby", dungeon = { gem = "flawed ruby", type = "ruby", grade = "flawed", level = 6 } },
    },
  })
  b.tick(5)
  yes(has(b.take(), "socket 'radiant amethyst' 'sash draga'"), "tries highest gem first")
  b.ap:line("Mirabel tells you 'Radiant amethyst is too fine a stone for a sash of Draga: it wants a piece of level 38 or more.'")
  b.tick(5)
  yes(has(b.take(), "socket 'flawed ruby' 'sash draga'"), "steps down to next-best gem when rejected")
end)

test("wears rarer item when COMPARE says About the same", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Items", {
    equipment = {
      { name = "a steel helm", slot = 6, dungeon = { quality = "rare", rank = 3, hidden = false, sockets = {} } },
    },
    inventory = {
      { name = "an obsidian helm", dungeon = { quality = "epic", rank = 4, hidden = false, sockets = {} } },
      { name = "a rusty helm", dungeon = { quality = "magic", rank = 2, hidden = false, sockets = {} } },
    },
  })
  b.take()

  -- Rarer equal item (epic 4 vs rare 3) -> wears it.
  b.ap.last_item = "an obsidian helm"
  b.ap:line("About the same as a steel helm.")
  yes(has(b.take(), "wear 'obsidian helm'"), "wears rarer equivalent item")

  -- Less rare equal item (magic 2 vs rare 3) -> does not wear it.
  b.ap.last_item = "a rusty helm"
  b.ap:line("About the same as a steel helm.")
  yes(not has(b.take(), "wear 'rusty helm'"), "does not wear lower-rarity equal item")
end)

test("warrior/thief/monk does not rest or quaff mana draughts for low mana", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 30, class = "warrior" })
  b.ap:gmcp("Char.Vitals", { hp = 500, maxhp = 500, mana = 10, maxmana = 200 })
  b.ap:gmcp("Char.Items", {
    inventory = { { name = "a dungeon mana draught" } },
  })
  b.ap:gmcp("Dungeon.Map", { run = 1, floor = 1, floors = 3, rooms = { { num = 40010, kind = "room" } } })
  b.ap:gmcp("Room.Info", { num = 40010, name = "A corridor", exits = { n = 40011 } })
  b.ap:gmcp("Room.Chars", { chars = {} })
  b.ap.shrine_done = true
  b.ap.shrine_pending = false
  b.take()

  b.tick(2)
  local cmds = b.take()
  yes(has(cmds, "n"), "keeps exploring instead of sleeping or drinking mana draught")
  yes(not has(cmds, "sleep") and not has(cmds, "quaff mana"), "ignores low mana on warrior")
end)

test("auto-hero at level 50 walks to Questmaster, buys hero, and recalls", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 50, class = "warrior" })
  b.ap:gmcp("Room.Info", { num = 39800, name = "Hollis Vane's Hall", exits = { w = 4649 } })
  b.ap.hall_salvaged = true
  b.ap.hall_upgraded = true
  b.take()

  -- 1) Checks quest points first.
  b.tick(2)
  yes(has(b.take(), "aquest points"), "checks quest points at level 50")
  b.ap:line("| Quest Points: 7100")

  -- 2) Starts walking to Questmaster (39800 -> 4649 -> 2401 -> 2410 -> 2411 -> 2414 -> 2497).
  b.tick(2)
  b.take()
  local steps = {
    { 39800, "w" }, { 4649, "u" }, { 2401, "u" },
    { 2410, "u" },  { 2411, "u" }, { 2414, "u" },
  }
  for _, s in ipairs(steps) do
    b.ap:gmcp("Room.Info", { num = s[1], exits = {} })
    b.tick(2)
    yes(has(b.take(), s[2]), "walks " .. s[2] .. " from " .. s[1])
  end

  -- 3) Arrives at 2497, buys hero, recalls on level-up.
  b.ap:gmcp("Room.Info", { num = 2497, exits = {} })
  b.tick(2)
  yes(has(b.take(), "aquest buy hero"), "buys hero at Questmaster")
  b.ap:line("You raise a level!  ")
  yes(has(b.take(), "recall"), "recalls after buying hero")
end)

test("auto-remort sends remort at cap, adapts to required level, and resets climb", function()
  local b = bot()
  b.ap:start()
  b.ap:command("remort testpass1 warrior warrior human")
  b.ap:gmcp("Char.Status", { level = 54, class = "warrior" })
  b.ap:gmcp("Room.Info", { num = 39800, name = "Hollis Vane's Hall", exits = {} })
  b.ap.hall_salvaged = true
  b.ap.hall_upgraded = true
  b.ap.climb_idx = 3
  b.take()

  b.tick(2)
  yes(has(b.take(), "remort testpass1 warrior warrior human"), "sends remort at level 54")

  -- If already 1 remort, server says advance till 55 -> waits until 55.
  b.ap:line("You need to advance till level 55.")
  eq(b.ap.remort_at_level, 55, "updates target remort level to 55")

  b.ap:gmcp("Char.Status", { level = 55, class = "warrior" })
  b.tick(20)
  yes(has(b.take(), "remort testpass1 warrior warrior human"), "sends remort at level 55")

  -- Level drops back to 1 -> climb resets to normal.
  b.ap:gmcp("Char.Status", { level = 1, class = "warrior" })
  eq(b.ap.climb_idx, 1, "resets climb ladder after remort")
end)

test("eats up to 3 four-leaf clovers until luck wears off and unwraps Winter Veil gifts", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Room.Info", { num = 39800, name = "Hollis Vane's Hall", exits = {} })
  b.ap:gmcp("Char.Affects", { affects = { { name = "luck" } } })
  b.ap:gmcp("Char.Items", {
    inventory = {
      { name = "a four-leaf clover" },
      { name = "a four-leaf clover" },
      { name = "a four-leaf clover" },
      { name = "a four-leaf clover" },
      { name = "a small wrapped gift" },
      { name = "a small wrapped gift" },
    },
  })
  b.take()

  b.tick(2); yes(has(b.take(), "eat clover"), "eats 1st clover")
  b.tick(2); yes(has(b.take(), "eat 1.clover"), "eats 2nd clover")
  b.tick(2); yes(has(b.take(), "eat clover"), "eats 3rd clover")
  -- 4th clover must NOT be eaten; moves straight on to opening gifts.
  b.tick(2); yes(has(b.take(), "open gift"), "stops at 3 clovers and opens 1st gift")
  b.tick(2); yes(has(b.take(), "open 1.gift"), "alternates command on 2nd gift")

  -- Once luck wears off in Char.Affects, eats the remaining clover.
  b.ap:gmcp("Char.Affects", { affects = {} })
  b.tick(2); yes(has(b.take(), "eat 1.clover"), "re-eats clover once luck wears off")
end)

test("the package script loads in a stubbed Mudlet and answers AP", function()
  local f = assert(io.open(root .. "/tools/mudlet-autopilot/ToCAutopilot.xml"))
  local xml = f:read("*a"); f:close()
  local code = xml:match("<name>ToC dungeon autopilot</name>.-<script>(.-)</script>")
  yes(code, "script found")
  code = code:gsub("&lt;", "<"):gsub("&gt;", ">"):gsub("&amp;", "&")
  local handlers, alias, timer, trig, echoed, sent = {}, nil, nil, nil, {}, {}
  local env = setmetatable({
    registerAnonymousEventHandler = function(ev, fn) handlers[ev] = fn; return #handlers + 1 end,
    tempRegexTrigger = function(_, fn) trig = fn; return 1 end,
    tempTimer = function(_, fn, rep) timer = fn; assert(rep == true); return 2 end,
    tempAlias = function(pat, fn) alias = { pat = pat, fn = fn }; return 3 end,
    killAnonymousEventHandler = function() end, killTrigger = function() end,
    killTimer = function() end, killAlias = function() end,
    cecho = function(s) echoed[#echoed + 1] = s end,
    send = function(c) sent[#sent + 1] = c end,
    getEpoch = function() return 5000 end,
    gmcp = { Room = { Info = { num = 39800, exits = {} } } },
  }, { __index = _G })
  local chunk = assert(load(code, "package", "t", env))
  chunk()
  yes(handlers["gmcp.Room.Info"] and handlers["gmcp.Dungeon.Map"], "gmcp handlers")
  yes(alias and timer and trig, "alias, timer and trigger")
  handlers["gmcp.Room.Info"]()
  env.matches = { "ap start", "start" }
  alias.fn()
  yes(has(sent, "dungeon"), "AP START asks DUNGEON")
  eq(env.ToCAutopilot.brain.room, 39800, "primed with the Room.Info Mudlet held")
  timer()
  chunk()            -- a reload must not break
end)

test("town errands: trains stats at Dawn the Wand Maker when holding trains", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 5, class = "warrior" })
  b.ap.gains_visited_lv = 5
  b.ap.all_gains_done = true
  b.ap:line("| To Level: 1200  | Trains: 2  | Recvd Pks: 0 |")
  b.room(39800)
  b.take()
  b.tick(2)
  b.take()
  local steps = {
    { 39800, "w" }, { 4649, "u" }, { 2401, "n" }, { 2402, "n" },
    { 2415, "w" },  { 2470, "w" }, { 2471, "n" },
  }
  for _, s in ipairs(steps) do
    b.ap:gmcp("Room.Info", { num = s[1], exits = {} })
    b.tick(2)
    yes(has(b.take(), s[2]), "walks " .. s[2] .. " from " .. s[1])
  end
  b.ap:gmcp("Room.Info", { num = 4319, exits = {} })
  b.tick(2)
  yes(has(b.take(), "train str"), "trains primary stat (str) for warrior")
  b.ap:line("Your strength is already at maximum.")
  b.tick(2)
  yes(has(b.take(), "train con"), "advances to next stat when maxed")
  b.ap:line("Your constitution increases!")
  b.ap:line("You don't have enough training sessions.")
  b.tick(2)
  yes(b.ap.errand == nil, "clears train errand when out of sessions")
end)

test("town errands: practices skills at class guildmasters via walkto", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 5, class = "thief" })
  b.ap:line("dagger              1%  backstab           25%")
  b.ap:line("You have 4 practice sessions left.")
  b.room(39800)
  b.take()
  b.tick(2)
  b.take()
  b.tick(2)
  yes(has(b.take(), "walkto tia"), "walks to first thief trainer (stationary Tia)")
  b.ap:gmcp("Room.Info", { num = 2442, exits = {} })
  b.tick(2)
  yes(has(b.take(), "practice"), "checks what guildmaster teaches")
  b.ap:line("backstab           25%")
  b.tick(2)
  yes(has(b.take(), "practice backstab max"), "practices lowest skill < 75% without quotes using max")
  b.ap:line("You practice backstab.")
  b.ap:line("You are now learned at backstab.")
  b.tick(2)
  b.take()
  b.tick(2)
  yes(has(b.take(), "walkto quickfingers"), "advances to next guildmaster")
end)

test("town errands: buys recall scrolls at Bidom's when level 5+ with gold, backs off if broke", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 6, class = "warrior" })
  b.ap:line("| Mana: 100 (100)  | Gold: 300 |")
  b.ap:gmcp("Char.Items", { inventory = { { name = "a buffalo water skin" } }, equipment = {} })
  b.room(39800)
  b.take()
  b.tick(2)
  b.take()
  b.ap:gmcp("Room.Info", { num = 2474, exits = {} })
  b.tick(2)
  yes(has(b.take(), "buy recall"), "buys recall scroll at Bidom's")
  b.ap:line("You can't afford it.")
  b.tick(2)
  yes(b.ap.errand == nil and b.ap.broke_until > b.ap:now(), "backs off shopping when broke")
end)

test("bag full mid-dungeon: opens portal, salvages/sells, and returns via dungeon return", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 10, class = "warrior" })
  b.ap:gmcp("Char.Items", {
    inventory = { { name = "a rusty iron dagger" } },
    equipment = {},
  })
  b.room(40005, { e = 40006 })
  b.ap:gmcp("Dungeon.Map", { run = 7, floor = 1, floors = 4, rooms = { { num = 40005, kind = "room" } } })
  b.tick(2)
  b.take()
  b.ap:line("You can't carry that many items.")
  b.tick(2)
  yes(has(b.take(), "dungeon portal"), "opens dungeon portal when bags full")
  b.room(39800)
  b.tick(4)
  yes(has(b.take(), "salvage rare all"), "salvages rares in hall when bag_full")
  b.tick(2)
  b.take()
  b.ap:gmcp("Room.Info", { num = 2493, exits = {} })
  b.tick(2)
  yes(has(b.take(), "sell 'rusty iron dagger'"), "sells non-dungeon junk at Grocer")
  b.ap:gmcp("Char.Items", { inventory = {}, equipment = {} })
  b.tick(2)
  b.take()
  b.room(39800)
  b.tick(2)
  yes(has(b.take(), "dungeon return"), "returns to active dungeon after clearing bags")
end)

test("side vault floor transition preserves parent floor map and never loops back in", function()
  local b = bot()
  b.ap:start()
  -- On floor 2, walk 40069 -> 40070 (north leads to side vault 40150 on floor 6; east is unvisited 40071).
  b.ap:gmcp("Dungeon.Map", { run = 12, floor = 2, floors = 4, rooms = { { num = 40069, kind = "entry" } } })
  b.room(40069, { n = 40070 })
  b.tick(2); b.take()
  b.room(40070, { s = 40069, n = 40150, e = 40071 })
  b.tick(2); b.take()
  -- Step north into side vault (floor 6): server sends Dungeon.End(floor) then Dungeon.Map(floor=6).
  b.ap:gmcp("Dungeon.End", { run = 12, floor = 2, reason = "floor" })
  b.ap:gmcp("Dungeon.Map", { run = 12, floor = 6, floors = 4, rooms = { { num = 40150, kind = "room" } } })
  b.room(40150, { s = 40070 })
  b.tick(2); b.take()
  -- Step back south to floor 2 (40070): server sends Dungeon.End(floor) then Dungeon.Map(floor=2).
  b.ap:gmcp("Dungeon.End", { run = 12, floor = 6, reason = "floor" })
  b.ap:gmcp("Dungeon.Map", { run = 12, floor = 2, floors = 4, rooms = {
    { num = 40069, kind = "entry", visited = true },
    { num = 40070, kind = "room", visited = true },
  } })
  b.room(40070, { s = 40069, n = 40150, e = 40071 })
  b.tick(2)
  local sent = b.take()
  yes(has(sent, "e") and not has(sent, "n"), "continues exploring floor 2 (east) instead of looping back into 40150")
end)

test("hall DUNGEON saying DUNGEON RETURN takes you back triggers dungeon return", function()
  local b = bot()
  b.ap:start()
  b.room(39800)
  b.take()
  b.ap:line("You are out of it: DUNGEON RETURN takes you back.")
  b.tick(2)
  yes(has(b.take(), "dungeon return"), "re-enters active run instead of polling dungeon forever")
end)

test("AP:send interleaves a breaker before 25 identical commands can trigger PUT A LID ON IT", function()
  local b = bot()
  for _ = 1, 15 do b.ap:send("dungeon") end
  local sent = b.take()
  yes(has(sent, "time"), "interleaves harmless time command to reset server repeat counter")
end)

test("wakes from sleep in Healing Room when hungry/thirsty so it never starves", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Items", {
    inventory = { { name = "a buffalo water skin" } },
    equipment = {},
  })
  b.ap:gmcp("Char.Vitals", { hp = 50, maxhp = 100, mana = 100, maxmana = 100 })
  b.ap:gmcp("Dungeon.Map", { run = 9, floor = 1, floors = 4, rooms = { { num = 40010, kind = "healing" } } })
  b.room(40010, { e = 40011 })
  b.ap.sleeping = true
  b.take()
  b.ap:line("You are hungry.")
  b.ap:line("You are thirsty.")
  b.tick(2)
  local sent = b.take()
  yes(has(sent, "wake"), "wakes up when hungry/thirsty while sleeping")
  yes(has(sent, "drink spring"), "drinks from the Healing Room spring")
  yes(has(sent, "fill skin spring"), "refills water skin at the Healing Room spring")
  yes(has(sent, "get bread basket") and has(sent, "eat bread"), "gets and eats bread from the Healing Room basket")
end)

test("town errands: buys water skin when missing one, drinks/refills at Market Plaza fountain", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 6, class = "warrior" })
  b.ap:gmcp("Char.Items", { inventory = {}, equipment = {} })
  b.room(39800)
  b.take()
  b.tick(2)
  b.take()
  b.ap:gmcp("Room.Info", { num = 2493, exits = {} })
  b.tick(2)
  yes(has(b.take(), "buy skin"), "buys a water skin at the Grocer when missing a water container")
  -- Now carrying an empty water skin and thirsty in the hall -> walks to fountain (2483).
  b.ap:gmcp("Char.Items", { inventory = { { name = "a buffalo water skin" } }, equipment = {} })
  b.ap.errand = nil
  b.ap.thirsty = true
  b.ap.drink_empty = true
  b.room(39800)
  b.tick(2)
  b.take()
  b.ap:gmcp("Room.Info", { num = 2483, exits = {} })
  b.tick(2)
  local sent = b.take()
  yes(has(sent, "drink fountain") and has(sent, "fill skin fountain"), "drinks and refills water skin at Market Plaza fountain")
end)

test("town errands: repairs damaged gear at the Weapons Shop (2494)", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 10, class = "warrior" })
  b.ap:gmcp("Char.Items", { inventory = { { name = "a buffalo water skin" } }, equipment = {} })
  b.ap:line("Your shield cracks and falls into your pack -- take it to a repair shop.")
  b.room(39800)
  b.take()
  b.tick(2)
  b.take()
  local steps = {
    { 39800, "w" }, { 4649, "u" }, { 2401, "n" },
    { 2402, "n" },  { 2415, "e" }, { 2485, "s" },
  }
  for _, s in ipairs(steps) do
    b.ap:gmcp("Room.Info", { num = s[1], exits = {} })
    b.tick(2)
    yes(has(b.take(), s[2]), "walks " .. s[2] .. " from " .. s[1] .. " to Weapons Shop")
  end
  b.ap:gmcp("Room.Info", { num = 2494, exits = {} })
  b.tick(2)
  local sent = b.take()
  yes(has(sent, "repair all") and has(sent, "wear upgrade"), "runs repair all and re-equips repaired gear")
  yes(not b.ap.needs_repair and b.ap.errand == nil, "clears repair flag and errand")
end)

test("auto-relogin: reconnects after disconnect, logs back in, and resumes autopilot", function()
  local clock = 100
  local sent, secrets, reconnects, logins = {}, {}, 0, 0
  local saved_pw = nil
  local ap = AP.new({
    send = function(cmd) sent[#sent + 1] = cmd end,
    send_secret = function(cmd) secrets[#secrets + 1] = cmd end,
    reconnect = function() reconnects = reconnects + 1 end,
    on_login = function() logins = logins + 1 end,
    save_relogin = function(pw) saved_pw = pw end,
    log = function() end,
    now = function() return clock end,
  })
  ap:gmcp("Char.Status", { name = "TestHero", level = 20, class = "thief" })
  ap:command("relogin examplepass")
  yes(saved_pw == "examplepass", "persists relogin password locally")
  ap:start("normal")
  sent = {}
  ap:on_disconnect()
  yes(not ap.running and ap.relogin_state == "disconnected" and ap.relogin_should_resume,
      "pauses autopilot and arms reconnect on disconnect")
  clock = clock + 10
  ap:tick()
  yes(reconnects == 1, "calls reconnect() after 10s wait")
  ap:on_connect()
  yes(ap.relogin_state == "await_name", "awaits login name prompt after reconnect")
  ap:line("By what name art thou known? ")
  yes(has(sent, "TestHero") and ap.relogin_state == "await_password", "sends remembered character name")
  ap:line("Password: ")
  yes(has(secrets, "examplepass") and ap.relogin_state == "await_motd", "sends password via send_secret")
  ap:line("See also: NEWS, CHANGES, RULES")
  yes(has(sent, ""), "presses return past MOTD")
  ap:line("Welcome to the Times of Chaos.  May your stay be ... interesting.")
  yes(logins == 1 and ap.relogin_state == "await_resume", "fires on_login and schedules resume")
  sent = {}
  clock = clock + 2
  ap:tick()
  yes(ap.running and ap.relogin_state == nil and has(sent, "dungeon"),
      "resumes autopilot and checks dungeon after 2s")
end)

test("auto-relogin: aborts cleanly on wrong password", function()
  local clock = 100
  local ap = AP.new({
    send = function() end,
    send_secret = function() end,
    log = function() end,
    now = function() return clock end,
  })
  ap:gmcp("Char.Status", { name = "TestHero", level = 20, class = "thief" })
  ap:command("relogin wrongpass")
  ap:start()
  ap:on_disconnect()
  ap:on_connect()
  ap:line("By what name art thou known? ")
  ap:line("Password: ")
  ap:line("Wrong password.")
  yes(ap.relogin_state == nil and not ap.relogin_should_resume, "aborts auto-relogin on wrong password")
end)

test("auto-remort: automatically picks next unused class and skips already-lived classes", function()
  local clock = 100
  local secrets = {}
  local ap = AP.new({
    send = function() end,
    send_secret = function(cmd) secrets[#secrets + 1] = cmd end,
    log = function() end,
    now = function() return clock end,
  })
  ap:command("relogin examplepass")
  ap:start()
  ap:gmcp("Char.Status", { name = "TestHero", level = 54, class = "thief" })
  ap:gmcp("Room.Info", { num = 39800, exits = {} })
  ap.hall_upgraded = true
  ap.hall_salvaged = true
  clock = clock + 20
  ap:tick()
  yes(has(secrets, "remort examplepass warrior cleric human"),
      "auto-picks first unused class (warrior) using saved relogin password")
  ap:line("You have already lived as a warrior.  Every life before the last must be a new one.")
  secrets = {}
  clock = clock + 5
  ap:tick()
  yes(has(secrets, "remort examplepass cleric warrior human"),
      "skips already-lived class and immediately tries next class (cleric)")
end)

test("curse-blocked recall: uses WALKTO oak tree square instead of stopping and going idle", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Room.Info", { num = 4807, exits = { e = 4804 } })
  b.take()
  b.tick(5)
  yes(has(b.take(), "recall"), "tries recall first from guild training room")
  b.ap:line("The Gods have forsaken you.  (A curse blocks your recall -- visit a healer with HEAL UNCURSE.)")
  b.tick(5)
  local sent = b.take()
  yes(b.ap.running and has(sent, "walkto oak tree square"),
      "stays running and walks back to Oak Tree Square via WALKTO when cursed")
  b.ap:gmcp("Room.Info", { num = 2401, exits = { d = 4649 } })
  b.tick(7)
  yes(has(b.take(), "d"), "resumes normal walk from Oak Tree Square to Hollis Vane's hall")
end)

test("poison mid-dungeon: portals out, walks to Temple Altar healer (4208), heals poison, and returns", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 25, class = "monk" })
  b.ap:gmcp("Dungeon.Map", { run = 9, floor = 1, floors = 4, rooms = {} })
  b.room(40001, { e = 40002 })
  b.ap:gmcp("Char.Affects", { affects = { { name = "poison" } } })
  b.take()
  b.tick(65)
  yes(has(b.take(), "dungeon portal"), "opens dungeon portal when poisoned without cure spell/potion")
  yes(b.ap.return_to_dungeon, "marks return_to_dungeon for post-healer return")
  -- Arrives in the hall (39800) still poisoned.
  b.ap.hall_upgraded = true
  b.ap.hall_salvaged = true
  b.ap.town_checked_lv = 25
  b.room(39800)
  b.take()
  b.tick(4)
  b.tick(2)
  yes(has(b.take(), "walkto altar"), "walks to Temple Altar healer via WALKTO altar")
  -- Arrives at Temple Altar (4208).
  b.room(4208)
  b.take()
  b.tick(4)
  yes(has(b.take(), "heal poison"), "buys heal poison from the Temple Altar healer")
  -- Poison cleared, back in hall -> returns to dungeon.
  b.ap:gmcp("Char.Affects", { affects = {} })
  b.room(39800)
  b.take()
  b.tick(4)
  yes(has(b.take(), "dungeon return"), "returns to the active dungeon after curing poison")
end)

test("mid-floor reload: populates exits from Dungeon.Map and walks out of dead-end Healing Room", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Room.Info", { num = 40162, exits = { w = 40163 } })
  b.ap:gmcp("Dungeon.Map", {
    run = 10, floor = 2, floors = 4,
    rooms = {
      { num = 40162, kind = "healing", visited = true, exits = { w = 40163 } },
      { num = 40163, kind = "room", visited = true, exits = { e = 40162, w = 40164 } },
      { num = 40164, kind = "room", visited = false },
    },
  })
  b.take()
  b.tick(3)
  b.tick(3)
  yes(has(b.take(), "w"), "immediately walks west out of Healing Room instead of stalling")
end)

test("class combat skills: monk uses fists/kick in combat and iron/crane between fights", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 31, class = "monk" })
  b.ap:gmcp("Char.Vitals", { hp = 700, maxhp = 700, mana = 500, maxmana = 500 })
  b.ap:gmcp("Char.Target", { fighting = true })
  b.ap:line("fists of fury        85%  kick                 90%  iron skin            80%")
  b.ap:line("crane dance          75%  bash                 70%")
  b.take()
  b.tick(3)
  yes(has(b.take(), "fists"), "monk fires fists of fury first in combat")
  b.tick(3)
  yes(has(b.take(), "kick"), "monk rotates to kick while fists is on cooldown")
  -- Out of combat in dungeon: casts iron skin / crane dance buffs.
  b.ap:gmcp("Char.Target", { fighting = false })
  b.ap:gmcp("Dungeon.Map", { run = 11, floor = 1, floors = 4, rooms = {} })
  b.room(40001, { e = 40002 })
  b.ap.shrine_done = true
  b.take()
  b.tick(3)
  yes(has(b.take(), "iron"), "monk activates iron skin buff between fights")
end)

test("class combat skills: warrior and thief rotate learned skills", function()
  local w = bot()
  w.ap:start()
  w.ap:gmcp("Char.Status", { level = 45, class = "warrior" })
  w.ap:gmcp("Char.Vitals", { hp = 1000, maxhp = 1000 })
  w.ap:gmcp("Char.Target", { fighting = true })
  w.ap:line("headsman's blow      80%  bash                 85%  kick                 90%")
  w.take()
  w.tick(3)
  yes(has(w.take(), "headsman"), "warrior uses headsman's blow first")
  w.tick(3)
  local w2 = w.take()
  yes(has(w2, "kick") or has(w2, "bash"), "warrior rotates to kick/bash")

  local t = bot()
  t.ap:start()
  t.ap:gmcp("Char.Status", { level = 35, class = "thief" })
  t.ap:gmcp("Char.Vitals", { hp = 900, maxhp = 900 })
  t.ap:gmcp("Char.Target", { fighting = true })
  t.ap:line("circle               80%  trip                 85%  kick                 90%")
  t.take()
  t.tick(3)
  yes(has(t.take(), "circle"), "thief uses circle first in combat")
  t.tick(3)
  yes(has(t.take(), "trip"), "thief rotates to trip")
end)

test("Hermie arrival: portals out of dungeon, walks to Oak Tree Square, gets HEAL ALL, and returns", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 31, class = "monk" })
  b.ap:gmcp("Dungeon.Map", { run = 12, floor = 2, floors = 4, rooms = {} })
  b.room(40001, { e = 40002 })
  b.ap:line("A warm golden breeze sweeps through the realm as Hermie glides down into the center of Oak Tree Square!  (WALKTO HERMIE -- staying 1 hour)")
  b.take()
  b.tick(4)
  yes(has(b.take(), "dungeon portal"), "opens dungeon portal when Hermie arrives")
  yes(b.ap.return_to_dungeon, "marks return_to_dungeon for post-Hermie return")
  -- Arrives in hall -> walks to Hermie.
  b.ap.hall_upgraded = true
  b.ap.hall_salvaged = true
  b.ap.town_checked_lv = 31
  b.room(39800)
  b.take()
  b.tick(4)
  b.tick(2)
  yes(has(b.take(), "walkto hermie"), "walks to Hermie via WALKTO hermie")
  -- Arrives at Oak Tree Square (2401) -> gets full spellup.
  b.room(2401)
  b.take()
  b.tick(4)
  yes(has(b.take(), "heal all"), "requests full spellup (heal all) from Hermie")
  -- Back in hall -> returns to dungeon.
  b.room(39800)
  b.take()
  b.tick(4)
  yes(has(b.take(), "dungeon return"), "returns to active dungeon after Hermie spellup")
end)

test("remort transition: clears old class skills/state and refreshes score and practice", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 55, class = "monk" })
  b.ap:line("fists of fury        85%  kick                 90%")
  b.ap.return_to_dungeon = true
  b.take()
  b.ap:gmcp("Char.Status", { level = 3, class = "warrior" })
  local sent = b.take()
  yes(next(b.ap.skill_pct) == nil, "clears old class skills on remort")
  yes(b.ap.remort_used["monk"] == true and not b.ap.remort_used["warrior"], "records previous class (monk), not new class")
  yes(not b.ap.return_to_dungeon, "clears stale return_to_dungeon flag on remort")
  yes(has(sent, "score") and has(sent, "practice"), "refreshes score and practice for new class")
end)

test("boss room: focuses named boss instead of adds and ignores early pack_flee_hp", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 52, class = "monk" })
  b.ap:gmcp("Dungeon.Map", {
    run = 15, floor = 4, floors = 4,
    rooms = { { num = 40270, kind = "boss", visited = true } },
  })
  b.room(40270, { s = 40269 })
  b.ap.shrine_done = true
  b.ap:gmcp("Room.Chars", {
    chars = {
      { name = "a Giant", npc = true },
      { name = "A Blizzard Demon", npc = true },
      { name = "Malakor the Frozen", npc = true },
    },
  })
  b.take()
  b.tick(3)
  yes(has(b.take(), "kill malakor"), "targets named boss instead of generic add")
  -- Fighting at 45% HP (< pack_flee_hp 55%, > flee_below_hp 25%): should NOT flee early.
  b.ap:gmcp("Char.Vitals", { hp = 450, maxhp = 1000 })
  b.ap:gmcp("Char.Target", { fighting = true })
  b.take()
  b.tick(3)
  yes(not has(b.take(), "flee"), "does not trigger early pack_flee_hp in boss room")
end)

test("monk nerve pinch: uses nerve only with enough mana & movement, then falls back to kick", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 53, class = "monk" })
  b.ap:gmcp("Char.Vitals", { hp = 1000, maxhp = 1000, mana = 60, maxmana = 500, move = 350, maxmove = 400 })
  b.ap:gmcp("Char.Target", { fighting = true })
  b.ap:line("nerve damage         90%  kick                 95%")
  b.take()
  b.tick(4)
  yes(has(b.take(), "nerve"), "uses nerve pinch while mana >= 20 and move >= 60%")
  -- Drop movement below 60% using live server GMCP keys (move/maxmove): should switch to kick.
  b.ap:gmcp("Char.Vitals", { hp = 1000, maxhp = 1000, mana = 60, maxmana = 500, move = 200, maxmove = 400 })
  b.tick(7)
  yes(has(b.take(), "kick"), "falls back to kick once move < 60% even with mana available")
  -- Restore movement, drop mana below 20: should also fall back to kick.
  b.ap:gmcp("Char.Vitals", { hp = 1000, maxhp = 1000, mana = 10, maxmana = 500, move = 350, maxmove = 400 })
  b.tick(7)
  yes(has(b.take(), "kick"), "falls back to kick once mana < 20")
end)

test("exhausted sleep in dungeon: wakes up once server GMCP move/maxmove recovers", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 53, class = "monk" })
  b.ap:gmcp("Char.Vitals", { hp = 1000, maxhp = 1000, mana = 500, maxmana = 500, move = 10, maxmove = 400 })
  b.ap:gmcp("Dungeon.Map", { run = 9, floor = 2, floors = 4, rooms = {} })
  b.room(40208, { e = 40190 })
  b.ap.kinds[40208] = "healing"
  b.ap.shrine_done = true
  b.ap.has_snack = true
  b.ap.has_jug = true
  b.ap:line("You are too exhausted.")
  b.take()
  b.tick(3)
  yes(has(b.take(), "sleep"), "sleeps in healing room when exhausted")
  b.ap:gmcp("Char.Vitals", { hp = 1000, maxhp = 1000, mana = 500, maxmana = 500, move = 300, maxmove = 400 })
  b.tick(3)
  yes(has(b.take(), "wake"), "wakes up once move/maxmove >= 60%")
  yes(not b.ap.tired, "clears tired flag after waking")
end)

test("guildmaster gain: buys skills/groups via GAIN LIST before Dawn and converts spare practices", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 20, class = "monk" })
  b.ap.hall_upgraded = true
  b.ap.hall_salvaged = true
  b.ap.town_checked_lv = 20
  b.ap.trains = 3
  b.ap.practices = 16
  b.room(39800)
  b.take()
  b.tick(3)
  b.tick(2)
  local walked = false
  for _, c in ipairs(b.take()) do if string.find(c, "^walkto ") then walked = true end end
  yes(walked, "visits class guildmaster before Dawn when holding trains")
  -- Arrives at first monk guildmaster (4805).
  b.room(4805)
  b.take()
  b.tick(3)
  yes(has(b.take(), "gain list"), "checks GAIN LIST on arrival at guildmaster")
  b.ap:line("skill              cost  skill              cost  skill              cost")
  b.ap:line("nerve damage       3     fists of fury      4     ")
  b.ap:line("You have 3 training sessions and 16 practices (GAIN CONVERT: 10 practices for one session).")
  b.tick(2)
  yes(has(b.take(), "gain nerve damage"), "gains affordable skill (nerve damage, 3 trains)")
  b.tick(2)
  yes(has(b.take(), "gain convert"), "converts 10 spare practices into a train for remaining skills")
end)

test("cross-guild walkto refusal: skips unreachable guildmaster immediately and visits guild trainers", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 3, class = "warrior" })
  b.ap:line("Guild: Cleric")
  b.ap.hall_upgraded = true
  b.ap.hall_salvaged = true
  b.ap.town_checked_lv = 3
  b.ap.trains = 2
  b.ap.practices = 5
  b.room(39800)
  b.take()
  b.tick(3)
  b.tick(2)
  yes(has(b.take(), "walkto kalak"), "cross-guild warrior/cleric walks to stationary non-guild trainer Kalak first")
  -- Even if a guildmaster is refused by WALKTO, skip immediately without waiting 25s.
  b.ap:line("You can find no way to Geko the gladiator (Citadel of War) from here.  Only members of the warrior guild are let in.")
  b.tick(2)
  b.tick(2)
  yes(has(b.take(), "walkto grill"), "immediately skips refused guildmaster to next guild trainer")
end)

test("psionics: trains at Salir (7599), uses confuse/torment/mindbar, and TKs corpse on death", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { name = "TestHero", level = 22, class = "warrior" })
  b.ap:gmcp("Char.Vitals", { hp = 500, maxhp = 500, mana = 200, maxmana = 200, move = 300, maxmove = 300 })
  b.ap:line("confuse              40%  torment              50%")
  b.ap:line("mindbar              50%  telekinesis          75%")
  b.ap:line("kick                 75%")
  -- 1. Buffs with mindbar between fights in dungeon.
  b.ap:gmcp("Dungeon.Map", { run = 12, floor = 1, floors = 3, rooms = {} })
  b.room(40010, { e = 40011 })
  b.ap.shrine_done = true
  b.ap.has_snack = true
  b.ap.has_jug = true
  b.take()
  b.tick(3)
  yes(has(b.take(), "mindbar"), "uses mindbar psionic buff between fights")
  -- 2. Uses confuse in combat when mana >= 40 and level >= 21.
  b.ap:gmcp("Char.Target", { fighting = true })
  b.take()
  b.tick(4)
  yes(has(b.take(), "confuse"), "uses confuse in combat")
  -- 3. On death, uses telekinesis to pull back corpse and re-wears gear before returning.
  b.ap:gmcp("Char.Target", { fighting = false })
  b.ap:line("You have been KILLED!!")
  b.ap:gmcp("Dungeon.End", { run = 12, floor = 1, reason = "left" })
  b.room(4216)
  b.take()
  b.tick(4)
  b.tick(2)
  yes(has(b.take(), "tk testhero"), "uses telekinesis on own corpse after death")
  b.ap:line("You concentrate and the corpse of TestHero flies to your hand.")
  local s = b.take()
  yes(has(s, "get all corpse"), "loots TK'd corpse")
  yes(has(s, "wear all"), "re-wears all gear from TK'd corpse")
  yes(has(s, "drop corpse"), "drops empty corpse after looting")
  yes(b.ap.corpse_room == nil, "clears corpse_room after TK retrieval")
  -- 4. Includes Salir (7599) when practicing psionics at level >= 15.
  b.ap.return_pending = false
  b.ap.hall_upgraded = true
  b.ap.hall_salvaged = true
  b.ap.town_checked_lv = 22
  b.ap.practices = 6
  b.room(39800)
  b.take()
  b.tick(3)
  local found_salir = false
  for _, gm in ipairs(b.ap.errand and b.ap.errand.gms or {}) do
    if gm[1] == 7599 and gm[2] == "salir" then found_salir = true end
  end
  yes(found_salir, "includes Salir (7599) in trainer route when holding psionic powers")
end)

test("unpracticed combat skills: skips 1% kick instead of spamming misses", function()
  local b = bot()
  b.ap:start()
  b.ap:gmcp("Char.Status", { level = 10, class = "warrior" })
  b.ap:gmcp("Char.Vitals", { hp = 500, maxhp = 500, mana = 200, maxmana = 200, move = 300, maxmove = 300 })
  b.ap:line("kick                  1%  bash                 75%")
  b.ap:gmcp("Char.Target", { fighting = true })
  b.take()
  b.tick(4)
  local s = b.take()
  yes(not has(s, "kick"), "does not spam unpracticed 1% kick")
  yes(has(s, "bash"), "uses practiced bash (75%) instead")
end)

test("hyrule campaign: kits mortal band gear, navigates L1->chest->L2, and handles boss mechanics & 3-death skip", function()
  local b = bot()
  b.ap:gmcp("Char.Status", { name = "HyruleBot", level = 1, class = "warrior" })
  b.ap:gmcp("Char.Vitals", { hp = 200, maxhp = 200, mana = 100, maxmana = 100, move = 200, maxmove = 200 })
  b.room(2)
  b.ap:command("hyrule")
  b.take()
  -- Stage 1: in Limbo (room 2), advance 70 + clean inventory wipe (remove all, drop all, purge) -> roll dungeon loot gear
  b.tick(3)
  local s1 = b.take()
  yes(has(s1, "advance HyruleBot 70") and has(s1, "drop all") and has(s1, "purge"), "cleans inventory in Limbo before rolling L1 gear")
  yes(has(s1, "set char HyruleBot guild cleric"), "sets warrior/cleric combo guild")
  yes(has(s1, "dungeon loot 6 magic weapon warrior"), "spawns lv6 magic dungeon weapon while lv 70")
  -- Stage 2: demote to mortal target_lv 6, set stats/skills, equip gear
  b.tick(9)
  local s2 = b.take()
  yes(has(s2, "advance HyruleBot 6"), "demotes HyruleBot back to mortal L1 band target lv 6")
  yes(has(s2, "wear all"), "equips spawned dungeon gear")
  -- Stage 3: consumables & vitals restore (no L1 shard/bow pre-loaded; quiver skipped until L2+)
  b.tick(6)
  local s3 = b.take()
  yes(has(s3, "load obj 30695"), "stocks bombs via load obj")
  yes(not has(s3, "load obj 30543") and not has(s3, "load obj 30400"), "does not load lv8 quiver or L1 shard on L1")
  yes(has(s3, "restore HyruleBot"), "restores vitals before entering Hyrule")

  -- Spell level-gating check: lv6 character never casts lv48 vortex even if SPELLS listed it.
  b.ap.spells = {
    ["cause light"] = { level = 3, mana = 20 },
    ["vortex"]      = { level = 48, mana = 35 },
  }
  yes(b.ap:can_cast("cause light"), "can cast level 3 spell at level 6")
  yes(not b.ap:can_cast("vortex"), "blocks level 48 spell at level 6")
  b.ap.spells = {}

  -- Level-gating check: lv6 warrior does NOT spam lv55 bladestorm or lv42 headsman even if learned.
  b.ap:line("bladestorm           73%  headsman's blow      73%  kick                 73%")
  b.ap:gmcp("Char.Target", { fighting = true })
  b.take()
  b.tick(9)
  local sk_out = b.take()
  yes(not has(sk_out, "bladestorm") and not has(sk_out, "headsman"), "skips high-level warrior skills at level 6")
  yes(has(sk_out, "kick"), "uses level-appropriate kick at level 6")
  b.ap:gmcp("Char.Target", { fighting = false })

  -- Overworld routing never picks Power Bracelet warp-stone shortcuts (e.g. 30209 -> push stone).
  b.room(30209)
  local edge_l2 = b.ap:hyrule_edge_to(30276)
  yes(edge_l2 and edge_l2.need ~= "the Power Bracelet", "avoids Power Bracelet warp-stone shortcuts")

  -- Outside Hyrule (e.g. Limbo room 2 after kitting), jumps straight to Games Room (15068), skipping campus.are aggro/disarm.
  b.room(2)
  b.take()
  b.tick(3)
  yes(has(b.take(), "goto 15068"), "teleports directly to Games Room (15068) from Limbo")

  -- At Games Room (15068), enters the arcade cabinet into Hyrule (30200).
  b.room(15068)
  b.take()
  b.tick(3)
  yes(has(b.take(), "enter cabinet"), "enters Hyrule arcade cabinet from 15068")

  -- Friendly NPCs and invincible traps in Hyrule are ignored, real foes are attacked.
  b.room(30401)
  b.ap:gmcp("Room.Chars", {
    chars = {
      { name = "a weathered old man", npc = true },
      { name = "a bubble", npc = true },
      { name = "a blade trap", npc = true },
    },
  })
  local kw_none, _, cnt_none = b.ap:hyrule_foe_info()
  eq(cnt_none, 0, "ignores old men, bubbles, and blade traps")
  yes(kw_none == nil, "no target keyword for non-combatants")

  -- Never sleep in a cleared boss room at low HP: immediately advance into the Triforce goal room!
  b.ap.hy_stop_idx = 10
  b.room(30413)
  b.ap:gmcp("Room.Chars", { chars = {} })
  b.ap:gmcp("Char.Vitals", { hp = 30, maxhp = 200, mana = 100, maxmana = 100, move = 200, maxmove = 200 })
  b.take()
  b.tick(3)
  local sboss = b.take()
  yes(not has(sboss, "sleep"), "does not sleep in cleared boss room at low HP")
  yes(has(sboss, "unlock east") and has(sboss, "east"), "moves straight from cleared boss room into Triforce room")
  b.ap:gmcp("Char.Vitals", { hp = 200, maxhp = 200, mana = 100, maxmana = 100, move = 200, maxmove = 200 })

  -- Jump to L1 goal room (30414) at final stop to verify Triforce chest -> L2 progression.
  b.ap.hy_stop_idx = 10
  b.room(30414)
  b.ap:gmcp("Room.Chars", { chars = {} })
  b.take()
  b.tick(3)
  local sg = b.take()
  yes(has(sg, "unlock chest") and has(sg, "get all chest"), "unlocks and loots L1 Triforce chest")
  b.tick(3)
  local sx = b.take()
  yes(has(sx, "enter light"), "exits L1 via returning light")
  eq(b.ap.hy_level, 2, "advances automatically to Hyrule Level 2")
  eq(#b.ap.hy_results, 1, "records L1 balance result")
  eq(b.ap.hy_results[1].outcome, "CLEAR", "marks L1 as CLEAR")

  -- Weapon immunity detection: swaps to a carried backup weapon against ANY mob unaffected by current weapon.
  b.ap:gmcp("Char.Items", {
    equipment = { { slot = 16, name = "a Flaming broadsword" } },
    inventory = {
      { name = "a Stout iron mace", type = "weapon", level = 6 },
      { name = "a short bow", type = "weapon", level = 6 },
    },
  })
  b.take()
  b.ap:line("Aquamentus is unaffected by your flame!")
  b.ap:line("Aquamentus is unaffected by your flame!")
  yes(has(b.take(), "wield 'stout iron mace'"), "swaps to carried backup weapon when foe is unaffected")

  -- Boss mechanics: Manhandla (bombs), Digdogger (Recorder), Gohma (short bow), Ganon (Silver Arrow + next combo).
  b.ap:command("hyrule warrior/cleric 3")
  b.ap.hy_kit_stage = nil
  b.room(30449)
  b.ap:gmcp("Room.Chars", { chars = { { name = "Manhandla", npc = true } } })
  b.ap:gmcp("Char.Target", { fighting = true })
  b.take()
  b.tick(4)
  yes(has(b.take(), "bomb manhandla"), "throws bombs at Manhandla's heads")

  b.ap:command("hyrule thief/warrior 5")
  b.ap.hy_kit_stage = nil
  b.room(30489)
  b.ap:gmcp("Room.Chars", { chars = { { name = "Digdogger", npc = true } } })
  b.ap:gmcp("Char.Target", { fighting = true })
  b.ap:line("Your blows bounce off Digdogger's great rolling bulk: it is far too big to hurt.")
  b.take()
  b.tick(4)
  yes(has(b.take(), "play recorder"), "plays Recorder to shrink Digdogger")

  b.ap:command("hyrule mage/mage 6")
  b.ap.hy_kit_stage = nil
  b.room(30519)
  b.ap:gmcp("Room.Chars", { chars = { { name = "Gohma", npc = true } } })
  b.ap:gmcp("Char.Target", { fighting = true })
  b.ap:line("Gohma's armored eye closes; only an arrow can finish the blow.  SHOOT GOHMA.")
  b.take()
  b.tick(4)
  local sgoh = b.take()
  yes(has(sgoh, "wield 'short bow'") and has(sgoh, "shoot gohma"), "finishes Gohma with short bow")

  b.ap:command("hyrule warrior/cleric 9")
  b.ap.hy_kit_stage = nil
  b.room(30607)
  b.ap:gmcp("Room.Chars", { chars = { { name = "Ganon", npc = true } } })
  b.ap:gmcp("Char.Target", { fighting = true })
  b.ap:line("Ganon flashes bright red as the darkness around him shatters! Wield the Silver Arrow and type SHOOT GANON!")
  b.take()
  b.tick(3)
  local sgan = b.take()
  yes(has(sgan, "wield 'silver arrow'") and has(sgan, "shoot ganon"), "finishes staggered Ganon with Silver Arrow")

  -- 25-minute stalemate timeout logs STALEMATE and advances to the next dungeon.
  b.ap:command("hyrule cleric/cleric 3")
  b.ap.hy_kit_stage = nil
  b.ap.hy_d_start = b.ap:now() - 1600
  b.room(30440)
  b.ap:gmcp("Char.Target", { fighting = false })
  b.take()
  b.tick(3)
  eq(b.ap.hy_results[#b.ap.hy_results].outcome, "STALEMATE (25m timeout)", "logs STALEMATE after 25m timeout")
  eq(b.ap.hy_level, 4, "advances from stalemated L3 to L4")

  -- 3 deaths on a dungeon logs FAIL (3 deaths) and fails forward to the next combo/level.
  b.ap:command("hyrule warrior/cleric 9")
  b.ap.hy_kit_stage = nil
  b.ap.hy_d_deaths = 2
  b.ap:line("You have been KILLED!!")
  b.room(4216)
  b.take()
  b.tick(4)
  b.tick(2)
  eq(b.ap.hy_results[#b.ap.hy_results].outcome, "FAIL (3 deaths)", "logs FAIL after 3 deaths")
  eq(b.ap.hy_combo_idx, 2, "rotates from warrior/cleric to warrior/mage L1")
  eq(b.ap.hy_level, 1, "resets to L1 for next class/guild combo")
end)

test("ordered remort plan and Mud School Diploma protection", function()
  local saved_plan = nil
  local b = bot()
  b.ap.io.load_remort_plan = function() return saved_plan end
  b.ap.io.save_remort_plan = function(s) saved_plan = s end
  b.ap.remort_pw = "secret"
  b.ap:gmcp("Char.Status", { level = 54, class = "warrior", race = "elf" })
  b.ap:command("remort plan t/t m/w necro monk w/c/dwarf")
  eq(#b.ap.remort_plan, 5, "parses all 5 planned remorts")
  yes(saved_plan and saved_plan:find("thief/thief", 1, true), "persists remort plan without forcing human")

  local expected = {
    "remort secret thief thief elf",
    "remort secret mage warrior elf",
    "remort secret necromancer none elf",
    "remort secret monk none elf",
    "remort secret warrior cleric dwarf",
  }
  for i, want in ipairs(expected) do
    local cmd = b.ap:next_remort_cmd()
    eq(cmd, want, "remort step " .. i)
    -- Simulate completing that remort (level drops from 54+ to 3).
    b.ap:gmcp("Char.Status", { level = 53 + i, class = "warrior", race = "elf" })
    b.ap:gmcp("Char.Status", { level = 3, class = "thief", race = "elf" })
  end
  eq(b.ap:next_remort_cmd(), nil, "stops remorting after final planned life (W/C)")
  eq(b.ap.cfg.auto_remort, false, "disables auto-remort on final planned life")
  eq(saved_plan, "", "clears saved plan after final remort")

  -- If the server rejects a planned class ("already lived as a warrior"), skip it instead of looping!
  b.ap.cfg.auto_remort = true
  b.ap:command("remort plan w/m necro")
  b.ap:line("You have already lived as a warrior.  Every life before the last must be a new one.")
  eq(b.ap:next_remort_cmd(), "remort secret necromancer none elf", "skips already-lived planned class and advances to necro")

  -- Mud School Diploma: never vendor junk, auto-held below level 59, not forced at 59.
  b.ap:gmcp("Char.Status", { level = 10, class = "warrior" })
  b.ap:gmcp("Char.Items", {
    inventory = { { name = "a mud school diploma", type = "armor" } },
    equipment = {},
  })
  eq(#b.ap.vendor_junk, 0, "diploma is never treated as vendor junk")
  b.ap.running = true
  b.room(39800)
  b.take()
  b.tick(10)
  yes(has(b.take(), "hold diploma"), "re-equips Mud School Diploma when below level 59")

  b.ap:gmcp("Char.Status", { level = 59, class = "warrior" })
  b.ap:gmcp("Char.Items", {
    inventory = { { name = "a mud school diploma", type = "armor" } },
    equipment = {},
  })
  b.take()
  b.tick(10)
  yes(not has(b.take(), "hold diploma"), "does not force diploma at level 59")
end)

test("2-slot equipment upgrades remove the weaker slot 2 item before wearing", function()
  local b = bot()
  b.ap:gmcp("Char.Status", { level = 20, class = "warrior" })
  b.ap:gmcp("Char.Items", {
    inventory = {},
    equipment = {
      { slot = 1,  name = "a dragonbone signet" },
      { slot = 2,  name = "a rusted band" },
      { slot = 3,  name = "a ruby amulet" },
      { slot = 4,  name = "a frayed cord" },
      { slot = 14, name = "a steel vambrace" },
      { slot = 15, name = "a leather bracer" },
      { slot = 17, name = "a mud school diploma" },
    },
  })

  -- Ring upgrade over slot 2 (right finger): must remove rusted band first!
  b.ap:line("You get a sapphire ring from the corpse of a goblin.")
  b.ap:line("Upgrade: +14% damage per round over a rusted band.")
  local s1 = b.take()
  eq(s1[1], "remove 'rusted band'", "removes weaker right-finger ring first")
  eq(s1[2], "wear 'sapphire ring'", "wears new ring into freed right finger")

  -- Wrist upgrade over slot 15 (right wrist): must remove leather bracer first!
  b.ap:line("You get a runed bracer from the corpse of a goblin.")
  b.ap:line("Upgrade: +9% toughness over a leather bracer.")
  local s2 = b.take()
  eq(s2[1], "remove 'leather bracer'", "removes weaker right-wrist bracer first")
  eq(s2[2], "wear 'runed bracer'", "wears new bracer into freed right wrist")

  -- Neck upgrade over slot 4 (neck 2): must remove frayed cord first!
  b.ap:line("You get a silver torque from the corpse of a goblin.")
  b.ap:line("Upgrade: +11% toughness over a frayed cord.")
  local s3 = b.take()
  eq(s3[1], "remove 'frayed cord'", "removes weaker 2nd neck item first")
  eq(s3[2], "wear 'silver torque'", "wears new neck item into freed 2nd neck slot")

  -- Ring upgrade over slot 1 (left finger): wears directly without removing slot 2!
  b.ap:line("You get a mythic signet from the corpse of a goblin.")
  b.ap:line("Upgrade: +20% damage per round over a dragonbone signet.")
  local s4 = b.take()
  eq(#s4, 1, "does not send remove when replacing slot 1")
  eq(s4[1], "wear 'mythic signet'", "wears directly into slot 1")

  -- Held upgrade over Mud School Diploma while < 59: skipped!
  b.ap:line("You get a glowing orb from the corpse of a goblin.")
  b.ap:line("Upgrade: +15% toughness over a mud school diploma.")
  local s5 = b.take()
  eq(#s5, 0, "skips replacing Mud School Diploma while below level 59")
end)

test("skills_first holds trains for skills/abilities and includes stationary class trainers", function()
  local b = bot()
  b.ap.running = true
  b.ap:gmcp("Char.Status", { level = 15, class = "warrior" })
  b.ap.guild = "warrior"
  b.ap.trains = 3
  b.ap.practices = 0
  b.ap.town_checked_lv = 15
  b.room(39800)
  b.take()
  -- Step 4 starts practice errand and includes Kalak (2490) even for same-guild W/W!
  b.ap:tend_errands(b.ap:now())
  yes(b.ap.errand and b.ap.errand.kind == "practice", "starts practice/gain errand")
  eq(b.ap.errand.gms[1][2], "kalak", "visits stationary trainer Kalak first for same-guild W/W")

  -- After visiting guildmasters below Hero (lv 15), leftover trains are NOT dumped at Dawn!
  b.ap.errand = nil
  b.ap.gains_visited_lv = 15
  b.ap.pracs_visited_lv = 15
  b.ap.all_gains_done = false
  local started = b.ap:tend_errands(b.ap:now())
  yes(not started or (b.ap.errand and b.ap.errand.kind ~= "train"),
      "holds leftover trains for future skills/abilities instead of training stats at Dawn")

  -- Once Hero (51+) and all gains are exhausted, leftover trains may go to Dawn.
  b.ap:gmcp("Char.Status", { level = 54, class = "warrior" })
  b.ap.town_checked_lv = 54
  b.ap.gains_visited_lv = 54
  b.ap.pracs_visited_lv = 54
  b.ap.all_gains_done = true
  b.ap:tend_errands(b.ap:now())
  yes(b.ap.errand and b.ap.errand.kind == "train", "trains stats at Dawn once all Hero gains are done")
end)

test("death recovery rests before corpse-running, loots before fighting, and never death-loops", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 12, floor = 4, floors = 5, rooms = {
    { num = 40090, kind = "entry" } } })
  b.ap.shrine_done = true
  b.room(40090, { n = 40099 })
  b.room(40099, { s = 40090, n = 40098 })
  b.ap:line("You have been KILLED!!")
  b.ap:gmcp("Dungeon.End", { run = 12, floor = 4, reason = "left" })
  b.room(4216)
  b.ap:gmcp("Char.Vitals", { hp = 10, maxhp = 100, mp = 50, maxmp = 50, mv = 100, maxmv = 100 })
  b.take()
  b.tick(4)
  yes(has(b.take(), "dungeon return"), "returns to floor entry after death")

  -- Back at floor entry at 10% HP: MUST sleep to heal BEFORE walking north to corpse_room!
  b.ap:gmcp("Dungeon.Map", { run = 12, floor = 4, floors = 5, rooms = {
    { num = 40090, kind = "entry" } } })
  b.room(40090, { n = 40099 })
  b.tick(6)
  local s = b.take()
  yes(has(s, "sleep"), "sleeps at entry when low HP after death instead of corpse-running at 10 HP")
  yes(not has(s, "n"), "does not march straight into corpse_room at low HP")

  -- Once mended to 100% HP, wakes and walks to corpse_room (40099).
  b.ap:gmcp("Char.Vitals", { hp = 100, maxhp = 100, mp = 50, maxmp = 50, mv = 100, maxmv = 100 })
  b.tick(3)
  yes(has(b.take(), "wake"), "wakes once mended")
  b.tick(3)
  eq(b.take()[1], "n", "walks to corpse_room once healed")

  -- Arrives in corpse_room (40099) where the Blizzard Demon is STILL standing:
  -- MUST loot & wear corpse FIRST before attacking!
  b.room(40099, { s = 40090, n = 40098 })
  b.ap:gmcp("Room.Chars", { chars = { { name = "A Blizzard Demon", npc = true } } })
  b.tick(2)
  s = b.take()
  yes(has(s, "get all corpse") and has(s, "wear all"), "loots and wears corpse before fighting mob")
  yes(not has(s, "kill foe"), "does not attack naked before looting corpse")
  eq(b.ap.corpse_room, nil, "clears corpse_room after looting")
end)

test("death-loop protections: preserves original corpse, retreats when hurt, leaves after 2 deaths, stops at 5", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Dungeon.Map", { run = 13, floor = 4, floors = 5, rooms = {
    { num = 40090, kind = "entry" } } })
  b.ap.shrine_done = true
  b.room(40090, { n = 40099 })
  b.room(40099, { s = 40090, n = 40098 })
  b.ap:line("You have been KILLED!!")
  eq(b.ap.corpse_room, 40099, "records original gear corpse room")

  -- If we die again in another room (40098) before recovering 40099, keep 40099!
  b.ap.dead = false
  b.room(40098, { s = 40099 })
  b.ap:line("You have been KILLED!!")
  eq(b.ap.corpse_room, 40099, "preserves original gear corpse room instead of overwriting with empty corpse")
  yes(b.ap.abandon_run, "marks run too hard after 2 deaths")

  -- Loot corpse in 40099 while mob is present -> on next tick leaves instead of attacking!
  b.ap.dead = false
  b.room(40099, { s = 40090, n = 40098 })
  b.ap:gmcp("Room.Chars", { chars = { { name = "A Blizzard Demon", npc = true } } })
  b.take()
  b.tick(4)
  local s = b.take()
  yes(has(s, "get all corpse") and has(s, "wear all"), "loots corpse first")
  b.tick(3)
  s = b.take()
  yes(has(s, "dungeon leave"), "leaves too-hard dungeon immediately after looting corpse even with mob in room")
  yes(not has(s, "kill foe"), "does not re-engage killer mob when abandoning run")

  -- Hurt after fleeing into an occupied room: steps back to safe visited room instead of attacking!
  b.ap.abandon_run = false
  b.ap.need_rest = true
  b.ap:gmcp("Char.Vitals", { hp = 15, maxhp = 100, mp = 50, maxmp = 50, mv = 100, maxmv = 100 })
  b.tick(6)
  s = b.take()
  eq(s[1], "s", "retreats to safe visited room 40090 instead of attacking at 15% HP")
  yes(not has(s, "kill foe"), "does not send kill foe at 15% HP")

  -- Hard circuit breaker: 5 deaths in one run stops autopilot completely.
  b.ap.run_deaths = 4
  b.ap:line("You have been KILLED!!")
  yes(not b.ap.running, "stops autopilot after 5 deaths in one run to prevent infinite death loop")
end)

test("looting own corpse uses wear upgrade and ignores naked Upgrade lines from backpack junk", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Char.Status", { name = "TestHero", level = 47, class = "mage" })
  b.ap:gmcp("Dungeon.Map", { run = 14, floor = 2, floors = 4, rooms = {
    { num = 40044, kind = "normal" } } })
  b.ap.shrine_done = true
  b.ap.corpse_room = 40044
  b.room(40044, {})
  b.take()
  b.tick(2)
  local s = b.take()
  yes(has(s, "get all corpse") and has(s, "wear all") and has(s, "wear upgrade"),
      "loots own corpse with wear all + wear upgrade")
  -- Server emits Upgrade: lines for grey backpack junk while naked during get all corpse:
  b.ap:line("You get a moth-eaten breastplate from the corpse of TestHero.")
  b.ap:line("Upgrade: +1 AC over nothing.")
  b.ap:line("You get a cracked stiletto from the corpse of TestHero.")
  b.ap:line("Upgrade: +1 dam over nothing.")
  s = b.take()
  yes(not has(s, "wear 'moth-eaten breastplate'"), "does not overwrite good gear with grey junk from own corpse")
  yes(not has(s, "wear 'cracked stiletto'"), "does not equip cracked junk weapon from own corpse")
end)

test("gain list parses ampersand group names ('life & undeath') and walkto doesn't time out while moving", function()
  local b = bot()
  b.ap.running = true
  b.ap:gmcp("Char.Status", { level = 47, class = "necromancer" })
  b.ap.trains = 10
  b.ap.practices = 45
  b.room(4710)
  b.ap:start_errand("practice", { gms = { { 4710, "soul trapper" }, { 7599, "salir" } }, gm_idx = 1 })
  b.ap.errand.arrived = true
  b.ap.errand.checked_gain = true
  b.ap.gm_gains = {}
  b.ap.reading_gain_until = b.ap:now() + 5
  b.ap:line("life & undeath     7")
  b.take()
  b.ap:run_errand(b.ap:now())
  local s = b.take()
  yes(has(s, "gain life & undeath"), "gains full 'life & undeath' group name including ampersand")

  -- Advance to Salir (7599) and simulate a 35-second walk where rooms keep changing.
  b.ap.errand.gm_idx = 2
  b.ap.errand.arrived = false
  b.ap.errand.walkto_sent = false
  b.room(39800)
  b.take()
  b.ap:run_errand(b.ap:now())
  yes(has(b.take(), "walkto salir"), "starts walkto salir")
  for step = 1, 7 do
    b.tick(5)
    b.room(7500 + step)
    b.ap:run_errand(b.ap:now())
  end
  yes(not b.ap.errand.skip_gm, "does not time out walkto salir after 35s while still making room progress")
end)

test("attack_spell probes top spells on each target and locks onto highest observed damage", function()
  local b = bot()
  b.ap:command("start")
  b.ap:gmcp("Char.Status", { level = 47, class = "necromancer" })
  b.ap:gmcp("Char.Vitals", { hp = 500, maxhp = 500, mana = 600, maxmana = 600 })
  b.ap.spells = {
    ["tentacles"]      = { level = 42, mana = 70 },
    ["shock sphere"]   = { level = 15, mana = 30 },
    ["skeletal hands"] = { level = 13, mana = 18 },
    ["vampiric touch"] = { level = 10, mana = 20 },
  }
  b.ap:gmcp("Char.Target", { fighting = true, name = "A Death Knight", damage = 0 })
  b.take()

  -- Probe 1: highest theoretical spell -> tentacles (say it deals 420 dmg)
  b.tick(4)
  eq(b.take()[1], "cast 'tentacles'", "probes tentacles first")
  b.ap:gmcp("Char.Target", { fighting = true, name = "A Death Knight", damage = 420 })

  -- Probe 2: second theoretical spell -> shock sphere (deals 190 dmg)
  b.tick(4)
  eq(b.take()[1], "cast 'shock sphere'", "probes shock sphere second")
  b.ap:gmcp("Char.Target", { fighting = true, name = "A Death Knight", damage = 610 })

  -- Probe 3: third theoretical spell -> skeletal hands (0 dmg — negative immune!)
  b.tick(4)
  eq(b.take()[1], "cast 'skeletal hands'", "probes skeletal hands third")
  b.ap:gmcp("Char.Target", { fighting = true, name = "A Death Knight", damage = 610 })

  -- Now all top 3 are measured: locks onto tentacles (420 > 190 > 0)!
  b.tick(4)
  eq(b.take()[1], "cast 'tentacles'", "locks onto highest observed damage spell (tentacles)")

  -- If mana drops below 70 (can't cast tentacles), picks shock sphere (190) over immune skeletal hands (0)!
  b.ap:gmcp("Char.Vitals", { hp = 500, maxhp = 500, mana = 50, maxmana = 600 })
  b.tick(4)
  eq(b.take()[1], "cast 'shock sphere'", "falls back to shock sphere (190 dmg) instead of immune skeletal hands (0 dmg)")
end)

print(string.format("%d tests, %d failures", count, failures))
os.exit(failures == 0 and 0 or 1)
