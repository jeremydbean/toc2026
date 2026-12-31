-- ToC dungeon autopilot: the brain (owner, Dec 6, 2026).
--
-- Plays a character through the random dungeons on its own so a run can be
-- watched in real time: to Hollis Vane's hall, DUNGEON START, every floor
-- explored and cleared, the shrine, rests in the Healing Room, the stair,
-- the boss, DUNGEON LEAVE; then the cooldown and again.
--
-- Pure Lua 5.1 with no Mudlet calls: it is fed GMCP messages, text lines
-- and clock ticks, and answers through the send/log callbacks it is given,
-- so the same file runs in Mudlet (mudlet_glue.lua) and against a local
-- game in tests (harness.lua). What it relies on from the game:
--   Room.Info num/exits/doors, Room.Chars, Char.Vitals, Char.Target,
--   Dungeon.Map/Room/End (src/dungeon_map.c), every dungeon enemy
--   answering to FOE (src/dungeon.c), and DUNGEON's status lines.

local AP = {}
AP.__index = AP
AP.VERSION = "2026-12-31.3"

-- Each room's first step toward the hall (hall_paths.lua, generated from
-- the area files); the built package defines AP_HALL_PATHS before this.
local HALL_PATHS = AP_HALL_PATHS
if type(HALL_PATHS) ~= "table" and type(require) == "function" then
  local ok, t = pcall(require, "hall_paths")
  if ok and type(t) == "table" then HALL_PATHS = t end
end

local HYRULE_DATA = AP_HYRULE
if type(HYRULE_DATA) ~= "table" and type(require) == "function" then
  local ok, t = pcall(require, "hyrule_data")
  if ok and type(t) == "table" then HYRULE_DATA = t end
end

AP.defaults = {
  hall = 39800,
  -- From any room near enough, by vnum; RECALL first from farther away.
  to_hall = HALL_PATHS or { [4207] = "e", [4202] = "e", [4201] = "n", [2433] = "e",
                            [2405] = "e", [2401] = "d", [4649] = "e", [4216] = "d" },
  dungeon_lo = 40000, dungeon_hi = 59999,
  start_cmd = "dungeon start",
  step_delay = 1.0,         -- seconds between moves, to be watchable
  move_timeout = 6,
  rest_below_hp = 55,       -- percent: go rest when out of a fight below this
  rest_below_mana = 25,
  rest_until = 95,
  seek_heal_hp = 35,        -- percent: at or above this, look for an unfound
                            -- Healing Room before sleeping where it stands
  heal_search_steps = 4,    -- ... among rooms this many steps from the entry
  flee_below_hp = 20,
  combat_cmd = nil,         -- e.g. "bash"; sent every combat_every seconds
  opener = nil,             -- e.g. "backstab": opens each fight ("<opener> foe");
                            -- thieves get backstab unless AP OPENER says otherwise
  pack_size = 2,            -- this many foes on us at once ...
  pack_flee_hp = 35,        -- ... below this hp % (with no heal left): flee, then rest
  combat_every = 3,
  cast = true,              -- casters cast: the best known attack spell in a
                            -- fight, buffs between fights, a cure when hurt
  buff_above_mana = 50,     -- percent: buffs only with this much mana
  heal_below_hp = 50,       -- percent: a cure spell in a fight below this
  loot = true,              -- turns AUTOLOOT and AUTOGOLD on (AUTOLIST first)
  salvage = true,           -- salvages unworn dungeon gear in the hall
  salvage_tier = "magic",   -- highest tier to auto-salvage (junk|common|magic|rare|epic)
  climb = true,             -- progressively climb normal -> hard -> nightmare 1..10
  max_deaths_per_run = 2,   -- this many deaths in one run = too hard; recover corpse then leave
  max_deaths_stop = 5,      -- hard circuit breaker: stop autopilot after this many deaths in one run
  split = true,             -- split crowded rooms via lure/bow pull or shove
  crowd_size = 2,           -- rooms with this many foes trigger pull/shove splitting
  stuck_after = 120,        -- seconds with no progress before a re-sweep
  poll_hall = 60,           -- seconds between DUNGEON checks while waiting
  sleep_in_hall = true,
  auto_hero = true,         -- at level 50 with enough QP, walk to Questmaster & buy Hero
  auto_remort = true,       -- automatically progress through unused classes at level cap
  remort_cmd = nil,         -- optional explicit override via AP REMORT <pw> <class> <guild> <race>
  keep_diploma = true,      -- keep Mud School Diploma held for max stat gains on every level-up (< 59)
  skills_first = true,      -- hold trains for skills/spells/Hero abilities before training stats at Dawn
  town_errands = true,      -- train stats, practice skills, buy food/water/recalls, sell when full
}

-- Verified paths from Hollis Vane's Hall (39800) to Dresden errands (identical in
-- dresden.are, dresden_xmas.are, and dresden_halloween.are).
local ERRAND_PATHS = {
  dawn = {
    room = 4319,
    steps = { [39800] = "w", [4649] = "u", [2401] = "n", [2402] = "n",
              [2415] = "w",  [2470] = "w", [2471] = "n" },
  },
  grocer = {
    room = 2493,
    steps = { [39800] = "w", [4649] = "u", [2401] = "n", [2402] = "n",
              [2415] = "e",  [2485] = "e", [2486] = "s" },
  },
  baker = {
    room = 2488,
    steps = { [39800] = "w", [4649] = "u", [2401] = "n", [2402] = "n",
              [2415] = "n",  [2496] = "n", [2416] = "e", [2479] = "n" },
  },
  bidom = {
    room = 2474,
    steps = { [39800] = "w", [4649] = "u", [2401] = "n", [2402] = "n",
              [2415] = "w",  [2470] = "w", [2471] = "w", [2472] = "n", [2473] = "w" },
  },
  weaponsmith = {
    room = 2494,
    steps = { [39800] = "w", [4649] = "u", [2401] = "n", [2402] = "n",
              [2415] = "e",  [2485] = "s" },
  },
  leather = {
    room = 2452,
    steps = { [39800] = "w", [4649] = "u", [2401] = "e", [2403] = "e",
              [2420] = "e",  [2421] = "s", [2441] = "e", [2442] = "n" },
  },
  fountain = {
    room = 2483,
    steps = { [39800] = "w", [4649] = "u", [2401] = "n", [2402] = "n",
              [2415] = "e",  [2485] = "n", [2482] = "e" },
  },
}

local CLASS_TRAIN_STATS = {
  warrior     = { "str", "con", "dex", "hp" },
  thief       = { "dex", "str", "con", "hp" },
  monk        = { "dex", "wis", "con", "str", "hp" },
  mage        = { "int", "wis", "con", "mana", "hp" },
  cleric      = { "wis", "int", "con", "mana", "hp" },
  necromancer = { "int", "wis", "con", "mana", "hp" },
}

-- Guildmasters in area/walkto.dat per class (reached via WALKTO <name>).
local CLASS_GUILDMASTERS = {
  warrior     = { { 4411, "geko" }, { 4412, "dolonar" }, { 4421, "breark" },
                  { 4468, "vladamir" }, { 2405, "rakar" } },
  thief       = { { 4504, "quickfingers" }, { 4507, "nihi" }, { 4509, "suma" },
                  { 4505, "picky" }, { 4521, "stout" }, { 4532, "mizry" },
                  { 4519, "warder" }, { 2405, "rakar" } },
  mage        = { { 4301, "danko" }, { 4332, "creole" }, { 4370, "chamis" },
                  { 4355, "diemos" }, { 4368, "flame" }, { 4343, "kilar" },
                  { 4366, "tranis" }, { 4346, "drixt" } },
  cleric      = { { 4605, "grill" }, { 4642, "fredar" }, { 4648, "eriak" },
                  { 4635, "qualo" }, { 4639, "tempora" }, { 4640, "dominic" },
                  { 4629, "lunk" }, { 4630, "silius" } },
  monk        = { { 4805, "grand monk" }, { 4806, "silent master" },
                  { 4807, "master movement" } },
  necromancer = { { 4702, "necromantic warrior" }, { 4710, "soul trapper" },
                  { 4721, "necro guild master" }, { 4720, "undead spirit" },
                  { 4717, "marilith" } },
}

-- Stationary non-guild class trainers in Dresden (for cross-guild remorts who
-- cannot enter their class's guild hall), plus Hero (4652) & Psionic (7599) trainers.
local NONGUILD_TRAINER = {
  warrior = { 2490, "kalak" },
  thief   = { 2442, "tia" },
  cleric  = { 2435, "david" },
  mage    = { 2472, "gioli" },
}
local HERO_TRAINER = { 4652, "freddy" }
local PSI_TRAINER = { 7599, "salir" }
local PSI_SKILLS = {
  ["astral walk"] = true, ["clairvoyance"] = true, ["confuse"] = true,
  ["ego whip"] = true, ["mindbar"] = true, ["mindblast"] = true,
  ["nightmare"] = true, ["project"] = true, ["psionic armor"] = true,
  ["psychic shield"] = true, ["shift"] = true, ["telekinesis"] = true,
  ["torment"] = true, ["transfusion"] = true, ["mind leech"] = true,
  ["enervate"] = true, ["pyrotechnics"] = true, ["psychic scream"] = true,
  ["dominate mind"] = true, ["psionic storm"] = true, ["ascendance"] = true,
}

-- Shortest path from Hollis Vane's Hall (39800) to the Questmaster's Globe (2497).
local QUESTMASTER_ROOM = 2497
local TO_QUESTMASTER = {
  [39800] = "w", [4649] = "u", [2401] = "u",
  [2410] = "u",  [2411] = "u", [2414] = "u",
}

local CLIMB_LADDER = {
  { label = "normal",       cmd = "dungeon start" },
  { label = "hard",         cmd = "dungeon start hard" },
  { label = "nightmare 1",  cmd = "dungeon start nightmare 1" },
  { label = "nightmare 2",  cmd = "dungeon start nightmare 2" },
  { label = "nightmare 3",  cmd = "dungeon start nightmare 3" },
  { label = "nightmare 4",  cmd = "dungeon start nightmare 4" },
  { label = "nightmare 5",  cmd = "dungeon start nightmare 5" },
  { label = "nightmare 6",  cmd = "dungeon start nightmare 6" },
  { label = "nightmare 7",  cmd = "dungeon start nightmare 7" },
  { label = "nightmare 8",  cmd = "dungeon start nightmare 8" },
  { label = "nightmare 9",  cmd = "dungeon start nightmare 9" },
  { label = "nightmare 10", cmd = "dungeon start nightmare 10" },
}

local FOOD_WORDS = {
  "bread", "rations", "ration", "meat", "pie", "cake", "apple",
  "berry", "cheese", "steak", "jerky", "mushroom", "loaf", "biscuit",
}
local DRINK_WORDS = {
  "waterskin", "skin", "canteen", "flask", "jug", "gourd", "bottle",
}

local STOP_WORDS = {
  a = true, an = true, the = true, of = true, pair = true, set = true,
  some = true, with = true, ["and"] = true, ["in"] = true, ["for"] = true,
}

-- Turn an item's short description (e.g. "a pair of grim gauntlets of the bear")
-- into a precise multi-word MUD target ("'grim gauntlets bear'") so WEAR,
-- COMPARE, RECITE and IDENTIFY hit the exact item instead of an unrelated one.
local function item_target(name)
  if type(name) ~= "string" then return nil end
  local clean = name:gsub("{.", ""):lower():gsub("'", ""):gsub("[^%a%d%-]+", " ")
  local words = {}
  for w in clean:gmatch("%S+") do
    if not STOP_WORDS[w] then
      words[#words + 1] = w
      if #words >= 4 then break end
    end
  end
  if #words == 0 then return nil end
  if #words == 1 then return words[1] end
  return "'" .. table.concat(words, " ") .. "'"
end

local function format_elapsed(secs)
  secs = math.max(0, math.floor(secs or 0))
  local h = math.floor(secs / 3600)
  local m = math.floor((secs % 3600) / 60)
  local s = secs % 60
  if h > 0 then return string.format("%dh %dm", h, m) end
  if m > 0 then return string.format("%dm %ds", m, s) end
  return string.format("%ds", s)
end

local function match_word_list(low, words)
  for _, w in ipairs(words) do
    if string.find(low, "%f[%a]" .. w .. "%f[%A]") then return w end
  end
  return nil
end

-- Spells the autopilot casts, by the names SPELLS lists. Of the attack
-- spells known, affordable, and not blocked by a missing prerequisite,
-- the one with the highest expected single-target damage at the player's
-- level and class goes (mirroring src/magic.c and src/combat_rules.c).
-- None of these strikes a whole room: blizzard, chain lightning and the
-- like would reach the dungeon's friendly NPCs too.
local function dam_each_linear(lv, start_lv, start_val, step1, mid_lv, mid_val, step2)
  if lv < start_lv then return 0 end
  local clamped = math.min(lv, 50)
  local d
  if clamped <= mid_lv then
    d = start_val + (clamped - start_lv) * step1
  else
    d = mid_val + (clamped - mid_lv) * step2
  end
  return d * 1.25
end

local ATTACK_SPELLS = {
  ["tentacles"] = {
    aoe = true,
    damage = function() return 495 end,
  },
  ["acid blast"] = {
    damage = function(lv) return 6.5 * lv end,
  },
  ["lightning bolt"] = {
    damage = function(lv, cls)
      local cap = math.min(math.max(lv, 1), 59)
      local n = (cls == "mage") and cap or math.floor((cap + 1) / 2)
      return 5.5 * n
    end,
  },
  ["flamestrike"] = {
    damage = function(lv, cls)
      local cap = math.min(math.max(lv, 1), 59)
      local n = (cls == "cleric") and cap or math.floor((cap + 1) / 2)
      return 5.0 * n
    end,
  },
  ["shock sphere"] = {
    damage = function(lv) return 4.0 * lv end,
  },
  ["moonbeam"] = {
    requires = "night",
    damage = function(lv) return 3.5 * lv end,
  },
  ["skeletal hands"] = {
    damage = function(lv)
      local h = 1 + (lv >= 20 and 1 or 0) + (lv >= 30 and 1 or 0)
                  + (lv >= 45 and 1 or 0) + (lv >= 55 and 1 or 0)
      return h * 2.5 * math.max(1, math.floor(lv / 3))
    end,
  },
  ["cone of cold"] = {
    aoe = true,
    damage = function(lv) return 1.75 * lv end,
  },
  ["fireball"] = {
    damage = function(lv) return dam_each_linear(lv, 15, 30, 5, 25, 80, 2) end,
  },
  ["icicle"] = {
    damage = function(lv) return dam_each_linear(lv, 15, 30, 5, 25, 80, 2) end,
  },
  ["sunray"] = {
    requires = "light",
    damage = function(lv) return 3.5 * lv end,
  },
  ["vortex"] = {
    damage = function(lv) return 55 + lv end,
  },
  ["geyser"] = {
    requires = "water",
    damage = function(lv) return 55 + lv end,
  },
  ["harm"] = {
    damage = function(lv) return math.min(100, 20 + 2 * lv) end,
  },
  ["colour spray"] = {
    damage = function(lv) return dam_each_linear(lv, 16, 40, 4, 21, 58, 0.72) end,
  },
  ["dust devil"] = {
    damage = function(lv) return 28 + lv end,
  },
  ["shocking grasp"] = {
    damage = function(lv) return dam_each_linear(lv, 7, 20, 4, 15, 39, 0.52) end,
  },
  ["burning hands"] = {
    damage = function(lv) return dam_each_linear(lv, 5, 14, 3.5, 12, 31, 0.45) end,
  },
  ["water burst"] = {
    requires = "water",
    damage = function(lv) return 22.5 + 0.5 * lv end,
  },
  ["cause critical"] = {
    damage = function(lv) return math.max(1, 7.5 + lv) end,
  },
  ["spiritual hammer"] = {
    requires = "hammer",
    damage = function(lv) return 1.67 * lv end,
  },
  ["chill touch"] = {
    damage = function(lv) return dam_each_linear(lv, 3, 6, 1.2, 15, 16, 0.31) end,
  },
  ["cause serious"] = {
    damage = function(lv) return 9 + 0.5 * lv end,
  },
  ["vampiric touch"] = {
    damage = function(lv) return 0.83 * lv + 2.5 end,
  },
  ["magic missile"] = {
    damage = function(lv) return dam_each_linear(lv, 1, 4, 0.35, 20, 9, 0.13) end,
  },
  ["energy drain"] = {
    damage = function(lv) return 0.5 * lv + 1.5 end,
  },
  ["cause light"] = {
    damage = function(lv) return 4.5 + lv / 3 end,
  },
}
-- Kept up between fights when Char.Affects shows them gone.
local BUFF_SPELLS = { "armor", "shield", "stone skin", "giant strength",
                      "bless", "haste", "sanctuary", "infravision" }
-- Best first: one of these on oneself when hurt in a fight.
local HEAL_SPELLS = { "heal", "cure critical", "cure serious", "cure light" }

local DIRS = { n = true, e = true, s = true, w = true, ne = true, nw = true,
               se = true, sw = true, u = true, d = true }
local DIR_WORD = { n = "north", e = "east", s = "south", w = "west", u = "up",
                   d = "down", ne = "northeast", nw = "northwest",
                   se = "southeast", sw = "southwest" }
local REV_DIR  = { n = "s", s = "n", e = "w", w = "e", u = "d", d = "u",
                   ne = "sw", sw = "ne", nw = "se", se = "nw" }

function AP.new(io)
  local self = setmetatable({}, AP)
  self.io = io or {}
  self.cfg = {}
  for k, v in pairs(AP.defaults) do self.cfg[k] = v end
  self.char_name = nil
  self.relogin_pw = (self.io.load_relogin and self.io.load_relogin()) or nil
  self.remort_pw = nil
  self.remort_used = {}
  self.remort_plan = nil
  if self.io.load_remort_plan then
    local saved = self.io.load_remort_plan()
    if saved and saved ~= "" then
      local parsed = self:parse_remort_plan(saved)
      if parsed and #parsed > 0 then self.remort_plan = parsed end
    end
  end
  self.relogin_state = nil
  self.relogin_at = nil
  self.relogin_should_resume = false
  self.relogin_resume_mode = ""
  self:reset_all()
  return self
end

function AP:reset_all()
  self.running = false
  self.room = nil
  self.hp, self.maxhp, self.mana, self.maxmana = nil, nil, nil, nil
  self.fighting = false
  self.chars = {}
  self.next_at = 0
  self.waiting = nil
  self.sleeping = false
  self.dead = false
  self.room_info = nil
  self.corpse_room = nil
  self.last_dungeon_room = nil
  self.return_pending = false
  self.return_tries = 0
  self.run_over = false
  self.return_to_dungeon = false
  self.left_at = nil
  self.recall_tries = 0
  self.recall_blocked = false
  self.walk_hall_tried = false
  self.walk_hall_at = 0
  self.last_cmd_at = self:now()
  self.runs = 0
  self.need_rest = false
  self.spells = {}          -- name -> { level =, mana = } from SPELLS
  self.spells_until = 0     -- SPELLS' rows are read until then
  self.spell_blocked = {}   -- name -> expiry time when a prereq failed
  self.last_cast = nil      -- spell name most recently sent via CAST
  self.target_name = nil    -- current combat target name from Char.Target
  self.target_damage = 0    -- cumulative fight meter damage from Char.Target
  self.pending_spell = nil  -- { name, target, dmg_before, at } awaiting Char.Target delta
  self.spell_obs = {}       -- target_name -> { [spell] = { avg = N, n = count } }
  self.level = nil          -- character level from Char.Status
  self.has_snack = nil      -- nil=unknown, true/false from Char.Items or refusal
  self.has_jug = nil        -- nil=unknown, true/false from Char.Items or refusal
  self.food_word = nil      -- fallback carried food noun from Char.Items
  self.drink_word = nil     -- fallback carried drink noun from Char.Items
  self.heal_draughts = 0    -- carried dungeon healing draughts (Char.Items)
  self.mana_draughts = 0    -- carried dungeon mana draughts (Char.Items)
  self.sight_scrolls = 0    -- carried scrolls of plain sight (Char.Items)
  self.clovers = 0          -- carried four-leaf clovers (Char.Items)
  self.clovers_eaten = 0    -- clovers eaten since luck last wore off (cap at 3)
  self.clover_maxed = false -- true once luck reached its max ("at most +N")
  self.gifts = 0            -- carried Winter Veil wrapped gifts (Char.Items)
  self.gift_alt = false     -- alternate "open gift" / "open 1.gift" to avoid repeat cap
  self.clover_alt = false   -- alternate "eat clover" / "eat 1.clover"
  self.gift_open_blocked_until = 0
  self.hidden_items = {}    -- carried/worn item names with unrevealed hidden affixes
  self.dungeon_gear = {}    -- carried dungeon equipment names (Char.Items)
  self.item_rank = {}       -- item name (lower) -> dungeon quality rank (0..5)
  self.carried_gems = {}    -- { name =, level = } carried dungeon gems (Char.Items)
  self.open_sockets = {}    -- worn item names with at least one empty ("") socket
  self.id_tried = {}        -- item name -> true once identify/scroll tried
  self.id_retries = {}      -- item name -> retry count on mispronounce/fizzle
  self.last_id_item = nil   -- item name most recently sent to recite/identify
  self.recite_failed = false -- true if recite sight mispronounced (prefer identify)
  self.compared = {}        -- item name -> true once compared
  self.compare_queue = {}   -- item name -> true to compare next (after identify)
  self.combine_tried = {}   -- gem type -> true once combine all <type> tried this hall visit
  self.socket_tried = {}    -- item name -> total attempts this hall visit
  self.socket_rejected = {} -- "item|gem" or "item|grade:<g>" -> true when rejected
  self.socket_max_level = {} -- item name -> highest allowed gem level (when "too fine")
  self.last_socket_item = nil
  self.last_socket_gem = nil
  self.last_socket_level = nil
  self.last_socket_grade = nil
  self.hidden_eq_set = {}   -- worn hidden item name -> true
  self.gear_only = false    -- true when AP GEAR was run while stopped
  self.heal_potion_word = nil -- fallback non-draught healing potion noun
  self.mana_potion_word = nil -- fallback non-draught mana potion noun
  self.blind_potion_word = nil -- carried cure-blindness potion target
  self.poison_potion_word = nil -- carried cure-poison / antidote potion target
  self.infra_potion_word = nil -- carried infravision potion target
  self.healer_blocked_until = 0
  self.healer_trip_at = 0
  self.hermie_available = false
  self.hermie_buffed_at = nil
  self.hermie_trip_at = nil
  self.has_light = false    -- true when a light is equipped (slot 0)
  self.light_item = nil     -- carried light item target (lantern/torch/ball)
  self.blinded = false
  self.blinded_since = nil
  self.blinded_from_affects = false
  self.last_need_cmd = nil  -- "snack", "jug", "food", "drink", "heal_draught", "mana_draught", "heal_potion", "mana_potion"
  self.sleep_blocked_until = 0
  self.affects = nil        -- name -> true from Char.Affects (nil: none seen)
  self.buff_tried = {}      -- name -> when last cast
  self.no_mana_until = 0
  self.can_shove = nil      -- nil=unknown, false if told skill not learned
  self.can_shoot = nil      -- nil=unknown, false if told archery not learned
  self.wielding_bow = false -- true when Char.Items.equipment shows a bow
  -- Real-player town loop & baseline metrics.
  self.trains = nil
  self.practices = nil
  self.gold = nil
  self.platinum = nil
  self.skill_pct = {}
  self.skill_cd = {}        -- cmd -> epoch when combat/buff skill may be used again
  self.last_skill_cmd = nil
  self.last_skill_at = 0
  self.gm_skills = nil
  self.reading_practice_until = 0
  self.practice_req_at = 0
  self.stat_maxed = {}
  self.last_train_stat = nil
  self.last_prac_skill = nil
  self.pracs_visited_lv = nil
  self.gains_visited_lv = nil
  self.reading_gain_until = 0
  self.gm_gains = nil
  self.gained_any = false
  self.town_checked_lv = nil
  self.broke_until = 0
  self.train_blocked_until = 0
  self.repair_blocked_until = 0
  self.needs_repair = false
  self.last_repair_run = 0
  self.food_count = 0
  self.recall_scrolls = 0
  self.vendor_junk = {}
  self.drink_empty = false
  self.filled_here = {}
  self.bread_taken = {}
  self.bag_full = false
  self.return_to_dungeon = false
  self.portal_tried_at = nil
  self.errand = nil
  self.stats = {
    deaths = 0, flees = 0, sleeps = 0, potions_used = 0,
    town_trips = 0, bag_full_trips = 0, trains_spent = 0,
    pracs_spent = 0, items_sold = 0, start_level = nil,
  }
  self.last_split_cmd = nil
  self.started_at = nil
  self.milestone_50 = false
  self.milestone_51 = false
  self.qp = nil
  self.qp_checked_at = 0
  self.hero_cost = 5000
  self.going_hero = false
  self.remort_at_level = 54
  self.remort_tried_at = 0
  self.hall_upgraded = false
  self.climb_idx = 1
  self.best_beaten = 1
  self.holding_at_best = false
  self.wins_at_best = 0
  self.failed_at_level = nil
  self:reset_run()
end

function AP:reset_run()
  self.in_run = false
  self.floor, self.floors, self.run_id = nil, nil, nil
  self.floor_cache = {}
  self.run_visited = {}
  self.boss_slain = false
  self.run_won = false
  self.run_failed = false
  self.abandon_run = false
  self.run_deaths = 0
  self.run_started_at = nil
  self.can_start = false
  self.return_from_hall = false
  self.left_reason = nil
  self.start_sent_at = nil
  self.start_tries = 0
  self.has_vault_key = false
  self.hall_salvaged = false
  self.hall_upgraded = false
  self.qp_checked_at = 0
  self.combine_tried = {}
  self.socket_tried = {}
  self.last_socket_item = nil
  self.last_socket_gem = nil
  self.last_socket_level = nil
  self.last_socket_grade = nil
  self.blinded = false
  self.blinded_since = nil
  self.blinded_from_affects = false
  self:reset_floor()
end

function AP:save_floor_state(fl)
  if not fl then return end
  self.floor_cache = self.floor_cache or {}
  self.floor_cache[fl] = {
    rooms = self.rooms,
    visited = self.visited,
    kinds = self.kinds,
    chests_looted = self.chests_looted,
    floor_looted = self.floor_looted,
    shrines_used = self.shrines_used,
    shrine_done = self.shrine_done,
    shrine_pending = self.shrine_pending,
    cleared = self.cleared,
    stair_blocked = self.stair_blocked,
    unfinished_rooms = self.unfinished_rooms,
    bad = self.bad,
    no_foe = self.no_foe,
    pull_failed = self.pull_failed,
    shove_failed = self.shove_failed,
  }
end

function AP:restore_floor_state(fl)
  local st = fl and self.floor_cache and self.floor_cache[fl]
  if not st then return false end
  self.rooms = st.rooms or {}
  self.visited = st.visited or {}
  self.kinds = st.kinds or {}
  self.chests_looted = st.chests_looted or {}
  self.floor_looted = st.floor_looted or {}
  self.shrines_used = st.shrines_used or {}
  self.shrine_done = st.shrine_done or false
  self.shrine_pending = st.shrine_pending or false
  self.cleared = st.cleared or false
  self.stair_blocked = st.stair_blocked or false
  self.unfinished_rooms = st.unfinished_rooms or {}
  self.bad = st.bad or {}
  self.no_foe = st.no_foe or {}
  self.pull_failed = st.pull_failed or {}
  self.shove_failed = st.shove_failed or {}
  -- Keep every room already visited in this run (such as a completed side vault
  -- wing) marked visited so returning to the parent floor never loops back in.
  for rnum in pairs(self.run_visited or {}) do
    self.visited[rnum] = true
  end
  return true
end

function AP:reset_floor()
  self.rooms = {}           -- num -> { exits = {}, doors = {} } for rooms entered
  self.key_here = nil
  self.chest_here = nil
  self.chests_looted = {}
  self.floor_loot_here = nil
  self.floor_looted = {}
  self.filled_here = {}
  self.bread_taken = {}
  self.kinds = {}           -- num -> kind from Dungeon.Map/Room
  self.bad = {}             -- "num:dir" -> failures
  self.shrine_done = false
  self.shrine_here = false
  self.shrine_room = nil
  self.shrines_used = {}    -- room num -> true once DUNGEON SHRINE tried there
  -- On a new floor the first thing is DUNGEON SHRINE, before any move: the
  -- room's text and Room.Info come before Dungeon.End/Map (gmcp.c), so the
  -- entry is not known yet when the bot would otherwise walk off.
  self.shrine_pending = true
  self.visited = {}         -- rooms walked since the last sweep (rooms keeps the map)
  self.cleared = false      -- DUNGEON said (n/n cleared): the stair is open
  self.opened = {}          -- chars signature -> the opener was tried
  self.no_foe = {}          -- room num -> chars signature that answered "not here"
  self.pull_target = nil    -- { from = room, dir = dir, room = crowded_room, tries = n }
  self.pull_failed = {}     -- crowded room num -> true once pull failed/exhausted
  self.shove_failed = {}    -- room num -> true once shove refused there
  self.shove_tries = {}     -- room num -> attempts
  self.unfinished_rooms = {} -- room num -> true when we left/fled/pulled with foes still alive
  self.kill_sent = nil
  self.stair_blocked = false
  self.dark_floor = false
  self.dark_room = false
  self.dark_tried_at = nil
  self.light_ball_pending = false
  self.swept = 0
  self.progress_at = self:now()
  self.status_at = 0
  -- The game sends Room.Info for the room arrived in before Dungeon.End
  -- for the floor left (gmcp.c), so the room stood in survives a reset.
  if self.room_info then self:on_room(self.room_info) end
end

-- ---------------------------------------------------------------- output

function AP:now() return self.io.now and self.io.now() or os.time() end

local DIR_CMD = { n = true, e = true, s = true, w = true, u = true, d = true,
                  north = true, east = true, south = true, west = true, up = true, down = true }

function AP:send(cmd)
  if not self.io.send then return end
  self.last_cmd_at = self:now()
  if type(cmd) == "string" and #cmd > 1 and not DIR_CMD[cmd] then
    if cmd == self.last_sent_cmd then
      self.last_sent_repeat = (self.last_sent_repeat or 0) + 1
      -- Server disconnects at 25 identical non-direction commands ("PUT A LID ON IT").
      -- Interleave a harmless command at 10 repeats so d->repeat always resets to 0.
      if self.last_sent_repeat >= 10 then
        local breaker = (cmd == "time") and "look" or "time"
        self.io.send(breaker)
        self.last_sent_repeat = 0
      end
    else
      self.last_sent_cmd = cmd
      self.last_sent_repeat = 0
    end
  end
  self.io.send(cmd)
end

function AP:say(msg)
  if msg ~= self.last_said then
    self.last_said = msg
    if self.io.log then self.io.log(msg) end
  end
end

function AP:wait(seconds)
  self.next_at = self:now() + seconds
end

function AP:pct(cur, max)
  if not cur or not max or max <= 0 then return 100 end
  return math.floor(cur * 100 / max)
end

local NON_MANA_CLASSES = { warrior = true, thief = true, monk = true }

function AP:hp_pct() return self:pct(self.hp, self.maxhp) end
function AP:mana_pct() return self:pct(self.mana, self.maxmana) end
function AP:mv_pct() return self:pct(self.mv, self.maxmv) end

function AP:uses_mana()
  if not self.maxmana or self.maxmana <= 0 then return false end
  if not self.cfg.cast then return false end
  if self.class and NON_MANA_CLASSES[self.class] then return false end
  return true
end

function AP:in_dungeon()
  local r = self.room
  if r ~= nil then
    return r >= self.cfg.dungeon_lo and r <= self.cfg.dungeon_hi
  end
  return self.in_run == true
end

function AP:climb_label(idx)
  local entry = CLIMB_LADDER[idx or self.climb_idx or 1]
  return entry and entry.label or "normal"
end

function AP:climb_on_win(now)
  self.runs = self.runs + 1
  local run_secs = self.run_started_at and (now - self.run_started_at) or nil
  local total_secs = self.started_at and (now - self.started_at) or nil
  local cur_label = self:climb_label(self.climb_idx)
  local bits = { "run #" .. self.runs .. " done" }
  if self.cfg.climb then bits[#bits + 1] = "(" .. cur_label .. ")" end
  if run_secs then bits[#bits + 1] = "in " .. format_elapsed(run_secs) end
  if self.level then bits[#bits + 1] = "level " .. self.level end
  if total_secs then bits[#bits + 1] = "elapsed " .. format_elapsed(total_secs) end

  if self.cfg.climb then
    if self.climb_idx > (self.best_beaten or 1) then
      self.best_beaten = self.climb_idx
    end
    if self.holding_at_best then
      self.wins_at_best = (self.wins_at_best or 0) + 1
      local leveled_up = self.level and self.failed_at_level and (self.level >= self.failed_at_level + 2)
      if (leveled_up or self.wins_at_best >= 2) and self.climb_idx < #CLIMB_LADDER then
        self.holding_at_best = false
        self.wins_at_best = 0
        self.climb_idx = self.climb_idx + 1
        self.cfg.start_cmd = CLIMB_LADDER[self.climb_idx].cmd
        bits[#bits + 1] = "-> retrying " .. self:climb_label(self.climb_idx)
      else
        bits[#bits + 1] = "-> staying on " .. self:climb_label(self.climb_idx)
      end
    elseif self.climb_idx < #CLIMB_LADDER then
      self.climb_idx = self.climb_idx + 1
      self.cfg.start_cmd = CLIMB_LADDER[self.climb_idx].cmd
      bits[#bits + 1] = "-> stepping up to " .. self:climb_label(self.climb_idx)
    end
  end
  self.last_said = nil
  self:say(table.concat(bits, " ") .. ". Back to the hall.")
end

function AP:climb_on_fail(why)
  if not self.cfg.climb then return end
  local target = math.max(1, math.min(self.best_beaten or 1, (self.climb_idx or 1) - 1))
  local was = self:climb_label(self.climb_idx)
  self.climb_idx = target
  self.cfg.start_cmd = CLIMB_LADDER[target].cmd
  self.holding_at_best = true
  self.wins_at_best = 0
  self.failed_at_level = self.level
  self.last_said = nil
  self:say(was .. " too hard (" .. tostring(why or "failed") .. "); stepping back to "
           .. self:climb_label(target) .. ".")
end

-- ---------------------------------------------------------------- control

function AP:start(mode)
  mode = type(mode) == "string" and mode:gsub("^%s+", ""):gsub("%s+$", "") or ""
  if mode:lower():find("^hyrule") then
    return self:start_hyrule(mode:gsub("^[Hh][Yy][Rr][Uu][Ll][Ee]%s*", ""))
  end
  self.hyrule_mode = false
  self.relogin_resume_mode = mode
  local nm = tonumber(string.match(mode, "^nightmare%s+(%d+)$"))

  -- Already running: continue seamlessly instead of wiping run state.
  if self.running then
    if mode == "normal" then
      self.cfg.climb = false
      self.climb_idx = 1
      self.cfg.start_cmd = CLIMB_LADDER[1].cmd
    elseif mode == "hard" then
      self.cfg.climb = true
      self.climb_idx = 2
      self.cfg.start_cmd = CLIMB_LADDER[2].cmd
    elseif nm and nm >= 1 and nm <= 10 then
      self.cfg.climb = true
      self.climb_idx = math.min(#CLIMB_LADDER, 2 + nm)
      self.cfg.start_cmd = CLIMB_LADDER[self.climb_idx].cmd
    elseif mode == "climb" then
      self.cfg.climb = true
    end
    self.last_said = nil
    self:say("already running (continuing"
             .. (self.cfg.climb and ("; climb: " .. self:climb_label(self.climb_idx)) or "")
             .. ").")
    return
  end

  self:reset_all()
  self.running = true
  self.started_at = self:now()
  self.hall_salvaged = false
  if mode == "normal" then
    self.cfg.climb = false
    self.climb_idx = 1
    self.best_beaten = 1
    self.cfg.start_cmd = CLIMB_LADDER[1].cmd
  elseif mode == "hard" then
    self.cfg.climb = true
    self.climb_idx = 2
    self.best_beaten = 1
    self.cfg.start_cmd = CLIMB_LADDER[2].cmd
  elseif nm and nm >= 1 and nm <= 10 then
    self.cfg.climb = true
    self.climb_idx = math.min(#CLIMB_LADDER, 2 + nm)
    self.best_beaten = math.max(1, self.climb_idx - 1)
    self.cfg.start_cmd = "dungeon start nightmare " .. nm
  else
    -- Default (`ap start` or `ap start climb`): climb normal -> hard -> nightmare 1..10.
    self.cfg.climb = true
    self.climb_idx = 1
    self.best_beaten = 1
    self.cfg.start_cmd = CLIMB_LADDER[1].cmd
  end
  self:say("on: " .. self.cfg.start_cmd
           .. (self.cfg.climb and " (climb mode: normal -> hard -> nightmare 1..10)" or "")
           .. ", then every floor. AP STOP stops.")
  self:send("wake")
  if self.cfg.loot then
    -- AUTOLOOT and AUTOGOLD toggle: ask first, and turn on only what is off.
    self:send("autolist")
  end
  self:read_spells()
  if self.cfg.town_errands then
    self:send("score")
  end
  self.reading_practice_until = self:now() + 20
  self.practice_req_at = self:now()
  self:send("practice")
  self:send("dungeon")
  self:wait(2)
end

function AP:stop(why)
  self.relogin_should_resume = false
  if self.relogin_state == "await_resume" then
    self.relogin_state = nil
    self.relogin_at = nil
  end
  if self.running then
    self.running = false
    self:say("off" .. (why and (": " .. why) or "."))
  end
end

function AP:on_disconnect()
  if not self.relogin_pw or not self.char_name or self.char_name == "" then return end
  if self.running then
    self.relogin_should_resume = true
    self.running = false
  end
  self.relogin_state = "disconnected"
  self.relogin_at = self:now() + 10
  self.last_said = nil
  self:say("disconnected: will reconnect and relogin as " .. self.char_name .. " in 10s.")
end

function AP:on_connect()
  if self.relogin_state == "disconnected" and self.relogin_pw and self.char_name and self.char_name ~= "" then
    self.relogin_state = "await_name"
    self.relogin_at = self:now() + 5
    self.last_said = nil
    self:say("connected: logging back in as " .. self.char_name .. ".")
  end
end

function AP:finish_relogin()
  if self.io.on_login then self.io.on_login() end
  if self.relogin_should_resume then
    self.relogin_state = "await_resume"
    self.relogin_at = self:now() + 2
    self.last_said = nil
    self:say("logged back in as " .. (self.char_name or "?") .. ": resuming autopilot in 2s.")
  else
    self.relogin_state = nil
    self.relogin_at = nil
    self.last_said = nil
    self:say("logged back in as " .. (self.char_name or "?") .. ".")
  end
end

function AP:status()
  local s = { self.running and "running" or "stopped" }
  -- 3b. Hungry or thirsty: use endless snack pack / endless water jug (or carried food/drink) right away.
  if (self.hungry and (self.has_snack ~= false or self.food_word))
      or (self.thirsty and (self.has_jug ~= false or self.drink_word)) then
    if self:tend_needs(false) then
      self:wait(1)
      return
    end
  end

  if self.hyrule_mode then
    local combo = self:hyrule_combo()
    local d = HYRULE_DATA and HYRULE_DATA.dungeons and HYRULE_DATA.dungeons[self.hy_level or 1]
    s[#s + 1] = string.format("hyrule L%d (%s) as %s/%s lv%s [%d runs logged]",
      self.hy_level or 1, d and d.title or "?",
      combo and combo.cls or "?", combo and combo.guild or "?",
      tostring(self.level or (d and d.target_lv) or "?"),
      #(self.hy_results or {}))
  elseif self:in_dungeon() then
    s[#s + 1] = string.format("floor %s of %s", tostring(self.floor or "?"),
                              tostring(self.floors or "?"))
    local walked = 0
    for _ in pairs(self.rooms) do walked = walked + 1 end
    s[#s + 1] = walked .. " rooms walked"
  else
    s[#s + 1] = self.room == self.cfg.hall and "in the hall" or "outside"
  end
  s[#s + 1] = "hp " .. self:hp_pct() .. "%"
  if self:attack_spell() then s[#s + 1] = "casting " .. self:attack_spell() end
  if self.cfg.climb then
    s[#s + 1] = "climb: " .. self:climb_label(self.climb_idx)
        .. " (best " .. self:climb_label(self.best_beaten) .. ")"
  end
  if self.started_at then s[#s + 1] = "elapsed " .. format_elapsed(self:now() - self.started_at) end
  s[#s + 1] = self.runs .. " run(s) done"
  s[#s + 1] = "v" .. tostring(AP.VERSION or "?")
  self.last_said = nil
  self:say(table.concat(s, ", "))
end

-- ---------------------------------------------------------------- input

function AP:gmcp(name, data)
  if type(data) ~= "table" then return end
  if name == "Char.Status" then
    if type(data.name) == "string" and data.name ~= "" then
      self.char_name = data.name
      if self.relogin_state == "await_motd" or self.relogin_state == "await_password" then
        self:finish_relogin()
      end
    end
    local prev_cls = self.class
    if type(data.class) == "string" then self.class = data.class:lower() end
    if type(data.race) == "string" and data.race ~= "" then self.race = data.race:lower() end
    if tonumber(data.level) then
      local prev_lv = self.level
      local lv = tonumber(data.level)
      self.level = lv
      if prev_lv and lv and lv ~= prev_lv then
        self.all_gains_done = false
      end
      if prev_lv and prev_lv >= 50 and lv < 10 then
        -- Remorted back to level 3: record previous class & reset climb ladder, skills, and hero state.
        if prev_cls then self.remort_used[prev_cls] = true end
        self.cfg.remort_cmd = nil
        if self.remort_plan and #self.remort_plan > 0 then
          table.remove(self.remort_plan, 1)
          self:save_remort_plan()
          if #self.remort_plan == 0 then
            self.cfg.auto_remort = false
          end
        end
        self.climb_idx = 1
        self.best_beaten = 1
        self.holding_at_best = false
        self.wins_at_best = 0
        self.failed_at_level = nil
        if self.cfg.climb then self.cfg.start_cmd = CLIMB_LADDER[1].cmd end
        self.milestone_50 = false
        self.milestone_51 = false
        self.hero_cost = 5000
        self.going_hero = false
        self.qp = nil
        self.qp_checked_at = 0
        self.remort_at_level = math.min(58, (self.remort_at_level or 54) + 1)
        self.spells = {}
        self.skill_pct = {}
        self.skill_cd = {}
        self.last_skill_cmd = nil
        self.pracs_visited_lv = nil
        self.gains_visited_lv = nil
        self.town_checked_lv = nil
        self.return_to_dungeon = false
        self.bag_full = false
        self.needs_repair = false
        if self.cfg.cast then self:read_spells() end
        self.reading_practice_until = self:now() + 3
        self:send("score")
        self:send("practice")
        self.last_said = nil
        local note = (self.remort_plan and #self.remort_plan == 0)
          and "reached final planned life; auto-remort complete."
          or ("next remort at level " .. self.remort_at_level .. ".")
        self:say("remorted to level " .. lv .. " (" .. note .. ")")
      end
      if self.running and self.started_at then
        if lv >= 50 and not self.milestone_50 then
          self.milestone_50 = true
          self.last_said = nil
          self:say("milestone: reached level 50 in " .. format_elapsed(self:now() - self.started_at)
                   .. " (" .. self.runs .. " runs).")
        end
        if lv >= 51 and not self.milestone_51 then
          self.milestone_51 = true
          self.last_said = nil
          self:say("milestone: reached Hero (level 51) in " .. format_elapsed(self:now() - self.started_at)
                   .. " (" .. self.runs .. " runs).")
        end
      end
      if self.stats and not self.stats.start_level then
        self.stats.start_level = lv
      end
      if self.town_checked_lv == nil then
        self.town_checked_lv = lv
      end
    end
  elseif name == "Char.Affects" then
    self.affects = {}
    for _, a in ipairs(type(data.affects) == "table" and data.affects or {}) do
      if type(a) == "table" and a.name then self.affects[tostring(a.name):lower()] = true end
    end
    if self.affects["blindness"] or self.affects["dirt kicking"] then
      self.blinded = true
      self.blinded_since = self.blinded_since or self:now()
      self.blinded_from_affects = true
    elseif self.blinded_from_affects then
      self.blinded = false
      self.blinded_since = nil
      self.blinded_from_affects = false
    end
    if self.affects["infravision"] then
      self.dark_room = false
    end
    if not self.affects["luck"] then
      self.clovers_eaten = 0
      self.clover_maxed = false
    end
  elseif name == "Char.Items" then
    if type(data.inventory) == "table" then
      local snack, jug = false, false
      local food_word, drink_word = nil, nil
      local hd, md = 0, 0
      local hp_pot, mp_pot, blind_pot, poison_pot, infra_pot = nil, nil, nil, nil, nil
      local light_item = nil
      local vkey = false
      local sights = 0
      local clovers, gifts = 0, 0
      local hidden_list, gear_list, gem_list = {}, {}, {}
      local food_count, recall_scrolls = 0, 0
      local vendor_junk = {}
      local inv_weapons = {}
      local diploma_in_inv = false
      for _, it in ipairs(data.inventory) do
        if type(it) == "table" and type(it.name) == "string" then
          local low = it.name:lower()
          local is_keep = false
          if type(it.type) == "string" and it.type:lower() == "weapon" then
            local is_ranged = string.find(low, "boomerang", 1, true)
                or string.find(low, "short bow", 1, true)
                or string.find(low, "silver arrow", 1, true)
            if not is_ranged then
              inv_weapons[#inv_weapons + 1] = {
                name = it.name,
                target = item_target(it.name),
                level = tonumber(it.level) or 0,
              }
            end
          end
          if string.find(low, "endless snack", 1, true) then snack = true; is_keep = true end
          if string.find(low, "endless water", 1, true) then jug = true; is_keep = true end
          if string.find(low, "vault key", 1, true) then vkey = true; is_keep = true end
          if string.find(low, "plain sight", 1, true) then sights = sights + 1; is_keep = true end
          if string.find(low, "four-leaf clover", 1, true) then clovers = clovers + 1; is_keep = true end
          if string.find(low, "wrapped gift", 1, true) then gifts = gifts + 1; is_keep = true end
          if string.find(low, "scroll", 1, true) and string.find(low, "recall", 1, true) then
            recall_scrolls = recall_scrolls + 1; is_keep = true
          end
          if type(it.dungeon) == "table" then
            is_keep = true
            if tonumber(it.dungeon.rank) then
              self.item_rank[low] = tonumber(it.dungeon.rank)
            end
            if it.dungeon.hidden == true then
              hidden_list[#hidden_list + 1] = it.name
            end
            if it.dungeon.gem then
              gem_list[#gem_list + 1] = {
                name = it.dungeon.gem,
                type = type(it.dungeon.type) == "string" and it.dungeon.type:lower() or nil,
                grade = type(it.dungeon.grade) == "string" and it.dungeon.grade:lower() or nil,
                level = tonumber(it.dungeon.level) or 1,
              }
            elseif it.dungeon.quality then
              gear_list[#gear_list + 1] = it.name
              if tonumber(it.dungeon.rank) then
                self.item_rank[low] = tonumber(it.dungeon.rank)
              end
            end
          end
          if not string.find(low, "endless snack", 1, true) then
            local fw = match_word_list(low, FOOD_WORDS)
            if fw then
              food_count = food_count + 1
              is_keep = true
              if not food_word then food_word = fw end
            end
          end
          if not string.find(low, "endless water", 1, true)
              and not string.find(low, "potion", 1, true)
              and not string.find(low, "draught", 1, true) then
            local dw = match_word_list(low, DRINK_WORDS)
            if dw then
              is_keep = true
              if not drink_word then drink_word = dw end
            end
          end
          if string.find(low, "draught", 1, true) then
            is_keep = true
            if string.find(low, "healing", 1, true) then hd = hd + 1 end
            if string.find(low, "mana", 1, true) then md = md + 1 end
          elseif string.find(low, "potion", 1, true) or string.find(low, "elixir", 1, true)
              or string.find(low, "vial", 1, true) then
            is_keep = true
            local w = string.match(low, "([%a%-]+)%W*$")
            if not blind_pot and string.find(low, "blind", 1, true) then
              blind_pot = item_target(it.name) or w or "potion"
            elseif not poison_pot and (string.find(low, "poison", 1, true)
                or string.find(low, "antidote", 1, true)
                or string.find(low, "sea green", 1, true)
                or string.find(low, "murky violet", 1, true)) then
              poison_pot = item_target(it.name) or w or "potion"
            elseif not infra_pot and string.find(low, "infra", 1, true) then
              infra_pot = item_target(it.name) or w or "potion"
            elseif not hp_pot and (string.find(low, "heal", 1, true)
                or string.find(low, "cure", 1, true)
                or string.find(low, "restore", 1, true)) then
              hp_pot = w or "potion"
            elseif not mp_pot and string.find(low, "mana", 1, true) then
              mp_pot = w or "potion"
            end
          elseif (string.find(low, "lantern", 1, true)
              or string.find(low, "torch", 1, true)
              or string.find(low, "ball of light", 1, true)
              or string.find(low, "orb of light", 1, true)
              or string.find(low, "glowing ball", 1, true)
              or string.find(low, "candle", 1, true)
              or string.find(low, "lamp", 1, true)) then
            is_keep = true
            if not light_item then light_item = item_target(it.name) end
          elseif string.find(low, "diploma", 1, true) then
            is_keep = true
            diploma_in_inv = true
          elseif string.find(low, "key", 1, true) or string.find(low, "bag", 1, true)
              or string.find(low, "backpack", 1, true) or string.find(low, "pouch", 1, true)
              or string.find(low, "token", 1, true) or string.find(low, "scroll", 1, true)
              or string.find(low, "compass", 1, true) or string.find(low, "map", 1, true) then
            is_keep = true
          end
          if not is_keep then
            vendor_junk[#vendor_junk + 1] = it.name
          end
        end
      end
      self.has_snack = snack
      self.has_jug = jug
      self.food_word = food_word
      self.drink_word = drink_word
      self.food_count = food_count
      self.recall_scrolls = recall_scrolls
      self.vendor_junk = vendor_junk
      self.has_vault_key = vkey
      table.sort(gem_list, function(a, b) return a.level > b.level end)
      self.heal_draughts = hd
      self.mana_draughts = md
      self.sight_scrolls = sights
      self.clovers = clovers
      self.gifts = gifts
      self.hidden_inv = hidden_list
      self.dungeon_gear = gear_list
      self.carried_gems = gem_list
      self.heal_potion_word = hp_pot
      self.mana_potion_word = mp_pot
      self.blind_potion_word = blind_pot
      self.poison_potion_word = poison_pot
      self.infra_potion_word = infra_pot
      self.light_item = light_item
      self.inv_weapons = inv_weapons
      self.diploma_in_inv = diploma_in_inv
    end
    if type(data.equipment) == "table" then
      local bow = false
      local has_light = false
      local wielded_name = nil
      local diploma_held = false
      local eq_by_slot = {}
      local hidden_eq, sockets_list = {}, {}
      for _, it in ipairs(data.equipment) do
        if type(it) == "table" and type(it.name) == "string" then
          local low = it.name:lower()
          local slot = tonumber(it.slot)
          if slot then eq_by_slot[slot] = it.name end
          if slot == 0 then has_light = true end
          if slot == 16 then wielded_name = it.name end
          if string.find(low, "diploma", 1, true) then diploma_held = true end
          if string.find(low, "%f[%a]bow%f[%A]")
              or string.find(low, "shortbow", 1, true)
              or string.find(low, "longbow", 1, true)
              or string.find(low, "crossbow", 1, true) then
            bow = true
          end
          if type(it.dungeon) == "table" then
            if tonumber(it.dungeon.rank) then
              self.item_rank[low] = tonumber(it.dungeon.rank)
            end
            if it.dungeon.hidden == true then
              hidden_eq[#hidden_eq + 1] = it.name
            end
            if type(it.dungeon.sockets) == "table" then
              for _, s in ipairs(it.dungeon.sockets) do
                if s == "" then
                  sockets_list[#sockets_list + 1] = it.name
                  break
                end
              end
            end
          end
        end
      end
      self.wielding_bow = bow
      self.has_light = has_light
      self.wielded_weapon_name = wielded_name
      self.diploma_held = diploma_held
      self.eq_by_slot = eq_by_slot
      self.hidden_eq = hidden_eq
      local eq_set = {}
      for _, n in ipairs(hidden_eq) do eq_set[n] = true end
      self.hidden_eq_set = eq_set
      self.open_sockets = sockets_list
    end
    -- Combine hidden items from both worn equipment and carried inventory.
    if type(data.inventory) == "table" or type(data.equipment) == "table" then
      local combined = {}
      for _, n in ipairs(self.hidden_eq or {}) do combined[#combined + 1] = n end
      for _, n in ipairs(self.hidden_inv or {}) do combined[#combined + 1] = n end
      self.hidden_items = combined
    end
  elseif name == "Char.Vitals" then
    self.hp = tonumber(data.hp) or self.hp
    self.maxhp = tonumber(data.maxhp) or self.maxhp
    self.mana = tonumber(data.mana) or self.mana
    self.maxmana = tonumber(data.maxmana) or self.maxmana
    self.mv = tonumber(data.mv or data.move or data.moves) or self.mv
    self.maxmv = tonumber(data.maxmv or data.maxmove or data.maxmoves) or self.maxmv
    if self.tired and self.maxmv and self.maxmv > 0 and self:mv_pct() >= 60 then
      self.tired = false
    end
    if self.hyrule_mode and self.maxhp and self.maxhp > 0 then
      local p = self:hp_pct()
      if p < (self.hy_d_min_hp or 100) then self.hy_d_min_hp = p end
    end
  elseif name == "Char.Target" then
    local was = self.fighting
    self.fighting = data.fighting == true
    if self.fighting then
      self.progress_at = self:now()
      if not was then self.fight_started = self:now() end
      local tname = type(data.name) == "string" and data.name ~= "" and data.name:lower() or self.target_name
      local tdmg = tonumber(data.damage)
      if self.pending_spell and tdmg ~= nil and tname and self.pending_spell.target == tname
          and self:now() - (self.pending_spell.at or 0) <= 10 then
        local delta = math.max(0, tdmg - (self.pending_spell.dmg_before or 0))
        self:record_spell_damage(tname, self.pending_spell.name, delta)
        self.pending_spell = nil
      end
      self.target_name = tname
      if tdmg ~= nil then self.target_damage = tdmg end
    elseif was then
      if self.pending_spell and type(data.last) == "table" and tonumber(data.last.damage) then
        local delta = math.max(0, tonumber(data.last.damage) - (self.pending_spell.dmg_before or 0))
        if delta > 0 then
          self:record_spell_damage(self.pending_spell.target, self.pending_spell.name, delta)
        end
      end
      self.pending_spell = nil
      self.target_name = nil
      self.target_damage = 0
      self:after_fight()
      if self.running and next(self.skill_pct or {}) == nil
          and self:now() - (self.practice_req_at or 0) >= 15 then
        self.reading_practice_until = self:now() + 20
        self.practice_req_at = self:now()
        self:send("practice")
      end
    end
  elseif name == "Room.Chars" then
    self.chars = type(data.chars) == "table" and data.chars or {}
  elseif name == "Room.Info" then
    self:on_room(data)
  elseif name == "Dungeon.Map" or name == "Dungeon.Room" then
    if name == "Dungeon.Map" then
      local same_run = self.run_id ~= nil and self.run_id == data.run
      if self.run_id ~= data.run or self.floor ~= data.floor then
        if self.floor and self.floor ~= data.floor then
          if same_run and next(self.rooms or {}) ~= nil then
            self:save_floor_state(self.floor)
          end
          if not (same_run and self:restore_floor_state(data.floor)) then
            self:reset_floor()
          end
        end
        if not self.in_run then
          self.run_started_at = self:now()
          self:say("in the run: " .. tostring(data.name or ""))
        end
        self.in_run = true
        self.run_id, self.floor = data.run, data.floor
        self.floors = data.floors or self.floors
        self:say(string.format("floor %s of %s", tostring(self.floor), tostring(self.floors or "?")))
      end
    end
    self.in_run = true
    self.return_pending = false
    self.return_tries = 0
    self.run_over = false
    for _, r in ipairs(type(data.rooms) == "table" and data.rooms or {}) do
      local rnum = tonumber(r.num)
      if rnum and r.kind and (r.kind ~= "room" or self.kinds[rnum] == nil) then
        self.kinds[rnum] = r.kind
      end
      if rnum and type(r.exits) == "table" and not self.rooms[rnum] then
        local exits, doors = {}, {}
        for d, target in pairs(r.exits) do
          local dir = tostring(d):lower()
          local to = tonumber(target)
          if DIRS[dir] and to then exits[dir] = to end
        end
        if type(r.doors) == "table" then
          for d, state in pairs(r.doors) do doors[tostring(d):lower()] = state end
        end
        if next(exits) ~= nil then self.rooms[rnum] = { exits = exits, doors = doors } end
      end
      if rnum and r.visited == true then
        self.visited[rnum] = true
        self.run_visited = self.run_visited or {}
        self.run_visited[rnum] = true
      end
    end
    if data.num then
      local rnum = tonumber(data.num)
      if rnum and data.kind and (data.kind ~= "room" or self.kinds[rnum] == nil) then
        self.kinds[rnum] = data.kind
      end
      if rnum and type(data.exits) == "table" and not self.rooms[rnum] then
        local exits, doors = {}, {}
        for d, target in pairs(data.exits) do
          local dir = tostring(d):lower()
          local to = tonumber(target)
          if DIRS[dir] and to then exits[dir] = to end
        end
        if type(data.doors) == "table" then
          for d, state in pairs(data.doors) do doors[tostring(d):lower()] = state end
        end
        if next(exits) ~= nil then self.rooms[rnum] = { exits = exits, doors = doors } end
      end
    end
  elseif name == "Dungeon.End" then
    if data.reason == "floor" then
      self:save_floor_state(tonumber(data.floor) or self.floor)
      self:reset_floor()
      self.floor = (tonumber(data.floor) or self.floor or 0) + 1
    elseif self.boss_slain or self.run_won then
      self:climb_on_win(self:now())
      self:reset_run()
    else
      -- Out of the run but not finished: most often a death, whose line
      -- may come just after this. What was walked is kept for DUNGEON
      -- RETURN (dungeon_map.c keeps its record the same way); a real end
      -- is forgotten once outside (decide_outside).
      self.in_run = false
      self.left_at = self:now()
      self.left_reason = data.reason
      if self.abandon_run or self.run_failed or not (self.dead or self.corpse_room) then
        self.run_over = true
      end
    end
  end
end

function AP:sig()
  local t = {}
  for _, c in ipairs(self.chars) do
    if c.npc then t[#t + 1] = tostring(c.name) end
  end
  table.sort(t)
  return table.concat(t, "|")
end

-- Foes on us at once: NPCs here fighting (Room.Chars "fighting"), or
-- aggressive ones when that is all there is to go by.
function AP:pack()
  local n = 0
  for _, c in ipairs(self.chars) do
    if c.npc and (c.fighting or c.aggressive) then n = n + 1 end
  end
  return n
end

-- The fight opener: AP OPENER's, else backstab for a thief (Char.Status).
function AP:opener()
  if self.cfg.opener == false then return nil end
  if self.cfg.opener then return self.cfg.opener end
  if self.class == "thief" then return "backstab" end
  local spell = self:attack_spell()
  if spell then return "cast '" .. spell .. "'" end
  return nil
end

-- ---------------------------------------------------------------- spells

-- SPELLS: each row is the spells learned at a level, with what CAST
-- charges ("magic missile        13 mana"), or n/a when not reached yet.
function AP:read_spells(secs)
  self.spells = {}
  self.spell_blocked = {}
  self.spells_until = self:now() + (secs or 4)
  self.spells_level = nil
  self:send("spells")
end

function AP:spell_row(text)
  local lev, rest = string.match(text, "^%s*Level%s+(%d+):(.*)$")
  if lev then
    self.spells_level = tonumber(lev)
  else
    rest = string.match(text, "^%s*Staff:(.*)$")
    if rest then self.spells_level = 999
    elseif string.match(text, "^%s+%a") and self.spells_level then rest = text
    else return false end
  end
  local found = lev ~= nil
  for name, cost in string.gmatch(rest, "(%a[%a' %-]-)%s+(%d+) mana") do
    self.spells[name:lower()] = { level = self.spells_level, mana = tonumber(cost) }
    found = true
  end
  return found
end

function AP:can_cast(name)
  local s = self.spells[name]
  local blocked_until = self.spell_blocked and self.spell_blocked[name]
  local granted_hy = self.hyrule_mode and (self.hy_level or 1) >= 4
      and (name == "sanctuary" or name == "haste")
  return s ~= nil and self.cfg.cast and (self.mana or 0) >= s.mana
      and (granted_hy or not s.level or not self.level or s.level <= self.level)
      and self:now() >= self.no_mana_until
      and (not blocked_until or self:now() >= blocked_until)
end

function AP:block_spell(name, secs)
  if not name then return end
  self.spell_blocked = self.spell_blocked or {}
  self.spell_blocked[name] = self:now() + (secs or 180)
  if self.fighting then self.next_at = 0 end
end

function AP:caster_level()
  if self.level and self.level > 0 then return self.level end
  local hi = 1
  for _, s in pairs(self.spells) do
    if s.level and s.level < 999 and s.level > hi then hi = s.level end
  end
  return hi
end

function AP:spell_damage(name)
  local def = ATTACK_SPELLS[name]
  if not def then return 0 end
  return def.damage(self:caster_level(), self.class)
end

function AP:record_spell_damage(target_key, spell, dmg)
  if not target_key or not spell or dmg == nil then return end
  self.spell_obs = self.spell_obs or {}
  local t = self.spell_obs[target_key]
  if not t then
    t = {}
    self.spell_obs[target_key] = t
  end
  local rec = t[spell]
  if not rec then
    t[spell] = { avg = dmg, n = 1 }
  else
    -- Exponential moving average so recent observations stay responsive.
    rec.n = rec.n + 1
    rec.avg = (rec.avg * 0.6) + (dmg * 0.4)
  end
end

-- The most damaging attack spell known, affordable, and usable now, or nil.
-- During combat against a named target (Char.Target), explores the top 3
-- theoretical spells once each to measure actual damage dealt (catching
-- immunities/resistances/vulnerabilities) and then uses whichever dealt the most.
function AP:attack_spell()
  local cands = {}
  for name, def in pairs(ATTACK_SPELLS) do
    local s = self.spells[name]
    if s and self:can_cast(name) then
      cands[#cands + 1] = {
        name = name,
        dmg = self:spell_damage(name),
        req = def.requires ~= nil,
        mana = s.mana or 0,
      }
    end
  end
  if #cands == 0 then return nil end
  table.sort(cands, function(a, b)
    if math.abs(a.dmg - b.dmg) > 0.5 then return a.dmg > b.dmg end
    if a.req ~= b.req then return not a.req end
    if a.mana ~= b.mana then return a.mana < b.mana end
    return a.name < b.name
  end)

  if self.fighting and self.target_name then
    local obs = self.spell_obs and self.spell_obs[self.target_name]
    local obs_count = 0
    local best_avail_obs = 0
    if obs then
      for _ in pairs(obs) do obs_count = obs_count + 1 end
      for _, c in ipairs(cands) do
        local rec = obs[c.name]
        if rec and rec.avg > best_avail_obs then best_avail_obs = rec.avg end
      end
    end
    -- Phase 1: try up to 3 top theoretical spells once on this target type
    -- (or keep probing if every observed castable spell dealt 0 damage).
    if obs_count < 3 or best_avail_obs <= 0 then
      local probe_n = math.min(3, #cands)
      for i = 1, probe_n do
        local c = cands[i]
        if not obs or not obs[c.name] then
          return c.name
        end
      end
    end
    -- Phase 2: pick whichever observed spell deals the most actual damage here.
    local best, best_obs, best_mana, best_theo = nil, -1, 9999, -1
    for _, c in ipairs(cands) do
      local rec = obs and obs[c.name]
      local score = rec and rec.avg or c.dmg
      if score > best_obs + 0.5
          or (math.abs(score - best_obs) <= 0.5 and (c.mana < best_mana or (c.mana == best_mana and c.dmg > best_theo))) then
        best, best_obs, best_mana, best_theo = c.name, score, c.mana, c.dmg
      end
    end
    if best then return best end
  end

  return cands[1].name
end

function AP:heal_spell()
  for _, name in ipairs(HEAL_SPELLS) do
    if self:can_cast(name) then return name end
  end
  return nil
end

-- A buff that has worn off (Char.Affects) and is not just tried.
function AP:buff_spell()
  if not self.affects or self:mana_pct() < self.cfg.buff_above_mana then return nil end
  local now = self:now()
  for _, name in ipairs(BUFF_SPELLS) do
    if not self.affects[name] and self:can_cast(name)
        and now - (self.buff_tried[name] or -1e9) > 30 then
      return name
    end
  end
  return nil
end

function AP:foes_here()
  for _, c in ipairs(self.chars) do
    if c.npc then
      return self.no_foe[self.room] ~= self:sig()
    end
  end
  return false
end

function AP:foe_count()
  if not self:foes_here() then return 0 end
  local n = 0
  for _, c in ipairs(self.chars) do
    if c.npc then n = n + 1 end
  end
  return n
end

function AP:can_pull()
  return self:can_cast("lure") or (self.wielding_bow and self.can_shoot ~= false)
end

-- An open, unlocked non-down exit from the current room; when visited_only
-- is true, requires a room already explored (safe to step back into for a pull).
function AP:split_exit(visited_only)
  local r = self.rooms[self.room]
  if not r then return nil, nil end
  local fallback_dir, fallback_to = nil, nil
  for dir, to in pairs(r.exits or {}) do
    if DIRS[dir] and dir ~= "d" and (r.doors[dir] == nil or r.doors[dir] == "open")
        and (self.bad[tostring(self.room) .. ":" .. dir] or 0) < 3 then
      if self.visited[to] then
        return dir, to
      elseif not visited_only and not fallback_dir then
        fallback_dir, fallback_to = dir, to
      end
    end
  end
  return fallback_dir, fallback_to
end

-- Find a safe adjacent room to retreat into when hurt in a room with foes.
-- Prefers an adjacent healing/entry room, then a visited room with no known
-- unfinished foes, then any visited room (deterministic exit order).
function AP:retreat_exit()
  local r = self.rooms[self.room]
  if not r then return nil, nil end
  local safe_dir, safe_to = nil, nil
  local visited_dir, visited_to = nil, nil
  for _, dir in ipairs({ "n", "e", "s", "w", "u" }) do
    local to = r.exits and r.exits[dir]
    if to and (r.doors[dir] == nil or r.doors[dir] == "open")
        and (self.bad[tostring(self.room) .. ":" .. dir] or 0) < 3 then
      local kind = self.kinds and self.kinds[to]
      if self.visited[to] and (kind == "healing" or kind == "entry") then
        return dir, to
      elseif self.visited[to] and not (self.unfinished_rooms and self.unfinished_rooms[to]) and not safe_dir then
        safe_dir, safe_to = dir, to
      elseif self.visited[to] and not visited_dir then
        visited_dir, visited_to = dir, to
      end
    end
  end
  if safe_dir then return safe_dir, safe_to end
  return visited_dir, visited_to
end

function AP:on_room(data)
  local num = tonumber(data.num)
  if not num then return end
  local prev = self.room
  local moved = num ~= prev
  if moved and self.hyrule_mode and prev and num then
    self.hy_opened = self.hy_opened or {}
    self.hy_opened[prev .. ">" .. num] = true
    self.hy_opened[num .. ">" .. prev] = true
  end
  local in_d = num >= self.cfg.dungeon_lo and num <= self.cfg.dungeon_hi
  local prev_in_d = prev ~= nil and prev >= self.cfg.dungeon_lo and prev <= self.cfg.dungeon_hi
  -- Stepping down a stair to a new floor lands in a room not connected to
  -- the previous room's exits; reset floor state immediately even if
  -- Dungeon.End / Dungeon.Map hasn't arrived.
  if in_d and prev_in_d and moved and not self.rooms[num] then
    local pr = self.rooms[prev]
    local adjacent = false
    if pr and pr.exits then
      for _, to in pairs(pr.exits) do
        if to == num then adjacent = true break end
      end
    end
    if not adjacent then
      self.room_info = nil
      self:reset_floor()
    end
  end
  self.room_info = data
  self.room = num
  if in_d then
    local exits, doors = {}, {}
    for d, v in pairs(type(data.exits) == "table" and data.exits or {}) do
      exits[d] = tonumber(v)
    end
    for d, v in pairs(type(data.doors) == "table" and data.doors or {}) do
      doors[d] = v
    end
    self.rooms[num] = { exits = exits, doors = doors }
    self.visited[num] = true
    self.run_visited = self.run_visited or {}
    self.run_visited[num] = true
    self.last_dungeon_room = num
    if type(data.name) == "string" then
      local low = data.name:lower()
      if string.find(low, "healing room", 1, true) then
        self.kinds[num] = "healing"
      elseif string.find(low, "going down", 1, true)
          or string.find(low, "stair of floating stones", 1, true) then
        self.kinds[num] = "stairs"
      end
    end
  elseif self.in_run then
    -- Left the dungeon to an outside room (e.g. Hollis Vane's hall after
    -- DUNGEON LEAVE) even if Dungeon.End GMCP hasn't arrived or wasn't sent.
    self.in_run = false
    self.left_at = self:now()
    if self.boss_slain or self.run_won then
      self:climb_on_win(self:now())
      self:reset_run()
    elseif self.abandon_run or self.run_failed or not (self.dead or self.corpse_room) then
      self.run_over = true
    end
  end
  if moved then
    self.progress_at = self:now()
    if self.waiting and self.waiting.kind == "move" then
      self.waiting = nil
      self:wait(self.cfg.step_delay)
    end
  end
end

local function has(text, s) return string.find(text, s, 1, true) ~= nil end

function AP:line(text)
  if type(text) ~= "string" or text == "" then return end
  if self.relogin_state and self.relogin_pw and self.char_name then
    local send_raw = self.io.send
    local send_sec = self.io.send_secret or send_raw
    if has(text, "Wrong password") then
      self.relogin_state = nil
      self.relogin_at = nil
      self.relogin_should_resume = false
      self.last_said = nil
      self:say("auto-relogin aborted: wrong password.")
      return
    elseif has(text, "Welcome to the Times of Chaos") or has(text, "Reconnecting.") then
      self:finish_relogin()
      return
    elseif self.relogin_state == "await_name"
        and (has(text, "By what name art thou known") or has(text, "Ungrim, & Killuminati.")) then
      if send_raw then send_raw(self.char_name) end
      self.relogin_state = "await_password"
      self.relogin_at = self:now() + 2
      return
    elseif self.relogin_state == "await_password" and has(text, "Password:") then
      if send_sec then send_sec(self.relogin_pw) end
      self.relogin_state = "await_motd"
      self.relogin_at = self:now() + 3
      return
    elseif (self.relogin_state == "await_motd" or self.relogin_state == "await_password")
        and (has(text, "Connect anyway") or has(text, "already playing")) then
      if send_raw then send_raw("Y") end
      self.relogin_at = self:now() + 3
      return
    elseif self.relogin_state == "await_motd"
        and (has(text, "See also: NEWS, CHANGES, RULES")
             or has(text, "[Hit Return to continue]")
             or has(text, "Type MOTD to read this again")
             or has(text, "immtalk <message>")) then
      if send_raw then send_raw("") end
      self.relogin_at = self:now() + 3
      return
    end
  end
  if self:now() <= self.spells_until or string.match(text, "^%s*Level%s+%d+:") then
    if string.match(text, "^%s*Level%s+%d+:") then
      self.spells_until = math.max(self.spells_until or 0, self:now() + 5)
    end
    if self:spell_row(text) then return end
    if has(text, "[Hit Return to continue]") then self:send("") return end
  end
  -- A new level may bring a spell: read SPELLS again, but only while
  -- running and once a read (owner, Dec 11, 2026: a staff ADVANCE to 69,
  -- one "You raise a level!" a level, sent SPELLS nineteen times).
  if has(text, "You raise a level!") and self.running and self:now() > self.spells_until
      and not self.hy_kit_stage then
    self:read_spells()
    self.reading_practice_until = self:now() + 20
    self.practice_req_at = self:now()
    self:send("practice")
  end
  -- Hunger and thirst can appear together on one line (update.c hunger_thirst_tick).
  -- Reading GAIN LIST output at a guildmaster.
  local gtr, gpr = string.match(text, "You have (%d+) training sessions? and (%d+) practices")
  if gtr and gpr then
    self.trains = tonumber(gtr)
    self.practices = tonumber(gpr)
  elseif self:now() <= (self.reading_gain_until or 0)
      and not has(text, "group") and not has(text, "skill")
      and not has(text, "cost") and not has(text, "GAIN CONVERT")
      and not has(text, "%") and not has(text, "You have") then
    self.gm_gains = self.gm_gains or {}
    for nm, cost_s in string.gmatch(text, "([%a][%a%s%&%-']-)%s+(%d+)") do
      local clean = nm:gsub("^%s+", ""):gsub("%s+$", ""):lower()
      local cost = tonumber(cost_s)
      if clean ~= "" and cost and cost > 0 and cost <= 50 then
        self.gm_gains[#self.gm_gains + 1] = { name = clean, cost = cost, bought = false }
      end
    end
  end
  -- Reading PRACTICE output (either global list or a guildmaster's teachable list).
  if self:now() <= (self.reading_practice_until or 0) then
    for sk, pct_s in string.gmatch(text, "([%a][%a%s%-']-)%s+(%d+)%%") do
      local clean = sk:gsub("^%s+", ""):gsub("%s+$", ""):lower()
      local pct = tonumber(pct_s)
      if clean ~= "" and pct then
        self.skill_pct[clean] = pct
        if self.errand and self.errand.kind == "practice" and self.errand.arrived then
          self.gm_skills = self.gm_skills or {}
          self.gm_skills[clean] = pct
        end
      end
    end
  end
  -- SCORE & PRACTICE session/coin counters (can appear on the same line as other text).
  local tr_s = string.match(text, "Trains:%s*(%d+)")
  if tr_s then self.trains = tonumber(tr_s) end
  local pr_s = string.match(text, "Pracs:%s*(%d+)")
      or string.match(text, "You have (%d+) practice sessions? left%.")
  if pr_s then self.practices = tonumber(pr_s) end
  local g_s = string.match(text, "Gold:%s*(%d+)")
  if g_s then self.gold = tonumber(g_s) end
  local p_s = string.match(text, "Platinum:%s*(%d+)")
  if p_s then self.platinum = tonumber(p_s) end
  if has(text, "You raise a level!") then
    self.pracs_visited_lv = nil
    self.town_checked_lv = nil
    if self.trains then self.trains = self.trains + 1 end
    if self.practices then self.practices = self.practices + 3 end
  end
  if has(text, "It is empty.") and self.last_need_cmd == "drink" then
    self.drink_empty = true
    self.thirsty = true
  end
  if has(text, "take it to a repair shop")
      or has(text, "cannot be used again until repaired")
      or has(text, "loud CRACK and is badly damaged")
      or has(text, "groans under the blow") then
    self.needs_repair = true
  end
  if has(text, "which is more than you are carrying") then
    self.repair_blocked_until = self:now() + 900
    self.needs_repair = false
    if self.errand and self.errand.kind == "repair" then
      self.errand = nil
    end
  end
  if has(text, "You can't carry that many items.") or has(text, "you can't carry that many items.")
      or has(text, "You can't carry that much weight.")
      or has(text, "cannot carry that much weight") or has(text, "too heavy for you to carry") then
    self.bag_full = true
  end
  if has(text, "You have been KILLED!!") or has(text, "You have died") then
    self.stats.deaths = (self.stats.deaths or 0) + 1
  end
  if self.hyrule_mode then
    if has(text, "far too big to hurt") then
      self.hy_need_recorder = true
    elseif has(text, "SHOOT GOHMA") or has(text, "only an arrow can finish") then
      self.hy_gohma_shoot = true
    elseif has(text, "SHOOT GANON") or has(text, "flashes bright red as the darkness") then
      self.hy_ganon_shoot = true
      self.fighting = false
      self.next_at = 0
    elseif has(text, "You have no bombs") then
      self.hy_extra_bombs = (self.hy_extra_bombs or 0) + 1
      self:send("load obj 30695")
    elseif has(text, "You lack the key") and not self:in_hyrule_boss_room() then
      self.hy_extra_keys = (self.hy_extra_keys or 0) + 1
      self:send("load obj 30227")
    elseif has(text, "As the last enemy falls,") then
      self:send("get all")
    elseif has(text, "DISARMS you") or has(text, "sends your weapon flying") then
      self:send("get all")
      self:send("wear all")
    elseif has(text, "is DEAD!!") then
      self.hy_d_kills = (self.hy_d_kills or 0) + 1
      self.weapon_immune_hits = 0
      self.fight_immune_weapons = {}
      if self.hy_restore_weapon then
        self.hy_restore_weapon = false
        self:send("remove bow")
        self:send("remove arrow")
        self:send("wear upgrade")
        self:send("wear all")
      end
    end
  end
  if has(text, "is DEAD!!") or has(text, "You flee from combat!") then
    self.weapon_immune_hits = 0
    self.fight_immune_weapons = {}
  end
  if self.running and has(text, "is unaffected by your ") then
    local atk = string.match(text:lower(), "is unaffected by your ([^!%.]+)")
    local non_weapon = atk and (
        atk:find("spell", 1, true) or atk:find("kick", 1, true) or atk:find("bash", 1, true)
        or atk:find("sweep", 1, true) or atk:find("dirt", 1, true) or atk:find("fists", 1, true)
        or atk:find("nerve", 1, true) or atk:find("breath", 1, true) or atk:find("blast", 1, true)
        or atk:find("bolt", 1, true) or atk:find("strike", 1, true) or atk:find("pinch", 1, true)
    )
    if atk and not non_weapon then
      self.weapon_immune_hits = (self.weapon_immune_hits or 0) + 1
      if self.weapon_immune_hits >= 2 and self:now() >= (self.weapon_swap_cd_at or 0) then
        self.weapon_swap_cd_at = self:now() + 4
        self.weapon_immune_hits = 0
        self:swap_immune_weapon()
      end
    end
  end
  if has(text, "You are not yet ready") or has(text, "don't know how to")
      or has(text, "aren't skilled enough") or has(text, "not skilled enough")
      or has(text, "have not learned") or has(text, "can't do that")
      or has(text, "Bashing? What's that?") then
    if self.last_skill_cmd and (self:now() - (self.last_skill_at or 0)) <= 4 then
      self.skill_blocked = self.skill_blocked or {}
      self.skill_blocked[self.last_skill_cmd] = true
    end
  end
  if has(text, "You flee from combat!") then
    self.stats.flees = (self.stats.flees or 0) + 1
    if self.hyrule_mode then self.hy_d_flees = (self.hy_d_flees or 0) + 1 end
  end
  if has(text, "You go to sleep.") then
    self.stats.sleeps = (self.stats.sleeps or 0) + 1
  end
  if has(text, "You quaff ") then
    self.stats.potions_used = (self.stats.potions_used or 0) + 1
  end
  if string.match(text, "^Your .+ increases!$") then
    if self.trains and self.trains > 0 then self.trains = self.trains - 1 end
    self.stats.trains_spent = (self.stats.trains_spent or 0) + 1
  elseif has(text, "already at maximum") and self.last_train_stat then
    self.stat_maxed[self.last_train_stat] = true
  elseif has(text, "don't have enough training sessions") then
    self.trains = 0
  elseif string.match(text, "^You practice ") then
    if self.practices and self.practices > 0 then self.practices = self.practices - 1 end
    self.stats.pracs_spent = (self.stats.pracs_spent or 0) + 1
  elseif (has(text, "You are now learned at ") or has(text, "You are already learned at "))
      and self.last_prac_skill then
    self.skill_pct[self.last_prac_skill] = 75
    if self.gm_skills then self.gm_skills[self.last_prac_skill] = 75 end
  elseif has(text, "not enough practice sessions") or has(text, "no practice sessions left") then
    self.practices = 0
  elseif has(text, "You can't practice that.") or has(text, "wrong class to train")
      or has(text, "only train members of my guild") or has(text, "knowledge is beyond mine")
      or has(text, "no one here to teach you") or has(text, "no guildmaster or trainer")
      or has(text, "cannot train it until level")
      or has(text, "You can't practice") then
    if self.errand and self.errand.kind == "practice" then
      if self.last_prac_skill and self.gm_skills
          and (has(text, "You can't practice") or has(text, "cannot train it until level")) then
        self.gm_skills[self.last_prac_skill] = 75
      else
        self.reading_gain_until = 0
        self.errand.skip_gm = true
      end
    end
  elseif string.match(text, "^You sell ") then
    self.stats.items_sold = (self.stats.items_sold or 0) + 1
  elseif has(text, "You can't afford it.") or has(text, "can't afford") then
    self.broke_until = self:now() + 900
    if self.errand and (self.errand.kind == "baker" or self.errand.kind == "grocer" or self.errand.kind == "bidom") then
      self.errand = nil
    end
  end

  -- Parse guild from SCORE ("Guild: Cleric") so cross-guild remorts (e.g. warrior/cleric)
  -- visit their actual guild's trainers as well as universal trainers like Rakar.
  local g = string.match(text, "Guild:%s*(%a+)")
  if g then
    local gl = g:lower()
    if gl == "none" or gl == "no" then self.guild = nil else self.guild = gl end
  end

  if has(text, "You have arrived") or has(text, "You are already there")
      or has(text, "You are already at ") then
    if self.errand and self.errand.walkto then
      self.errand.arrived = true
    end
  elseif (has(text, "You can find no way to") or has(text, "No path")
      or has(text, "cannot walk") or has(text, "can't walk")
      or has(text, "Only ") or has(text, "only members")
      or has(text, "Nobody has told you") or has(text, "know of nowhere called")
      or has(text, "not in the world just now")
      or has(text, "doesn't match any")) and self.errand and self.errand.walkto then
    self.errand.skip_gm = true
  elseif has(text, "That run is over") or has(text, "You are not in a dungeon.") then
    self.return_to_dungeon = false
  end

  if has(text, "You are hungry.") or has(text, "stomach cramps with hunger")
      or has(text, "weak from hunger") or has(text, "starving, and your body is wasting away") then
    self.hungry = true
  end
  if has(text, "You are thirsty.") or has(text, "mouth is dry with thirst")
      or has(text, "throat is parched") or has(text, "desperate for water") then
    self.thirsty = true
  end
  if has(text, "Hunger gnaws you awake.") then
    self.sleeping = false
    self.hungry = true
    self.next_at = 0
    return
  end
  if has(text, "Thirst drags you awake.") then
    self.sleeping = false
    self.thirsty = true
    self.next_at = 0
    return
  end

  if self.tk_needed and has(text, "flies to your hand") then
    self.tk_needed = false
    self.tk_tries = 0
    self.corpse_room = nil
    self.looting_own_corpse_until = self:now() + 3
    self.last_item = nil
    self:say("telekinesis retrieved my corpse: looting and re-wearing gear.")
    self:send("get all corpse")
    self:send("wear all")
    self:send("wear upgrade")
    self:send("drop corpse")
    self:wait(2)
    return
  end
  if self.tk_needed and (has(text, "Your mind finds no") or has(text, "cannot fetch")
      or has(text, "TK will not") or has(text, "Do what?")) then
    self.tk_needed = false
    return
  end

  if has(text, "You have been KILLED!!") then
    self.dead = true
    self.fighting = false
    self.sleeping = false
    if self.hyrule_mode then
      self.hy_d_deaths = (self.hy_d_deaths or 0) + 1
      self.hy_recover_death = true
      self.waiting = nil
      self:say("died in Hyrule L" .. tostring(self.hy_level or 1)
               .. " (death " .. self.hy_d_deaths .. " of 3).")
      self:wait(3)
      return
    end
    self.tk_needed = true
    self.tk_tries = 0
    self.need_rest = true
    self.run_deaths = (self.run_deaths or 0) + 1
    if self:in_dungeon() or (self.left_at and self:now() - self.left_at < 15) then
      -- Preserve the original corpse_room if we died naked on the way back to it,
      -- so we recover our gear corpse rather than an empty one.
      if not self.corpse_room then
        self.corpse_room = self.last_dungeon_room
      end
      self.run_over = false
      local max_d = self.cfg.max_deaths_per_run or 2
      if self.run_deaths >= max_d then
        self.abandon_run = true
      end
    end
    self.waiting = nil
    local hard_stop = self.cfg.max_deaths_stop or 5
    if self.run_deaths >= hard_stop then
      self.dead = false
      self:stop("stopping: died " .. self.run_deaths .. "x in one run — recover corpse manually to avoid a death loop.")
      return
    end
    if self.abandon_run then
      self:say("died (" .. self.run_deaths .. "x this run) — too hard; resting, recovering corpse, then leaving.")
    else
      self:say("died. Returning to rest and recover the corpse.")
    end
    self:wait(3)
  elseif has(text, "You may start another in ") then
    local n = tonumber(string.match(text, "another in (%d+) minute"))
    if n then
      self.cooldown_until = self:now() + n * 60
      self:say("cooldown: " .. n .. " minute(s) before the next run.")
    end
  elseif has(text, "DUNGEON START in Hollis Vane's hall begins one") then
    self.cooldown_until = nil
    self.can_start = true
  elseif has(text, "The dungeons are not open yet") then
    self.cooldown_until = self:now() + 300
    self:say("the dungeons are closed; checking every 5 minutes.")
  elseif has(text, "You are already in a dungeon")
      or has(text, "DUNGEON RETURN takes you back") then
    self.in_run = true
    self.start_tries = 0
    self.start_sent_at = nil
    if not self:in_dungeon() then
      self.return_to_dungeon = true
    end
  elseif has(text, "The boss is slain: DUNGEON LEAVE goes home")
      or has(text, "A shaft of pale light falls from far above: the way home is open")
      or has(text, "The boss is slain and the light home is open: DUNGEON LEAVE") then
    self.boss_slain = true
    self.run_won = true
    self.next_at = 0
  elseif has(text, "The nightmare ends unbeaten")
      or has(text, "Too late: the nightmare's time had run out") then
    self.run_failed = true
  elseif self.cfg.climb and (has(text, "has not cleared a Hard dungeon yet")
      or has(text, "may go down to Nightmare")
      or has(text, "The nightmares go down to tier")) then
    self:climb_on_fail("not unlocked")
    self.can_start = true
    self.start_sent_at = nil
    self.start_tries = 0
    self:wait(1)
  elseif has(text, "Stand up and stop fighting first") then
    self:send("stand")
    self.sleeping = false
  elseif has(text, "The way down is too far from here") then
    self.return_from_hall = true
  elseif has(text, "That run is over; its way down has closed")
      or text == "You are not in a dungeon." then
    self.in_run = false
    if self.boss_slain or self.run_won then
      self:climb_on_win(self:now())
      self:reset_run()
    elseif self.return_pending or self.abandon_run or self.run_failed
        or has(text, "That run is over; its way down has closed") then
      self.return_pending = false
      self.corpse_room = nil
      self.run_over = true
    end
  elseif has(text, "You are out of it: DUNGEON RETURN takes you back") then
    self.need_return = true
  elseif string.match(text, "floor %d+ of %d+ at level %d+") then
    local f, n = string.match(text, "floor (%d+) of (%d+)")
    local nf, nn = tonumber(f), tonumber(n)
    if self.floor and nf and nf ~= self.floor then
      self:reset_floor()
    end
    self.floor, self.floors = nf, nn
    self.in_run = true
    local a, b = string.match(text, "%((%d+)/(%d+) cleared%)")
    if a and tonumber(a) >= tonumber(b) and not self.cleared then
      self.cleared = true
      self.stair_blocked = false
      if self.floor < self.floors then self:say("floor cleared: to the stair.") end
    end
  elseif has(text, "With the guardian fallen, the stair down lies open")
      or has(text, "The warden opens the stair down") then
    self.cleared = true
    self.stair_blocked = false
    if has(text, "With the guardian fallen") and self:in_dungeon() and self.room
        and not self:stairs_room() then
      self.kinds[self.room] = "stairs"
    end
    if self.floor and self.floors and self.floor < self.floors then
      self:say("stair open: heading down.")
    end
  elseif self:in_dungeon() and self.room
      and (string.match(text, "^%[Exits:.*%f[%a]down%f[%A]")
           or has(text, "A narrow stair winds down into the dark")
           or has(text, "The stair down is right here: go DOWN")) then
    self.kinds[self.room] = "stairs"
  elseif has(text, "A warding shrine stands here") then
    self.shrine_here = true
  elseif has(text, "A shrine of pale stone glows here") or has(text, "(DUNGEON SHRINE)") then
    if self.room then self.shrine_room = self.room end
  elseif has(text, "shrine has warded you once on this floor") then
    self.shrine_done = true
    if self.room then self.shrines_used[self.room] = true end
  elseif has(text, "There is no shrine here") or has(text, "its blessing is spent") then
    self.shrine_done = true
    if self.room then self.shrines_used[self.room] = true end
  elseif has(text, "They aren't here.") then
    if self.kill_sent then
      self.no_foe[self.room or 0] = self.kill_sent
      self.kill_sent = nil
    end
  elseif has(text, "This is a healing room.") then
    if self.room then self.kinds[self.room] = "healing" end
  elseif has(text, "A tarnished vault key lies here.") then
    self.key_here = self.room
  elseif has(text, "You get a tarnished vault key") then
    self.has_vault_key = true
    self.key_here = nil
  elseif has(text, "An iron-bound chest sits") then
    if self.room and not (self.chests_looted and self.chests_looted[self.room]) then
      self.chest_here = self.room
    end
  elseif self:in_dungeon() and self.cfg.loot and self.room
      and not (self.floor_looted and self.floor_looted[self.room])
      and (has(text, " lies here") or has(text, " lies on the ground")
           or has(text, "A pile of ") and has(text, " coins."))
      and not has(text:lower(), "corpse")
      and not has(text:lower(), "pamphlet") then
    self.floor_loot_here = self.room
  elseif self.last_skill_cmd and self:now() - (self.last_skill_at or 0) <= 4
      and (has(text, "aren't ready") or has(text, "cooling down") or has(text, "must wait")
           or has(text, "already affected") or has(text, "already in a")
           or has(text, "You need a") or has(text, "You don't know")
           or has(text, "not trained") or has(text, "can only use")
           or has(text, "cannot hold a weapon") or has(text, "can't focus enough energy")
           or has(text, "aren't skilled enough") or has(text, "You fail to")) then
    local long_cd = has(text, "You need a") or has(text, "You don't know")
        or has(text, "not trained") or has(text, "can only use")
        or has(text, "cannot hold a weapon")
    self.skill_cd[self.last_skill_cmd] = self:now() + (long_cd and 300 or 25)
  elseif has(text, "Hermie glides down") or has(text, "WALKTO HERMIE")
      or has(text, "visiting Oak Tree Square") then
    self.hermie_available = true
    self.hermie_buffed_at = nil
    self:say("Hermie arrived in Oak Tree Square: will go get full spellup.")
  elseif has(text, "Hermie closes her notebook") or has(text, "flies away from Oak Tree Square") then
    self.hermie_available = false
  elseif has(text, "You don't have enough gold") then
    if self.errand and self.errand.kind == "healer" then
      self.healer_blocked_until = self:now() + 300
      self.errand = nil
      self:say("not enough gold for the healer; skipping healer trips for 5m.")
    end
  elseif has(text, "The Gods have forsaken you") or has(text, "blocks your recall")
      or has(text, "blocks recall") then
    self.recall_blocked = true
    self.recall_tries = 0
  elseif has(text, "You feel better.") then
    self.recall_blocked = false
  elseif has(text, "It is locked.") or has(text, "You lack the key.") then
    self:move_failed(true)
  elseif has(text, "Alas, you cannot go that way.") then
    self:move_failed(true)
  elseif string.match(text, "^The .+ is closed%.") or text == "It is closed." then
    if self.waiting and self.waiting.kind == "move" then
      self.waiting.reopen = true
      self:move_failed(false)
    end
  elseif has(text, "lunges into your path") then
    self.waiting = nil
  elseif has(text, "The stair's guardian still stands") or has(text, "still holds the stair down") then
    self.stair_blocked = true
    self.blocked_at = self:now()
    self.waiting = nil
  elseif string.match(text, "^Found for you: .+%.$") then
    self.last_item = string.match(text, "^Found for you: (.+)%.$")
    self.last_item_picked = false
  elseif string.match(text, "^You get .+ from ") and not string.match(text, "^You get %d+ %a+ coins?")
      and not string.match(text, "^You get %d+ %a+ coins? from") then
    local from_own_corpse = self:now() < (self.looting_own_corpse_until or 0)
    if not from_own_corpse and self.char_name and self.char_name ~= "" then
      local low_t = text:lower()
      if string.find(low_t, "from the corpse of " .. self.char_name:lower(), 1, true) then
        from_own_corpse = true
      end
    end
    if from_own_corpse then
      -- Ignore Upgrade: lines emitted while looting our own corpse naked;
      -- `wear all` + `wear upgrade` handles re-equipping best gear cleanly.
      self.last_item = nil
      self.last_item_picked = nil
    else
      self.last_item = string.match(text, "^You get (.+) from ")
      self.last_item_picked = true
      local low_it = self.last_item:lower()
      if string.find(low_it, "four-leaf clover", 1, true) then self.clovers = (self.clovers or 0) + 1 end
      if string.find(low_it, "wrapped gift", 1, true) then self.gifts = (self.gifts or 0) + 1 end
    end
  elseif string.match(text, "^You get .+%.$") and not string.match(text, "^You get %d+ %a+ coins?") then
    self.last_item = string.match(text, "^You get (.+)%.$")
    self.last_item_picked = true
    local low_it = self.last_item:lower()
    if string.find(low_it, "four-leaf clover", 1, true) then self.clovers = (self.clovers or 0) + 1 end
    if string.find(low_it, "wrapped gift", 1, true) then self.gifts = (self.gifts or 0) + 1 end
  elseif string.match(text, "^Upgrade: ") and self.last_item then
    -- A dungeon piece better than what is worn: put it on using a precise
    -- multi-word target, and for 2-slot gear (finger/neck/wrist) remove the
    -- weaker 2nd-slot item first so WEAR doesn't overwrite the stronger 1st slot.
    if has(text, "(+1 hidden)") and self.last_item_picked then
      self.hidden_items[#self.hidden_items + 1] = self.last_item
    end
    local worn_raw = string.match(text, " over (.+)%.$")
    self:wear_upgrade_item(self.last_item, worn_raw, "wearing an upgrade")
    self.last_item = nil
    self.last_item_picked = nil
  elseif string.match(text, "^Not an upgrade: ") and self.last_item then
    if has(text, "(+1 hidden)") and self.last_item_picked then
      self.hidden_items[#self.hidden_items + 1] = self.last_item
    end
    self.last_item = nil
    self.last_item_picked = nil
  elseif string.match(text, "^About the same as ") and self.last_item then
    if has(text, "(+1 hidden)") and self.last_item_picked then
      self.hidden_items[#self.hidden_items + 1] = self.last_item
    end
    local worn_raw = string.match(text, "^About the same as (.+)%.$")
    if worn_raw then
      local worn_clean = worn_raw:gsub("%s*%(%+1 hidden%)$", ""):gsub("^your%s+", "")
      local new_rank = self.item_rank[self.last_item:lower()]
      local worn_rank = self.item_rank[worn_clean:lower()]
      if worn_rank == nil then
        for k, r in pairs(self.item_rank or {}) do
          if k == worn_clean:lower() or k:sub(-#worn_clean) == worn_clean:lower() then
            worn_rank = r
            break
          end
        end
      end
      if new_rank ~= nil and new_rank > (worn_rank or -1) then
        self:wear_upgrade_item(self.last_item, worn_raw, "wearing rarer equivalent")
      end
    end
    self.last_item = nil
  elseif has(text, "You are too hungry to sleep.") then
    self.sleeping = false
    self.hungry = true
    if self.has_snack == false then self.sleep_blocked_until = self:now() + 20 end
    self.next_at = 0
  elseif has(text, "You are too thirsty to sleep.") then
    self.sleeping = false
    self.thirsty = true
    if self.has_jug == false then self.sleep_blocked_until = self:now() + 20 end
    self.next_at = 0
  elseif has(text, "You do not have that item.") and (self.last_need_cmd == "snack" or self.last_need_cmd == "food") then
    if self.last_need_cmd == "snack" then self.has_snack = false end
    if self.last_need_cmd == "food" then self.food_word = nil end
    self.last_need_cmd = nil
  elseif has(text, "You can't find it.") and (self.last_need_cmd == "jug" or self.last_need_cmd == "drink") then
    if self.last_need_cmd == "jug" then self.has_jug = false end
    if self.last_need_cmd == "drink" then self.drink_word = nil end
    self.last_need_cmd = nil
  elseif has(text, "It is already empty.") and self.last_need_cmd == "drink" then
    self.drink_word = nil
    self.last_need_cmd = nil
  elseif has(text, "You do not have that potion.") then
    if self.last_need_cmd == "heal_draught" then self.heal_draughts = 0 end
    if self.last_need_cmd == "mana_draught" then self.mana_draughts = 0 end
    if self.last_need_cmd == "heal_potion" then self.heal_potion_word = nil end
    if self.last_need_cmd == "mana_potion" then self.mana_potion_word = nil end
    self.last_need_cmd = nil
  elseif string.match(text, "^autoloot%s+OFF") then
    if self.cfg.loot then self:send("autoloot") end
  elseif string.match(text, "^autogold%s+OFF") then
    if self.cfg.loot then self:send("autogold") end
  elseif has(text, "You can't backstab") or has(text, "to backstab.")
      or has(text, "Better go practice the skill") or has(text, "you can't sneak up")
      or has(text, "Go pick on someone else") then
    -- The opener refused: plain attacks for this fight.
    if self.kill_sent then
      self.opened[self.kill_sent] = true
      self.kill_at = 0
      self.next_at = 0
    end
  elseif has(text, "You must learn this skill to use it.") and self.last_split_cmd == "shove" then
    self.can_shove = false
    self.last_split_cmd = nil
  elseif has(text, "Aggresive monsters can't be shoved around.") or has(text, "You can't budge em.") then
    if self.room then self.shove_failed[self.room] = true end
    self.last_split_cmd = nil
  elseif has(text, "You need to know archery to shoot.") then
    self.can_shoot = false
    self.pull_target = nil
    self.last_split_cmd = nil
  elseif has(text, "You can only shoot with a bow.") then
    self.wielding_bow = false
    self.pull_target = nil
    self.last_split_cmd = nil
  elseif has(text, "would come at a noise.") or has(text, "your noise would only bounce off the door.")
      or has(text, "They aren't within range.") then
    if self.pull_target then
      self.pull_failed[self.pull_target.room] = true
      self.pull_target = nil
    end
  elseif (has(text, "still recovering") or has(text, "not ready yet")) and self.last_cast == "lure" then
    self:block_spell("lure", 20)
    self.pull_target = nil
  elseif has(text, "You don't enough mana.") or has(text, "You don't have enough mana.") then
    self.no_mana_until = self:now() + 10
    self:spell_refused()
  elseif has(text, "You don't know any spells of that name")
      or has(text, "best go practice some more") then
    self:block_spell(self.last_cast, 300)
    self:spell_refused()
  elseif has(text, "You need a carried water container holding at least") then
    if has(text, "45 units") then
      self:block_spell("geyser", 300)
    else
      self:block_spell("water burst", 300)
      self:block_spell("geyser", 300)
    end
    self:spell_refused()
  elseif has(text, "You need a hammer to fuel this spell.") then
    self:block_spell("spiritual hammer", 300)
    self:spell_refused()
  elseif has(text, "There isn't enough light to use this spell.") then
    self:block_spell("sunray", 180)
    self:spell_refused()
  elseif has(text, "There isn't enough moonlight to use this spell.") then
    self:block_spell("moonbeam", 180)
    self:spell_refused()
  elseif has(text, "You must be out of doors.") or has(text, "You need bad weather.") then
    self:block_spell(self.last_cast, 180)
    self:spell_refused()
  elseif has(text, "too fine a stone for") then
    if self.last_socket_item and self.last_socket_gem then
      self.socket_rejected[self.last_socket_item .. "|" .. self.last_socket_gem] = true
      if self.last_socket_level then
        local cap = self.last_socket_level - 1
        local cur = self.socket_max_level[self.last_socket_item]
        if not cur or cap < cur then self.socket_max_level[self.last_socket_item] = cap end
      end
    end
  elseif has(text, "would overwhelm") then
    if self.last_socket_item and self.last_socket_gem then
      self.socket_rejected[self.last_socket_item .. "|" .. self.last_socket_gem] = true
      if self.last_socket_grade then
        self.socket_rejected[self.last_socket_item .. "|grade:" .. self.last_socket_grade] = true
      end
    end
  elseif has(text, "You can't remove") or has(text, "has no sockets to fill")
      or has(text, "Every socket in") then
    if self.last_socket_item then
      self.socket_tried[self.last_socket_item] = 99
    end
  elseif string.match(text, "Quest Points:%s*(%d+)") then
    self.qp = tonumber(string.match(text, "Quest Points:%s*(%d+)"))
  elseif has(text, "don't have enough quest points") then
    if self.going_hero then
      self.going_hero = false
      self.hero_cost = 7000
      self.qp_checked_at = self:now()
      self:say("need 7000 QP for Hero (0-remort): heading back to the hall.")
      self:send("recall")
    end
  elseif has(text, "You raise a level!") and self.going_hero then
    self.going_hero = false
    self.qp = nil
    self:say("Hero unlocked! Heading back to the hall.")
    self:send("recall")
  elseif has(text, "Finish or abort your active automatic quest before remorting")
      or has(text, "has an AQUEST contract out") then
    self:say("aborting active automatic quest so we can remort/enter dungeon.")
    self:send("aquest quit")
    self.remort_tried_at = 0
  elseif string.match(text, "must be level (%d+) to (%d+)%.") then
    self:wait(30)
  elseif string.match(text, "You have already lived as a (%a+)%.") then
    local prev_cls = string.match(text, "You have already lived as a (%a+)%.")
    if prev_cls then
      local lc = prev_cls:lower()
      self.remort_used[lc] = true
      self.cfg.remort_cmd = nil
      self.remort_tried_at = 0
      self.last_said = nil
      if self.remort_plan and #self.remort_plan > 0 and self.remort_plan[1].cls == lc then
        table.remove(self.remort_plan, 1)
        self:save_remort_plan()
        if #self.remort_plan == 0 then
          self.remort_plan = nil
        end
      end
      self:say("already lived as " .. lc .. "; trying next class.")
    end
  elseif string.match(text, "You need to advance till level (%d+)%.") then
    self.remort_at_level = tonumber(string.match(text, "You need to advance till level (%d+)%."))
  elseif has(text, "You are not allowed to remort anymore.") then
    self.cfg.auto_remort = false
    self.cfg.remort_cmd = nil
    self:say("max remorts reached; auto-remort disabled.")
  elseif has(text, "Wrong password.") and (self.cfg.remort_cmd or (self:now() - (self.remort_tried_at or 0) < 15)) then
    self.cfg.auto_remort = false
    self.cfg.remort_cmd = nil
    self:say("auto-remort disabled (wrong password).")
  elseif string.match(text, "Your luck is %+(%d+) %(at most %+(%d+)%)") then
    local cur, mx = string.match(text, "Your luck is %+(%d+) %(at most %+(%d+)%)")
    if tonumber(cur) and tonumber(mx) and tonumber(cur) >= tonumber(mx) then
      self.clover_maxed = true
    end
  elseif has(text, "not a container.") then
    self.gift_open_blocked_until = self:now() + 300
  elseif has(text, "You can't find it.") or has(text, "You do not have that item.") then
    if self.last_id_item then
      self.compare_queue[self.last_id_item] = nil
      self.last_id_item = nil
    end
  elseif has(text, "You mispronounce a syllable.") then
    self.recite_failed = true
    if self.last_id_item then
      local n = (self.id_retries[self.last_id_item] or 0) + 1
      if n <= 8 then
        self.id_retries[self.last_id_item] = n
        self.id_tried[self.last_id_item] = nil
      end
    end
  elseif has(text, "You lost your concentration.") then
    if self.last_cast == "identify" and self.last_id_item then
      local n = (self.id_retries[self.last_id_item] or 0) + 1
      if n <= 6 then
        self.id_retries[self.last_id_item] = n
        self.id_tried[self.last_id_item] = nil
      end
    end
    -- Some mana spent and no fight begun: the opener may go again.
    if self.kill_sent and not self.fighting then
      self.opened[self.kill_sent] = nil
      self.kill_at = 0
    end
  elseif has(text, "In your dreams, or what?") or has(text, "You can't do that while sleeping")
      or has(text, "You are asleep") or has(text, "you're sleeping!") then
    self.sleeping = true
    self.slept_at = self.slept_at or self:now()
  elseif has(text, "You wake and stand up") or has(text, "You stand up") then
    self.sleeping = false
  elseif has(text, "You go to sleep") then
    self.sleeping = true
  elseif has(text, "You are blinded!") or has(text, "You can't see a thing!") then
    self.blinded = true
    self.blinded_since = self.blinded_since or self:now()
    if self:in_dungeon() and self.room then self.visited[self.room] = nil end
  elseif has(text, "Your vision returns!") or has(text, "You can see again.")
      or has(text, "You rub the dirt out of your eyes.") then
    self.blinded = false
    self.blinded_since = nil
    self.blinded_from_affects = false
  elseif has(text, "Darkness swallows this floor") then
    self.dark_floor = true
    self.dark_room = true
  elseif has(text, "It is pitch black") then
    self.dark_room = true
    if self:in_dungeon() and self.room then self.visited[self.room] = nil end
  elseif has(text, "Your eyes glow red.") or has(text, "You can already see in the dark.") then
    self.dark_room = false
  elseif has(text, "You twiddle your thumbs and") then
    self.light_ball_pending = true
    self.dark_room = false
  elseif has(text, "You are too exhausted") then
    self.tired = true
    self:move_failed(false)
  end
end

-- CAST refused: the opener counts as tried, so KILL FOE goes next.
function AP:spell_refused()
  if self.kill_sent and not self.fighting then
    self.opened[self.kill_sent] = true
    self.kill_at = 0
    self.next_at = 0
  end
end

function AP:move_failed(bad_exit)
  local w = self.waiting
  if not w or w.kind ~= "move" then return end
  self.waiting = nil
  if bad_exit then
    local key = tostring(w.from) .. ":" .. w.dir
    self.bad[key] = (self.bad[key] or 0) + 3
    if self.going_hero then
      self.hero_move_fails = (self.hero_move_fails or 0) + 1
      if self.hero_move_fails >= 3 then
        self.going_hero = false
        self.hero_move_fails = 0
        self.qp_checked_at = self:now()
        self:say("blocked on the way to the Questmaster from room " .. tostring(w.from) .. ": recalling to the hall.")
        self:send("recall")
        self:wait(3)
        return
      end
    end
    if self.errand and not self.errand.walkto then
      self.errand.step_fails = (self.errand.step_fails or 0) + 1
      if self.errand.step_fails >= 3 then
        if self.errand.kind == "train" then
          self.train_blocked_until = self:now() + 600
        end
        self:say("blocked on errand (" .. tostring(self.errand.kind) .. ") from room " .. tostring(w.from) .. ": returning to the hall.")
        self.errand = nil
        self:send("recall")
        self:wait(3)
        return
      end
    end
  elseif w.reopen then
    self:send("open " .. DIR_WORD[w.dir])
  end
  self:wait(self.cfg.step_delay)
end

function AP:after_fight()
  self.progress_at = self:now()
  self.kill_sent = nil
  -- 3b. Hungry or thirsty: use endless snack pack / endless water jug (or carried food/drink) right away.
  if (self.hungry and (self.has_snack ~= false or self.food_word))
      or (self.thirsty and (self.has_jug ~= false or self.drink_word)) then
    if self:tend_needs(false) then
      self:wait(1)
      return
    end
  end

  if self:in_dungeon() then
    -- (n/n cleared) opens the stair; on the last floor, is the boss slain?
    self:send("dungeon")
    self.status_at = self:now()
  end
  self:wait(1)
end

-- ---------------------------------------------------------------- pathing

-- Breadth-first over the rooms entered this floor. goal(num) says whether
-- a room is wanted; returns the first step's direction, the goal and the
-- number of steps, or nil.
function AP:path(goal, allow_unvisited_goal)
  local start = self.room
  if not start or not self.rooms[start] then return nil end
  local prev = { [start] = false }
  local queue, head = { start }, 1
  while head <= #queue do
    local u = queue[head]; head = head + 1
    if u ~= start and goal(u) then
      local steps, dir, cur = 0, nil, u
      while prev[cur] do
        dir = prev[cur].dir
        cur = prev[cur].from
        steps = steps + 1
      end
      return dir, u, steps
    end
    local room = self.rooms[u]
    if room then
      local order = {}
      for d in pairs(room.exits) do order[#order + 1] = d end
      table.sort(order)
      for _, d in ipairs(order) do
        local v = room.exits[d]
        local door = room.doors[d]
        if v and prev[v] == nil and (door ~= "locked" or self.has_vault_key)
            and (self.bad[u .. ":" .. d] or 0) < 3
            and d ~= "d" and d ~= "u" then
          if self.rooms[v] or allow_unvisited_goal then
            prev[v] = { from = u, dir = d }
            queue[#queue + 1] = v
          end
        end
      end
    end
  end
  return nil
end

-- The nearest room not walked since the last sweep: a room never entered,
-- or (after a sweep) one entered before. Known rooms are crossed freely.
function AP:frontier_step()
  return self:path(function(v) return not self.visited[v] or not self.rooms[v] end, true)
end

function AP:find_kind(kind, allow_unvisited)
  if self.room and self.kinds[self.room] == kind then
    return self.room
  end
  local fallback = nil
  for num, k in pairs(self.kinds) do
    if k == kind and (allow_unvisited or self.rooms[num]) then
      if self:path(function(v) return v == num end, allow_unvisited == true) then
        return num
      end
      fallback = fallback or num
    end
  end
  return fallback
end

-- The Healing Room not found yet: the game puts it among the rooms
-- nearest the floor's entry (dheal_pick, the nearest 15%). The next step
-- toward the unentered room nearest the entry, within heal_search_steps
-- of it, or nil (no entry known, nothing that near left to look in).
function AP:heal_search_step()
  local entry = self:find_kind("entry")
  if not entry then return nil end
  local dist = { [entry] = 0 }
  local queue, head, target = { entry }, 1, nil
  while head <= #queue and not target do
    local u = queue[head]; head = head + 1
    local room = self.rooms[u]
    if room and dist[u] < self.cfg.heal_search_steps then
      local order = {}
      for d in pairs(room.exits) do order[#order + 1] = d end
      table.sort(order)
      for _, d in ipairs(order) do
        local v = room.exits[d]
        if v and dist[v] == nil and (room.doors[d] ~= "locked" or self.has_vault_key) and d ~= "u" and d ~= "d"
            and (self.bad[u .. ":" .. d] or 0) < 3 then
          dist[v] = dist[u] + 1
          if not self.rooms[v] then target = v break end
          queue[#queue + 1] = v
        end
      end
    end
  end
  if not target then return nil end
  return self:path(function(v) return v == target end, true)
end

function AP:stairs_room()
  local s = self:find_kind("stairs")
  if s then return s end
  for num, r in pairs(self.rooms) do
    if r.exits.d then return num end
  end
  return nil
end

function AP:step(dir)
  local room = self.rooms[self.room]
  if room and room.doors[dir] == "locked" then
    self:send("unlock " .. DIR_WORD[dir])
    self:send("open " .. DIR_WORD[dir])
    room.doors[dir] = "open"
  elseif room and room.doors[dir] == "closed" then
    self:send("open " .. DIR_WORD[dir])
    room.doors[dir] = "open"
  end
  self:send(dir)
  self.waiting = { kind = "move", from = self.room, dir = dir,
                   deadline = self:now() + self.cfg.move_timeout }
end

function AP:go_to(target, allow_unvisited)
  if self.room == target then return true end
  local dir = self:path(function(v) return v == target end, allow_unvisited == true)
  if dir then self:step(dir) return false end
  return nil
end

-- ---------------------------------------------------------------- decisions

function AP:tick()
  local now = self:now()
  if self.relogin_state and self.relogin_at and now >= self.relogin_at then
    if self.relogin_state == "disconnected" then
      if self.io.reconnect then self.io.reconnect() end
      self.relogin_at = now + 15
    elseif self.relogin_state == "await_name" and self.char_name then
      if self.io.send then self.io.send(self.char_name) end
      self.relogin_state = "await_password"
      self.relogin_at = now + 2
    elseif self.relogin_state == "await_password" and self.relogin_pw then
      local send_sec = self.io.send_secret or self.io.send
      if send_sec then send_sec(self.relogin_pw) end
      self.relogin_state = "await_motd"
      self.relogin_at = now + 3
    elseif self.relogin_state == "await_motd" then
      if self.io.send then self.io.send("") end
      self.relogin_at = now + 4
    elseif self.relogin_state == "await_resume" then
      local mode = self.relogin_resume_mode or ""
      self.relogin_state = nil
      self.relogin_at = nil
      self.relogin_should_resume = false
      self:start(mode)
    end
    return
  end
  if not self.running then return end
  -- Keepalive: prevent the server's ~35m idle-to-Limbo kick while waiting on cooldowns or curses.
  if self.last_cmd_at and now - self.last_cmd_at >= 300 then
    self:send("time")
  end
  if self.waiting then
    if now < self.waiting.deadline then return end
    if self.waiting.kind == "move" then
      local key = tostring(self.waiting.from) .. ":" .. self.waiting.dir
      self.bad[key] = (self.bad[key] or 0) + 1
    end
    self.waiting = nil
  end
  if now < self.next_at then return end
  self:decide(now)
end

-- Satisfy hunger/thirst with endless snack pack / endless water jug,
-- falling back to carried food/drink items and the Healing Room's bread/spring.
function AP:tend_needs(in_healing)
  local acted = false
  if self.thirsty then
    if in_healing then
      self:send("drink spring")
      self:send("drink spring")
      if self.has_jug == false and self.drink_word then
        self:send("fill " .. self.drink_word .. " spring")
        self.drink_empty = false
        if self.room then self.filled_here[self.room] = true end
      end
      self.thirsty = false
      acted = true
    elseif self.has_jug ~= false then
      self.last_need_cmd = "jug"
      self:send("drink jug")
      self:send("drink jug")
      self.thirsty = false
      acted = true
    elseif self.drink_word and not self.drink_empty then
      self.last_need_cmd = "drink"
      self:send("drink " .. self.drink_word)
      self:send("drink " .. self.drink_word)
      self.thirsty = false
      acted = true
    end
  end
  if self.hungry then
    if self.has_snack ~= false then
      self.last_need_cmd = "snack"
      self:send("eat snack")
      self:send("eat snack")
      self.hungry = false
      acted = true
    elseif self.food_word then
      self.last_need_cmd = "food"
      self:send("eat " .. self.food_word)
      self.hungry = false
      acted = true
    elseif in_healing then
      self:send("get bread basket")
      self:send("eat bread")
      self.hungry = false
      acted = true
    end
  end
  return acted
end

-- Identify hidden-affix dungeon items (via scroll of plain sight or IDENTIFY)
-- and COMPARE freshly-identified or carried dungeon gear to wear upgrades.
function AP:tend_gear(do_compare)
  for _, name in ipairs(self.hidden_items or {}) do
    if not self.id_tried[name] then
      local target = item_target(name)
      if target then
        local use_scroll = (self.sight_scrolls or 0) > 0 and not self.recite_failed
        if use_scroll then
          self.id_tried[name] = true
          self.last_id_item = name
          self.last_cast = nil
          self.sight_scrolls = self.sight_scrolls - 1
          if not (self.hidden_eq_set and self.hidden_eq_set[name]) then
            self.compare_queue[name] = true
            self.compared[name] = nil
          end
          self:say("identifying " .. name .. " with scroll of plain sight.")
          self:send("recite sight " .. target)
          self:wait(4.5)
          return true
        elseif self:can_cast("identify") then
          self.id_tried[name] = true
          self.last_id_item = name
          self.last_cast = "identify"
          if not (self.hidden_eq_set and self.hidden_eq_set[name]) then
            self.compare_queue[name] = true
            self.compared[name] = nil
          end
          self:say("identifying " .. name .. ".")
          self:send("cast 'identify' " .. target)
          self:wait(3.5)
          return true
        elseif (self.sight_scrolls or 0) > 0 then
          self.id_tried[name] = true
          self.last_id_item = name
          self.last_cast = nil
          self.sight_scrolls = self.sight_scrolls - 1
          if not (self.hidden_eq_set and self.hidden_eq_set[name]) then
            self.compare_queue[name] = true
            self.compared[name] = nil
          end
          self:say("retrying scroll of plain sight on " .. name .. ".")
          self:send("recite sight " .. target)
          self:wait(4.5)
          return true
        end
      end
    end
  end

  for name in pairs(self.compare_queue or {}) do
    self.compare_queue[name] = nil
    local target = item_target(name)
    if target then
      self.compared[name] = true
      self.last_item = name
      self:send("compare " .. target)
      return true
    end
  end

  if do_compare then
    for _, name in ipairs(self.dungeon_gear or {}) do
      if not self.compared[name] then
        local target = item_target(name)
        self.compared[name] = true
        if target then
          self.last_item = name
          self:send("compare " .. target)
          return true
        end
      end
    end
  end
  return false
end

-- Combine carried gems into higher grades at Mirabel (3+ of same type & grade).
function AP:tend_combine()
  local counts = {}
  for _, gem in ipairs(self.carried_gems or {}) do
    if gem.type and gem.grade and not self.combine_tried[gem.type] then
      local key = gem.type .. ":" .. gem.grade
      counts[key] = (counts[key] or 0) + 1
      if counts[key] >= 3 then
        self.combine_tried[gem.type] = true
        self:say("combining " .. gem.type .. " gems.")
        self:send("combine all " .. gem.type)
        return true
      end
    end
  end
  return false
end

-- Socket carried gems into empty sockets on worn gear at Mirabel (in the hall).
-- Mirabel refuses to work on worn gear ("Take X off first"), so we remove,
-- socket, and immediately re-wear each piece. If a gem is too high level or
-- overwhelms a piece, we record it in socket_rejected and step down to the
-- next-best gem on the following tick.
function AP:tend_sockets()
  local gems = self.carried_gems or {}
  local pieces = self.open_sockets or {}
  if #gems == 0 or #pieces == 0 then return false end
  for _, item_name in ipairs(pieces) do
    local tries = self.socket_tried[item_name] or 0
    if tries < 8 then
      local item_t = item_target(item_name)
      local max_lv = (self.socket_max_level and self.socket_max_level[item_name]) or 999
      if item_t then
        for _, gem in ipairs(gems) do
          local key = item_name .. "|" .. gem.name
          local gkey = gem.grade and (item_name .. "|grade:" .. gem.grade) or nil
          if (gem.level or 0) <= max_lv
              and not (self.socket_rejected and self.socket_rejected[key])
              and not (gkey and self.socket_rejected and self.socket_rejected[gkey]) then
            local gem_t = item_target(gem.name)
            if gem_t then
              self.socket_tried[item_name] = tries + 1
              self.last_socket_item = item_name
              self.last_socket_gem = gem.name
              self.last_socket_level = gem.level
              self.last_socket_grade = gem.grade
              self.compared[item_name] = true
              self:say("socketing " .. gem.name .. " into " .. item_name .. ".")
              self:send("remove " .. item_t)
              self:send("socket " .. gem_t .. " " .. item_t)
              self:send("wear " .. item_t)
              return true
            end
          end
        end
      end
    end
  end
  return false
end

-- Quaff a carried healing or mana draught (inside dungeons) or regular potion.
function AP:quaff_draught(want_hp, want_mana)
  if want_hp then
    if self:in_dungeon() and (self.heal_draughts or 0) > 0 then
      self.heal_draughts = self.heal_draughts - 1
      self.last_need_cmd = "heal_draught"
      self:send("quaff healing")
      return true
    elseif self.heal_potion_word then
      self.last_need_cmd = "heal_potion"
      self:send("quaff " .. self.heal_potion_word)
      return true
    end
  end
  if want_mana then
    if self:in_dungeon() and (self.mana_draughts or 0) > 0 then
      self.mana_draughts = self.mana_draughts - 1
      self.last_need_cmd = "mana_draught"
      self:send("quaff mana")
      return true
    elseif self.mana_potion_word then
      self.last_need_cmd = "mana_potion"
      self:send("quaff " .. self.mana_potion_word)
      return true
    end
  end
  return false
end

local CLASS_COMBAT_SKILLS = {
  monk = {
    { skill = "seven-sided strike", cmd = "sevenstrike", cd = 60, min_level = 57 },
    { skill = "fists of fury",      cmd = "fists",       cd = 12, min_level = 30, min_mana = 30, min_mv_pct = 40, min_mv = 40 },
    { skill = "blinding fists",     cmd = "blinding",    cd = 18, min_level = 20, min_mana = 20, min_mv_pct = 40, min_mv = 40 },
    { skill = "nerve damage",       cmd = "nerve",       cd = 6,  min_level = 15, min_mana = 20, min_mv_pct = 60, min_mv = 50 },
    { skill = "kick",               cmd = "kick",        cd = 3,  min_level = 3  },
    { skill = "bash",               cmd = "bash",        cd = 6,  min_level = 12 },
    { skill = "trip",               cmd = "trip",        cd = 6,  min_level = 10 },
    { skill = "dirt kicking",       cmd = "dirt",        cd = 15, min_level = 20 },
  },
  warrior = {
    { skill = "bladestorm",         cmd = "bladestorm",  cd = 60, min_level = 55 },
    { skill = "war cry",            cmd = "warcry",      cd = 30, min_level = 52, affect = "war cry" },
    { skill = "headsman's blow",    cmd = "headsman",    cd = 12, min_level = 42 },
    { skill = "sweeping strike",    cmd = "sweep",       cd = 12, min_level = 28 },
    { skill = "hamstring",          cmd = "hamstring",   cd = 15, min_level = 22 },
    { skill = "berserk",            cmd = "berserk",     cd = 30, min_level = 18, affect = "berserk", min_hp = 65 },
    { skill = "dirt kicking",       cmd = "dirt",        cd = 15, min_level = 8  },
    { skill = "kick",               cmd = "kick",        cd = 3,  min_level = 4  },
    { skill = "bash",               cmd = "bash",        cd = 6,  min_level = 3  },
  },
  thief = {
    { skill = "shadow dance",       cmd = "shadowdance", cd = 60, min_level = 58 },
    { skill = "throat jab",         cmd = "jab",         cd = 15, min_level = 33 },
    { skill = "hamstring",          cmd = "hamstring",   cd = 15, min_level = 24 },
    { skill = "circle",             cmd = "circle",      cd = 10, min_level = 21 },
    { skill = "trip",               cmd = "trip",        cd = 6,  min_level = 1  },
    { skill = "dirt kicking",       cmd = "dirt",        cd = 15, min_level = 6  },
    { skill = "kick",               cmd = "kick",        cd = 3,  min_level = 14 },
  },
}

local FALLBACK_COMBAT_SKILLS = {
  { skill = "kick",         cmd = "kick", cd = 3,  min_level = 12 },
  { skill = "bash",         cmd = "bash", cd = 6,  min_level = 5  },
  { skill = "trip",         cmd = "trip", cd = 6,  min_level = 19 },
  { skill = "dirt kicking", cmd = "dirt", cd = 15, min_level = 15 },
}

local CLASS_BUFF_SKILLS = {
  monk = {
    { skill = "iron skin",   cmd = "iron",  affect = "iron skin",   cd = 30, min_level = 22 },
    { skill = "steel fist",  cmd = "steel", affect = "steel fist",  cd = 30, min_level = 25 },
    { skill = "crane dance", cmd = "crane", affect = "crane dance", cd = 30, min_level = 35 },
  },
}

-- Psionic powers usable by any class that has earned them through remorts.
local PSI_COMBAT_SKILLS = {
  { skill = "psionic storm",  cmd = "psionicstorm",  cd = 20, min_mana = 60, min_level = 30 },
  { skill = "psychic scream", cmd = "psychicscream", cd = 15, min_mana = 45, min_level = 25 },
  { skill = "confuse",        cmd = "confuse",       cd = 20, min_mana = 40, min_level = 21 },
  { skill = "ego whip",       cmd = "ego whip",      cd = 18, min_mana = 25, min_level = 15 },
  { skill = "nightmare",      cmd = "nightmare",     cd = 18, min_mana = 25, min_level = 15 },
  { skill = "enervate",       cmd = "enervate",      cd = 18, min_mana = 40, min_level = 15 },
  { skill = "mind leech",     cmd = "mindleech",     cd = 15, min_mana = 35, min_level = 15 },
  { skill = "mindblast",      cmd = "mindblast",     cd = 12, min_mana = 55, min_level = 15 },
  { skill = "torment",        cmd = "torment",       cd = 10, min_mana = 25, min_level = 15 },
  { skill = "pyrotechnics",   cmd = "pyrotechnics",  cd = 12, min_mana = 25, min_level = 15 },
}

local PSI_BUFF_SKILLS = {
  { skill = "psionic armor",  cmd = "psionic",    affect = "psionic armor",  cd = 30, min_mana = 25, min_level = 17 },
  { skill = "psychic shield", cmd = "psychic",    affect = "psychic shield", cd = 30, min_mana = 55, min_level = 20 },
  { skill = "mindbar",        cmd = "mindbar",    affect = "mindbar",        cd = 30, min_mana = 55, min_level = 22 },
  { skill = "ascendance",     cmd = "ascendance", affect = "ascendance",     cd = 60, min_mana = 80, min_level = 45 },
}

function AP:combat_skill(now)
  if next(self.skill_pct or {}) == nil then return nil end
  local list = CLASS_COMBAT_SKILLS[(self.class or ""):lower()] or FALLBACK_COMBAT_SKILLS
  local aff = self.affects or {}
  local function pick_from(entries)
    for _, sk in ipairs(entries) do
      local pct = self.skill_pct[sk.skill] or 0
      if pct >= 25 and not (self.skill_blocked and self.skill_blocked[sk.cmd])
          and now >= (self.skill_cd[sk.cmd] or 0) then
        if (not sk.affect or not aff[sk.affect])
            and (not sk.min_level or not self.level or self.level >= sk.min_level)
            and (not sk.min_hp or self:hp_pct() >= sk.min_hp)
            and (not sk.min_mana or (self.mana or 0) >= sk.min_mana)
            and (not sk.min_mv or not self.mv or self.mv >= sk.min_mv)
            and (not sk.min_mv_pct or self:mv_pct() >= sk.min_mv_pct) then
          return sk
        end
      end
    end
    return nil
  end
  -- Weave psionic combat powers (on 10-20s cooldowns) when mana allows, then class skills.
  return pick_from(PSI_COMBAT_SKILLS) or pick_from(list)
end

function AP:buff_skill(now)
  if next(self.skill_pct or {}) == nil then return nil end
  local aff = self.affects or {}
  local function pick_from(entries)
    if not entries then return nil end
    for _, sk in ipairs(entries) do
      if (self.skill_pct[sk.skill] or 0) >= 25
          and not (self.skill_blocked and self.skill_blocked[sk.cmd])
          and not aff[sk.affect]
          and (not sk.min_level or not self.level or self.level >= sk.min_level)
          and (not sk.min_mana or (self.mana or 0) >= sk.min_mana)
          and now >= (self.skill_cd[sk.cmd] or 0) then
        return sk
      end
    end
    return nil
  end
  return pick_from(CLASS_BUFF_SKILLS[(self.class or ""):lower()]) or pick_from(PSI_BUFF_SKILLS)
end

function AP:decide(now)
  -- 1. In a fight.
  if self.fighting then
    -- If we walked onto our corpse and an aggro foe engaged us immediately,
    -- grab and re-wear our gear first so we don't flee or die naked.
    if self.corpse_room and self.room == self.corpse_room then
      self.looting_own_corpse_until = self:now() + 3
      self.last_item = nil
      self:send("get all corpse")
      self:send("wear all")
      self:send("wear upgrade")
      self:say("corpse looted under fire.")
      self.corpse_room = nil
      self:wait(1.5)
      return
    end
    if self.abandon_run and not self.corpse_room then
      self:say("abandoning run: fleeing from combat to leave.")
      self:send("flee")
      self:wait(2)
      return
    end
    if self:hp_pct() < self.cfg.flee_below_hp then
      self:say("hurt badly: fleeing.")
      if self.room then self.visited[self.room] = nil end
      self:send("flee")
      self.need_rest = true
      self:wait(2)
    elseif self:hp_pct() < self.cfg.heal_below_hp and self:quaff_draught(true, false) then
      self:wait(self.cfg.combat_every)
    elseif self:hp_pct() < self.cfg.heal_below_hp and self:heal_spell() then
      self:send("cast '" .. self:heal_spell() .. "'")
      self:wait(self.cfg.combat_every)
    elseif self.blinded and self:can_cast("cure blindness") then
      self.last_cast = "cure blindness"
      self:send("cast 'cure blindness'")
      self:wait(self.cfg.combat_every)
    elseif self.blinded and self.blind_potion_word then
      self:send("quaff " .. self.blind_potion_word)
      self:wait(self.cfg.combat_every)
    elseif self:pack() >= self.cfg.pack_size and self:hp_pct() < self.cfg.pack_flee_hp
        and not (self.room and self.kinds[self.room] == "boss")
        and not self:in_hyrule_boss_room() then
      self:say(self:pack() .. " foes at once: fleeing to rest.")
      if self.room then self.visited[self.room] = nil end
      self:send("flee")
      self.need_rest = true
      self:wait(2)
    elseif self.hyrule_mode and self:hyrule_combat_action(now) then
      return
    elseif self:uses_mana() and self:mana_pct() < self.cfg.rest_below_mana
        and self:quaff_draught(false, true) then
      self:wait(self.cfg.combat_every)
    elseif self:attack_spell() then
      local sp = self:attack_spell()
      self.last_cast = sp
      if self.target_name then
        self.pending_spell = {
          name = sp,
          target = self.target_name,
          dmg_before = self.target_damage or 0,
          at = now,
        }
      end
      self:send("cast '" .. sp .. "'")
      self:wait(self.cfg.combat_every)
    elseif self.cfg.combat_cmd and self.cfg.combat_cmd ~= "" then
      self:send(self.cfg.combat_cmd)
      self:wait(self.cfg.combat_every)
    elseif self:combat_skill(now) then
      local sk = self:combat_skill(now)
      self.skill_cd[sk.cmd] = now + sk.cd
      self.last_skill_cmd = sk.cmd
      self.last_skill_at = now
      self:send(sk.cmd)
      self:wait(self.cfg.combat_every)
    else
      self:wait(1)
    end
    return
  end

  -- 2. Dead: back into the run.
  if self.dead then
    self.dead = false
    self.sleeping = false
    self.blinded = false
    self.blinded_since = nil
    self.blinded_from_affects = false
    self.return_pending = self.corpse_room ~= nil
    self.return_tries = 0
    self:send("stand")
    if self.hyrule_mode then
      self:wait(1)
      return
    end
    local can_tk = self.tk_needed and (self.skill_pct["telekinesis"] or 0) > 0
        and (self.level or 0) >= 21
    if can_tk then
      -- Defer DUNGEON RETURN until decide_outside pulls the corpse via TK and re-wears gear.
      self:wait(1)
      return
    end
    if self.return_pending then
      self:send("dungeon return")
      self.return_tries = 1
    end
    self:wait(5)
    return
  end

  -- 3. Asleep: until mended (but always wake briefly if hungry/thirsty so we never starve in our sleep).
  if self.sleeping then
    local in_heal = self:in_dungeon() and self.room and self.kinds[self.room] == "healing"
    local can_eat = self.has_snack ~= false or self.food_word ~= nil or in_heal or not self:in_dungeon()
    local can_drink = self.has_jug ~= false or (self.drink_word ~= nil and not self.drink_empty)
        or in_heal or not self:in_dungeon()
    if (self.hungry and can_eat) or (self.thirsty and can_drink) then
      self:say("waking to eat/drink.")
      self:send("wake")
      self.sleeping = false
      self:tend_needs(in_heal)
      self:wait(1.5)
      return
    end
    if not self.hyrule_mode and self.hermie_available and (not self.hermie_buffed_at or now - self.hermie_buffed_at >= 1800)
        and (not self.hermie_trip_at or now - self.hermie_trip_at >= 60) then
      self:say("waking for Hermie's full spellup.")
      self:send("wake")
      self.sleeping = false
      self:wait(1)
      return
    end
    local has_poison = self.affects and self.affects["poison"]
    local has_plague = self.affects and self.affects["plague"]
    local can_cure_here = (has_poison and self:can_cast("cure poison"))
        or (has_plague and self:can_cast("cure disease"))
        or ((has_poison or has_plague) and self.poison_potion_word ~= nil)
    if (has_poison or has_plague) and (can_cure_here
        or (not self.hyrule_mode and self.cfg.town_errands and now >= (self.healer_blocked_until or 0)
            and now - (self.healer_trip_at or 0) >= 60)) then
      self:say("waking to cure poison/disease.")
      self:send("wake")
      self.sleeping = false
      self:wait(1)
      return
    end
    local want = self.cfg.rest_until
    local mv_ok = not self.tired
        or (self.maxmv and self.maxmv > 0 and (100 * (self.mv or 0) / self.maxmv) >= 60)
        or (not self.maxmv and self.slept_at and now - self.slept_at >= 6)
    local mended = self:hp_pct() >= want
        and (not self:uses_mana() or self:mana_pct() >= want)
        and mv_ok
    local waiting_out_cooldown = not self:in_dungeon() and self.cooldown_until
        and now < self.cooldown_until - 5
    local ready_for_tk = not self:in_dungeon() and self.tk_needed
        and (self.skill_pct["telekinesis"] or 0) > 0
        and (self.level or 0) >= 21 and (self.tk_tries or 0) < 4
        and (self.mana or 0) >= 50
    if (mended and not waiting_out_cooldown) or ready_for_tk then
      self:send("wake")
      self.sleeping = false
      self.tired = false
      self.need_rest = false
      self.sleep_ping_at = nil
      self.progress_at = now
      self:wait(1)
    else
      -- Hit Return periodically while sleeping to refresh the prompt &
      -- Char.Vitals (empty lines never trip the server's repeat counter).
      if not waiting_out_cooldown and now - (self.sleep_ping_at or 0) >= 5 then
        self.sleep_ping_at = now
        self:send("")
      end
      self:wait(2)
    end
    return
  end

  -- 3b. Hungry or thirsty: use endless snack pack / endless water jug (or carried food/drink) right away.
  if (self.hungry and (self.has_snack ~= false or self.food_word))
      or (self.thirsty and (self.has_jug ~= false or self.drink_word)) then
    if self:tend_needs(false) then
      self:wait(1)
      return
    end
  end

  -- 3c. Holiday drops: eat up to 3 four-leaf clovers until luck is maxed
  -- (re-eating only when the "luck" affect wears off), and unwrap Winter Veil gifts.
  if (self.clovers or 0) > 0 and not self.clover_maxed and (self.clovers_eaten or 0) < 3 then
    self.clovers = self.clovers - 1
    self.clovers_eaten = (self.clovers_eaten or 0) + 1
    self.clover_alt = not self.clover_alt
    self:say("eating a four-leaf clover for luck.")
    self:send(self.clover_alt and "eat clover" or "eat 1.clover")
    self:wait(1)
    return
  end
  if (self.gifts or 0) > 0 and now >= (self.gift_open_blocked_until or 0) then
    self.gifts = self.gifts - 1
    self.gift_alt = not self.gift_alt
    self:say("unwrapping a Winter Veil gift.")
    self:send(self.gift_alt and "open gift" or "open 1.gift")
    self:wait(1)
    return
  end

  if self.hyrule_mode then
    return self:decide_hyrule(now)
  end
  if self:in_dungeon() then
    return self:decide_dungeon(now)
  end
  return self:decide_outside(now)
end

function AP:has_unlearned_skill()
  for _, pct in pairs(self.skill_pct or {}) do
    if pct < 75 then return true end
  end
  return false
end

function AP:start_errand(kind, opts)
  opts = opts or {}
  local e = {
    kind = kind,
    room = opts.room,
    steps = opts.steps,
    walkto = opts.walkto,
    walkto_sent = false,
    arrived = false,
    step_fails = 0,
    started_at = self:now(),
    gm_idx = opts.gm_idx or 1,
    gms = opts.gms,
    checked_gm = false,
    shop_idx = opts.shop_idx or 1,
    shops = opts.shops,
    bought = 0,
    want = opts.want or 1,
    buy_word = opts.buy_word,
    sold_here = false,
  }
  self.errand = e
  self.stats.town_trips = (self.stats.town_trips or 0) + 1
  return true
end

function AP:run_errand(now)
  local e = self.errand
  if not e then return false end
  local cfg = self.cfg

  -- Safety timeout so no errand can ever hang the autopilot.
  if now - (e.started_at or now) > 90 then
    if e.kind == "train" then self.train_blocked_until = now + 600 end
    if e.kind == "practice" then
      self.pracs_visited_lv = self.level or 0
      self.gains_visited_lv = self.level or 0
    end
    self:say("errand (" .. tostring(e.kind) .. ") timed out: heading back to the hall.")
    self.errand = nil
    return false
  end

  -- Hermie errand: walk to Oak Tree Square (2401) and get a full spellup (HEAL ALL).
  if e.kind == "hermie" then
    if self.room == 2401 then
      self:say("at Oak Tree Square: getting full spellup from Hermie.")
      self:send("heal all")
      self.hermie_buffed_at = now
      self.hermie_available = false
      self.errand = nil
      self:wait(2)
      return true
    end
    if not e.walkto_sent then
      e.walkto_sent = true
      e.walkto_at = now
      self:say("walking to Hermie in Oak Tree Square.")
      self:send("walkto hermie")
      self:wait(3)
      return true
    end
    if now - (e.walkto_at or now) > 25 then
      self.hermie_available = false
      self.errand = nil
      return false
    end
    self:wait(1)
    return true
  end

  -- Healer errand: walk to the Temple Altar healer (4208) via WALKTO altar and cure afflictions.
  if e.kind == "healer" then
    if self.room == 4208 then
      local aff = self.affects or {}
      if aff["poison"] then self:send("heal poison") end
      if aff["plague"] then self:send("heal disease") end
      if aff["curse"] or self.recall_blocked then
        self:send("heal uncurse")
        self.recall_blocked = false
      end
      if self.blinded or aff["blindness"] then self:send("heal blind") end
      self.errand = nil
      self:wait(1.5)
      return true
    end
    if not e.walkto_sent then
      e.walkto_sent = true
      e.walkto_at = now
      self:say("walking to the Temple Altar healer (4208).")
      self:send("walkto altar")
      self:wait(3)
      return true
    end
    if now - (e.walkto_at or now) > 25 then
      self.healer_blocked_until = now + 120
      self.errand = nil
      return false
    end
    self:wait(1)
    return true
  end

  -- Practice errand: visit class guildmasters via WALKTO <name>.
  if e.kind == "practice" then
    local gm = e.gms and e.gms[e.gm_idx]
    if not gm or ((self.practices or 0) <= 0 and (self.trains or 0) <= 0) then
      if not gm and not e.saw_unbought_gain and (self.level or 0) >= 51 then
        self.all_gains_done = true
      elseif e.saw_unbought_gain then
        self.all_gains_done = false
      end
      self.pracs_visited_lv = self.level or 0
      self.gains_visited_lv = self.level or 0
      self.errand = nil
      if self.gained_any then
        self.gained_any = false
        if self.cfg.cast then self:read_spells() end
        self.reading_practice_until = now + 3
        self:send("practice")
      end
      return false
    end
    if e.skip_gm then
      e.skip_gm = nil
      e.gm_idx = e.gm_idx + 1
      e.walkto_sent = false
      e.arrived = false
      e.checked_gain = false
      e.checked_gm = false
      self.gm_gains = nil
      self.gm_skills = nil
      self:wait(0.5)
      return true
    end
    local gm_room, gm_name = gm[1], gm[2]
    if self.room == gm_room then e.arrived = true end
    if not e.arrived then
      if not e.walkto_sent then
        e.walkto_sent = true
        e.walkto = gm_name
        e.walkto_at = now
        e.last_room = self.room
        e.last_move_at = now
        self:say("walking to " .. gm_name .. " to gain and practice skills.")
        self:send("walkto " .. gm_name)
        self:wait(2)
        return true
      end
      if self.room ~= e.last_room then
        e.last_room = self.room
        e.last_move_at = now
      end
      -- Only give up on walkto if we stopped moving for 15s (or hit 90s total),
      -- so longer walks like Dresden -> Salir (7599) don't time out mid-stride.
      if now - (e.last_move_at or e.walkto_at or now) > 15
          or now - (e.walkto_at or now) > 90 then
        e.skip_gm = true
      else
        self:wait(1.5)
      end
      return true
    end
    -- Phase 1: check GAIN LIST at this guildmaster and learn every skill/group we can afford.
    if not e.checked_gain then
      e.checked_gain = true
      if (self.trains or 0) > 0 or (self.practices or 0) >= 15 then
        self.gm_gains = {}
        self.reading_gain_until = now + 3
        self:send("gain list")
        self:wait(1.5)
        return true
      end
    end
    local cheap_idx, cheap_cost = nil, 999
    for idx, entry in ipairs(self.gm_gains or {}) do
      if not entry.bought and entry.cost < cheap_cost then
        cheap_idx, cheap_cost = idx, entry.cost
      end
    end
    if cheap_idx then
      local entry = self.gm_gains[cheap_idx]
      if (self.trains or 0) >= entry.cost then
        entry.bought = true
        self.trains = (self.trains or 0) - entry.cost
        self.gained_any = true
        self:say("gaining " .. entry.name .. " (" .. entry.cost .. " train(s)).")
        self:send("gain " .. entry.name)
        self:wait(1.2)
        return true
      elseif (self.practices or 0) >= (self.cfg.skills_first and 15 or (self:has_unlearned_skill() and 25 or 15)) then
        self.practices = (self.practices or 0) - 10
        self.trains = (self.trains or 0) + 1
        self:say("converting 10 practices into 1 train to gain " .. entry.name .. ".")
        self:send("gain convert")
        self:wait(1.2)
        return true
      else
        e.saw_unbought_gain = true
      end
    end
    -- Phase 2: read PRACTICE at this guildmaster and practice lowest < 75% to adept.
    if not e.checked_gm then
      e.checked_gm = true
      self.reading_gain_until = 0
      self.gm_skills = {}
      self.reading_practice_until = now + 3
      self:send("practice")
      self:wait(1.5)
      return true
    end
    local best_sk, best_pct = nil, 75
    for sk, pct in pairs(self.gm_skills or {}) do
      if pct < best_pct then
        best_sk, best_pct = sk, pct
      end
    end
    if best_sk and (self.practices or 0) > 0 then
      self.last_prac_skill = best_sk
      self.gm_skills[best_sk] = 75
      self:say("practicing " .. best_sk .. " (" .. best_pct .. "%) to adept.")
      self:send("practice " .. best_sk .. " max")
      self:wait(1.2)
      return true
    end
    -- Done with this guildmaster; advance immediately to next.
    e.gm_idx = e.gm_idx + 1
    e.walkto_sent = false
    e.arrived = false
    e.checked_gain = false
    e.checked_gm = false
    self.gm_gains = nil
    self.gm_skills = nil
    self:wait(0.5)
    return true
  end

  -- Fixed-path errands (Freddy trainer, Baker, Grocer, Bidom, Sell shops).
  if self.room == e.room then
    if e.kind == "train" then
      if (self.trains or 0) <= 0 then
        self.errand = nil
        return false
      end
      local cls = (self.class or ""):lower()
      local order = CLASS_TRAIN_STATS[cls] or { "con", "str", "dex", "hp" }
      for _, st in ipairs(order) do
        if not self.stat_maxed[st] then
          self.last_train_stat = st
          self:say("training " .. st .. " (" .. tostring(self.trains) .. " left).")
          self:send("train " .. st)
          self:wait(1)
          return true
        end
      end
      self.trains = 0
      self.errand = nil
      return false
    elseif e.kind == "baker" or e.kind == "grocer" or e.kind == "bidom" then
      if e.bought < e.want then
        e.bought = e.bought + 1
        self:say("buying " .. e.buy_word .. " (" .. e.bought .. "/" .. e.want .. ").")
        self:send("buy " .. e.buy_word)
        self:wait(1)
        return true
      end
      if e.kind == "baker" and self.hungry then
        self:send("eat bread")
        self.hungry = false
      end
      self.errand = nil
      return false
    elseif e.kind == "fountain" then
      self:say("drinking and refilling at the Market Plaza fountain.")
      self:send("drink fountain")
      self:send("drink fountain")
      if self.drink_word then
        self:send("fill " .. self.drink_word .. " fountain")
      end
      self.thirsty = false
      self.drink_empty = false
      self.errand = nil
      self:wait(1.5)
      return true
    elseif e.kind == "repair" then
      self:say("repairing all damaged equipment at the Weapons Shop.")
      self:send("repair all")
      self:send("wear upgrade")
      self.needs_repair = false
      self.last_repair_run = self.runs or 0
      self.errand = nil
      self:wait(1.5)
      return true
    elseif e.kind == "sell" then
      if not e.sold_here then
        e.sold_here = true
        local n = 0
        for _, name in ipairs(self.vendor_junk or {}) do
          local t = item_target(name)
          if t then
            self:send("sell " .. t)
            n = n + 1
            if n >= 12 then break end
          end
        end
        if n > 0 then
          self:say("selling " .. n .. " non-dungeon item(s).")
          self:wait(1.5)
          return true
        end
      end
      -- Try next shop in the sell list if we still have vendor junk.
      if e.shops and e.shop_idx < #e.shops and #(self.vendor_junk or {}) > 0 then
        e.shop_idx = e.shop_idx + 1
        local nxt = ERRAND_PATHS[e.shops[e.shop_idx]]
        e.room = nxt.room
        e.steps = nxt.steps
        e.sold_here = false
        e.step_fails = 0
        self:wait(1)
        return true
      end
      self.bag_full = false
      self.errand = nil
      return false
    end
    self.errand = nil
    return false
  end

  local dir = self.room and e.steps and e.steps[self.room]
  if dir then
    self:send(dir)
    self.waiting = { kind = "move", from = self.room, dir = dir,
                     deadline = now + cfg.move_timeout }
    return true
  end
  -- Off the errand path (e.g., switching shops): fall through to walk back to the hall first.
  return false
end

function AP:tend_errands(now)
  -- 1. Mid-dungeon bag-full clearing: salvage rares too, then sell non-dungeon junk if needed.
  if self.bag_full then
    if not self.hall_salvaged_rare then
      self.hall_salvaged_rare = true
      self:send("salvage rare all")
      self:wait(1.5)
      return true
    end
    if #(self.vendor_junk or {}) > 0 then
      local first = ERRAND_PATHS.grocer
      self:say("bags full: heading to Dresden shops to sell " .. #self.vendor_junk .. " item(s).")
      self:start_errand("sell", {
        room = first.room, steps = first.steps,
        shops = { "grocer", "weaponsmith", "leather" }, shop_idx = 1,
      })
      self:wait(1)
      return true
    end
    self.bag_full = false
    self.hall_salvaged_rare = false
  end

  -- 1b. Cure poison, plague, or curse before returning to a dungeon or starting a new run.
  local aff = self.affects or {}
  local has_poison = aff["poison"]
  local has_plague = aff["plague"]
  local has_curse = aff["curse"] or self.recall_blocked
  if has_poison and self:can_cast("cure poison") then
    self.last_cast = "cure poison"
    self:say("poisoned: casting cure poison.")
    self:send("cast 'cure poison'")
    self:wait(2)
    return true
  elseif has_plague and self:can_cast("cure disease") then
    self.last_cast = "cure disease"
    self:say("diseased: casting cure disease.")
    self:send("cast 'cure disease'")
    self:wait(2)
    return true
  elseif has_curse and self:can_cast("remove curse") then
    self.last_cast = "remove curse"
    self:say("cursed: casting remove curse.")
    self:send("cast 'remove curse'")
    self:wait(2)
    return true
  elseif has_poison and self.poison_potion_word then
    self:say("poisoned: quaffing " .. self.poison_potion_word .. ".")
    self:send("quaff " .. self.poison_potion_word)
    self:wait(1.5)
    return true
  elseif (has_poison or has_plague or has_curse) and now >= (self.healer_blocked_until or 0) then
    self:say("afflicted (" .. (has_poison and "poison" or (has_plague and "disease" or "curse"))
             .. "): visiting the Temple Altar healer.")
    self:start_errand("healer", { room = 4208 })
    self:wait(1)
    return true
  end

  -- 1c. Hermie is in Oak Tree Square (2401): go grab a full spellup (HEAL ALL).
  if self.hermie_available and (not self.hermie_buffed_at or now - self.hermie_buffed_at >= 1800) then
    self:start_errand("hermie", { room = 2401 })
    self:wait(1)
    return true
  end

  -- 2. If we left an active dungeon to clear bags, return to it right away.
  if self.return_to_dungeon then
    self.return_to_dungeon = false
    self:say("inventory cleared: returning to the dungeon.")
    self:send("dungeon return")
    self:wait(3)
    return true
  end

  -- 3. Refresh SCORE and PRACTICE once per level in the hall.
  if self.level and self.town_checked_lv ~= self.level then
    self.town_checked_lv = self.level
    self.reading_practice_until = now + 3
    self:send("score")
    self:send("practice")
    self:wait(1.5)
    return true
  end

  -- 3b. Repair damaged gear (or periodic upkeep every 3 runs) at the Weapons Shop (2494).
  if (self.needs_repair or ((self.runs or 0) - (self.last_repair_run or 0) >= 3))
      and now >= (self.repair_blocked_until or 0) then
    local p = ERRAND_PATHS.weaponsmith
    self:say("equipment needs repair: walking to the Weapons Shop.")
    self:start_errand("repair", { room = p.room, steps = p.steps })
    self:wait(1)
    return true
  end

  -- 4. Gain new class skills/spell groups and practice at guildmasters FIRST
  -- (so class skills get priority over dumping spare trains into train hp at Dawn).
  -- Cross-guild remorts (e.g. warrior/cleric) cannot enter their class's guild hall;
  -- check their actual guild's trainers + Rakar (2405) first, then class trainers.
  local cls = (self.class or ""):lower()
  local gld = (self.guild or ""):lower()
  local gms = nil
  local has_psi = false
  if (self.level or 0) >= 15 then
    for sk, pct in pairs(self.skill_pct or {}) do
      if PSI_SKILLS[sk] and pct > 0 then has_psi = true; break end
    end
  end
  local cross_guild = gld ~= "" and gld ~= cls and CLASS_GUILDMASTERS[gld] ~= nil
  local is_hero = (self.level or 0) >= 51
  local base_gms = CLASS_GUILDMASTERS[cls]
  if base_gms or cross_guild or has_psi or is_hero then
    gms = {}
    local seen = {}
    local function add_gm(entry)
      if entry and not seen[entry[1]] then seen[entry[1]] = true; gms[#gms + 1] = entry end
    end
    -- Always include the class's stationary trainer (Kalak/Tia/David/Gioli) so
    -- even same-guild characters learn the Dec 2026 class abilities!
    add_gm(NONGUILD_TRAINER[cls])
    if cross_guild then
      for _, entry in ipairs(CLASS_GUILDMASTERS[gld]) do add_gm(entry) end
    else
      for _, entry in ipairs(base_gms or {}) do add_gm(entry) end
    end
    if is_hero then add_gm(HERO_TRAINER) end
    if has_psi then add_gm(PSI_TRAINER) end
  end
  local want_gain = gms and ((self.trains or 0) > 0 or (self.practices or 0) >= 15)
      and self.gains_visited_lv ~= (self.level or 0)
  local want_prac = gms and (self.practices or 0) >= 3 and self:has_unlearned_skill()
      and self.pracs_visited_lv ~= (self.level or 0)
  if want_gain or want_prac then
    self:say("visiting " .. cls .. " guildmasters to gain and practice skills ("
             .. tostring(self.trains or 0) .. " train(s), " .. tostring(self.practices or 0) .. " prac(s)).")
    self:start_errand("practice", { gms = gms, gm_idx = 1 })
    self:wait(1)
    return true
  end

  -- 5. Train leftover stats / HP at Dawn the Wand Maker (4319) after checking guildmasters.
  -- When skills_first is on, save all trains for skills/spells/Hero abilities until Hero (51+)
  -- with every guildmaster & Freddy having nothing left to gain.
  if (self.trains or 0) > 0 and now >= (self.train_blocked_until or 0)
      and (not self.cfg.skills_first or self.all_gains_done) then
    local p = ERRAND_PATHS.dawn
    self:say("have " .. self.trains .. " train(s): walking to Dawn the Wand Maker.")
    self:start_errand("train", { room = p.room, steps = p.steps })
    self:wait(1)
    return true
  end

  -- 6. Town water container, fountain refill, emergency food, and recall scrolls.
  if self.has_jug == false and not self.drink_word and now >= (self.broke_until or 0) then
    local p = ERRAND_PATHS.grocer
    self:say("no water container: walking to the Grocer to buy a water skin.")
    self:start_errand("grocer", { room = p.room, steps = p.steps, buy_word = "skin", want = 1 })
    self:wait(1)
    return true
  end
  if self.has_jug == false and (self.thirsty or self.drink_empty) then
    local p = ERRAND_PATHS.fountain
    self:say("thirsty/empty water skin: walking to the Market Plaza fountain.")
    self:start_errand("fountain", { room = p.room, steps = p.steps })
    self:wait(1)
    return true
  end
  if self.hungry and self.has_snack == false and not self.food_word and now >= (self.broke_until or 0) then
    local p = ERRAND_PATHS.baker
    self:say("hungry with no food: walking to the Bakery.")
    self:start_errand("baker", { room = p.room, steps = p.steps, buy_word = "bread", want = 2 })
    self:wait(1)
    return true
  end
  if now >= (self.broke_until or 0) then
    if (self.recall_scrolls or 0) < 2 and (self.level or 1) >= 5
        and ((self.gold or 0) + (self.platinum or 0) * 100) >= 200 then
      local p = ERRAND_PATHS.bidom
      local need = math.max(1, 2 - (self.recall_scrolls or 0))
      self:say("low on recall scrolls: walking to Bidom's Magic Shop.")
      self:start_errand("bidom", { room = p.room, steps = p.steps, buy_word = "recall", want = need })
      self:wait(1)
      return true
    end
  end

  return false
end

function AP:print_stats()
  local s = self.stats or {}
  local parts = {
    "lv " .. tostring(s.start_level or "?") .. "->" .. tostring(self.level or "?"),
    tostring(self.runs or 0) .. " runs",
    tostring(s.deaths or 0) .. " deaths",
    tostring(s.flees or 0) .. " flees",
    tostring(s.sleeps or 0) .. " sleeps",
    tostring(s.potions_used or 0) .. " potions",
    tostring(s.town_trips or 0) .. " town trips (" .. tostring(s.bag_full_trips or 0) .. " bag-full)",
    "trains=" .. tostring(s.trains_spent or 0) .. " pracs=" .. tostring(s.pracs_spent or 0),
    "sold=" .. tostring(s.items_sold or 0),
  }
  if self.gold or self.platinum then
    parts[#parts + 1] = tostring(self.platinum or 0) .. "p " .. tostring(self.gold or 0) .. "g"
  end
  if self.started_at then
    parts[#parts + 1] = "elapsed " .. format_elapsed(self:now() - self.started_at)
  end
  self.last_said = nil
  self:say("stats: " .. table.concat(parts, ", "))
end

local REMORT_LADDER = {
  { cls = "warrior",     guild = "cleric",  race = "human" },
  { cls = "cleric",      guild = "warrior", race = "human" },
  { cls = "thief",       guild = "warrior", race = "human" },
  { cls = "mage",        guild = "cleric",  race = "human" },
  { cls = "monk",        guild = "none",    race = "human" },
  { cls = "necromancer", guild = "none",    race = "human" },
}

local REMORT_CLASS_SHORT = {
  w = "warrior", war = "warrior", warrior = "warrior",
  t = "thief",   thi = "thief",   thief = "thief",
  c = "cleric",  cle = "cleric",  cleric = "cleric",
  m = "mage",    mag = "mage",    mage = "mage",
  monk = "monk",
  necro = "necromancer", necromancer = "necromancer",
}

function AP:parse_remort_plan(spec)
  if type(spec) ~= "string" then return nil end
  local out = {}
  for tok in spec:gmatch("%S+") do
    local t = tok:lower():gsub("[,;]+$", "")
    if t ~= "" then
      local parts = {}
      for p in t:gmatch("[^/]+") do parts[#parts + 1] = p end
      local cls = REMORT_CLASS_SHORT[parts[1]]
      if not cls then return nil, "unknown class '" .. tok .. "'" end
      local guild, race
      if cls == "monk" or cls == "necromancer" then
        guild = "none"
        race = parts[2] and (parts[2] == "none" and parts[3] or parts[2]) or nil
      else
        local g_raw = parts[2]
        if not g_raw then return nil, "missing guild in '" .. tok .. "' (e.g. w/c, t/t)" end
        guild = REMORT_CLASS_SHORT[g_raw]
        if not guild or guild == "monk" or guild == "necromancer" then
          return nil, "invalid guild '" .. g_raw .. "' in '" .. tok .. "'"
        end
        race = parts[3] or nil
      end
      out[#out + 1] = { cls = cls, guild = guild, race = race }
    end
  end
  return out
end

function AP:format_remort_plan(plan)
  plan = plan or self.remort_plan
  if not plan or #plan == 0 then return "(none)" end
  local parts = {}
  for _, e in ipairs(plan) do
    local r = e.race or self.race
    parts[#parts + 1] = e.cls .. "/" .. e.guild .. (r and ("/" .. r) or "")
  end
  return table.concat(parts, " -> ")
end

function AP:save_remort_plan()
  if not self.io.save_remort_plan then return end
  if not self.remort_plan or #self.remort_plan == 0 then
    self.io.save_remort_plan("")
    return
  end
  local parts = {}
  for _, e in ipairs(self.remort_plan) do
    parts[#parts + 1] = e.cls .. "/" .. e.guild .. (e.race and ("/" .. e.race) or "")
  end
  self.io.save_remort_plan(table.concat(parts, " "))
end

-- Two-slot equipment pairs (WEAR_* from src/merc.h): wear_obj() always
-- replaces slot 1 first when both are full, so if COMPARE says an item is
-- an upgrade over slot 2 we must REMOVE slot 2 before WEARING the new piece.
local DUAL_WEAR_SLOTS = {
  { 1, 2 },   -- left / right finger (rings)
  { 3, 4 },   -- neck 1 / neck 2
  { 14, 15 }, -- left / right wrist (bracers / bracelets)
}

local function norm_item_name(s)
  if type(s) ~= "string" then return "" end
  local low = s:lower()
  low = low:gsub("%s*%(%+1 hidden%)$", "")
  low = low:gsub("%s*%[[%a]+%]$", "")
  low = low:gsub("^your%s+", "")
  low = low:gsub("^an?%s+", ""):gsub("^the%s+", ""):gsub("^some%s+", "")
  low = low:gsub("^%s+", ""):gsub("%s+$", "")
  return low
end

function AP:wear_upgrade_item(new_item, worn_raw, reason)
  local target = item_target(new_item)
  if not target then return end
  local worn_norm = norm_item_name(worn_raw)
  -- Never replace the Mud School Diploma while keep_diploma is active (< 59).
  if self.cfg.keep_diploma and not self.hyrule_mode and (self.level or 1) < 59
      and worn_norm ~= "" and string.find(worn_norm, "diploma", 1, true) then
    self:say("keeping Mud School Diploma instead of " .. new_item .. ".")
    return
  end

  local eq = self.eq_by_slot or {}
  local remove_cmd = nil
  local replaced_slot = nil
  if worn_norm ~= "" and worn_norm ~= "empty slot" then
    for _, pair in ipairs(DUAL_WEAR_SLOTS) do
      local s1, s2 = pair[1], pair[2]
      local n1, n2 = eq[s1], eq[s2]
      if n1 and n2 then
        local k1, k2 = norm_item_name(n1), norm_item_name(n2)
        local m1 = (k1 == worn_norm)
        local m2 = (k2 == worn_norm)
        if m2 and not m1 then
          local t1 = item_target(n1)
          local t2 = item_target(n2)
          if t2 then
            if t1 == t2 then
              -- Strip surrounding quotes if item_target returned 'word1 word2' -> 2.'word1 word2'
              remove_cmd = "remove 2." .. t2
            else
              remove_cmd = "remove " .. t2
            end
            replaced_slot = s2
          end
          break
        elseif m1 then
          replaced_slot = s1
          break
        end
      end
    end
  end

  if remove_cmd then
    self:say((reason or "wearing an upgrade") .. ": " .. new_item
             .. " (replacing " .. tostring(eq[replaced_slot] or worn_raw) .. ")")
    self:send(remove_cmd)
    self:send("wear " .. target)
  else
    self:say((reason or "wearing an upgrade") .. ": " .. new_item)
    self:send("wear " .. target)
  end
  if replaced_slot then
    eq[replaced_slot] = new_item
  end
end

function AP:ensure_diploma(now)
  if not self.cfg.keep_diploma or self.hyrule_mode then return false end
  if self.level and self.level >= 59 then return false end
  if not self.diploma_in_inv or self.diploma_held then return false end
  if self.fighting or self.sleeping then return false end
  if now - (self.diploma_tried_at or 0) < 8 then return false end
  self.diploma_tried_at = now
  self:say("re-equipping Mud School Diploma for level-up stat gains.")
  self:send("hold diploma")
  self:wait(1.0)
  return true
end

function AP:next_remort_cmd()
  if self.cfg.remort_cmd then
    return self.cfg.remort_cmd, nil
  end
  if not self.cfg.auto_remort then return nil, nil end
  local pw = self.remort_pw or self.relogin_pw
  if not pw or pw == "" then return nil, nil end
  local function fmt_race(r)
    local rv = r or self.race or "human"
    if rv:find("%s") then return "'" .. rv .. "'", rv end
    return rv, rv
  end
  if self.remort_plan then
    local entry = self.remort_plan[1]
    if not entry then return nil, nil end
    local rarg, rdisp = fmt_race(entry.race)
    return "remort " .. pw .. " " .. entry.cls .. " " .. entry.guild .. " " .. rarg,
           entry.cls .. "/" .. entry.guild .. "/" .. rdisp
  end
  local used = {}
  for k, v in pairs(self.remort_used or {}) do if v then used[k] = true end end
  if self.class then used[self.class] = true end
  local pick = nil
  for _, entry in ipairs(REMORT_LADDER) do
    if not used[entry.cls] then
      pick = entry
      break
    end
  end
  if not pick then pick = REMORT_LADDER[1] end
  local rarg, rdisp = fmt_race(self.race or pick.race)
  return "remort " .. pw .. " " .. pick.cls .. " " .. pick.guild .. " " .. rarg,
         pick.cls .. "/" .. pick.guild .. "/" .. rdisp
end

function AP:decide_outside(now)
  local cfg = self.cfg
  if self.room == nil then
    -- Room.Info is sent on a change of room; a client that missed it
    -- recalls once to get its bearings before giving up.
    self.unknown_tries = (self.unknown_tries or 0) + 1
    if self.unknown_tries == 2 then
      self:say("no Room.Info yet: recalling to get our bearings.")
      self:send("recall")
      self:wait(4)
      return
    elseif self.unknown_tries > 3 then
      self:stop("no Room.Info from the game: is GMCP enabled in Mudlet's settings?")
      return
    end
    self:say("waiting to hear where we are (GMCP Room.Info).")
    self:wait(3)
    return
  end
  -- Exhausted in town (e.g., low-level mv = 0 while walking errands): sleep to recover mv.
  if (self.tired or (self.maxmv and self.maxmv > 0 and (100 * (self.mv or 0) / self.maxmv) < 10))
      and not self.sleeping and now >= (self.sleep_blocked_until or 0) then
    self.tired = true
    self.slept_at = now
    self:say("exhausted in town: resting to recover movement.")
    self:send("sleep")
    self.sleeping = true
    self:wait(2)
    return
  end
  if self.run_over then
    self.run_over = false
    if self.boss_slain or self.run_won then
      self:climb_on_win(now)
    else
      if self.left_reason then
        self:say("out of the run (" .. tostring(self.left_reason) .. ").")
      end
      self:climb_on_fail(self.abandon_run and "too many deaths" or self.left_reason or "unbeaten")
    end
    self:reset_run()
  end
  -- Telekinesis corpse retrieval after a death: summon the corpse straight to our
  -- hands, loot everything, and re-wear all gear before returning to the dungeon.
  if self.tk_needed and (self.skill_pct["telekinesis"] or 0) > 0
      and (self.level or 0) >= 21 and (self.tk_tries or 0) < 4 then
    if self.maxmana and self.maxmana >= 50 and (self.mana or 0) < 50 then
      if not self.sleeping and now >= (self.sleep_blocked_until or 0) then
        self:say("resting to reach 50 mana for telekinesis corpse retrieval.")
        self.slept_at = now
        self:send("sleep")
        self.sleeping = true
      end
      self:wait(2)
      return
    end
    self.tk_tries = (self.tk_tries or 0) + 1
    local target = (self.char_name and self.char_name ~= "") and self.char_name:lower() or "corpse"
    self:say("using telekinesis to pull back my corpse (attempt " .. self.tk_tries .. ").")
    self:send("stand")
    self:send("tk " .. target)
    self:wait(3)
    return
  end
  if self.return_pending and (self.room == cfg.hall or not self.return_from_hall) then
    if self.return_tries >= 4 then
      self.return_pending = false
      self.corpse_room = nil
      self:reset_run()
      self:say("could not get back into the run; starting over.")
    else
      self.return_tries = self.return_tries + 1
      self:send("stand")
      self:send("dungeon return")
      self:wait(5)
      return
    end
  end
  -- Auto-Hero trip: walk from the hall to the Questmaster (2497) and buy Hero.
  if self.going_hero then
    if self.level and self.level >= 51 then
      self.going_hero = false
      self:send("recall")
      self:wait(3)
      return
    end
    if self.room == QUESTMASTER_ROOM then
      self:say("buying Hero from the Questmaster.")
      self:send("aquest buy hero")
      self:wait(3)
      return
    end
    local qdir = self.room and TO_QUESTMASTER[self.room]
    if qdir then
      self:send(qdir)
      self.waiting = { kind = "move", from = self.room, dir = qdir,
                       deadline = now + cfg.move_timeout }
      return
    end
    -- Off the hall->questmaster path: fall through to walk to the hall first.
  end

  -- Active town errand (train, practice, buy supplies, sell junk).
  if self.errand and self:run_errand(now) then
    return
  end

  if self.room ~= cfg.hall then
    local dir = self.room and cfg.to_hall[self.room]
    if dir then
      self.recall_tries = 0
      self.recall_blocked = false
      self.walk_hall_tried = false
      self:say("walking to Hollis Vane's hall.")
      self:send(dir)
      self.waiting = { kind = "move", from = self.room, dir = dir,
                       deadline = now + cfg.move_timeout }
    else
      local cursed = self.recall_blocked or (self.affects and self.affects["curse"])
      if cursed and self:can_cast("remove curse") then
        self.last_cast = "remove curse"
        self:say("cursed: casting remove curse.")
        self:send("cast 'remove curse'")
        self:wait(2)
        return
      end
      if cursed or self.recall_tries >= 2 then
        if not self.walk_hall_tried or (cursed and now - (self.walk_hall_at or 0) >= 20) then
          self.walk_hall_tried = true
          self.walk_hall_at = now
          self:say((cursed and "recall blocked by curse: " or "recall failed: ")
                   .. "walking back to Oak Tree Square via WALKTO.")
          self:send("walkto oak tree square")
          self:wait(6)
          return
        end
        if cursed then
          -- Still cursed and couldn't WALKTO: wait safely instead of stopping & going idle.
          self:wait(10)
          return
        end
        self:stop("lost: RECALL and WALKTO could not reach Oak Tree Square (" .. tostring(self.room)
                  .. "). Walk to Hollis Vane's hall and AP START again.")
        return
      end
      self.recall_tries = self.recall_tries + 1
      self:say("recalling, then walking to the hall.")
      self:send("recall")
      self:wait(4)
    end
    return
  end
  self.recall_tries = 0
  self.recall_blocked = false
  self.walk_hall_tried = false

  -- In the hall: identify hidden items, run WEAR UPGRADE, salvage, combine 3+ gems, socket.
  if not self.sleeping and self:tend_gear(true) then
    if self.next_at <= now then self:wait(1.5) end
    return
  end
  if not self.hall_upgraded and not self.sleeping then
    self.hall_upgraded = true
    self:send("wear upgrade")
  end
  if cfg.salvage and not self.hall_salvaged and not self.sleeping then
    self.hall_salvaged = true
    self:send("salvage " .. (cfg.salvage_tier or "magic") .. " all")
  end
  if not self.sleeping and self:tend_combine() then
    self:wait(1.5)
    return
  end
  if not self.sleeping and self:tend_sockets() then
    self:wait(2.0)
    return
  end
  if self.gear_only then
    self.gear_only = false
    self:stop("gear check complete.")
    return
  end

  -- Auto-Hero at level 50: check QP and walk to Questmaster when ready.
  if cfg.auto_hero and self.level == 50 and not self.sleeping then
    if self.qp == nil or now - (self.qp_checked_at or 0) > 60 then
      self.qp_checked_at = now
      self:send("aquest points")
      self:wait(1.5)
      return
    end
    if self.qp >= (self.hero_cost or 5000) then
      self.going_hero = true
      self:say("have " .. self.qp .. " QP at level 50: walking to Questmaster to buy Hero.")
      self:wait(1)
      return
    end
  end

  -- Auto-Remort at level cap (54 + remorts): uses explicit AP REMORT override,
  -- or automatically progresses through unused classes using saved password.
  if self.level and self.level >= (self.remort_at_level or 54)
      and not self.sleeping and now - (self.remort_tried_at or 0) >= 15 then
    local rcmd, rlabel = self:next_remort_cmd()
    if rcmd then
      self.remort_tried_at = now
      self:say("reached level " .. self.level .. ": remorting"
               .. (rlabel and (" -> " .. rlabel) or "") .. ".")
      local send_sec = self.io.send_secret or self.io.send
      if send_sec then send_sec(rcmd) end
      self:wait(4)
      return
    end
  end

  -- Keep Mud School Diploma held for max stat gains on every level-up (< 59).
  if self:ensure_diploma(now) then return end

  -- Town errands: bag-full clearing/return, training stats, practicing skills, buying supplies.
  if cfg.town_errands and not self.sleeping and self:tend_errands(now) then
    return
  end

  -- Returning to an already-active dungeon (e.g. after reconnect or bag-full trip).
  if self.return_to_dungeon and not self.sleeping then
    self.return_to_dungeon = false
    self:say("re-entering active dungeon via DUNGEON RETURN.")
    self:send("dungeon return")
    self:wait(3)
    return
  end

  if self.cooldown_until and now < self.cooldown_until then
    if cfg.sleep_in_hall and not self.sleeping and now >= (self.sleep_blocked_until or 0) then
      self:tend_needs(false)
      self.slept_at = now
      self:send("sleep")
      self.sleeping = true
    end
    if now - (self.hall_polled or 0) >= cfg.poll_hall then
      self.hall_polled = now
      self:send("dungeon")
    end
    self:wait(5)
    return
  end
  if not self.can_start then
    if now - (self.hall_polled or 0) >= 4 then
      self.hall_polled = now
      self:send("dungeon")
    end
    self:wait(1)
    return
  end
  if self.start_sent_at and now - self.start_sent_at < 8 then
    self:wait(1)
    return
  end
  if self.start_tries >= 3 then
    self:stop("DUNGEON START keeps failing; see the game's answer above.")
    return
  end
  self.start_tries = self.start_tries + 1
  self.start_sent_at = now
  self.can_start = false
  self:say("starting a run.")
  self:send(cfg.start_cmd)
  self:wait(3)
end

function AP:decide_dungeon(now)
  local cfg = self.cfg
  self.start_tries = 0
  self.cooldown_until = nil

  if self.need_return then
    self.need_return = false
    self:send("dungeon return")
    self:wait(4)
    return
  end

  if self.boss_slain then
    self:say("the boss is dead: leaving.")
    self:send("dungeon leave")
    self:wait(5)
    return
  end

  -- Pick up and wear a freshly conjured ball of light (continual light).
  if self.light_ball_pending then
    self.light_ball_pending = false
    self:send("get ball")
    self:send("wear ball")
    self:send("look")
    self:wait(1.5)
    return
  end

  -- Keep Mud School Diploma held after upgrades so every dungeon level-up gets +10 INT/WIS/CON.
  if self:ensure_diploma(now) then return end

  -- Blinded: cure it or wait for dirt/blindness to wear off before exploring,
  -- otherwise Room.Chars is empty and we'd walk straight past mobs.
  if self.blinded then
    if self:can_cast("cure blindness") then
      self.last_cast = "cure blindness"
      self:say("blinded: casting cure blindness.")
      self:send("cast 'cure blindness'")
      self:wait(2)
      return
    elseif self.blind_potion_word then
      self:say("blinded: quaffing cure blindness potion.")
      self:send("quaff " .. self.blind_potion_word)
      self:wait(2)
      return
    elseif now - (self.blinded_since or now) > 60 then
      self.blinded = false
      self.blinded_since = nil
      self.blinded_from_affects = false
      self:send("look")
      self:wait(1.5)
      return
    else
      self:say("blinded: waiting for vision to return.")
      self:wait(3)
      return
    end
  end

  -- Hermie arrived in Oak Tree Square: portal out for full spellup (HEAL ALL), then return.
  if self.hermie_available and cfg.town_errands
      and (not self.hermie_buffed_at or now - self.hermie_buffed_at >= 1800)
      and (not self.hermie_trip_at or now - self.hermie_trip_at >= 60)
      and (not self.portal_tried_at or now - self.portal_tried_at >= 30) then
    self.hermie_trip_at = now
    self.portal_tried_at = now
    self.return_to_dungeon = true
    self:say("Hermie is in Oak Tree Square: opening dungeon portal for full spellup.")
    self:send("dungeon portal")
    self:wait(3)
    return
  end

  -- Poisoned or diseased mid-dungeon: cast cure, quaff antidote, or portal out to the healer.
  local d_aff = self.affects or {}
  if d_aff["poison"] or d_aff["plague"] then
    if d_aff["poison"] and self:can_cast("cure poison") then
      self.last_cast = "cure poison"
      self:say("poisoned: casting cure poison.")
      self:send("cast 'cure poison'")
      self:wait(2)
      return
    elseif d_aff["plague"] and self:can_cast("cure disease") then
      self.last_cast = "cure disease"
      self:say("diseased: casting cure disease.")
      self:send("cast 'cure disease'")
      self:wait(2)
      return
    elseif d_aff["poison"] and self.poison_potion_word then
      self:say("poisoned: quaffing " .. self.poison_potion_word .. ".")
      self:send("quaff " .. self.poison_potion_word)
      self:wait(1.5)
      return
    elseif cfg.town_errands and now >= (self.healer_blocked_until or 0)
        and now - (self.healer_trip_at or 0) >= 60
        and now - (self.portal_tried_at or 0) >= 30 then
      self.healer_trip_at = now
      self.portal_tried_at = now
      self.return_to_dungeon = true
      self:say("poisoned/diseased: opening dungeon portal to visit the healer.")
      self:send("dungeon portal")
      self:wait(3)
      return
    end
  end

  -- Dark room / dark floor mutator: cast infravision, equip a carried light,
  -- conjure continual light, or quaff an infravision potion so we can see foes.
  local need_sight = self.dark_room
      or (self.dark_floor and not (self.affects and self.affects["infravision"]) and not self.has_light)
  if need_sight and now - (self.dark_tried_at or 0) >= 8 then
    self.dark_tried_at = now
    self.dark_room = false
    if self:can_cast("infravision") and not (self.affects and self.affects["infravision"]) then
      self.last_cast = "infravision"
      self:say("dark here: casting infravision.")
      self:send("cast 'infravision'")
      self:send("look")
      self:wait(2)
      return
    elseif self.light_item and not self.has_light then
      self:say("dark here: equipping a light.")
      self:send("wear " .. self.light_item)
      self:send("look")
      self:wait(1.5)
      return
    elseif self:can_cast("continual light") and not self.has_light then
      self.last_cast = "continual light"
      self:say("dark here: casting continual light.")
      self:send("cast 'continual light'")
      self:wait(2)
      return
    elseif self.infra_potion_word then
      self:say("dark here: quaffing infravision potion.")
      self:send("quaff " .. self.infra_potion_word)
      self:send("look")
      self:wait(1.5)
      return
    end
  end

  -- 1) The warding shrine where the floor begins (Normal only: Hard and
  -- Nightmare floors have no entry warding shrine, dungeon.c).
  local normal = self.cfg.start_cmd == "dungeon start"
  if normal and not self.shrine_done
      and (self.shrine_pending or self.shrine_here or self.kinds[self.room] == "entry") then
    self.shrine_pending = false
    self.shrine_done = true
    if self.room then self.shrines_used[self.room] = true end
    self:send("dungeon shrine")
    self:wait(1.5)
    return
  end
  self.shrine_pending = false

  -- 2) Any mid-floor blessing shrine (Normal, Hard, and Nightmare): spotted
  -- via GMCP kind=="shrine" or room text ("A shrine of pale stone glows here").
  if self.room and not self.shrines_used[self.room]
      and (self.kinds[self.room] == "shrine" or self.shrine_room == self.room) then
    self.shrines_used[self.room] = true
    self.shrine_room = nil
    self:say("using a dungeon shrine.")
    self:send("dungeon shrine")
    self:wait(1.5)
    return
  end

  -- Standing on our own corpse: grab and wear gear immediately before engaging foes or leaving.
  if self.corpse_room and self.room == self.corpse_room then
    self.looting_own_corpse_until = self:now() + 3
    self.last_item = nil
    self:send("get all corpse")
    self:send("wear all")
    self:send("wear upgrade")
    self:say("corpse looted; carrying on.")
    self.corpse_room = nil
    self:wait(2)
    return
  end

  -- Too many deaths in this run: once our corpse is recovered, leave immediately
  -- rather than engaging foes again.
  if self.abandon_run and not self.corpse_room then
    self:say("leaving too-hard dungeon.")
    self:send("dungeon leave")
    self:wait(5)
    return
  end

  -- Something to fight here: split crowded rooms first (pull one with LURE
  -- or a bow from an adjacent safe room, or SHOVE an extra mob out), then
  -- open with the opener (a thief's backstab) or plain attacks.
  if self:foes_here() then
    if self.room then self.unfinished_rooms[self.room] = true end
    -- Never initiate combat while critically hurt (e.g., right after fleeing into
    -- an adjacent occupied room): quaff a draught or step back to a safe room to rest.
    local too_hurt = self:hp_pct() < cfg.rest_below_hp
        or (self.need_rest and self:hp_pct() < cfg.rest_until)
    if too_hurt then
      if self:quaff_draught(true, false) then
        self:wait(1.5)
        return
      end
      local rdir = self:retreat_exit()
      if rdir then
        self:say("hurt with foes here: stepping back to rest.")
        self:step(rdir)
        return
      end
    end
    local in_boss_room = self.room and self.kinds[self.room] == "boss"
    local foes = self:foe_count()
    if cfg.split and not in_boss_room and foes >= (cfg.crowd_size or 2) then
      if self:can_pull() and not self.pull_failed[self.room] then
        local back_dir, safe_room = self:split_exit(true)
        if back_dir and safe_room and REV_DIR[back_dir] then
          self.pull_target = { from = safe_room, dir = REV_DIR[back_dir], room = self.room, tries = 0 }
          self.visited[self.room] = nil
          self:say(foes .. " foes here: stepping back to pull one.")
          self:step(back_dir)
          return
        end
      end
      if self.can_shove ~= false and not self.shove_failed[self.room]
          and (self.shove_tries[self.room] or 0) < 2 then
        local sdir = self:split_exit(false)
        if sdir and DIR_WORD[sdir] then
          self.shove_tries[self.room] = (self.shove_tries[self.room] or 0) + 1
          self.last_split_cmd = "shove"
          self:say(foes .. " foes here: shoving one " .. DIR_WORD[sdir] .. ".")
          self:send("shove foe " .. DIR_WORD[sdir])
          self:wait(1.5)
          return
        end
      end
    end
    local sig = self:sig()
    if self.kill_sent ~= sig or now - (self.kill_at or 0) > 4 then
      local target = "foe"
      if in_boss_room then
        for _, c in ipairs(self.chars or {}) do
          if type(c) == "table" and c.npc and type(c.name) == "string" then
            local nm = c.name
            local low = nm:lower()
            if string.find(low, " the ", 1, true)
                or (not low:match("^a%s+") and not low:match("^an%s+") and not low:match("^the%s+")) then
              local word = low:match("^([%a][%a%-']+)")
              if word and #word >= 3 and word ~= "the" then
                target = word
                break
              end
            end
          end
        end
      end
      local opener = self:opener()
      local cmd = "kill " .. target
      if opener and not self.opened[sig] then
        self.opened[sig] = true
        cmd = opener .. " " .. target
        local sp = string.match(opener, "^cast '([^']+)'$")
        if sp then self.last_cast = sp end
      end
      self.kill_sent = sig
      self.kill_at = now
      self:send(cmd)
    end
    self:wait(1.5)
    return
  elseif self.room then
    self.unfinished_rooms[self.room] = nil
  end

  -- Standing in a safe adjacent room to pull one mob out of a crowded room.
  if self.pull_target then
    if self.room == self.pull_target.from and self.pull_target.tries < 2 then
      self.pull_target.tries = self.pull_target.tries + 1
      if self:can_cast("lure") and DIR_WORD[self.pull_target.dir] then
        self.last_cast = "lure"
        self:say("luring one foe from the " .. DIR_WORD[self.pull_target.dir] .. ".")
        self:send("cast 'lure' " .. DIR_WORD[self.pull_target.dir])
        self:wait(2)
        return
      elseif self.wielding_bow and self.can_shoot ~= false then
        self.last_split_cmd = "shoot"
        self:say("shooting to pull one foe.")
        self:send("shoot foe")
        self:wait(2)
        return
      else
        self.pull_failed[self.pull_target.room] = true
        self.pull_target = nil
      end
    elseif self.room == self.pull_target.from then
      self.pull_failed[self.pull_target.room] = true
      self.pull_target = nil
    else
      self.pull_target = nil
    end
  end

  -- Pick up a spotted vault key before leaving the room.
  if self.key_here and self.key_here == self.room then
    self.key_here = nil
    self:say("picking up the vault key.")
    self:send("get key")
    self:wait(1)
    return
  end

  -- Pick up loose floor loot (gear, draughts, scrolls, stones, coins) once per room.
  if self.cfg.loot and self.floor_loot_here and self.floor_loot_here == self.room
      and not (self.floor_looted and self.floor_looted[self.room]) then
    self.floor_looted = self.floor_looted or {}
    self.floor_looted[self.room] = true
    self.floor_loot_here = nil
    self:send("get all")
    self:wait(1)
    return
  end

  -- Unlock, open, and loot an iron-bound dungeon chest here.
  if self.chest_here and self.chest_here == self.room
      and not (self.chests_looted and self.chests_looted[self.room]) then
    self.chests_looted = self.chests_looted or {}
    self.chests_looted[self.room] = true
    self.chest_here = nil
    self:say("looting the chest.")
    self:send("unlock chest")
    self:send("open chest")
    self:send("get all chest")
    self:wait(1.5)
    return
  end

  -- Identify hidden-affix items and compare freshly-identified gear.
  if self:tend_gear(false) then
    self:wait(1.5)
    return
  end

  -- Bags full mid-dungeon: pop to town (portal or recall) to salvage/sell, then DUNGEON RETURN.
  if cfg.town_errands and self.bag_full and not self.fighting and not self.sleeping then
    self.return_to_dungeon = true
    if not self.portal_tried_at or now - self.portal_tried_at > 30 then
      self.portal_tried_at = now
      self.stats.bag_full_trips = (self.stats.bag_full_trips or 0) + 1
      self:say("bags full: opening dungeon portal to clear inventory.")
      self:send("dungeon portal")
      self:wait(3)
    else
      self:say("bags full: recalling to clear inventory.")
      self:send("recall")
      self:wait(4)
    end
    return
  end

  -- Hurt or drained: quaff a dropped healing/mana draught before sleeping.
  local low_hp = self:hp_pct() < cfg.rest_below_hp
      or (self.need_rest and self:hp_pct() < cfg.rest_until)
  local low_mana = self:uses_mana()
      and (self:mana_pct() < cfg.rest_below_mana
           or (self.need_rest and self:mana_pct() < cfg.rest_until))
  if (low_hp or low_mana) and self:quaff_draught(low_hp, low_mana) then
    local mended_hp = self:hp_pct() >= cfg.rest_until
    local mended_mana = not self:uses_mana() or self:mana_pct() >= cfg.rest_until
    if self.need_rest and mended_hp and mended_mana then
      self.need_rest = false
    end
    self:wait(1.5)
    return
  end

  -- In a dungeon Healing Room: stock up on free bread and refill our water container.
  if self.room and self.kinds[self.room] == "healing" and not self.fighting and not self.sleeping then
    local stocked = false
    if self.has_jug == false and self.drink_word and not self.filled_here[self.room] then
      self.filled_here[self.room] = true
      self:send("fill " .. self.drink_word .. " spring")
      self.drink_empty = false
      stocked = true
    end
    if self.has_snack == false and (self.food_count or 0) < 2 and not self.bread_taken[self.room] then
      self.bread_taken[self.room] = true
      self:send("get bread basket")
      self:send("get bread basket")
      stocked = true
    end
    if stocked then
      self:wait(1)
      return
    end
  end

  -- Clear need_rest once already mended (e.g., after a heal or full-HP respawn).
  if self.need_rest and self:hp_pct() >= cfg.rest_until
      and (not self:uses_mana() or self:mana_pct() >= cfg.rest_until) then
    self.need_rest = false
  end

  -- Still hurt or drained with no draught left: mend, in the Healing Room when there is one.
  local low = self:hp_pct() < cfg.rest_below_hp or self.tired or self.need_rest
      or (self:uses_mana() and self:mana_pct() < cfg.rest_below_mana)
  local heal = self:find_kind("healing", true)
  if low or ((self.hungry or self.thirsty) and heal) then
    -- Not found yet, and well enough to walk: look near the entry first.
    if not heal and low and self:hp_pct() >= cfg.seek_heal_hp then
      local dir = self:heal_search_step()
      if dir then
        if not self.heal_searching then
          self:say("looking for the Healing Room near the entry.")
          self.heal_searching = true
        end
        self:step(dir)
        return
      end
    end
    self.heal_searching = false
    if heal and self.room ~= heal then
      local r = self:go_to(heal, true)
      if r == false then self:say("heading back to the Healing Room to rest.") return end
    end
    self:tend_needs(self.room == heal)
    if low and now >= (self.sleep_blocked_until or 0) then
      self:say("resting until mended.")
      self.slept_at = now
      self:send("sleep")
      self.sleeping = true
    end
    self:wait(2)
    return
  end

  -- Buffs worn off, between fights (spells and class skill stances like Monk iron skin / crane dance).
  local buff = self:buff_spell()
  if buff then
    self.buff_tried[buff] = now
    self:say("casting " .. buff .. ".")
    self:send("cast '" .. buff .. "'")
    self:wait(2)
    return
  end
  local bsk = self:buff_skill(now)
  if bsk then
    self.skill_cd[bsk.cmd] = now + bsk.cd
    self.last_skill_cmd = bsk.cmd
    self.last_skill_at = now
    self:say("using " .. bsk.skill .. ".")
    self:send(bsk.cmd)
    self:wait(2)
    return
  end

  -- Walk back to our corpse AFTER resting and re-buffing so we never corpse-run at 1 HP.
  if self.corpse_room then
    local r = self:go_to(self.corpse_room)
    if r == true then
      self.looting_own_corpse_until = self:now() + 3
      self.last_item = nil
      self:send("get all corpse")
      self:send("wear all")
      self:send("wear upgrade")
      self:say("corpse looted; carrying on.")
      self.corpse_room = nil
      self:wait(2)
      return
    elseif r == nil then
      self:send("where corpse")
      self.corpse_room = nil
      self:wait(2)
      return
    end
    return
  end

  -- The floor is cleared (DUNGEON's count or guardian death): straight to
  -- the stair, with no more walking of what is left.
  local last = self.floors and self.floor and self.floor >= self.floors
  if self.cleared and not last and not self.stair_blocked then
    local stairs = self:stairs_room()
    if stairs and self.room == stairs then
      self:say("down the stair.")
      self:send("d")
      self.waiting = { kind = "move", from = self.room, dir = "d", deadline = now + cfg.move_timeout }
      return
    elseif stairs and self:go_to(stairs) == false then
      return
    end
  end

  -- Explore what is left of the floor.
  local dir = self:frontier_step()
  if dir then
    self:step(dir)
    return
  end

  -- All walked: revisit any room where we left foes alive (after fleeing
  -- or a failed lure/pull), then go down the stair or head back to the boss.
  for rnum in pairs(self.unfinished_rooms) do
    if rnum ~= self.room then
      local r = self:go_to(rnum, true)
      if r == false then self:say("heading back to finish the foes we left.") return end
    end
  end

  if last then
    local boss = self:find_kind("boss", true)
    if boss and self.room ~= boss then
      local r = self:go_to(boss, true)
      if r == false then self:say("heading back to the boss room.") return end
    end
    if now - (self.status_at or 0) > 20 then
      self.status_at = now
      self:send("dungeon")
    end
  else
    local stairs = self:stairs_room()
    if stairs and not self.stair_blocked then
      if self.room == stairs then
        self:say("down the stair.")
        self:send("d")
        self.waiting = { kind = "move", from = self.room, dir = "d", deadline = now + cfg.move_timeout }
        return
      end
      local r = self:go_to(stairs)
      if r == false then self:say("floor walked: to the stair.") return end
    end
  end

  -- Stuck: walk the floor again (a guardian or the boss may have moved),
  -- keeping the map so the way back is short; three times, then say so.
  -- A guardian known to still stand is looked for at once.
  local blocked_long = self.stair_blocked and now - (self.blocked_at or now) > 10
  if blocked_long or now - self.progress_at > cfg.stuck_after then
    if self.swept < 3 then
      self.swept = self.swept + 1
      self.stair_blocked = false
      self.blocked_at = nil
      self.visited = { [self.room] = true }
      self.no_foe = {}
      self.progress_at = now
      self:send("dungeon")
      self:say("something still stands on this floor; walking it again.")
    else
      self:stop("stuck on this floor (no stair or boss found). DUNGEON and LOOK may say why.")
      return
    end
  end
  self:wait(2)
end

-- ---------------------------------------------------------------- hyrule campaign

local HYRULE_COMBOS = {
  { cls = "warrior",     guild = "cleric"  },
  { cls = "warrior",     guild = "mage"    },
  { cls = "warrior",     guild = "warrior" },
  { cls = "thief",       guild = "thief"   },
  { cls = "thief",       guild = "warrior" },
  { cls = "cleric",      guild = "cleric"  },
  { cls = "mage",        guild = "mage"    },
  { cls = "necromancer", guild = "none"    },
  { cls = "monk",        guild = "none"    },
}

-- Prerequisite progression tool object vnums by the dungeon level that awards them.
local HYRULE_PREREQ_TOOLS = {
  [1] = { 30232, 30222 }, -- small boomerang, short bow
  [2] = { 30410 },        -- Magical Boomerang
  [3] = { 30411 },        -- dungeon raft
  [4] = { 30412 },        -- stepladder
  [5] = { 30413 },        -- Recorder
  [6] = { 30245 },        -- Magical Rod
  [7] = { 30414 },        -- Red Candle
  [8] = { 30416, 30415 }, -- Magical Key, Magic Book
  [9] = { 30218, 30579 }, -- Silver Arrow, Red Ring
}

local HYRULE_MONK_SLOTS = {
  "fist", "fist", "head", "body", "legs", "feet", "arms", "about", "waist",
  "wrist", "wrist", "finger", "finger", "neck", "neck",
}
local HYRULE_STD_SLOTS = {
  "weapon", "weapon", "shield", "head", "body", "legs", "feet", "hands", "arms",
  "about", "waist", "wrist", "wrist", "finger", "finger", "neck", "neck",
}

-- Swap to a different carried weapon whenever any mob is immune to our current weapon's damage type.
function AP:swap_immune_weapon()
  self.fight_immune_weapons = self.fight_immune_weapons or {}
  if self.wielded_weapon_name then
    self.fight_immune_weapons[self.wielded_weapon_name:lower()] = true
  end
  local lv = self.level or 99
  for _, w in ipairs(self.inv_weapons or {}) do
    if w.level <= lv and not self.fight_immune_weapons[w.name:lower()] then
      self.last_said = nil
      self:say("foe is unaffected by current weapon; swapping to " .. w.name .. ".")
      self:send("wield " .. w.target)
      return true
    end
  end
  if self.wielded_weapon_name then
    self.last_said = nil
    self:say("foe is unaffected by current weapon and no backup weapon carried; removing weapon.")
    self:send("remove weapon")
    return true
  end
  return false
end

-- Exact multi-word Hyrule item names to purge ONLY when starting combo 2..6 (never blind-purged,
-- since do_purge falls back to get_char_world if an item isn't carried!).
local HYRULE_PURGE_ITEMS = {
  "triforce", "'triforce shard'", "'triforce piece'", "'small boomerang'", "'magical boomerang'",
  "'short bow'", "'dungeon raft'", "stepladder", "recorder", "'red candle'", "'blue candle'",
  "'magical key'", "'small key'", "'golden key'", "'silver arrow'", "quiver", "'enemy bait'",
  "'four bombs'", "'magical rod'", "'magic book'", "'master sword'", "'red ring'", "'blue ring'",
}

function AP:hyrule_combo()
  return HYRULE_COMBOS[self.hy_combo_idx or 1] or HYRULE_COMBOS[1]
end

function AP:in_hyrule_boss_room()
  if not self.hyrule_mode or not HYRULE_DATA then return false end
  local d = HYRULE_DATA.dungeons[self.hy_level or 1]
  return d ~= nil and self.room == d.boss_room
end

function AP:in_hyrule_dungeon_rooms(d)
  if not self.room or not d then return false end
  return (self.room >= d.first_vnum and self.room <= d.last_vnum)
      or self.room == d.goal_room
      or (self.hy_level == 9 and self.room == HYRULE_DATA.zelda_room)
end

-- Identify attackable Hyrule enemies in self.chars (ignoring old men, merchants,
-- gamblers, fairies, Zelda, friendly secret-cave moblins, hungry Goriya, bubbles, blade traps).
local HYRULE_FRIENDLY_PATTERNS = {
  "old man", "old woman", "merchant", "gambler", "fairy", "princess zelda",
  "hungry goriya", "a bubble", "a blade trap",
  "bashful moblin", "giggling moblin", "grinning moblin", "grizzled moblin",
  "jowly moblin", "battered helmet", "gold earring", "nervous moblin",
  "one%-tusked moblin", "pot%-bellied moblin", "skinny moblin", "sleepy moblin",
  "twitchy%-eared moblin", "young moblin",
}

function AP:hyrule_foe_info()
  local d = HYRULE_DATA and HYRULE_DATA.dungeons[self.hy_level or 1]
  local best_kw, best_kind, count = nil, nil, 0
  for _, c in ipairs(self.chars or {}) do
    if c.npc and type(c.name) == "string" then
      local low = c.name:lower()
      local skip = false
      for _, pat in ipairs(HYRULE_FRIENDLY_PATTERNS) do
        if low:find(pat) then skip = true; break end
      end
      if not skip then
        count = count + 1
        local words = {}
        for w in low:gmatch("[a-z]+") do
          if w ~= "a" and w ~= "an" and w ~= "the" and w ~= "of" then
            words[#words + 1] = w
          end
        end
        local kw = words[#words]
        local kind = "normal"
        if low:find("ganon") then kw = "ganon"; kind = "ganon"
        elseif low:find("gohma") then kw = "gohma"; kind = "gohma"
        elseif low:find("digdogger") then kw = "digdogger"; kind = "digdogger"
        elseif low:find("dodongo") then kw = "dodongo"; kind = "dodongo"
        elseif low:find("manhandla") then kw = "manhandla"; kind = "manhandla"
        elseif low:find("pols voice") then kw = "voice"; kind = "pols" end
        -- Prioritize the dungeon guardian or special mechanic enemy first.
        if not best_kw or (d and kw == d.boss_kw) or kind ~= "normal" then
          best_kw, best_kind = kw, kind
        end
      end
    end
  end
  return best_kw, best_kind, count
end

function AP:hyrule_combat_action(now)
  local kw, kind = self:hyrule_foe_info()
  if self.hy_need_recorder or (kind == "digdogger" and self.hy_shrunk_room ~= self.room) then
    self.hy_need_recorder = false
    self.hy_shrunk_room = self.room
    self:say("shrinking Digdogger with the Recorder.")
    self:send("play recorder")
    self:wait(3)
    return true
  end
  if self.hy_gohma_shoot then
    self.hy_gohma_shoot = false
    self.hy_restore_weapon = true
    self:say("finishing Gohma with a short bow arrow!")
    self:send("remove weapon")
    self:send("wield 'short bow'")
    self:send("shoot gohma")
    self:wait(3)
    return true
  end
  if kind == "dodongo" then
    self:say("feeding Dodongo a bomb!")
    self:send("bomb dodongo")
    self:wait(3)
    return true
  end
  if kind == "manhandla" and now >= (self.hy_manhandla_bomb_at or 0) then
    self.hy_manhandla_bomb_at = now + 6
    self:say("bombing Manhandla's heads!")
    self:send("bomb manhandla")
    self:wait(2.5)
    return true
  end
  if self:hp_pct() < 45 and now >= (self.hy_pot_cd_at or 0) then
    self.hy_pot_cd_at = now + 8
    self:send("quaff 'bottled fairy'")
    self:send("quaff 'recovery heart'")
    self:wait(1.5)
    return true
  end
  return false
end

function AP:hyrule_sync_resume_tag()
  local c = self:hyrule_combo()
  self.relogin_resume_mode = string.format("hyrule %s/%s %d", c.cls, c.guild, self.hy_level or 1)
end

function AP:start_hyrule(rest)
  if type(HYRULE_DATA) ~= "table" or not HYRULE_DATA.dungeons then
    self:say("Hyrule data table missing (rebuild with gen_hyrule.py & build.py).")
    return
  end
  rest = (rest or ""):lower():gsub("^%s+", ""):gsub("%s+$", "")
  if rest == "start" or rest == "on" then rest = "" end

  -- Parse optional "[class[/guild]] [1-9]" arguments.
  local req_combo, req_lv = nil, nil
  for tok in rest:gmatch("%S+") do
    local n = tonumber(tok)
    if n and n >= 1 and n <= 9 then
      req_lv = n
    else
      local c_part, g_part = tok:match("^([a-z]+)/([a-z]+)$")
      if not c_part then c_part = tok end
      for idx, cb in ipairs(HYRULE_COMBOS) do
        if cb.cls == c_part and (not g_part or cb.guild == g_part) then
          req_combo = idx
          break
        end
      end
    end
  end

  local keep_results = self.hy_results or {}
  local prev_room, prev_name = self.room, self.char_name
  local p_hp, p_mhp, p_mn, p_mmn, p_mv, p_mmv = self.hp, self.maxhp, self.mana, self.maxmana, self.mv, self.maxmv
  if not self.running or not self.hyrule_mode then
    self:reset_all()
    self.room = prev_room
    self.char_name = prev_name
    self.hp, self.maxhp, self.mana, self.maxmana, self.mv, self.maxmv = p_hp, p_mhp, p_mn, p_mmn, p_mv, p_mmv
  end
  self.running = true
  self.hyrule_mode = true
  self.hy_results = keep_results
  self.hy_combo_idx = req_combo or self.hy_combo_idx or 1
  self.hy_level = req_lv or self.hy_level or 1
  self.hy_kit_stage = 1
  self.hy_purged_combo = (self.hy_level > 1)
  self.hy_stop_idx = 1
  self.hy_opened = {}
  self.started_at = self.started_at or self:now()
  self:hyrule_sync_resume_tag()

  local c = self:hyrule_combo()
  local d = HYRULE_DATA.dungeons[self.hy_level]
  -- If reloading mid-dungeon via `ap update` on L2+ (or after already kitting with v2026-12-21.5+),
  -- continue in place; on L1 with 0 runs logged, re-kit cleanly so bags are purged and dungeon gear rolls.
  if req_combo == nil and req_lv == nil and self:in_hyrule_dungeon_rooms(d)
      and self.level == d.target_lv and self.class == c.cls and #(keep_results) > 0 then
    self.hy_kit_stage = nil
    self.hy_d_start = self:now()
    self.hy_d_min_hp = self:hp_pct()
    self:send("wake")
    self:send("load obj 30695")
    self:send("load obj 30695")
    self:send("load obj 30543")
    if self.hy_level == 7 then self:send("load obj 30548") end
    self:read_spells()
    self.reading_practice_until = self:now() + 20
    self.practice_req_at = self:now()
    self:send("practice")
    self.last_said = nil
    self:say(string.format(
      "Hyrule campaign autopilot resumed in-place inside Level %d (%s) as lv%d %s/%s.",
      self.hy_level, d.title, d.target_lv, c.cls, c.guild))
    self:wait(1.5)
    return
  end
  self.last_said = nil
  self:say(string.format(
    "Hyrule campaign autopilot ON: starting at %s/%s -> Level %d (%s, target lv %d, %s dungeon gear). AP HYRULE REPORT shows metrics; AP STOP stops.",
    c.cls, c.guild, self.hy_level, d.title, d.target_lv, d.gear_quality))
  self:send("wake")
  self:send("autolist")
  self:send("score")
  self:wait(1.5)
end

function AP:hyrule_print_report()
  local res = self.hy_results or {}
  self.last_said = nil
  if #res == 0 then
    self:say("Hyrule report: no dungeons completed yet in this session.")
    return
  end
  self:say(string.format("Hyrule balance report (%d dungeon run(s)):", #res))
  for _, r in ipairs(res) do
    self.last_said = nil
    local saved = r.est_rest_secs or 0
    self:say(string.format(
      "  %-15s | L%d %-14s (lv%2d %-5s) | %4ds (+%4ds rest=%2d, mortal~%4ds) | kills=%2d deaths=%d flees=%d minHP=%3d%% | %s",
      r.combo, r.dungeon, r.title, r.target_lv, r.gear, r.secs, saved, r.restores or 0, r.secs + saved,
      r.kills, r.deaths, r.flees, r.min_hp, r.outcome))
  end
end

function AP:hyrule_record_result(now, outcome)
  local c = self:hyrule_combo()
  local d = HYRULE_DATA.dungeons[self.hy_level or 1]
  self.hy_results = self.hy_results or {}
  local rec = {
    combo = c.cls .. "/" .. c.guild,
    dungeon = self.hy_level or 1,
    title = d and d.title or "?",
    target_lv = d and d.target_lv or (self.level or 0),
    gear = d and d.gear_quality or "?",
    secs = math.max(1, math.floor(now - (self.hy_d_start or now))),
    restores = self.hy_d_restores or 0,
    est_rest_secs = self.hy_d_est_rest_secs or 0,
    kills = self.hy_d_kills or 0,
    deaths = self.hy_d_deaths or 0,
    flees = self.hy_d_flees or 0,
    min_hp = self.hy_d_min_hp or 100,
    outcome = outcome,
  }
  self.hy_results[#self.hy_results + 1] = rec
  self.last_said = nil
  self:say(string.format(
    "[HYRULE RESULT] %s L%d (%s, lv%d %s): %s in %ds (restores=%d, ~%ds sleep saved, est mortal=%ds | kills=%d, deaths=%d, flees=%d, minHP=%d%%)",
    rec.combo, rec.dungeon, rec.title, rec.target_lv, rec.gear,
    rec.outcome, rec.secs, rec.restores, rec.est_rest_secs, rec.secs + rec.est_rest_secs,
    rec.kills, rec.deaths, rec.flees, rec.min_hp))
end

function AP:hyrule_advance_next(now)
  -- Solo sweep covers Levels 1-7 (L8-L9 are duo/group endgame; still playable explicitly via `ap hyrule <combo> 8`).
  if (self.hy_level or 1) < 7 then
    self.hy_level = (self.hy_level or 1) + 1
    self.hy_kit_stage = 1
  else
    self:hyrule_print_report()
    if (self.hy_combo_idx or 1) < #HYRULE_COMBOS then
      self.hy_combo_idx = (self.hy_combo_idx or 1) + 1
      self.hy_level = 1
      self.hy_purged_combo = false
      self.hy_kit_stage = 1
      local nxt = self:hyrule_combo()
      self:say("completed solo sweep (L1-L7)! Advancing to next class/guild combo: " .. nxt.cls .. "/" .. nxt.guild .. ".")
    else
      self:stop("completed full Hyrule L1-L7 solo sweep across all " .. #HYRULE_COMBOS .. " class/guild combinations!")
      return
    end
  end
  self:hyrule_sync_resume_tag()
  self:wait(2)
end

-- Multi-stage trust-70 mortal setup calibrated to realistic dungeon stats/gear at d.target_lv.
function AP:hyrule_kit_step(now)
  local who = self.char_name
  if not who or who == "" then
    self:send("score")
    self:wait(2)
    return
  end
  local c = self:hyrule_combo()
  local lv = self.hy_level or 1
  local d = HYRULE_DATA.dungeons[lv]

  -- Leave any active random dungeon and move to Limbo (room 2, completely empty)
  -- so we can cleanly wipe all old gear/gems/potions (`remove all` + `drop all` + `purge`)
  -- without affecting any NPCs, then restore ONLY already-earned Hyrule shards & tools (1..lv-1).
  if self:in_dungeon() then
    self:say("leaving active random dungeon before starting Hyrule sweep.")
    self:send("dungeon leave")
    self:send("goto 2")
    self:wait(2)
    return
  end
  if self.room ~= 2 then
    self:send("goto 2")
    self:wait(1.5)
    return
  end

  if self.hy_kit_stage == 1 then
    self:say(string.format("configuring %s as lv%d %s/%s (%s dungeon gear) for Hyrule L%d (%s).",
      who, d.target_lv, c.cls, c.guild, d.gear_quality, lv, d.title))
    -- Step up to level 70 briefly so `drop all`, `purge`, and `dungeon loot` are permitted;
    -- clear the entire inventory on Limbo's empty floor so leftover dungeon junk never blocks key pickup.
    self:send("wake")
    self:send("advance " .. who .. " 70")
    self:send("remove all")
    -- `drop all` caps at 20 items per command (src/act_obj.c), so alternate drop/purge 3x to clear up to 60 items.
    self:send("drop all")
    self:send("purge")
    self:send("drop all")
    self:send("purge")
    self:send("drop all")
    self:send("purge")
    self.hy_purged_combo = true
    self:send("set char " .. who .. " class warrior")
    self:send("set char " .. who .. " guild " .. c.guild)
    self:send("set char " .. who .. " class " .. c.cls)
    local slots = (c.cls == "monk") and HYRULE_MONK_SLOTS or HYRULE_STD_SLOTS
    for _, slot in ipairs(slots) do
      self:send(string.format("dungeon loot %d %s %s %s", d.target_lv, d.gear_quality, slot, c.cls))
    end
    self.hy_kit_stage = 2
    self:wait(8)
    return
  elseif self.hy_kit_stage == 2 then
    -- Hold the Mud School Diploma (+10 INT/WIS/CON) and set base stats BEFORE demoting
    -- so every level gain from 1..d.target_lv rolls realistic max mortal HP/mana!
    local pri = math.min(25, 20 + math.floor(d.target_lv / 8))
    local sec = math.min(23, 16 + math.floor(d.target_lv / 10))
    for _, st in ipairs({ "str", "int", "wis", "dex", "con" }) do
      local v = (st == "con" or st == (CLASS_TRAIN_STATS[c.cls] and CLASS_TRAIN_STATS[c.cls][1])) and pri or sec
      self:send("set char " .. who .. " " .. st .. " " .. tostring(v))
    end
    self:send("load obj 3715")
    self:send("hold diploma")
    -- Demote back to authentic mortal target level (`do_advance` revokes immortal kit and rolls mortal HP/mana/mv).
    self:send("advance " .. who .. " " .. tostring(d.target_lv))
    self:send("remove diploma")
    self:send("drop diploma")
    self:send("purge")
    local sk_pct = math.min(95, 70 + math.floor(d.target_lv / 2))
    self:send("set skill " .. who .. " reset")
    self:send("set skill " .. who .. " class " .. tostring(sk_pct))
    if lv >= 4 then
      self:send("set skill " .. who .. " sanctuary 95")
      self:send("set skill " .. who .. " haste 95")
    end
    self:send("set char " .. who .. " gold 5000")
    self:send("set char " .. who .. " hunger 48")
    self:send("set char " .. who .. " thirst 48")
    self:send("wear all")
    self.class = c.cls
    self.guild = c.guild ~= "none" and c.guild or nil
    self.level = d.target_lv
    self.spells = {}
    self.spell_blocked = {}
    self.skill_pct = {}
    self.skill_cd = {}
    self.skill_blocked = {}
    self.hy_kit_stage = 3
    self:wait(5)
    return
  elseif self.hy_kit_stage == 3 then
    -- Re-create ONLY already-earned Triforce shards & Hyrule progression tools from completed
    -- earlier dungeons (1..lv-1) that Stage 1's clean inventory wipe removed; NEVER pre-load
    -- the current dungeon's (lv) shard or item — those are always earned by clearing lv.
    self.hy_shards_earned = self.hy_shards_earned or {}
    for prev = 1, lv - 1 do
      self:send("load obj " .. tostring(30399 + prev))
      for _, tv in ipairs(HYRULE_PREREQ_TOOLS[prev] or {}) do
        self:send("load obj " .. tostring(tv))
      end
      self.hy_shards_earned[prev] = true
    end
    self.hy_ensure_prereqs = false
    self:send("load obj 30695")
    if lv < 8 then self:send("load obj 30546") end
    if lv >= 2 then self:send("load obj 30543") end
    if lv == 7 then self:send("load obj 30548") end
    self:send("wear all")
    self:send("restore " .. who)
    if lv >= 4 then
      self:send("cast 'sanctuary'")
      self:send("cast 'haste'")
      self:send("restore " .. who)
    end
    self:read_spells(30)
    self.reading_practice_until = now + 30
    self.practice_req_at = now
    self:send("practice")
    self:send("inventory")
    self:send("equipment")
    self.hy_kit_stage = nil
    self.hy_stop_idx = 1
    self.hy_opened = {}
    self.hy_seal_done = false
    self.hy_goal_looted = false
    self.hy_ganon_shoot = false
    self.hy_gohma_shoot = false
    self.hy_need_recorder = false
    self.hy_shrunk_room = nil
    self.hy_d_start = self.hy_death_rekit and self.hy_d_start or now
    if not self.hy_death_rekit then
      self.hy_d_deaths = 0
      self.hy_d_flees = 0
      self.hy_d_kills = 0
      self.hy_d_restores = 0
      self.hy_d_est_rest_secs = 0
      self.hy_d_min_hp = 100
    end
    self.hy_death_rekit = false
    self:wait(8)
    return
  end
end

-- Weighted shortest-path step across HYRULE_DATA.graph from self.room to goal.
function AP:hyrule_edge_to(goal)
  local src = self.room
  if not src or src == goal or not HYRULE_DATA or not HYRULE_DATA.graph then return nil end
  local g = HYRULE_DATA.graph
  if not g[src] then return nil end
  local has_mkey = (self.hy_level or 1) >= 9
  local opened = self.hy_opened or {}
  local dist, first_edge = { [src] = 0 }, {}
  local q = { src }
  while #q > 0 do
    local bi = 1
    for i = 2, #q do
      if dist[q[i]] < dist[q[bi]] then bi = i end
    end
    local u = table.remove(q, bi)
    if u == goal then return first_edge[goal] end
    for _, e in ipairs(g[u] or {}) do
      local v, cmd, act, need = e[1], e[2], e[3], e[4]
      -- Never route through Power Bracelet warp stones (we walk open roads or ride the Recorder).
      if need ~= "the Power Bracelet" then
        local ekey = u .. ">" .. v
        local cost = 1
        if not opened[ekey] then
          if need == "the room's enemies dead" then cost = 2
          elseif need == "a small key or the Magical Key" then cost = has_mkey and 1 or 6
          elseif need == "a bomb" then cost = 12
          elseif need == "the guardian's key" and v ~= goal then cost = 999 end
        end
        local nd = dist[u] + cost
        if nd < (dist[v] or 1e9) then
          dist[v] = nd
          first_edge[v] = (u == src) and { to = v, cmd = cmd, act = act, need = need, key = ekey, rkey = v .. ">" .. u }
                          or first_edge[u]
          q[#q + 1] = v
        end
      end
    end
  end
  return nil
end

function AP:hyrule_engage_foe(now, kw, kind)
  if kind == "dodongo" then
    self:say("engaging Dodongo with bombs.")
    self:send("bomb dodongo")
    self:wait(2.5)
    return
  end
  if kind == "digdogger" and self.hy_shrunk_room ~= self.room then
    self.hy_shrunk_room = self.room
    self:say("playing Recorder to shrink Digdogger before attacking.")
    self:send("play recorder")
    self:send("kill " .. kw)
    self:wait(2.5)
    return
  end
  if kind == "pols" then
    self.hy_restore_weapon = true
    self:send("remove weapon")
    self:send("wield 'short bow'")
    self:send("shoot voice")
    self:wait(2)
    return
  end
  local sp = self:attack_spell()
  if sp then
    self.last_cast = sp
    self:send("cast '" .. sp .. "' " .. kw)
    self:wait(3.2)
  else
    self:send("kill " .. kw)
    self:wait(2)
  end
end

function AP:hyrule_walk_to(now, goal)
  if self.room == goal then return true end
  -- When outside Hyrule (e.g. Limbo after kitting up, or Dresden after respawn),
  -- jump straight to the Games Room (15068) so campus.are aggro mobs can't disarm or kill us.
  if self.room and (self.room < 30200 or self.room > 30799) and self.room ~= 15068 then
    self:send("goto 15068")
    self:wait(1.5)
    return false
  end
  local edge = self:hyrule_edge_to(goal)
  if not edge then
    self:say("no graph route from " .. tostring(self.room) .. " to " .. tostring(goal) .. "; jumping to Games Room.")
    self:send("goto 15068")
    self:wait(1.5)
    return false
  end

  -- Shutter doors & push blocks require the room's enemies to be slain first.
  local kw, kind, nfoes = self:hyrule_foe_info()
  if nfoes > 0 and (edge.need == "the room's enemies dead" or edge.act:find("^push ")) then
    self:hyrule_engage_foe(now, kw, kind)
    return false
  end

  self.hy_opened = self.hy_opened or {}
  if edge.act:find("^unlock ") then
    -- Always send both unlock + open (harmless when already unlocked, prevents getting stuck if relocked or first try missed).
    local dir = edge.act:gsub("^unlock%s+", "")
    self:send("unlock " .. dir)
    self:send("open " .. dir)
  elseif edge.act ~= "" and not self.hy_opened[edge.key] then
    if edge.act == "burn bush" then
      self:send("hold 'red candle'")
      self:send("hold 'blue candle'")
      self:send("burn bush")
      self:send("wear all")
    else
      self:send(edge.act)
    end
  end
  self:send(edge.cmd)
  self:wait(math.max(0.8, self.cfg.step_delay or 1.0))
  return false
end

function AP:decide_hyrule(now)
  if not self.room then
    self:send("look")
    self:wait(2)
    return
  end

  -- 1. Post-death recovery or 3-death skip so the multi-class sweep never stalls.
  if self.hy_recover_death then
    self.hy_recover_death = false
    local who = (self.char_name and self.char_name ~= "") and self.char_name:lower() or "self"
    if (self.hy_d_deaths or 0) >= 3 then
      self:hyrule_record_result(now, "FAIL (3 deaths)")
      self.hy_ensure_prereqs = true
      self:hyrule_advance_next(now)
      return
    end
    -- Re-equip our dungeon gear (re-kit cleanly from stage 1 so level 70 rolls gear & demotes back) & restore vitals.
    self:send("restore " .. who)
    self.hy_death_rekit = true
    self.hy_kit_stage = 1
    self:wait(2)
    return
  end

  -- 2. Kit calibration before entering the target dungeon.
  if self.hy_kit_stage then
    return self:hyrule_kit_step(now)
  end

  -- 2b. Stalemate timeout: if a class can't die (e.g. C/C healing) but also can't clear
  -- within 25 minutes, log STALEMATE and fail forward to the next dungeon/combo.
  if self.hy_d_start and not self.fighting and (now - self.hy_d_start) >= 1500 then
    self:hyrule_record_result(now, "STALEMATE (25m timeout)")
    self.hy_ensure_prereqs = true
    self:hyrule_advance_next(now)
    return
  end

  local lv = self.hy_level or 1
  local d = HYRULE_DATA.dungeons[lv]

  -- 3. Ganon 1-HP Silver Arrow finisher (combat breaks off automatically at 1 HP!).
  if self.hy_ganon_shoot and self.room == d.boss_room then
    self.hy_ganon_shoot = false
    self.hy_restore_weapon = true
    self:say("Ganon staggered at 1 HP: wielding Silver Arrow and shooting Ganon!")
    self:send("remove weapon")
    self:send("wield 'silver arrow'")
    self:send("shoot ganon")
    self:wait(2.5)
    return
  end

  -- 3b. If in a pitch-black Hyrule room, cast infravision / continual light or light a Blue Candle.
  if self.dark_room and not self.fighting then
    self.dark_room = false
    if self:can_cast("infravision") and not (self.affects and self.affects["infravision"]) then
      self.last_cast = "infravision"
      self:send("cast 'infravision'")
      self:wait(3.2)
    elseif self:can_cast("continual light") and not self.has_light then
      self.last_cast = "continual light"
      self:send("cast 'continual light'")
      self:send("get ball")
      self:send("wear ball")
      self:wait(3.2)
    elseif self.light_item then
      self:send("wear " .. self.light_item)
      self:wait(1.5)
    else
      self:send("load obj 30546")
      self:send("wear all")
      self:wait(1.5)
    end
    return
  end

  -- 3c. If bag_full fired mid-dungeon in Hyrule, free a slot by equipping/quaffing a heart potion.
  if self.bag_full and not self.fighting then
    self.bag_full = false
    self:send("wear all")
    self:send("quaff 'recovery heart'")
    self:wait(1.5)
    return
  end

  -- 3d. Cure blindness/poison/plague before resting so tick()'s sleep-wake check never loops.
  if not self.fighting then
    if self.blinded then
      if self:can_cast("cure blindness") then
        self.last_cast = "cure blindness"
        self:send("cast 'cure blindness'")
        self:wait(3.2)
      elseif self.blind_potion_word then
        self:send("quaff " .. self.blind_potion_word)
        self:wait(1.5)
      else
        self:send("at 4208 heal blind")
        self:wait(1.5)
      end
      return
    elseif self.affects and self.affects["poison"] then
      if self:can_cast("cure poison") then
        self.last_cast = "cure poison"
        self:send("cast 'cure poison'")
        self:wait(3.2)
      elseif self.poison_potion_word then
        self:send("quaff " .. self.poison_potion_word)
        self:wait(1.5)
      else
        self:send("at 4208 heal poison")
        self:wait(1.5)
      end
      return
    elseif self.affects and self.affects["plague"] then
      if self:can_cast("cure disease") then
        self.last_cast = "cure disease"
        self:send("cast 'cure disease'")
        self:wait(3.2)
      elseif self.poison_potion_word then
        self:send("quaff " .. self.poison_potion_word)
        self:wait(1.5)
      else
        self:send("at 4208 heal disease")
        self:wait(1.5)
      end
      return
    end
  end

  -- 4. Rest between fights if hurt or low on mana/movement.
  -- Never sleep or rebuff inside a cleared boss room or the Triforce goal room:
  -- grab the chest and exit immediately so an area repop can't respawn the boss on top of us!
  local _, _, room_foes = self:hyrule_foe_info()
  local skip_rest_buff = (self.room == d.boss_room and room_foes == 0) or self.room == d.goal_room
  local low = self:hp_pct() < self.cfg.rest_below_hp or self.tired or self.need_rest
      or (self:uses_mana() and self:mana_pct() < self.cfg.rest_below_mana)
  if low and not self.fighting and not skip_rest_buff then
    -- Use carried potions and heal spells first, just like a real player.
    if self:hp_pct() < self.cfg.rest_below_hp then
      if self:quaff_draught(true, false) then
        self:wait(1.5)
        return
      end
      if self:heal_spell() then
        self:send("cast '" .. self:heal_spell() .. "'")
        self:wait(3.2)
        return
      end
    end
    if self:uses_mana() and self:mana_pct() < self.cfg.rest_below_mana
        and self:quaff_draught(false, true) then
      self:wait(1.5)
      return
    end
    -- Out of potions/heals: fast-forward the out-of-combat sleep regen with `restore`
    -- while tracking the restore count and estimated mortal sleep time saved (~22% per 45s tick).
    local miss_hp = math.max(0, 95 - self:hp_pct())
    local miss_mn = self:uses_mana() and math.max(0, 95 - self:mana_pct()) or 0
    local est_secs = math.max(45, math.ceil(math.max(miss_hp, miss_mn) / 22) * 45)
    self.hy_d_restores = (self.hy_d_restores or 0) + 1
    self.hy_d_est_rest_secs = (self.hy_d_est_rest_secs or 0) + est_secs
    local who = (self.char_name and self.char_name ~= "") and self.char_name:lower() or "self"
    self.tired = false
    self.need_rest = false
    self.last_said = nil
    self:say(string.format("fast-restoring between fights (#%d; ~%ds mortal sleep saved).",
      self.hy_d_restores, est_secs))
    self:send("restore " .. who)
    self:wait(1.5)
    return
  end

  -- 5. Maintain buffs between fights.
  if not skip_rest_buff then
    local buff = self:buff_spell()
    if buff then
      self.buff_tried[buff] = now
      self:send("cast '" .. buff .. "'")
      self:wait(3.2)
      return
    end
    local bsk = self:buff_skill(now)
    if bsk then
      self.skill_cd[bsk.cmd] = now + bsk.cd
      self:send(bsk.cmd)
      self:wait(1.5)
      return
    end
  end

  -- 6. Not inside dungeon `lv` yet: travel across Dresden -> Cabinet -> Overworld -> Entrance!
  if not self:in_hyrule_dungeon_rooms(d) then
    -- Fast travel via Recorder once we hold it (L6+) and are on the Hyrule overworld!
    if lv >= 6 and self.room >= 30200 and self.room <= 30399
        and self.room ~= d.screen and not self.hy_whirlwind_tried then
      self.hy_whirlwind_tried = true
      self:say("playing Recorder to ride the whirlwind to Level " .. lv .. "!")
      self:send("play recorder " .. tostring(lv))
      self:wait(3.5)
      return
    end
    if self.room ~= d.screen then
      self:hyrule_walk_to(now, d.screen)
      return
    end
    -- Standing at `d.screen`: perform entrance seal (if any) and enter!
    self.hy_whirlwind_tried = false
    if d.seal_act ~= "" and not self.hy_seal_done then
      self.hy_seal_done = true
      self:say("opening Level " .. lv .. " entrance seal: " .. d.seal_act)
      if d.seal_act == "burn bush" then
        self:send("hold 'red candle'")
        self:send("hold 'blue candle'")
        self:send("burn bush")
        self:send("wear all")
      else
        self:send(d.seal_act)
      end
      self:wait(2)
      return
    end
    self:say("entering Hyrule Level " .. lv .. ": " .. d.title .. ".")
    self:send(d.enter_cmd)
    self:wait(2)
    return
  end

  -- 7. Inside Hyrule dungeon `lv`: execute ordered stops in `d.plan`.
  local st = d.plan[self.hy_stop_idx or 1]
  if not st then
    -- Safety fallback if past last stop.
    self:send("enter light")
    self:send("enter portal")
    self:wait(2)
    return
  end

  -- Special transition from boss_room -> goal_room (guardian's locked door).
  if st.kind == "goal" and self.room == d.boss_room then
    local kw, kind, nfoes = self:hyrule_foe_info()
    if nfoes > 0 then
      self:hyrule_engage_foe(now, kw, kind)
      return
    end
    self:send("get all corpse")
    self:send("get key")
    self:send("unlock " .. d.goal_dir)
    self:send("open " .. d.goal_dir)
    self:send(d.goal_dir)
    self:wait(2)
    return
  end

  if self.room ~= st.room then
    self:hyrule_walk_to(now, st.room)
    return
  end

  -- Arrived at stop `st.room`! Clear foes if required.
  local kw, kind, nfoes = self:hyrule_foe_info()
  if (st.clear or st.kind == "boss") and nfoes > 0 then
    self:hyrule_engage_foe(now, kw, kind)
    return
  end

  if st.kind == "key" or st.kind == "tool" then
    if st.item ~= "" then self:send("get " .. st.item) end
    self:send("get key")
    self:send("wear all")
    self.hy_stop_idx = (self.hy_stop_idx or 1) + 1
    self:wait(1.2)
    return
  elseif st.kind == "boss" then
    self:send("get all corpse")
    self:send("get all")
    self:send("get key")
    self:send("wear all")
    self.hy_stop_idx = (self.hy_stop_idx or 1) + 1
    self:wait(1.5)
    return
  elseif st.kind == "goal" then
    if not self.hy_goal_looted then
      self.hy_goal_looted = true
      self:say("claiming Level " .. lv .. " Triforce chest!")
      self:send("unlock chest")
      self:send("open chest")
      self:send("get all chest")
      if lv == 9 then
        self:send("combine triforce")
      end
      self.hy_shards_earned = self.hy_shards_earned or {}
      self.hy_shards_earned[lv] = true
      self:wait(2)
      return
    end
    self:hyrule_record_result(now, "CLEAR")
    self:send("enter light")
    self:send("enter portal")
    self:hyrule_advance_next(now)
    return
  end
end

-- ---------------------------------------------------------------- commands

function AP:command(arg)
  arg = (arg or ""):gsub("^%s+", ""):gsub("%s+$", "")
  local verb, rest = arg:match("^(%S*)%s*(.*)$")
  verb = (verb or ""):lower()
  if verb == "start" or verb == "on" then
    self:start(rest:lower())
  elseif verb == "stop" or verb == "off" then
    self:stop()
  elseif verb == "combat" then
    self.cfg.combat_cmd = rest ~= "" and rest or nil
    self.last_said = nil
    self:say("combat command: " .. (self.cfg.combat_cmd or "none (plain attacks)"))
  elseif verb == "opener" then
    if rest == "" then
      self.cfg.opener = nil
    elseif rest:lower() == "none" or rest:lower() == "off" then
      self.cfg.opener = false
    else
      self.cfg.opener = rest
    end
    self.last_said = nil
    self:say("opener: " .. (self:opener() or "none (KILL FOE)")
             .. (self.cfg.opener == nil and " (by class)" or ""))
  elseif verb == "cast" then
    local w = rest:lower()
    if w == "off" or w == "none" then self.cfg.cast = false
    elseif w == "on" or w == "" then self.cfg.cast = true end
    if self.cfg.cast and next(self.spells) == nil then self:read_spells() end
    self.last_said = nil
    local n = 0
    for _ in pairs(self.spells) do n = n + 1 end
    self:say("spells " .. (self.cfg.cast and "on" or "off") .. " (" .. n .. " known"
             .. (self:attack_spell() and ("; attacks with " .. self:attack_spell()) or "") .. ")")
  elseif verb == "climb" then
    local w = rest:lower()
    if w == "off" or w == "none" then
      self.cfg.climb = false
    elseif w == "on" or w == "" then
      self.cfg.climb = true
      if not self.started_at then self.started_at = self:now() end
    end
    self.last_said = nil
    self:say("climb mode: " .. (self.cfg.climb and ("on (" .. self:climb_label(self.climb_idx)
             .. ", best " .. self:climb_label(self.best_beaten) .. ")") or "off"))
  elseif verb == "split" then
    local w = rest:lower()
    if w == "off" or w == "none" then self.cfg.split = false
    elseif w == "on" or w == "" then self.cfg.split = true end
    self.last_said = nil
    self:say("crowd splitting (lure/bow/shove): " .. (self.cfg.split and "on" or "off"))
  elseif verb == "diploma" then
    local w = rest:lower()
    if w == "off" or w == "false" then
      self.cfg.keep_diploma = false
      self.last_said = nil
      self:say("keep Mud School Diploma held: off.")
    elseif w == "on" or w == "true" then
      self.cfg.keep_diploma = true
      self.last_said = nil
      self:say("keep Mud School Diploma held: on (below level 59).")
    else
      self.last_said = nil
      self:say("keep Mud School Diploma held: " .. (self.cfg.keep_diploma and "on" or "off")
               .. (self.diploma_held and " (currently held)" or (self.diploma_in_inv and " (in inventory)" or "")))
    end
  elseif verb == "remort" then
    local w = rest:lower()
    local plan_rest = rest:match("^[Pp][Ll][Aa][Nn]%s*(.-)%s*$")
    if plan_rest ~= nil then
      local pl = plan_rest:lower()
      if pl == "" then
        self.last_said = nil
        self:say("remort plan: " .. self:format_remort_plan() .. ".")
      elseif pl == "clear" or pl == "off" or pl == "none" then
        self.remort_plan = nil
        self:save_remort_plan()
        self.last_said = nil
        self:say("remort plan cleared (back to default class ladder).")
      else
        local parsed, err = self:parse_remort_plan(plan_rest)
        if not parsed or #parsed == 0 then
          self.last_said = nil
          self:say("invalid remort plan: " .. tostring(err or "empty")
                   .. " (example: AP REMORT PLAN t/t w/m necro monk w/c)")
        else
          self.remort_plan = parsed
          self.cfg.auto_remort = true
          self.cfg.remort_cmd = nil
          self:save_remort_plan()
          self.last_said = nil
          self:say("remort plan set (" .. #parsed .. " remort(s)): " .. self:format_remort_plan() .. ".")
        end
      end
    elseif w == "off" or w == "none" then
      self.cfg.auto_remort = false
      self.cfg.remort_cmd = nil
      self.last_said = nil
      self:say("auto-remort: off.")
    elseif w == "on" or w == "auto" then
      self.cfg.auto_remort = true
      self.cfg.remort_cmd = nil
      local _, rlabel = self:next_remort_cmd()
      self.last_said = nil
      self:say("auto-remort: on" .. (rlabel and (" (next: " .. rlabel .. " at level " .. tostring(self.remort_at_level or 54) .. ")")
               or " (set password via AP RELOGIN <pw> or AP REMORT <pw>)") .. ".")
    elseif w == "" then
      local rcmd, rlabel = self:next_remort_cmd()
      self.last_said = nil
      self:say("auto-remort: " .. (rcmd
        and ("on (" .. (rlabel or "custom") .. " at level " .. tostring(self.remort_at_level or 54) .. ")")
        or (self.cfg.auto_remort and "waiting for password (use AP RELOGIN <pw> or AP REMORT <pw>)"
            or "off (use AP REMORT ON or AP REMORT <pw>)")))
    else
      local pw, cls, gld, rce = rest:match("^(%S+)%s+(%S+)%s+(%S+)%s+(%S+)$")
      local single_pw = rest:match("^(%S+)$")
      if pw then
        self.remort_pw = pw
        self.cfg.auto_remort = true
        self.cfg.remort_cmd = "remort " .. pw .. " " .. cls .. " " .. gld .. " " .. rce
        self.last_said = nil
        self:say("auto-remort armed for " .. cls .. "/" .. gld .. "/" .. rce .. " (password hidden).")
      elseif single_pw then
        self.remort_pw = single_pw
        self.cfg.auto_remort = true
        self.cfg.remort_cmd = nil
        local _, rlabel = self:next_remort_cmd()
        self.last_said = nil
        self:say("auto-remort armed: next " .. (rlabel or "auto") .. " at level " .. tostring(self.remort_at_level or 54) .. " (password hidden).")
      else
        self.last_said = nil
        self:say("usage: AP REMORT ON|OFF|<password>  (or AP REMORT <pw> <class> <guild> <race>)")
      end
    end
  elseif verb == "gear" then
    self.id_tried = {}
    self.id_retries = {}
    self.last_id_item = nil
    self.compared = {}
    self.combine_tried = {}
    self.socket_tried = {}
    self.socket_rejected = {}
    self.socket_max_level = {}
    self.last_socket_item = nil
    self.last_socket_gem = nil
    self.last_socket_level = nil
    self.last_socket_grade = nil
    self.hall_salvaged = false
    self.hall_upgraded = false
    for _, name in ipairs(self.dungeon_gear or {}) do
      self.compare_queue[name] = true
    end
    if self.cfg.cast and next(self.spells) == nil then self:read_spells() end
    self:send("inventory")
    self:send("equipment")
    self:wait(1.5)
    self.last_said = nil
    if not self.running then
      self.gear_only = true
      self.running = true
      self:say("checking worn and carried gear (will stop when done).")
    else
      self:say("checking worn and carried gear for hidden affixes, upgrades, and empty sockets.")
    end
  elseif verb == "salvage" then
    local w = rest:lower()
    if w == "off" or w == "none" then
      self.cfg.salvage = false
    elseif w == "on" or w == "" then
      self.cfg.salvage = true
    elseif w == "junk" or w == "common" or w == "magic" or w == "rare" or w == "epic" then
      self.cfg.salvage = true
      self.cfg.salvage_tier = w
    end
    self.last_said = nil
    self:say("hall salvage (" .. (self.cfg.salvage_tier or "magic") .. " and lower): "
             .. (self.cfg.salvage and "on" or "off"))
  elseif verb == "spells" then
    self:read_spells()
  elseif verb == "step" and tonumber(rest) then
    self.cfg.step_delay = tonumber(rest)
    self.last_said = nil
    self:say("step delay " .. self.cfg.step_delay .. "s")
  elseif verb == "rest" and tonumber(rest) then
    self.cfg.rest_below_hp = tonumber(rest)
    self.last_said = nil
    self:say("rests below " .. self.cfg.rest_below_hp .. "% hp")
  elseif verb == "flee" and tonumber(rest) then
    self.cfg.flee_below_hp = tonumber(rest)
    self.last_said = nil
    self:say("flees below " .. self.cfg.flee_below_hp .. "% hp")
  elseif verb == "relogin" then
    local w = rest:lower()
    if w == "off" or w == "none" then
      self.relogin_pw = nil
      self.relogin_state = nil
      self.relogin_at = nil
      self.relogin_should_resume = false
      if self.io.save_relogin then self.io.save_relogin(nil) end
      self.last_said = nil
      self:say("auto-relogin: off.")
    elseif w == "" then
      self.last_said = nil
      self:say("auto-relogin: " .. (self.relogin_pw
        and ("on (character: " .. (self.char_name or "pending Char.Status") .. ", password saved locally)")
        or "off (use AP RELOGIN <password>)"))
    else
      local pw = rest:match("^(%S+)$")
      if not pw then
        self.last_said = nil
        self:say("usage: AP RELOGIN <password>  (or AP RELOGIN OFF)")
      else
        self.relogin_pw = pw
        if self.io.save_relogin then self.io.save_relogin(pw) end
        self.last_said = nil
        self:say("auto-relogin: on (character: " .. (self.char_name or "pending Char.Status") .. ", password saved locally).")
      end
    end
  elseif verb == "errands" then
    local w = rest:lower()
    if w == "off" or w == "none" then
      self.cfg.town_errands = false
      self.errand = nil
    elseif w == "on" or w == "" then
      self.cfg.town_errands = true
    end
    self.last_said = nil
    self:say("town errands (train/practice/supplies/sell): " .. (self.cfg.town_errands and "on" or "off"))
  elseif verb == "hyrule" then
    local sub = rest:lower()
    if sub == "report" or sub == "results" then
      self:hyrule_print_report()
    elseif sub == "stop" or sub == "off" then
      self:stop()
    else
      self:start_hyrule(rest)
    end
  elseif verb == "stats" then
    self:print_stats()
  elseif verb == "status" or verb == "" then
    self:status()
  else
    self.last_said = nil
    self:say("AP START [NORMAL|HARD|NIGHTMARE <N>], AP HYRULE [CLASS[/GUILD] [1-9]|REPORT], AP STOP, AP STATUS, "
             .. "AP CLIMB ON|OFF, AP SPLIT ON|OFF, AP GEAR, AP SALVAGE ON|OFF|MAGIC|RARE, AP OPENER <command>|NONE, "
             .. "AP CAST ON|OFF, AP SPELLS, AP COMBAT <command>, AP STEP <seconds>, AP REST <hp%>, AP FLEE <hp%>")
  end
end

return AP
