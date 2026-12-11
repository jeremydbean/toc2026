#!/usr/bin/env python3
"""Build and verify the official Times of Chaos Mudlet assets."""

from __future__ import annotations

import argparse
import collections
import dataclasses
import heapq
import io
import json
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree
from xml.sax.saxutils import quoteattr

ROOT = Path(__file__).resolve().parents[1]
PACKAGE_SOURCE = ROOT / "mudlet" / "package"
PACKAGE_OUTPUT = ROOT / "mudlet" / "TimesOfChaos.mpackage"
MAP_OUTPUT = ROOT / "mudlet" / "toc-world-map.xml"

# Mudlet's package manager shows the picture config.lua names in `icon`,
# which it looks for under .mudlet/Icon/ inside the package.
PACKAGE_FILES = ("config.lua", "TimesOfChaos.xml", ".mudlet/Icon/toc-icon.png")
STARTER_ROOM_IDS = (frozenset(range(3700, 3723)) - {3706}) | {3757, 3758, 3759}
DIRECTION_NAMES = (
    "north", "east", "south", "west", "up", "down",
    "northeast", "northwest", "southeast", "southwest",
)
DIRECTION_OFFSET = {
    0: (0, 1, 0), 1: (1, 0, 0), 2: (0, -1, 0), 3: (-1, 0, 0),
    4: (0, 0, 1), 5: (0, 0, -1), 6: (1, 1, 0), 7: (-1, 1, 0),
    8: (1, -1, 0), 9: (-1, -1, 0),
}
SECTOR_NAMES = {
    0: "Inside", 1: "City", 2: "Field", 3: "Forest", 4: "Hills",
    5: "Mountains", 6: "Water", 7: "Deep water", 8: "Underwater",
    9: "Air", 10: "Desert", 11: "Underground",
}
SECTOR_COLOURS = {
    0: 8, 1: 7, 2: 10, 3: 2, 4: 11, 5: 15,
    6: 12, 7: 4, 8: 6, 9: 14, 10: 3, 11: 8,
}

# Custom environment IDs shared between toc-world-map.xml and TimesOfChaos.xml:
#   21..34: Recall hubs, town services, and safety/danger flags
#   35..39: Random Dungeon special rooms (entry, stairs, vault, shrine, boss)
#   40..49: NES First Quest Hyrule Overworld biomes & caves
#   50..58: NES First Quest Hyrule Dungeons 1..9 wall palettes
#   59..66: NES First Quest Hyrule Dungeon special room looks (Ganon black, dark,
#           Triforce gold, Zelda rose-gold, boss crimson, water moat, hearth, cellar)
#   67..70: Iconic world thematic zones (Volcanic/Hell, Ice/Frost, Astral, Underdark)
EXTRA_ENVIRONMENTS = {
    21: ("Recall Hub",            15),
    22: ("Shop",                  11),
    23: ("Bank",                   3),
    24: ("Healer",                10),
    25: ("Trainer / Guild",       12),
    26: ("Quest Master",          14),
    27: ("Regen Shrine",           6),
    28: ("Safe Sanctuary",         6),
    29: ("Arena",                  9),
    30: ("No-Recall Zone",         5),
    31: ("Jail",                   1),
    32: ("Silent Room",            5),
    33: ("Dark Interior",          8),
    34: ("Death Trap",             9),
    35: ("Dungeon Entry",         12),
    36: ("Dungeon Stairs",        14),
    37: ("Dungeon Vault",         11),
    38: ("Dungeon Shrine",        13),
    39: ("Dungeon Boss",           9),
    40: ("Hyrule Water",          12),
    41: ("Hyrule Shore",          14),
    42: ("Hyrule Meadow",         10),
    43: ("Hyrule Forest",          2),
    44: ("Hyrule Lost Woods",      2),
    45: ("Hyrule Sand",           11),
    46: ("Hyrule Graveyard",       7),
    47: ("Hyrule Foothills",       3),
    48: ("Hyrule Death Mountain",  1),
    49: ("Hyrule Cave",            8),
    50: ("Hyrule L1 (Eagle)",      6),
    51: ("Hyrule L2 (Moon)",      12),
    52: ("Hyrule L3 (Manji)",     10),
    53: ("Hyrule L4 (Snake)",     11),
    54: ("Hyrule L5 (Lizard)",     2),
    55: ("Hyrule L6 (Dragon)",     3),
    56: ("Hyrule L7 (Demon)",     10),
    57: ("Hyrule L8 (Lion)",      15),
    58: ("Hyrule L9 (Death Mtn)",  7),
    59: ("Hyrule Ganon Chamber",   0),
    60: ("Hyrule Dark Chamber",    8),
    61: ("Hyrule Triforce Room",  11),
    62: ("Hyrule Zelda Chamber",  13),
    63: ("Hyrule Boss Chamber",    9),
    64: ("Hyrule Dungeon Water",   4),
    65: ("Hyrule Hearth Alcove",   1),
    66: ("Hyrule Cellar",          4),
    67: ("Volcanic / Hell",        1),
    68: ("Ice / Frost",           14),
    69: ("Astral Plane",          13),
    70: ("Underdark",              5),
}

HUB_VNUMS = frozenset({2401, 3700})
BANK_VNUMS = frozenset({4, 9621})

THEMATIC_AREA_ENV = {
    "hell.are": 67,
    "firenewt.are": 67,
    "ashen_wastes.are": 67,
    "abyss.are": 67,
    "icekeep.are": 68,
    "mahntor.are": 68,
    "astral.are": 69,
    "drow1.are": 70,
    "underdrk.are": 70,
}

# NES Legend of Zelda (First Quest) Overworld biome per 16x8 coordinate (A1..P8):
# 40=Water/Islands/River/Ponds/Falls, 41=Lake Hylia Shores & Eastern Coast,
# 42=Meadow, 43=Forest, 44=Lost Woods, 45=Sand/Dunes, 46=Graveyard,
# 47=Foothills/Crags, 48=Death Mountain summit.
HYRULE_OVERWORLD_WATER = frozenset({
    "K8", "P6", "H5", "I5", "J5", "C4", "D4", "E4", "F4", "E3", "F2", "J2", "K2",
})
HYRULE_OVERWORLD_SHORE = frozenset({
    "M6", "N6", "O6", "M5", "N5", "O5", "P5",
    "G4", "H4", "I4", "M4", "P4", "F3", "G3", "P3", "P2", "P1",
})
HYRULE_OVERWORLD_GRAVEYARD = frozenset({"A6", "B6", "A5", "B5", "A4", "B4"})
HYRULE_OVERWORLD_LOST_WOODS = frozenset({"B2", "B3", "C3"})
HYRULE_OVERWORLD_SAND = frozenset({
    "F1", "L1", "M1", "E5", "K5", "L5", "J6", "K6", "L6",
})
HYRULE_OVERWORLD_FOOTHILLS = frozenset({
    "A7", "B7", "C7", "D7", "E7", "F7", "G7", "H7",
    "I7", "J7", "K7", "L7", "M7", "N7", "O7", "P7",
    "C6", "D6", "C5", "D5", "A3", "A2", "K4", "G1", "J1", "K1",
})
HYRULE_OVERWORLD_FOREST = frozenset({
    "B1", "C1", "D1", "E1", "C2", "D2", "L2", "M2", "N2", "O2",
    "D3", "L3", "M3", "N3", "O3", "L4", "N4", "O4",
})


def _hyrule_overworld_envs() -> dict[int, int]:
    """Map every Hyrule Overworld screen vnum (30200..30327) to its NES biome env ID."""
    manifest = json.loads((ROOT / "data" / "hyrule_first_quest.json")
                          .read_text(encoding="utf-8"))
    out: dict[int, int] = {}
    for entry in manifest["overworld"]["rooms"]:
        coord = entry["coordinate"]
        vnum = int(entry["vnum"])
        row = int(coord[1:])
        if coord in HYRULE_OVERWORLD_WATER:
            out[vnum] = 40
        elif coord in HYRULE_OVERWORLD_SHORE:
            out[vnum] = 41
        elif coord in HYRULE_OVERWORLD_GRAVEYARD:
            out[vnum] = 46
        elif row == 8:
            out[vnum] = 48
        elif coord in HYRULE_OVERWORLD_FOOTHILLS:
            out[vnum] = 47
        elif coord in HYRULE_OVERWORLD_SAND:
            out[vnum] = 45
        elif coord in HYRULE_OVERWORLD_LOST_WOODS:
            out[vnum] = 44
        elif coord in HYRULE_OVERWORLD_FOREST:
            out[vnum] = 43
        else:
            out[vnum] = 42
    # Lost Woods / Lost Hills puzzle stages (30750..30755)
    for vnum in (30750, 30751, 30752):
        out[vnum] = 44
    for vnum in (30753, 30754, 30755):
        out[vnum] = 47
    return out


def _room_environment(vnum: int, room, flags: set[str], services: set[str],
                      hyrule_ow: dict[int, int]) -> int:
    """Resolve the Mudlet environment ID for a room on the prebuilt world atlas."""
    # Hyrule Overworld keeps its authentic NES First Quest screen palette
    # (water, shore, graveyard, Death Mountain, foothills, sand, forest, meadow).
    if vnum in hyrule_ow:
        return hyrule_ow[vnum]
    if room.area_file == "hyrule.are":
        # Overworld caves & grottos: shops get Shop gold, other caves NES dark cave.
        if "shop" in services:
            return 22
        return 49

    if "deathtrap" in flags:
        return 34
    if "jail" in flags:
        return 31
    if vnum in HUB_VNUMS:
        return 21
    if "healer" in services:
        return 24
    if "quest" in services:
        return 26
    if vnum in BANK_VNUMS:
        return 23
    if "shop" in services or "pet_shop" in flags:
        return 22
    if "train" in services or "practice" in services:
        return 25
    if "arena" in flags:
        return 29
    if "hp_regen" in flags or "mana_regen" in flags:
        return 27
    if "safe" in flags:
        return 28
    if "no_recall" in flags:
        return 30
    if "silent" in flags:
        return 32

    sector = sector_index(room)
    thematic = THEMATIC_AREA_ENV.get(room.area_file)
    if thematic is not None and sector not in (6, 7, 8):
        return thematic
    if "dark" in flags and sector in (0, 11):
        return 33
    return sector + 1


def secret_exits(parser):
    """Every exit a player finds secret: (room vnum, direction).

    Read as the game reads it. load_rooms makes any exit whose keyword
    starts with "secret" lock 4; a door with lock 4 is made secret by its
    'D' reset (load_resets forces such a reset to state 4) and again by
    CLOSE whenever somebody shuts it; and a 'D' reset in state 4 hides any
    door it names -- Hyrule's bomb walls, bushes and Armos among them.
    """
    resets = {}
    for area_resets in parser.resets.values():
        for reset in area_resets:
            if reset.command == "D":
                resets[(reset.arg1, reset.arg2)] = reset.arg3
    hidden = set()
    for vnum, room in parser.rooms.items():
        for room_exit in room.exits:
            lock = room_exit.locks
            if (room_exit.keyword or "").strip().lower().startswith("secret"):
                lock = 4
            if lock == 4 or resets.get((vnum, room_exit.direction)) == 4:
                hidden.add((vnum, room_exit.direction))
    return hidden


def _load_world_data():
    """Parse committed world rooms, areas, and static room flags/services."""
    sys.path.insert(0, str(ROOT))
    from webadmin.area_parser import (  # pylint: disable=import-outside-toplevel
        ACT_FLAGS, ROOM_FLAGS, AreaParser, decode_flags)

    # Only what is committed: an area built in game (area/built/) changes
    # with every state sync, and a committed map must never depend on it.
    parser = AreaParser(ROOT / "area")
    parser.parse_all(built=False)

    room_flags_map: dict[int, set[str]] = {}
    room_services_map: dict[int, set[str]] = {}
    for vnum, room in parser.rooms.items():
        room_flags_map[vnum] = set(decode_flags(room.room_flags, ROOM_FLAGS))
        svcs: set[str] = set()
        for mob_vnum in room.mobs:
            mob = parser.mobiles.get(mob_vnum)
            if mob is None:
                continue
            if mob_vnum in parser.shopkeepers:
                svcs.add("shop")
            acts = set(decode_flags(mob.act_flags, ACT_FLAGS))
            if "is-healer" in acts:
                svcs.add("healer")
            if "questmaster" in acts:
                svcs.add("quest")
            if "train" in acts:
                svcs.add("train")
            if "practice" in acts:
                svcs.add("practice")
        if svcs:
            room_services_map[vnum] = svcs

    # Death traps stay off the starter map: you should find one the hard
    # way, not read it off the atlas. Exits into them are dropped with them
    # (build_map_bytes skips any exit whose target is not on the map), so
    # nothing points at the gap either. GMCP still sends the room when you
    # walk into one, so the mapper learns it then -- the owner's rule.
    #
    # Hyrule's nine dungeons stay off it too (owner, 2026-10-04): a dungeon
    # is drawn when its dungeon map is found -- the game sends the plan as
    # Hyrule.MapRoom -- or room by room as it is walked. The overworld is
    # on the map from the start.
    dungeons = json.loads((ROOT / "data" / "hyrule_first_quest.json")
                          .read_text(encoding="utf-8"))["dungeons"]
    hidden = set()
    for dungeon in dungeons:
        hidden.update(range(dungeon["first_room_vnum"], dungeon["last_room_vnum"] + 1))
    #
    # Secret exits are left off as well: the map would otherwise point at
    # every hidden door in the world. The rooms behind one stay on the map,
    # laid out only by the exits a player can see, so where they sit does
    # not give the door away either.
    secret = secret_exits(parser)
    rooms = {vnum: dataclasses.replace(room, exits=[
                 room_exit for room_exit in room.exits
                 if (vnum, room_exit.direction) not in secret])
             for vnum, room in parser.rooms.items()
             if "deathtrap" not in decode_flags(room.room_flags, ROOM_FLAGS)
             and vnum not in hidden}
    missing = STARTER_ROOM_IDS - rooms.keys()
    if missing:
        raise RuntimeError(f"Mud School starter rooms are missing: {sorted(missing)}")

    by_file = {}
    for vnum, room in rooms.items():
        by_file.setdefault(room.area_file or "unknown", set()).add(vnum)

    school_file = next(
        (name for name, members in by_file.items() if 3700 in members), None
    )
    ordered = sorted(by_file)
    if school_file is not None:
        ordered.remove(school_file)
        ordered.insert(0, school_file)

    # Dresden's 436 rooms bundle the outdoor city streets together with eight
    # large enclosed complexes (temples, guilds, university, citadel, morgue,
    # and the River of Wonders below the Bridge of Mermaids). Laying all 436
    # onto one z=0 plane forces 14-to-18-square tears straight through Oak
    # Tree Square, Main Processional and Market Plaza. Splitting those eight
    # complexes into their own Mudlet sub-areas keeps City of Dresden a 100%
    # straight, compact city grid while each compound opens its own clean
    # floorplan as soon as a player walks through its gate or pier.
    # (Temple of Breas's wrap-around garden maze is carved out separately in
    # layout5_splits below so existing sub-area IDs 93..102 stay stable.)
    dresden_splits = (
        ("Dresden: Temple of Devota",    lambda v: 4200 <= v <= 4299),
        ("Dresden: University of Magic", lambda v: 4300 <= v <= 4399),
        ("Dresden: Citadel of War",      lambda v: 4400 <= v <= 4499),
        ("Dresden: Thieves' Guild",      lambda v: 4500 <= v <= 4599),
        ("Dresden: Temple of Breas",     lambda v: 4600 <= v <= 4648 and not (v in (4615, 4618) or 4620 <= v <= 4630 or 4643 <= v <= 4647)),
        ("Dresden: Morgue",              lambda v: 4700 <= v <= 4799),
        ("Dresden: Palm of the Creator", lambda v: 4800 <= v <= 4899),
        ("Dresden: River of Wonders",    lambda v: 2515 <= v <= 2531),
    )
    # Mud School bundles the upstairs Colosseum/Bloody Pool wing (3200..3240,
    # reached via 3787 up) with the starter school (3700s + Train Cafe 3241),
    # and Hyrule bundles the 6 Lost Woods / Lost Hills puzzle stages (30750..30755)
    # with the 16x8 overworld. Splitting those keeps both starter areas crisp.
    school_splits = (
        ("Mud School: Upper Arena",      lambda v: 3200 <= v <= 3240),
    )
    hyrule_splits = (
        ("Hyrule: Lost Woods & Hills",   lambda v: 30750 <= v <= 30755),
    )

    # Layout 5 (2026-12-10): split enclosed palaces, yards, underground wings,
    # wrap-around mazes, and unreachable builder mob-chute closets out of the
    # remaining worst-tangled areas across the world. Appended after the
    # layout-4 sub-areas so existing area IDs 1..102 stay unchanged.
    layout5_splits_by_sentinel = (
        # Dresden: Temple of Breas wrap-around garden maze (4615,4618,4620..4630,4643..4647)
        (2401, (
            ("Dresden: Breas Garden Maze", lambda v: v in (4615, 4618) or 4620 <= v <= 4630 or 4643 <= v <= 4647),
        )),
        # Strange Campus: builder mob chutes + 9 enclosed multi-room campus halls
        (15000, (
            ("Strange Campus: Mob Chutes",           lambda v: 15184 <= v <= 15190),
            ("Strange Campus: Wally World",          lambda v: v == 15042 or 15101 <= v <= 15135),
            ("Strange Campus: Ellis Hall",           lambda v: v == 15032 or 15074 <= v <= 15100),
            ("Strange Campus: Leonard Hall",         lambda v: v == 15026 or 15194 <= v <= 15219),
            ("Strange Campus: Jock Hardy Arena",     lambda v: v == 15039 or 15052 <= v <= 15064),
            ("Strange Campus: Corry-Mack Hall",      lambda v: v in (15033, 15034) or 15174 <= v <= 15183),
            ("Strange Campus: Sterling Hall",        lambda v: v == 15030 or 15220 <= v <= 15229),
            ("Strange Campus: Mary Rotte Cafeteria", lambda v: v in (15027, 15028) or 15043 <= v <= 15051),
            ("Strange Campus: Grant Hall",           lambda v: v == 15040 or 15157 <= v <= 15165),
            ("Strange Campus: Frosty Annex",         lambda v: v == 15036 or 15166 <= v <= 15173),
        )),
        # Kerofk: builder mob chutes + underground Blue Temple + Mansion + Town Hall
        (8700, (
            ("Kerofk: Mob Chutes",  lambda v: v in (8750, 8768)),
            ("Kerofk: Blue Temple", lambda v: 8800 <= v <= 8835),
            ("Kerofk: Mansion",     lambda v: 8778 <= v <= 8797),
            ("Kerofk: Town Hall",   lambda v: 8755 <= v <= 8762),
        )),
        # The Land of Oz: Haunted Forest & Witch's Castle wing
        (17700, (
            ("Land of Oz: Haunted Forest", lambda v: 17728 <= v <= 17751 or 17787 <= v <= 17801),
        )),
        # Ruins of Midgaard: Outer Forest, South Concourse, Park, Temple of Mota, River
        (5714, (
            ("Ruins of Midgaard: Outer Forest",    lambda v: 5900 <= v <= 5947 or 5755 <= v <= 5766 or v == 5774),
            ("Ruins of Midgaard: Midgaard Park",   lambda v: v == 5805 or 5808 <= v <= 5816),
            ("Ruins of Midgaard: South Concourse", lambda v: 5800 <= v <= 5843 or v in (5955, 5956, 5970, 5971, 5972, 5973)),
            ("Ruins of Midgaard: Temple of Mota",  lambda v: v in (5701, 5702, 5703, 5704, 5705, 5706, 5707, 5736, 5754, 5794)),
            ("Ruins of Midgaard: Midgaard River",  lambda v: 5974 <= v <= 5979),
        )),
        # Moria: deeper lower mine levels (4100..4174)
        (4000, (
            ("Moria: Deep Caves", lambda v: 4100 <= v <= 4174),
        )),
        # New Thalos: Sultan's Palace, Ishtar River & Dragon Sea, Underground
        (9500, (
            ("New Thalos: Sultan's Palace",    lambda v: v in (9650, 9657, 9658, 9660, 9661, 9663, 9665, 9666) or 9671 <= v <= 9705),
            ("New Thalos: Ishtar River & Sea", lambda v: v in (9585, 9586, 9587) or 9719 <= v <= 9749 or 9772 <= v <= 9799),
            ("New Thalos: Underground",        lambda v: 9575 <= v <= 9602 and v not in (9585, 9586, 9587)),
        )),
        # The Prison: outdoor Exercise Yard (separates from central indoor hallway)
        (20100, (
            ("The Prison: Exercise Yard", lambda v: 20163 <= v <= 20188),
        )),
        # Sea of Serenity: airborne Jet Stream loop above the ship
        (6419, (
            ("Sea of Serenity: Jet Stream", lambda v: 6468 <= v <= 6471),
        )),
        # Werith's Wayhouse: multi-floor interior (keeps outdoor perimeter clean)
        (14000, (
            ("Werith's Wayhouse: Interior", lambda v: 14010 <= v <= 14039),
        )),
    )

    # Layout 6 (2026-12-10): split the remaining interior mansions/halls,
    # wrap-around aqueduct/library/passage mazes, and Battleground's trivia
    # puzzle + arena. Appended after layout-5 sub-areas so IDs 1..130 stay fixed.
    layout6_splits_by_sentinel = (
        # Dresden: University Library Stacks (8-room maze) and Citadel Lost Passages
        (2401, (
            ("Dresden: University Library Stacks", lambda v: 4351 <= v <= 4358),
            ("Dresden: Citadel Lost Passages",     lambda v: 4482 <= v <= 4490),
        )),
        # Holy Grove: enclosed Mansion inside the 3x3 grove
        (8901, (
            ("Holy Grove: Mansion", lambda v: 8910 <= v <= 8919),
        )),
        # Dylan's Area: enclosed Mansion inside the lawn perimeter
        (9160, (
            ("Dylan's Area: Mansion", lambda v: 9174 <= v <= 9188),
        )),
        # Rome: looping Aqueduct maze sitting inside the city grid
        (19132, (
            ("Rome: The Aqueduct", lambda v: v in (19141, 19148, 19154, 19157)),
        )),
        # Dwarven Catacombs: 4-room outer bypass tunnel spanning west-to-east
        (2001, (
            ("Dwarven Catacombs: Secret Bypass", lambda v: 2066 <= v <= 2069),
        )),
        # Battleground: trivia loop + PvP arena
        (29202, (
            ("Battleground: Path of Questions", lambda v: 29235 <= v <= 29241 or v == 29327),
            ("Battleground: Arena",             lambda v: 29242 <= v <= 29293),
        )),
        # Old Thalos: City Hall (market chasm) and The Void (non-Euclidean cube)
        (5301, (
            ("Old Thalos: City Hall", lambda v: 5331 <= v <= 5334),
            ("Old Thalos: The Void",  lambda v: 5375 <= v <= 5378),
        )),
        # Thalos: City Hall (closes the 5-square market stand stretch)
        (5201, (
            ("Thalos: City Hall", lambda v: 5231 <= v <= 5234),
        )),
    )

    # Layout 8 (2026-12-10): move disconnected 1-room train platforms / holding
    # closets out of Hatchet Mud School (3242, 3774..3793) and City of Dresden
    # (2536, 4911) so both starter areas are single, 100%-connected maps with
    # zero unreachable floating islands below the Arena or city walls.
    layout8_splits_by_sentinel = (
        (3700, (
            ("Mud School: Newbie Train Stops", lambda v: v == 3242 or 3774 <= v <= 3782 or 3791 <= v <= 3793),
        )),
        (2401, (
            ("Dresden: Holding Rooms", lambda v: v in (2536, 4911)),
        )),
    )

    # Layout 9 (2026-12-10): area/limbo.are holds several Dresden city rooms
    # (First National Bank 4, Exotic Pet Shop 2562, Mayor's Office 2550..2560,
    # South Wall Roads 2564..2584, Oracle's Sanctum 8, Pet Storage 2563) along
    # with unrelated system rooms (The Void 1, Limbo 2, The Jail 3/5/6/7, Rest
    # Area 9). Re-home the Dresden rooms into Dresden and give The Void and The
    # Jail their own areas so each isolated room floats cleanly on its own floor.
    limbo_to_dresden_city = frozenset({4, 2562} | set(range(2564, 2585)))
    limbo_to_devota = frozenset({8})
    limbo_to_holding = frozenset({2563})
    limbo_mayor_office = frozenset(range(2550, 2561))
    limbo_void = frozenset({1})
    limbo_jail = frozenset({3, 5, 6, 7})
    limbo_trial = frozenset({71})

    areas = []
    extra_areas = []
    layout5_extra_areas = []
    layout6_extra_areas = []
    layout8_extra_areas = []
    layout9_extra_areas = []
    dresden_city_extras = []
    devota_extras = []
    holding_extras = []
    for index, name in enumerate(ordered, start=1):
        members = by_file[name]
        sample = rooms[min(members)]
        title = (sample.area_name or name).strip() or name
        remaining = set(members)
        # Re-home Dresden rooms that live in limbo.are and carve out Void / Jail.
        if 1 in members and 2 in members:
            take = sorted(v for v in remaining if v in limbo_to_dresden_city)
            if take:
                remaining.difference_update(take)
                dresden_city_extras.extend(take)
            take = sorted(v for v in remaining if v in limbo_to_devota)
            if take:
                remaining.difference_update(take)
                devota_extras.extend(take)
            take = sorted(v for v in remaining if v in limbo_to_holding)
            if take:
                remaining.difference_update(take)
                holding_extras.extend(take)
            for sub_title, vset in (
                ("Dresden: Mayor's Office", limbo_mayor_office),
                ("The Void", limbo_void),
                ("The Jail", limbo_jail),
                ("Chamber of Enchantments", limbo_trial),
            ):
                sub = sorted(v for v in remaining if v in vset)
                if sub:
                    remaining.difference_update(sub)
                    layout9_extra_areas.append((sub_title, sub))
        # Apply layout-6 Dresden sub-splits out of existing Dresden sub-areas
        # after layout-4/5 carve-outs so IDs 93..130 keep their exact positions.
        splits = None
        if 2401 in members:
            splits = dresden_splits
        elif 3700 in members:
            splits = school_splits
        elif 30200 in members:
            splits = hyrule_splits
        if splits is not None:
            for sub_title, pred in splits:
                sub = sorted(v for v in remaining if pred(v))
                if sub:
                    remaining.difference_update(sub)
                    extra_areas.append((sub_title, sub))
        for sentinel, l5_splits in layout5_splits_by_sentinel:
            if sentinel in members:
                for sub_title, pred in l5_splits:
                    sub = sorted(v for v in remaining if pred(v))
                    if sub:
                        remaining.difference_update(sub)
                        layout5_extra_areas.append((sub_title, sub))
        for sentinel, l6_splits in layout6_splits_by_sentinel:
            if sentinel in members:
                for sub_title, pred in l6_splits:
                    # For Dresden, the target rooms were already placed in a
                    # layout-4 sub-area (University of Magic / Citadel of War).
                    if sentinel == 2401:
                        extracted = []
                        for idx, (ex_title, ex_members) in enumerate(extra_areas):
                            take = [v for v in ex_members if pred(v)]
                            if take:
                                take_set = set(take)
                                extra_areas[idx] = (
                                    ex_title,
                                    [v for v in ex_members if v not in take_set],
                                )
                                extracted.extend(take)
                        if extracted:
                            layout6_extra_areas.append((sub_title, sorted(extracted)))
                    else:
                        sub = sorted(v for v in remaining if pred(v))
                        if sub:
                            remaining.difference_update(sub)
                            layout6_extra_areas.append((sub_title, sub))
        for sentinel, l8_splits in layout8_splits_by_sentinel:
            if sentinel in members:
                for sub_title, pred in l8_splits:
                    sub = sorted(v for v in remaining if pred(v))
                    if sub:
                        remaining.difference_update(sub)
                        layout8_extra_areas.append((sub_title, sub))
        areas.append((index, title, sorted(remaining)))

    # Merge the re-homed limbo.are Dresden rooms into their Dresden areas.
    if dresden_city_extras:
        for idx, (aid, title, mems) in enumerate(areas):
            if 2401 in mems:
                areas[idx] = (aid, title, sorted(set(mems) | set(dresden_city_extras)))
                break
    if devota_extras:
        for idx, (sub_title, mems) in enumerate(extra_areas):
            if sub_title == "Dresden: Temple of Devota":
                extra_areas[idx] = (sub_title, sorted(set(mems) | set(devota_extras)))
                break
    if holding_extras:
        for idx, (sub_title, mems) in enumerate(layout8_extra_areas):
            if sub_title == "Dresden: Holding Rooms":
                layout8_extra_areas[idx] = (sub_title, sorted(set(mems) | set(holding_extras)))
                break

    next_id = len(areas) + 1
    for sub_title, sub_members in (
        extra_areas + layout5_extra_areas + layout6_extra_areas
        + layout8_extra_areas + layout9_extra_areas
    ):
        areas.append((next_id, sub_title, sub_members))
        next_id += 1

    areas = _rehome_bridges(rooms, areas)
    return rooms, areas, room_flags_map, room_services_map


# Areas made of bridge rooms, each leading from one area into another:
# Continental Drift's connectors and the Newbie Train's platforms. On their
# own they draw as dozens of one-room islands (owner, 2026-12-11: room 17 on
# the Marauder's Map sits beside Mud School, in Mudlet alone in the void), so
# each chain of them is drawn in the area it leads into.
BRIDGE_AREAS = ("Continental Drift", "Mud School: Newbie Train Stops")


def _rehome_bridges(rooms, areas):
    """Move each chain of bridge rooms into the area it leads into: of the
    areas its exits reach, the one fewest bridges lead to (the destination,
    not a hub such as the Plains of Hope), then the one it has most exits
    to, then the lowest area id. A room with no way out stays where it is.
    Area ids do not change."""
    area_of = {vnum: area_id for area_id, _title, members in areas for vnum in members}
    bridge_areas = {area_id for area_id, title, _members in areas
                    if any(name in title for name in BRIDGE_AREAS)}
    bridges = {vnum for vnum, area_id in area_of.items() if area_id in bridge_areas}

    def neighbours(vnum):
        found = [e.to_room for e in rooms[vnum].exits if e.to_room in rooms]
        found += [other for other in bridges if other != vnum
                  and any(e.to_room == vnum for e in rooms[other].exits)]
        return found

    chains = []
    seen = set()
    for start in sorted(bridges):
        if start in seen:
            continue
        chain = []
        stack = [start]
        seen.add(start)
        while stack:
            vnum = stack.pop()
            chain.append(vnum)
            for other in neighbours(vnum):
                if other in bridges and other not in seen and area_of[other] == area_of[start]:
                    seen.add(other)
                    stack.append(other)
        reach = collections.Counter(
            area_of[other] for vnum in chain for other in neighbours(vnum)
            if other not in bridges and other in area_of)
        chains.append((sorted(chain), reach))

    fame = collections.Counter(area_id for _chain, reach in chains for area_id in reach)
    move = {}
    for chain, reach in chains:
        if not reach:
            continue
        home = min(reach, key=lambda a: (fame[a], -reach[a], a))
        for vnum in chain:
            move[vnum] = home
    return [(area_id, title,
             sorted([v for v in members if v not in move]
                    + [v for v, home in move.items() if home == area_id]))
            for area_id, title, members in areas]


def load_world_rooms():
    """Every room in the shipped world, grouped into Mudlet areas.

    One Mudlet area per .are file. Mud School keeps area id 1 so an existing
    profile that already mapped it does not have its rooms shuffled into a
    different area; everything else is numbered by file name, which keeps the
    output byte-identical between runs and between machines.
    """
    rooms, areas, _flags, _services = _load_world_data()
    return rooms, areas


def room_title(room) -> str:
    """A room's name on one line. fread_string keeps a name's line breaks:
    valhalla.are 9945 writes its name across two lines, and underdrk.are
    25123 puts the tilde on the line after it."""
    return room.name.rstrip("\n").replace("\n", " ")


def sector_index(room) -> int:
    """Best-effort sector number for a room.

    Two rooms in the shipped world do not yield a plain integer in range:
    mountain.are 25022 uses ROM's `0|11` notation, which fread_number adds
    up, and one room carries -1. Neither should stop the map being built, so
    fall back to Inside and keep the value in range. (valhalla.are 9945 and
    underdrk.are 25123 used to leave a word of prose here too: the old line
    reader took the first line of a two-line name for all of it.)
    """
    raw = str(getattr(room, "sector_type", "0") or "0").strip()
    value = None
    if raw.lstrip("-").isdigit():
        value = int(raw)
    elif "|" in raw:
        parts = [part.strip() for part in raw.split("|")]
        if all(part.lstrip("-").isdigit() for part in parts if part):
            value = 0
            for part in parts:
                if part:
                    value |= int(part)
    if value is None or not 0 <= value <= 11:
        return 0
    return value


REVERSE_DIRECTION = {0: 2, 1: 3, 2: 0, 3: 1, 4: 5, 5: 4, 6: 9, 7: 8, 8: 7, 9: 6}
UP_DOWN = (4, 5)


def exit_drawn_straight(source, target, direction) -> bool:
    """Whether Mudlet draws this exit as a line in its own direction.

    Mudlet's 2D map draws a planar exit as a straight line from the room to
    wherever the target sits in the same area, ignoring z; up and down are a
    triangle inside the room and no line at all. So an up/down exit reads
    right whenever the target is on the level above or below, and a planar
    exit whenever the target lies along the exit's own ray on the same level
    -- one square away or ten. Anything else is a line at a wrong angle, or
    one to a room on another level that is not drawn, which is what made the
    old layout a tangle.
    """
    delta = DIRECTION_OFFSET[direction]
    dx, dy, dz = (target[i] - source[i] for i in range(3))
    if direction in UP_DOWN:
        return dz == delta[2]
    steps = max(abs(dx), abs(dy))
    return dz == 0 and steps > 0 and (dx, dy) == (delta[0] * steps, delta[1] * steps)


def _links(rooms):
    """Each room's ways to its neighbours in the area, both ends of every
    exit: {vnum: [(cost, offset to the neighbour, neighbour)]}.

    An exit that comes back the way it went is the surest guide to where a
    room lies (cost 0); a one-way or mismatched exit less so (4), and the
    far end of an exit, read backwards, least (6). Up and down cost one
    more, so a level is laid out before the next is started.
    """
    links = {vnum: [] for vnum in rooms}
    for vnum, room in rooms.items():
        for room_exit in room.exits:
            target = room_exit.to_room
            if target not in rooms or target == vnum:
                continue
            delta = DIRECTION_OFFSET[room_exit.direction]
            vertical = 1 if room_exit.direction in UP_DOWN else 0
            back = any(e.direction == REVERSE_DIRECTION[room_exit.direction]
                       and e.to_room == vnum for e in rooms[target].exits)
            links[vnum].append(((0 if back else 4) + vertical, delta, target))
            if not back:
                links[target].append((6 + vertical, (-delta[0], -delta[1], -delta[2]), vnum))
    return links


def _components(rooms, links):
    """The area's connected parts, largest first, each as a sorted list."""
    seen = set()
    parts = []
    for start in sorted(rooms):
        if start in seen:
            continue
        seen.add(start)
        part, pending = [], [start]
        while pending:
            vnum = pending.pop()
            part.append(vnum)
            for _cost, _delta, other in links[vnum]:
                if other not in seen:
                    seen.add(other)
                    pending.append(other)
        parts.append(sorted(part))
    parts.sort(key=lambda part: (-len(part), part[0]))
    return parts


def _place_by_insertion(part, links):
    """First pass: grow one connected part from its best-connected room.

    The surest links are followed first (_links). A room whose square is
    taken is not squeezed in beside it, which bent every exit around it:
    the level is opened instead -- every room on it at or past that square
    moves one step on in the exit's direction -- so the exit keeps its
    direction and the exits the cut crosses are only stretched, still
    straight. Opening a half-plane moves everything in it alike, so it can
    never put two rooms on one square. A room up or down whose square is
    taken goes a level further.
    """
    coordinates = {}
    occupied = {}
    sequence = 0
    root = min(part, key=lambda vnum: (-len(links[vnum]), vnum))
    coordinates[root] = (0, 0, 0)
    occupied[(0, 0, 0)] = root
    frontier = []

    def push(source):
        nonlocal sequence
        for cost, delta, target in links[source]:
            if target not in coordinates:
                sequence += 1
                heapq.heappush(frontier, (cost, sequence, source, delta, target))

    push(root)
    while frontier:
        _cost, _seq, source, delta, target = heapq.heappop(frontier)
        if target in coordinates:
            continue
        base = coordinates[source]
        want = (base[0] + delta[0], base[1] + delta[1], base[2] + delta[2])
        if want in occupied and delta[2]:
            # Keep vertical exits on the exact target floor (dz == delta[2])
            # rather than pushing z further and jumping 2-3 floors in Mudlet;
            # Mudlet renders up/down exits as a room triangle without a line,
            # so any free square on the target floor stays straight.
            wx, wy, wz = want
            found = None
            radius = 1
            while found is None:
                candidates = []
                for dx in range(-radius, radius + 1):
                    for dy in range(-radius, radius + 1):
                        if max(abs(dx), abs(dy)) == radius:
                            pos = (wx + dx, wy + dy, wz)
                            if pos not in occupied:
                                candidates.append((abs(dx) + abs(dy), dx, dy, pos))
                if candidates:
                    candidates.sort()
                    found = candidates[0][3]
                radius += 1
            want = found
        elif want in occupied:
            level = want[2]
            moved = {}
            for vnum, (x, y, z) in coordinates.items():
                if z != level:
                    continue
                nx, ny = x, y
                if delta[0] > 0 and x >= want[0]:
                    nx += 1
                elif delta[0] < 0 and x <= want[0]:
                    nx -= 1
                if delta[1] > 0 and y >= want[1]:
                    ny += 1
                elif delta[1] < 0 and y <= want[1]:
                    ny -= 1
                if (nx, ny) != (x, y):
                    moved[vnum] = (nx, ny, z)
            for vnum in moved:
                del occupied[coordinates[vnum]]
            for vnum, coordinate in moved.items():
                coordinates[vnum] = coordinate
                occupied[coordinate] = vnum
        coordinates[target] = want
        occupied[want] = target
        push(target)
    return coordinates


def _pack(blocks):
    """Lay the parts of an area out cleanly: main part on top, smaller
    disconnected parts neatly tucked underneath.

    Each block is {vnum: (x, y, z)}; its footprint is taken over every
    level, so no two parts share a square on any of them. Keeping the main
    connected part on its own row and placing smaller disconnected parts
    (isolated portals, train stops, caves) below it stops single-room islands
    from sprawling across the right side of Mud School or Dresden.
    """
    placed = {}
    if not blocks:
        return placed
    normalised = []
    for block in blocks:
        # The level holding most of a part's rooms is its ground floor, z 0
        # (ties to the lower level), whichever room the layout grew it from.
        levels = {}
        for _x, _y, z in block.values():
            levels[z] = levels.get(z, 0) + 1
        ground = min(levels, key=lambda z: (-levels[z], z))
        normalised.append({vnum: (x, y, z - ground) for vnum, (x, y, z) in block.items()})

    main = normalised[0]
    mxs = [c[0] for c in main.values()]
    mys = [c[1] for c in main.values()]
    mdx, mdy = -min(mxs), -max(mys)
    for vnum, (x, y, z) in main.items():
        placed[vnum] = (x + mdx, y + mdy, z)
    main_width = max(mxs) - min(mxs) + 1
    main_height = max(mys) - min(mys) + 1

    if len(normalised) == 1:
        return placed

    # In any area with a real main map (>= 10 rooms), tiny disconnected
    # 1-to-4-room satellites (pet storage closets, builder work rooms, rooms
    # behind stripped secret doors) are tucked onto their own floor below the
    # lowest walkable floor instead of sitting on floor 0 as unclickable
    # floating boxes beneath the main map.
    regular = []
    satellites = []
    for block in normalised[1:]:
        if len(main) >= 10 and len(block) <= 4:
            satellites.append(block)
        else:
            regular.append(block)

    def pack_shelf(items, start_y, z_ceil=None):
        shelf_width = max(16, min(40, main_width))
        x_cursor = 0
        y_cursor = start_y
        shelf_height = 0
        for block in items:
            xs = [c[0] for c in block.values()]
            ys = [c[1] for c in block.values()]
            width, height = max(xs) - min(xs) + 1, max(ys) - min(ys) + 1
            gap = 1 if len(block) == 1 else 2
            if x_cursor > 0 and x_cursor + width > shelf_width:
                y_cursor -= shelf_height + gap
                x_cursor = shelf_height = 0
            dx, dy = x_cursor - min(xs), y_cursor - max(ys)
            dz = (z_ceil - max(c[2] for c in block.values())) if z_ceil is not None else 0
            for vnum, (x, y, z) in block.items():
                placed[vnum] = (x + dx, y + dy, z + dz)
            x_cursor += width + gap
            shelf_height = max(shelf_height, height)

    pack_shelf(regular, -main_height - 3)
    if satellites:
        # Give each disconnected satellite component its own dedicated floor
        # below the lowest walkable floor so standing in one closet or secret
        # room never shows unrelated closets beside it.
        next_z = min(c[2] for c in placed.values()) - 2
        for block in satellites:
            xs = [c[0] for c in block.values()]
            ys = [c[1] for c in block.values()]
            zs = [c[2] for c in block.values()]
            dx, dy = -min(xs), -max(ys)
            dz = next_z - max(zs)
            for vnum, (x, y, z) in block.items():
                placed[vnum] = (x + dx, y + dy, z + dz)
            next_z -= (max(zs) - min(zs) + 1)
    return placed


def _settle(rooms, coordinates, radius=3, passes=6):
    """Second pass: move or swap single rooms while that straightens exits.

    What the world's geometry cannot agree with (a loop whose sides differ,
    an exit that does not come back the way it went) still bends somewhere;
    this pulls each such room to the free square, or swaps it with the
    room on the square, that its exits agree with best. Deterministic: rooms
    and squares are visited in sorted order and only a strict gain moves.
    """
    coordinates = dict(coordinates)
    occupied = {c: v for v, c in coordinates.items()}
    neighbours = {vnum: [] for vnum in rooms}
    for vnum, room in rooms.items():
        for room_exit in room.exits:
            if room_exit.to_room in rooms and room_exit.to_room != vnum:
                delta = DIRECTION_OFFSET[room_exit.direction]
                neighbours[vnum].append((room_exit.to_room, delta))
                neighbours[room_exit.to_room].append(
                    (vnum, (-delta[0], -delta[1], -delta[2])))

    def exit_cost(a, b, delta):
        dx, dy, dz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        if delta[2]:
            return 0.0 if dz == delta[2] else 3.0
        if (dx, dy, dz) == delta:
            return 0.0
        steps = max(abs(dx), abs(dy))
        if dz == 0 and steps and (dx, dy) == (delta[0] * steps, delta[1] * steps):
            return 0.05 * (steps - 1)
        off = abs(dx - delta[0]) + abs(dy - delta[1])
        return (6.0 + off) if dz else (1.0 + 0.3 * off)

    def room_cost(vnum, at):
        return sum(exit_cost(at, coordinates[other], delta)
                   for other, delta in neighbours[vnum])

    for _ in range(passes):
        moved = 0
        for vnum in sorted(rooms):
            here = coordinates[vnum]
            cost = room_cost(vnum, here)
            if cost == 0:
                continue
            candidates = {(coordinates[o][0] - d[0], coordinates[o][1] - d[1],
                           coordinates[o][2] - d[2]) for o, d in neighbours[vnum]}
            candidates.update((here[0] + dx, here[1] + dy, here[2])
                              for dx in range(-radius, radius + 1)
                              for dy in range(-radius, radius + 1))
            best, best_gain = None, 1e-9
            for spot in sorted(candidates):
                if spot == here:
                    continue
                other = occupied.get(spot)
                if other is None:
                    gain = cost - room_cost(vnum, spot)
                else:
                    before = cost + room_cost(other, spot)
                    coordinates[vnum], coordinates[other] = spot, here
                    after = room_cost(vnum, spot) + room_cost(other, here)
                    coordinates[vnum], coordinates[other] = here, spot
                    gain = before - after
                if gain > best_gain:
                    best, best_gain = (spot, other), gain
            if best is None:
                continue
            spot, other = best
            if other is None:
                del occupied[here]
            else:
                occupied[here] = other
                coordinates[other] = here
            occupied[spot] = vnum
            coordinates[vnum] = spot
            moved += 1
        if not moved:
            break
    return coordinates


def _straighten_bends(rooms, coordinates, passes=20):
    """Block-shift pass that aligns bent planar exits on each z-level.

    Single-room settling (_settle) gets stuck on unequal-length rectangular
    loops (such as Plains of the North, Ruins of Midgaard, or Ofcol) where
    sliding one room collides with its neighbours. Shifting the rigidly-coupled
    block around one endpoint snaps those loops straight without breaking any
    already-straight exit or creating overlaps; multi-step sequences are only
    committed when they strictly reduce planar bends (or reduce total stretch
    without adding bends).
    """
    coordinates = dict(coordinates)
    by_z = {}
    for vnum, (_x, _y, z) in coordinates.items():
        by_z.setdefault(z, set()).add(vnum)

    neighbours = {vnum: [] for vnum in rooms}
    for vnum, room in rooms.items():
        for room_exit in room.exits:
            target = room_exit.to_room
            if target in rooms and target != vnum:
                delta = DIRECTION_OFFSET[room_exit.direction]
                neighbours[vnum].append((target, room_exit.direction, delta))
                neighbours[target].append(
                    (vnum, REVERSE_DIRECTION[room_exit.direction],
                     (-delta[0], -delta[1], -delta[2])))

    def bend_error(a, b, direction):
        dx, dy = b[0] - a[0], b[1] - a[1]
        vx, vy, _ = DIRECTION_OFFSET[direction]
        if vx == 0:
            return abs(dx) + max(0, 1 - dy * vy)
        if vy == 0:
            return abs(dy) + max(0, 1 - dx * vx)
        px, py = dx * vx, dy * vy
        return abs(px - py) + max(0, 1 - min(px, py))

    def score_level(zrooms):
        pb = berr = stretch = 0
        for vnum in zrooms:
            source = coordinates[vnum]
            for room_exit in rooms[vnum].exits:
                target = room_exit.to_room
                if target not in zrooms or target == vnum or room_exit.direction in UP_DOWN:
                    continue
                dest = coordinates[target]
                if exit_drawn_straight(source, dest, room_exit.direction):
                    stretch += max(abs(dest[0] - source[0]), abs(dest[1] - source[1])) - 1
                else:
                    pb += 1
                    berr += bend_error(source, dest, room_exit.direction)
        return (pb, berr, stretch)

    for _z, zrooms in sorted(by_z.items()):
        if len(zrooms) <= 2:
            continue
        best_coords = {vnum: coordinates[vnum] for vnum in zrooms}
        cur_score = score_level(zrooms)
        best_committed = (cur_score[0], cur_score[2])

        for _ in range(passes):
            bent = []
            for vnum in sorted(zrooms):
                source = coordinates[vnum]
                for room_exit in rooms[vnum].exits:
                    target = room_exit.to_room
                    if target not in zrooms or target == vnum or room_exit.direction in UP_DOWN:
                        continue
                    if not exit_drawn_straight(source, coordinates[target], room_exit.direction):
                        bent.append((vnum, target, room_exit.direction))
            if not bent:
                break
            moved = False
            for u, v, direction in bent:
                x1, y1, _ = coordinates[u]
                x2, y2, _ = coordinates[v]
                dx_req, dy_req, _ = DIRECTION_OFFSET[direction]
                steps = []
                if dx_req == 0:
                    if x1 != x2:
                        sx = 1 if x2 > x1 else -1
                        steps.extend(((u, v, (sx, 0)), (v, u, (-sx, 0))))
                    if (y2 - y1) * dy_req <= 0:
                        steps.extend(((v, u, (0, dy_req)), (u, v, (0, -dy_req))))
                elif dy_req == 0:
                    if y1 != y2:
                        sy = 1 if y2 > y1 else -1
                        steps.extend(((u, v, (0, sy)), (v, u, (0, -sy))))
                    if (x2 - x1) * dx_req <= 0:
                        steps.extend(((v, u, (dx_req, 0)), (u, v, (-dx_req, 0))))
                else:
                    for sx, sy in ((dx_req, 0), (-dx_req, 0), (0, dy_req), (0, -dy_req)):
                        steps.extend(((v, u, (sx, sy)), (u, v, (-sx, -sy))))

                for mover, anchor, (sx, sy) in steps:
                    occupied = {coordinates[w]: w for w in zrooms}
                    block = {mover}
                    queue = collections.deque([mover])
                    blocked = False
                    while queue:
                        curr = queue.popleft()
                        cx, cy, cz = coordinates[curr]
                        nc = (cx + sx, cy + sy, cz)
                        occupant = occupied.get(nc)
                        if occupant is not None and occupant not in block:
                            if occupant == anchor:
                                blocked = True
                                break
                            block.add(occupant)
                            queue.append(occupant)
                        for w, wd, wdelta in neighbours[curr]:
                            if w not in zrooms or w in block or wdelta[2]:
                                continue
                            wc = coordinates[w]
                            if (exit_drawn_straight((cx, cy, cz), wc, wd)
                                    and not exit_drawn_straight(nc, wc, wd)):
                                if w == anchor:
                                    blocked = True
                                    break
                                block.add(w)
                                queue.append(w)
                        if blocked:
                            break
                    if blocked or len(block) == len(zrooms):
                        continue
                    old = {w: coordinates[w] for w in block}
                    for w in block:
                        wx, wy, wz = old[w]
                        coordinates[w] = (wx + sx, wy + sy, wz)
                    new_score = score_level(zrooms)
                    if (new_score[0] < cur_score[0]
                            or (new_score[0] == cur_score[0] and new_score[1] < cur_score[1])):
                        cur_score = new_score
                        moved = True
                        if (cur_score[0], cur_score[2]) < best_committed:
                            best_committed = (cur_score[0], cur_score[2])
                            best_coords = {w: coordinates[w] for w in zrooms}
                        break
                    for w, oc in old.items():
                        coordinates[w] = oc
                if moved:
                    break
            if not moved:
                break
        for w, coord in best_coords.items():
            coordinates[w] = coord
    return coordinates


def _compact_levels(rooms, coordinates, passes=25):
    """Third pass: close stretched gaps left by half-plane splits.

    Opening a full half-plane in _place_by_insertion keeps exits straight,
    but an enclosed wing on one side of a city (such as Dresden's Temple of
    Breas) can open a 15+ square empty chasm across the main streets. Pulling
    rigidly-attached sub-blocks back across stretched straight exits closes
    those empty gaps without breaking straightness or creating overlaps.
    """
    coordinates = dict(coordinates)
    by_z = {}
    for vnum, (_x, _y, z) in coordinates.items():
        by_z.setdefault(z, set()).add(vnum)

    neighbours = {vnum: [] for vnum in rooms}
    for vnum, room in rooms.items():
        for room_exit in room.exits:
            target = room_exit.to_room
            if target in rooms and target != vnum:
                delta = DIRECTION_OFFSET[room_exit.direction]
                neighbours[vnum].append((target, room_exit.direction, delta))
                neighbours[target].append(
                    (vnum, REVERSE_DIRECTION[room_exit.direction],
                     (-delta[0], -delta[1], -delta[2])))

    def edge_cost(a, b, delta):
        dx, dy, dz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        if delta[2]:
            return 0.0 if dz == delta[2] else 5.0
        if (dx, dy, dz) == delta:
            return 0.0
        steps = max(abs(dx), abs(dy))
        if dz == 0 and steps and (dx, dy) == (delta[0] * steps, delta[1] * steps):
            return 0.25 * (steps - 1)
        off = abs(dx - delta[0]) + abs(dy - delta[1])
        return (10.0 + off) if dz else (3.0 + 0.5 * off)

    for z, zrooms in sorted(by_z.items()):
        if len(zrooms) <= 2:
            continue
        occupied = {coordinates[vnum]: vnum for vnum in zrooms}
        for _ in range(passes):
            improved = False
            stretched = []
            for vnum in sorted(zrooms):
                source = coordinates[vnum]
                for room_exit in rooms[vnum].exits:
                    target = room_exit.to_room
                    if target not in zrooms or target == vnum or room_exit.direction in UP_DOWN:
                        continue
                    dest = coordinates[target]
                    delta = DIRECTION_OFFSET[room_exit.direction]
                    dist = max(abs(dest[0] - source[0]), abs(dest[1] - source[1]))
                    if dist >= 2 and exit_drawn_straight(source, dest, room_exit.direction):
                        stretched.append((dist, vnum, target, delta))
            stretched.sort(key=lambda item: (-item[0], item[1], item[2]))
            seen_pairs = set()
            for _dist, vnum, target, delta in stretched:
                pair = (min(vnum, target), max(vnum, target))
                if pair in seen_pairs:
                    continue
                seen_pairs.add(pair)
                for anchor, mover, step in (
                    (vnum, target, (-delta[0], -delta[1], 0)),
                    (target, vnum, (delta[0], delta[1], 0)),
                ):
                    block = {mover}
                    stack = [mover]
                    touches_anchor = False
                    while stack:
                        u = stack.pop()
                        ux, uy, uz = coordinates[u]
                        shifted = (ux + step[0], uy + step[1], uz)
                        for w, wd, wdelta in neighbours[u]:
                            if w not in zrooms or w in block or wdelta[2]:
                                continue
                            wb = coordinates[w]
                            was_s = exit_drawn_straight((ux, uy, uz), wb, wd)
                            now_s = exit_drawn_straight(shifted, wb, wd)
                            was_d = max(abs(wb[0] - ux), abs(wb[1] - uy))
                            now_d = max(abs(wb[0] - shifted[0]), abs(wb[1] - shifted[1]))
                            if (was_s and not now_s) or shifted == wb or (was_d == 1 and now_d > 1):
                                if w == anchor:
                                    touches_anchor = True
                                    break
                                block.add(w)
                                stack.append(w)
                        if touches_anchor:
                            break
                    if touches_anchor or len(block) == len(zrooms):
                        continue
                    if any(
                        (coordinates[u][0] + step[0], coordinates[u][1] + step[1], z) in occupied
                        and occupied[(coordinates[u][0] + step[0], coordinates[u][1] + step[1], z)] not in block
                        for u in block
                    ):
                        continue
                    before = after = 0.0
                    broken = False
                    for u in block:
                        ua = coordinates[u]
                        ua2 = (ua[0] + step[0], ua[1] + step[1], z)
                        for w, wd, wdelta in neighbours[u]:
                            if w in block or w not in zrooms:
                                continue
                            wb = coordinates[w]
                            if exit_drawn_straight(ua, wb, wd) and not exit_drawn_straight(ua2, wb, wd):
                                broken = True
                                break
                            before += edge_cost(ua, wb, wdelta)
                            after += edge_cost(ua2, wb, wdelta)
                        if broken:
                            break
                    if broken or after >= before - 1e-9:
                        continue
                    for u in block:
                        del occupied[coordinates[u]]
                    for u in block:
                        nc = (coordinates[u][0] + step[0], coordinates[u][1] + step[1], z)
                        coordinates[u] = nc
                        occupied[nc] = u
                    improved = True
                    break
            if not improved:
                break
    return coordinates


def _layout_hyrule_overworld(rooms):
    """Canonical 16x8 NES Legend of Zelda overworld grid from hyrule_first_quest.json,
    with every cave/shop/grotto tucked cleanly on floor -1 directly beneath its
    parent overworld screen so floor 0 stays an exact 16x8 rectangle."""
    manifest = json.loads(
        (ROOT / "data" / "hyrule_first_quest.json").read_text(encoding="utf-8")
    )
    placed = {}
    occupied = set()
    cave_parent = {}
    for entry in manifest["overworld"]["rooms"]:
        coord = entry["coordinate"]
        col = ord(coord[0].upper()) - ord("A")
        row = int(coord[1:]) - 1
        vnum = entry["vnum"]
        if vnum in rooms:
            placed[vnum] = (col, row, 0)
            occupied.add((col, row, 0))
        for lm in entry.get("landmarks", []):
            rv = lm.get("room_vnum")
            if rv:
                cave_parent.setdefault(rv, (col, row))

    # Also infer cave/loft parents and vertical direction (+1 for up, -1 for down)
    # from up/down exits between non-overworld rooms and overworld screens.
    cave_dir = {}
    for vnum, room in rooms.items():
        if vnum in placed:
            for e in room.exits:
                if e.direction in (4, 5) and e.to_room in rooms and e.to_room not in placed:
                    px, py, _ = placed[vnum]
                    cave_parent.setdefault(e.to_room, (px, py))
                    cave_dir.setdefault(e.to_room, 1 if e.direction == 4 else -1)
        else:
            for e in room.exits:
                if e.direction in (4, 5) and e.to_room in placed:
                    px, py, _ = placed[e.to_room]
                    cave_parent.setdefault(vnum, (px, py))
                    cave_dir.setdefault(vnum, -1 if e.direction == 4 else 1)

    fallback_x = 0
    for vnum in sorted(rooms):
        if vnum in placed:
            continue
        parent = cave_parent.get(vnum)
        if parent is not None:
            px, py = parent
            step = cave_dir.get(vnum, -1)
            z = step
            while (px, py, z) in occupied:
                z += step
            pos = (px, py, z)
        else:
            while (fallback_x, -2, -1) in occupied:
                fallback_x += 1
            pos = (fallback_x, -2, -1)
        placed[vnum] = pos
        occupied.add(pos)
    return placed


# --- Compact layout (layout 11, owner 2026-12-11: "fix the mudlet to look
# more like the map" -- the Marauder's Map draws every step as one square and
# bends the odd exit rather than stretch a street across the map). ---

_BEND_PRICE = 4
_MAP_STEP = {0: (0, 1), 1: (1, 0), 2: (0, -1), 3: (-1, 0)}


def _place_compact(part, links, root):
    """Lay a connected part out one square per step from ROOT, cheapest
    link first; a room whose square is taken goes to the nearest free
    square that keeps the most of its exits straight, as the Marauder's
    Map's walk does, instead of opening a gap through the whole level."""
    coordinates = {root: (0, 0, 0)}
    taken = {(0, 0, 0): root}
    frontier = []
    order = 0

    def push(source):
        nonlocal order
        for cost, delta, target in links[source]:
            if target not in coordinates:
                order += 1
                heapq.heappush(frontier, (cost, order, source, delta, target))

    push(root)
    while frontier:
        _cost, _order, source, delta, target = heapq.heappop(frontier)
        if target in coordinates:
            continue
        base = coordinates[source]
        want = (base[0] + delta[0], base[1] + delta[1], base[2] + delta[2])
        if want in taken:
            best = None
            ring = 1
            while best is None or ring <= 2:
                for dx in range(-ring, ring + 1):
                    for dy in range(-ring, ring + 1):
                        if max(abs(dx), abs(dy)) != ring:
                            continue
                        square = (want[0] + dx, want[1] + dy, want[2])
                        if square in taken:
                            continue
                        score = abs(dx) + abs(dy)
                        for _c, step, other in links[target]:
                            at = coordinates.get(other)
                            if at is not None and (at[0] - square[0], at[1] - square[1],
                                                   at[2] - square[2]) == step:
                                score -= 2
                        candidate = (score, dx, dy, square)
                        if best is None or candidate < best:
                            best = candidate
                ring += 1
            want = best[3]
        coordinates[target] = want
        taken[want] = target
        push(target)
    return coordinates


def _settle_unit(rooms, coordinates, passes=8):
    """_settle, but a stretched exit costs nearly what a bend does, so rooms
    close up to one square per step."""
    placed = dict(coordinates)
    taken = {at: vnum for vnum, at in placed.items()}
    near = {vnum: [] for vnum in rooms}
    for vnum, room in rooms.items():
        for room_exit in room.exits:
            target = room_exit.to_room
            if target in rooms and target != vnum:
                step = DIRECTION_OFFSET[room_exit.direction]
                near[vnum].append((target, step))
                near[target].append((vnum, (-step[0], -step[1], -step[2])))

    def exit_cost(a, b, step):
        dx, dy, dz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        if step[2]:
            return 0.0 if dz == step[2] else 3.0
        if (dx, dy, dz) == step:
            return 0.0
        k = max(abs(dx), abs(dy))
        if dz == 0 and k and (dx, dy) == (step[0] * k, step[1] * k):
            return 0.8 * (k - 1)
        off = abs(dx - step[0]) + abs(dy - step[1])
        return (6.0 + off) if dz else (1.0 + 0.3 * off)

    def room_cost(vnum, at):
        return sum(exit_cost(at, placed[other], step) for other, step in near[vnum])

    for _ in range(passes):
        moved = 0
        for vnum in sorted(rooms):
            here = placed[vnum]
            cost = room_cost(vnum, here)
            if cost == 0:
                continue
            squares = {(placed[o][0] - s[0], placed[o][1] - s[1], placed[o][2] - s[2])
                       for o, s in near[vnum]}
            squares.update((here[0] + dx, here[1] + dy, here[2])
                           for dx in range(-2, 3) for dy in range(-2, 3))
            best = None
            gain_best = 1e-9
            for square in sorted(squares):
                if square == here:
                    continue
                other = taken.get(square)
                if other is None:
                    gain = cost - room_cost(vnum, square)
                else:
                    before = cost + room_cost(other, square)
                    placed[vnum], placed[other] = square, here
                    after = room_cost(vnum, square) + room_cost(other, here)
                    placed[vnum], placed[other] = here, square
                    gain = before - after
                if gain > gain_best:
                    best, gain_best = (square, other), gain
            if best is None:
                continue
            square, other = best
            if other is None:
                del taken[here]
            else:
                taken[here] = other
                placed[other] = here
            taken[square] = vnum
            placed[vnum] = square
            moved += 1
        if not moved:
            break
    return placed


def _map_agreement(rooms, coordinates, radius=3):
    """(rooms placed where the Marauder's Map would draw them, rooms looked
    at, planar exits bent): from every room, a walk of RADIUS steps over
    N/E/S/W, first come first placed, as marauder_render does."""
    agree = total = 0
    for start in coordinates:
        offset = {start: (0, 0)}
        seen = {(0, 0)}
        queue = collections.deque([(start, 0)])
        while queue:
            vnum, depth = queue.popleft()
            if depth >= radius:
                continue
            for room_exit in rooms[vnum].exits:
                step = _MAP_STEP.get(room_exit.direction)
                target = room_exit.to_room
                if step is None or target not in coordinates or target in offset:
                    continue
                square = (offset[vnum][0] + step[0], offset[vnum][1] + step[1])
                if square in seen:
                    continue
                seen.add(square)
                offset[target] = square
                queue.append((target, depth + 1))
        sx, sy, sz = coordinates[start]
        for vnum, (x, y) in offset.items():
            if vnum == start:
                continue
            total += 1
            at = coordinates[vnum]
            agree += (at[0] - sx, at[1] - sy, at[2] - sz) == (x, y, 0)
    bends = 0
    for vnum, at in coordinates.items():
        for room_exit in rooms[vnum].exits:
            target = room_exit.to_room
            if (room_exit.direction not in UP_DOWN and target in coordinates
                    and target != vnum
                    and not exit_drawn_straight(at, coordinates[target], room_exit.direction)):
                bends += 1
    return agree, total, bends


def _closer_to_the_map(subset, part, links, laid):
    """The compact layout of this part, if it draws more of the part as the
    Marauder's Map does without bending an area that had no bend; else LAID."""
    if len(part) < 4:
        return laid
    agree, total, bends = _map_agreement(subset, laid)
    if total == 0:
        return laid
    roots = sorted(part, key=lambda v: (-len(links[v]), v))[:3]
    if 2401 in part:
        roots.append(2401)          # Oak Tree Square, Dresden's hub
    best = None
    for root in roots:
        candidate = _settle(subset, _settle_unit(subset, _place_compact(part, links, root)),
                            passes=2)
        c_agree, _c_total, c_bends = _map_agreement(subset, candidate)
        key = (c_agree, -c_bends, -root)
        if best is None or key > best[0]:
            best = (key, candidate, c_bends)
    (c_agree, _neg_bends, _root), candidate, c_bends = best
    if bends == 0 and c_bends > 0:
        return laid
    # Each exit the compact layout bends must buy BEND_PRICE more rooms
    # drawn where the Marauder's Map draws them.
    if c_agree - agree < max(2, 0.03 * total) + _BEND_PRICE * max(0, c_bends - bends):
        return laid
    return candidate


def layout_area(rooms):
    """Coordinates for one Mudlet area's rooms: {vnum: (x, y, z)}.

    No two rooms share a square (checked again in build_map_bytes), and as
    many exits as the world's geometry allows are drawn straight in their
    own direction (exit_drawn_straight). The old breadth-first layout put a
    room whose square was taken on the nearest free one, which bent every
    exit around it and stacked the city into a block where neighbouring
    squares were not neighbouring rooms -- 1,700 of the world's planar exits
    drawn at a wrong angle, against about 640 now. Each connected part is
    laid out on its own, settled, compacted to close half-plane stretch gaps
    (_compact_levels), and packed with smaller parts tucked below (_pack).
    """
    if 30200 in rooms:
        return _layout_hyrule_overworld(rooms)
    # Isolated system rooms (Limbo/Rest Area or The Jail's separate cells):
    # put each room alone on its own floor at (0, 0, -i) so standing in Limbo
    # or a jail cell shows a single solitary room instead of a row of boxes.
    if rooms.keys() <= {2, 9} or rooms.keys() <= {3, 5, 6, 7}:
        return {vnum: (0, 0, -idx) for idx, vnum in enumerate(sorted(rooms))}
    links = _links(rooms)
    blocks = []
    for part in _components(rooms, links):
        subset = {vnum: rooms[vnum] for vnum in part}
        laid = _settle(subset, _place_by_insertion(part, links))
        laid = _straighten_bends(subset, laid)
        laid = _compact_levels(subset, laid)
        laid = _settle(subset, laid, passes=2)
        laid = _closer_to_the_map(subset, part, links, laid)
        blocks.append(laid)
    placed = _pack(blocks)
    # Dresden's north-wall perimeter trail (3902..3906) climbs only three steps
    # north from the west/east gates while the city inside reaches six steps
    # north; lift those five trail rooms one row above the northernmost street
    # so the trail frames the outer north wall cleanly instead of cutting
    # horizontally across Market Plaza and Main Processional.
    if 2401 in placed and all(v in placed for v in range(3902, 3907)):
        trail = set(range(3902, 3907))
        z0_y = [c[1] for v, c in placed.items() if c[2] == 0 and v not in trail]
        if z0_y:
            north_y = max(z0_y) + 1
            for v in range(3902, 3907):
                x, _y, z = placed[v]
                placed[v] = (x, north_y, z)
    return placed


def build_map_bytes() -> bytes:
    rooms, areas, room_flags_map, room_services_map = _load_world_data()
    hyrule_ow = _hyrule_overworld_envs()

    # Each Mudlet area has an independent coordinate space, so lay every area
    # out on its own. Sharing one space would push later areas thousands of
    # squares from the origin for no benefit.
    coordinates = {}
    area_of = {}
    for area_id, title, members in areas:
        subset = {vnum: rooms[vnum] for vnum in members}
        laid = layout_area(subset)
        # Two rooms on one square of one area is the stacking the owner saw
        # (2026-11-12): never ship it, whatever the layout does.
        squares = {}
        for vnum in members:
            other = squares.setdefault(laid[vnum], vnum)
            if other != vnum:
                raise RuntimeError(
                    f"{title}: rooms {other} and {vnum} share {laid[vnum]}")
        coordinates.update(laid)
        for vnum in members:
            area_of[vnum] = area_id

    lines = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        "<map>",
        " <areas>",
    ]
    for area_id, title, _members in areas:
        lines.append(f'  <area id="{area_id}" name={quoteattr(title)} />')
    lines.extend((" </areas>", " <rooms>"))

    for vnum in sorted(rooms):
        room = rooms[vnum]
        env_id = _room_environment(
            vnum, room,
            room_flags_map.get(vnum, set()),
            room_services_map.get(vnum, set()),
            hyrule_ow,
        )
        x, y, z = coordinates[vnum]
        lines.append(
            f"  <room id={quoteattr(str(vnum))} area=\"{area_of[vnum]}\" "
            f"title={quoteattr(room_title(room))} environment={quoteattr(str(env_id))}>"
        )
        lines.append(f'   <coord x="{x}" y="{y}" z="{z}" />')
        for room_exit in sorted(room.exits, key=lambda item: item.direction):
            # Cross-area exits are kept: Mudlet links them fine and they are
            # what makes the atlas navigable as one world.
            if room_exit.to_room not in rooms:
                continue
            lines.append(
                f"   <exit direction={quoteattr(DIRECTION_NAMES[room_exit.direction])} "
                f"target={quoteattr(str(room_exit.to_room))} />"
            )
        lines.append("  </room>")

    lines.extend((" </rooms>", " <environments>"))
    for sector in sorted(SECTOR_NAMES):
        lines.append(
            f'  <environment id="{sector + 1}" name={quoteattr(SECTOR_NAMES[sector])} '
            f'color="{SECTOR_COLOURS[sector]}" />'
        )
    for env_id in sorted(EXTRA_ENVIRONMENTS):
        env_name, env_colour = EXTRA_ENVIRONMENTS[env_id]
        lines.append(
            f'  <environment id="{env_id}" name={quoteattr(env_name)} '
            f'color="{env_colour}" />'
        )
    lines.extend((" </environments>", "</map>", ""))
    data = "\n".join(lines).encode("utf-8")
    ElementTree.fromstring(data)
    return data


def build_package_bytes() -> bytes:
    output = io.BytesIO()
    # Stored entries avoid zlib-version-dependent bytes across build hosts.
    with zipfile.ZipFile(output, "w", zipfile.ZIP_STORED) as archive:
        for filename in PACKAGE_FILES:
            source = PACKAGE_SOURCE / filename
            info = zipfile.ZipInfo(filename, date_time=(2026, 9, 11, 0, 0, 0))
            info.create_system = 3
            info.compress_type = zipfile.ZIP_STORED
            info.external_attr = 0o644 << 16
            archive.writestr(info, source.read_bytes())
    return output.getvalue()


def write_or_check(path: Path, expected: bytes, check: bool) -> bool:
    if check:
        if not path.exists() or path.read_bytes() != expected:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
            return False
        print(f"verified: {path.relative_to(ROOT)}")
        return True
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(expected)
    print(f"built: {path.relative_to(ROOT)}")
    return True


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="verify committed assets")
    args = parser.parse_args()

    results = (
        write_or_check(MAP_OUTPUT, build_map_bytes(), args.check),
        write_or_check(PACKAGE_OUTPUT, build_package_bytes(), args.check),
    )
    return 0 if all(results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
