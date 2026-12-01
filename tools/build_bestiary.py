#!/usr/bin/env python3
"""Write area/bestiary.dat: what the BESTIARY counts in every area and
holiday (owner, 2026-12-01).

An area's bestiary is every killable mobile TYPE (distinct vnum) that
actually loads there -- an M reset, or an H reset that hides one in an
object, in one of its rooms -- and that a player can reach and attack.
Left out, with the rule that says why:

  * shopkeepers, trainers, guildmasters and practicers (ACT_TRAIN,
    ACT_PRACTICE, ACT_GAIN), healers (ACT_IS_HEALER, spec_cast_adept),
    bankers, the questmaster (ACT_QUESTM, spec_quest_master), the guild
    clerk, the XP converter and Herbie -- is_protected_npc's list
  * pets and pet-shop stock (ACT_PET, or a room after a ROOM_PET_SHOP),
    charmed mobiles, ghosts (every blow passes through), ACT_NOKILL
  * the Oracle, Hermie, the training dummy, Hyrule's people and its
    bubbles and blade traps (nothing harms them)
  * the wandering dealer, the treasure goblin and the cartographer, the
    disaster dragon -- never placed by a reset anyway
  * a mobile whose every reset room is safe (ROOM_SAFE, the Temple, the
    altar), a jail, a death trap, staff-only, or unreachable from the
    Oak Tree Square, the Temple or Mud School (build_directions' world,
    portals and moving rooms; locked doors count -- keys and PASS DOOR)
  * holiday-only visitors: they are in the holidays' lists instead.

A holiday's bestiary is its seasonal copies' renamed killable mobiles
(the *_halloween.are and *_xmas.are files: a vnum whose short
description differs from the base file's, or exists only in the copy)
and the visitors the code brings: the Headless Horseman, Father Winter,
the giant turkey. Holiday ids are fixed here and never reused: the
player file keeps holiday kills as id * 100000 + vnum.

    python3 tools/build_bestiary.py           # write area/bestiary.dat
    python3 tools/build_bestiary.py --check   # fail if it is stale

tests/test_bestiary.py fails when the file does not match.
"""
from __future__ import annotations

import argparse
import collections
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "webadmin"))
sys.path.insert(0, str(ROOT / "tools"))
from area_parser import split_area_name  # noqa: E402
from area_reader import flag_value, read_area_file  # noqa: E402
import build_directions as bd  # noqa: E402

bd.AREA = ROOT / "area"     # it reads "area" relative to the working directory

AREA = ROOT / "area"
OUT = AREA / "bestiary.dat"

# Where a player can start walking: the Oak Tree Square, the Temple
# (recall and death) and Mud School.
STARTS = (2401, 4207, 3700)
TEMPLE, ALTAR = 4207, 4208

# Areas that are holiday-only: their mobiles are visitors, not residents.
HOLIDAY_AREAS = {"seasonal.are", "holidays.are"}

# Fixed holiday ids (never renumber: the player file keeps them), the
# key holiday.c and season.c use, its name, the copies season.c loads.
HOLIDAYS = [
    (1, "halloween", "Hallows End",
     ["dresden_halloween.are", "limbo_halloween.are", "midennir_halloween.are"]),
    (2, "xmas", "Winter Veil",
     ["dresden_xmas.are", "limbo_xmas.are", "midennir_xmas.are"]),
    (3, "pilgrim", "Pilgrim's Bounty", []),
]
# A player file keeps a holiday kill as id * HOLIDAY_SCALE + vnum
# (BESTIARY_HOLIDAY_SCALE in src/merc.h), so a holiday's vnums must stay
# below it: a larger one would read as another holiday's kind.
HOLIDAY_SCALE = 100000

# The visitors the code brings, by the constant that names them.
VISITORS = {
    "halloween": [("src/merc.h", "MOB_VNUM_EVENT_HORSEMAN")],
    "xmas": [("src/merc.h", "MOB_VNUM_EVENT_FATHER")],
    "pilgrim": [("src/disaster.c", "MOB_VNUM_GIANT_TURKEY")],
}

# Mobiles nobody may attack, or that no reset places: by the constant
# the code names them with.
PROTECTED_CONSTANTS = [
    ("src/merc.h", "MOB_VNUM_ORACLE"), ("src/merc.h", "MOB_VNUM_HERBIE"),
    ("src/merc.h", "MOB_VNUM_SPELLUP"), ("src/merc.h", "MOB_VNUM_TRAINING_DUMMY"),
    ("src/merc.h", "MOB_VNUM_TREASURE_GOBLIN"), ("src/merc.h", "MOB_VNUM_CARTOGRAPHER"),
    ("src/merc.h", "MOB_VNUM_BLACK_MARKET"), ("src/merc.h", "MOB_VNUM_PSIONIC_PROJECTION"),
    ("src/merc.h", "MOB_VNUM_ANIMATE"), ("src/merc.h", "HYRULE_ZELDA_VNUM"),
    ("src/fight.c", "HYRULE_FAIRY_VNUM"), ("src/fight.c", "HYRULE_OLD_MAN_VNUM"),
    ("src/fight.c", "HYRULE_REPAIR_MAN_VNUM"), ("src/fight.c", "HYRULE_GAMBLER_VNUM"),
    ("src/disaster.c", "MOB_VNUM_BLACK_DRAGON"),
]

PROTECTED_SPECS = {"spec_banker", "spec_quest_master", "spec_guild_clerk",
                   "spec_cast_adept", "spec_paramedic", "spec_xp_converter",
                   "spec_pet_shop_owner", "spec_pawn_shop_owner",
                   "spec_hyrule_fairy"}


def bit(letter: str) -> int:
    return 1 << (ord(letter) - ord("A"))


ACT_IS_HEALER, ACT_GAIN, ACT_PET = bit("D"), bit("E"), bit("I")
ACT_TRAIN, ACT_PRACTICE = bit("J"), bit("K")
ACT_NOKILL, ACT_QUESTM, ACT_FLAGS2 = bit("X"), bit("Y"), bit("Z")
AFF_CHARM = bit("S")
AFF2_GHOST = bit("K")
ROOM_SAFE, ROOM_PET_SHOP, ROOM_JAIL = "K", "M", "B"


def constant(path: str, name: str) -> int:
    text = (ROOT / path).read_text(encoding="latin-1")
    found = re.search(r"#define\s+%s\s+(\d+)" % name, text)
    if not found:
        raise SystemExit("build_bestiary: no #define %s in %s" % (name, path))
    return int(found.group(1))


def hyrule_unharmable() -> set:
    """Hyrule's people, and its bubbles and blade traps with their tier
    copies (is_hyrule_bystander, hyrule_enemy_is_invincible)."""
    first = constant("src/merc.h", "HYRULE_NPC_FIRST")
    last = constant("src/merc.h", "HYRULE_NPC_LAST")
    tier_first = constant("src/merc.h", "HYRULE_TIER_FIRST_VNUM")
    tier_last = constant("src/merc.h", "HYRULE_TIER_LAST_VNUM")
    kinds = {constant("src/merc.h", "HYRULE_KIND_BUBBLE"),
             constant("src/merc.h", "HYRULE_KIND_BLADE_TRAP")}
    out = set(range(first, last + 1)) | kinds
    for vnum in range(tier_first, tier_last + 1):
        if 30200 + (vnum - tier_first) // 10 in kinds:
            out.add(vnum)
    return out


def protected_vnums() -> set:
    return {constant(p, n) for p, n in PROTECTED_CONSTANTS} | hyrule_unharmable()


def act_flags(mob) -> tuple:
    act = flag_value(mob.act.text)
    act2 = flag_value(mob.act2.text) if mob.act2 is not None else 0
    aff = flag_value(mob.affected.text)
    aff2 = flag_value(mob.affected2.text) if mob.affected2 is not None else 0
    return act, act2, aff, aff2


def attackable_index(mob, shops: set, specs: dict, protected: set) -> bool:
    """The index-level half of is_safe / is_protected_npc."""
    act, _act2, aff, aff2 = act_flags(mob)
    if mob.vnum in shops or mob.vnum in protected:
        return False
    if specs.get(mob.vnum, "") in PROTECTED_SPECS:
        return False
    if act & (ACT_IS_HEALER | ACT_GAIN | ACT_PET | ACT_TRAIN | ACT_PRACTICE
              | ACT_NOKILL | ACT_QUESTM):
        return False
    if aff & AFF_CHARM or aff2 & AFF2_GHOST:
        return False
    return True


def reachable_rooms(areas) -> set:
    """Rooms a mortal can walk, portal or be carried into from a start:
    build_directions' world, without its routing costs. Death traps and
    staff-only rooms are no way through; locked doors are (a key, or PASS
    DOOR); rooms that throw you back to the Temple are left out."""
    rooms = bd.load_world(areas)
    portals = bd.load_portals(areas)
    for room, edges in bd.load_teleports(areas).items():
        portals.setdefault(room, []).extend(edges)
    for vnum in bd.load_ejectors(areas):
        rooms.pop(vnum, None)

    def walkable(vnum):
        room = rooms.get(vnum)
        if room is None:
            return False
        return bd.FLAG_DT not in room["flags"] and not any(
            f in room["flags"] for f in bd.FLAG_STAFF)

    seen = {s for s in STARTS if walkable(s)}
    todo = list(seen)
    while todo:
        here = todo.pop()
        nexts = [step[0] for step in rooms[here]["exits"].values()]
        nexts += [edge[2] for edge in portals.get(here, [])]
        for to in nexts:
            if to not in seen and walkable(to):
                seen.add(to)
                todo.append(to)
    return seen


def area_name(area) -> str:
    label = bd.area_label(area)
    builder, name = split_area_name(label)
    return " ".join((name or builder or area.name).split())


def key_for(file_name: str) -> str:
    stem = file_name[:-4] if file_name.endswith(".are") else file_name
    return re.sub(r"[^a-z0-9]+", "-", stem.lower()).strip("-")


def field(text: str) -> str:
    text = " ".join(str(text or "").split())
    return text or "-"


def loads(area_list):
    """(vnum, room vnum) for every M and H reset, per area file."""
    out = {}
    for area in area_list:
        rows = []
        for reset in area.resets:
            if reset.command == "M":
                rows.append((reset.arg1, reset.arg3, reset.arg2))
            elif reset.command == "H":
                # A mobile hidden in an object; where the object lies is
                # not known here, so the reset's own area holds it.
                rows.append((reset.arg3, None, 1))
        out[area.name] = rows
    return out


def build(areas=None, copies=None) -> dict:
    """Everything the file holds, as data (the test reads this too)."""
    areas = bd.world_files() if areas is None else areas
    room_area = {}
    room_flags = {}
    for area in areas:
        for room in area.rooms:
            room_area[room.vnum] = area.name
            room_flags[room.vnum] = bd.flag_letters(room.flags.text)
    reach = reachable_rooms(areas)
    protected = protected_vnums()

    mobs = {}
    shops = set()
    specs = {}
    for area in areas:
        for mob in area.mobiles:
            mobs[mob.vnum] = mob
        shops.update(s.keeper for s in area.shops)
        for s in area.specials:
            specs[s.vnum] = s.spec.lower()
    visitors = {key: [constant(p, n) for p, n in names]
                for key, names in VISITORS.items()}
    visitor_vnums = {v for vs in visitors.values() for v in vs}

    def fair_room(vnum):
        """A room a player can reach and fight in."""
        flags = room_flags.get(vnum)
        if flags is None or vnum not in reach or vnum in (TEMPLE, ALTAR):
            return False
        if ROOM_SAFE in flags or ROOM_JAIL in flags:
            return False
        before = room_flags.get(vnum - 1)
        return not (before is not None and ROOM_PET_SHOP in before)

    def area_lists(area_list, mob_index):
        """area file -> {vnum: copies} of killable mobiles it loads."""
        per_area = collections.defaultdict(lambda: collections.defaultdict(int))
        limit = collections.defaultdict(int)
        fair = collections.defaultdict(set)
        resets = loads(area_list)
        for area in area_list:
            for vnum, room, cap in resets[area.name]:
                home = room_area.get(room, area.name) if room is not None else area.name
                per_area[home][vnum] += 1
                limit[(home, vnum)] = max(limit[(home, vnum)], cap)
                if room is None or fair_room(room):
                    if room is None and not any(
                            fair_room(r.vnum) for r in area.rooms):
                        continue
                    fair[home].add(vnum)
        out = {}
        for home, counts in per_area.items():
            keep = {}
            for vnum, n in counts.items():
                mob = mob_index.get(vnum)
                if (mob is None or vnum not in fair[home]
                        or vnum in visitor_vnums
                        or not attackable_index(mob, shops, specs, protected)):
                    continue
                keep[vnum] = max(1, min(n, limit[(home, vnum)] or n))
            out[home] = keep
        return out

    by_file = area_lists(areas, mobs)
    result = {"areas": [], "holidays": []}
    used_names = collections.Counter(area_name(a) for a in areas)
    for area in areas:
        if area.name in HOLIDAY_AREAS:
            continue
        keep = by_file.get(area.name, {})
        if not keep:
            continue
        name = area_name(area)
        if used_names[name] > 1:
            name = bd.area_label(area)
        result["areas"].append({
            "file": area.name, "key": key_for(area.name), "name": name,
            "mobs": [(v, keep[v], mobs[v].short_desc) for v in sorted(keep)],
        })

    # The holidays: the copies' renamed mobiles, then the visitors.
    copies = {} if copies is None else copies
    for hid, key, hname, files in HOLIDAYS:
        entries = {}
        for copy_name in files:
            path = AREA / copy_name
            if copy_name not in copies:
                if not path.is_file():
                    continue
                copies[copy_name] = read_area_file(path, copy_name)
            copy = copies[copy_name]
            base_name = copy_name.split("_")[0] + ".are"
            seasonal = [copy if a.name == base_name else a for a in areas]
            index = dict(mobs)
            for mob in copy.mobiles:
                index[mob.vnum] = mob
            lists = area_lists(seasonal, index)
            base = {m.vnum: m for a in areas if a.name == base_name
                    for m in a.mobiles}
            for mob in copy.mobiles:
                old = base.get(mob.vnum)
                if old is not None and old.short_desc == mob.short_desc:
                    continue
                n = sum(lists.get(f, {}).get(mob.vnum, 0) for f in lists)
                if n:
                    kind = "renamed" if old is not None else "only"
                    entries[mob.vnum] = (kind, n, mob.short_desc)
        for vnum in visitors.get(key, []):
            mob = mobs.get(vnum)
            entries[vnum] = ("visitor", 1, mob.short_desc if mob else "?")
        for vnum in sorted(v for v in entries if v >= HOLIDAY_SCALE):
            print("build_bestiary: %s mobile %d is too large for a holiday id "
                  "(at most %d); left out." % (hname, vnum, HOLIDAY_SCALE - 1),
                  file=sys.stderr)
            del entries[vnum]
        if entries:
            result["holidays"].append({
                "id": hid, "key": key, "name": hname, "copies": files,
                "mobs": [(v,) + entries[v] for v in sorted(entries)],
            })
    return result


def render(data: dict) -> str:
    lines = [
        "# The BESTIARY's areas and holidays, generated by tools/build_bestiary.py.",
        "# Do not edit: change the generator or the world and regenerate.",
        "# area<TAB>file<TAB>key<TAB>name, then mob<TAB>vnum<TAB>copies<TAB>name",
        "# holiday<TAB>id<TAB>key<TAB>name<TAB>copies, then",
        "#   hmob<TAB>vnum<TAB>renamed|only|visitor<TAB>copies<TAB>name",
    ]
    for area in data["areas"]:
        lines.append("\t".join(("area", area["file"], area["key"], field(area["name"]))))
        for vnum, copies, name in area["mobs"]:
            lines.append("\t".join(("mob", str(vnum), str(copies), field(name))))
    for hol in data["holidays"]:
        lines.append("\t".join(("holiday", str(hol["id"]), hol["key"],
                                field(hol["name"]),
                                field(" ".join(hol["copies"])))))
        for vnum, kind, copies, name in hol["mobs"]:
            lines.append("\t".join(("hmob", str(vnum), kind, str(copies), field(name))))
    lines.append("end")
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--check", action="store_true",
                        help="fail if area/bestiary.dat is not what this writes")
    args = parser.parse_args()
    data = build()
    text = render(data)
    if args.check:
        old = OUT.read_text(encoding="latin-1") if OUT.is_file() else ""
        if old != text:
            print("area/bestiary.dat is stale: run tools/build_bestiary.py")
            return 1
        return 0
    with open(OUT, "w", encoding="latin-1", errors="replace", newline="") as fh:
        fh.write(text)
    print("area/bestiary.dat: %d areas, %d holidays"
          % (len(data["areas"]), len(data["holidays"])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
