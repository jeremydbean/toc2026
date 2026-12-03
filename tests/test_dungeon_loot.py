"""Random dungeons, wave B part 1: loot (wiki/dungeon-design.md, section 4
and "Aimed at the receiver's class"; the agent notes, "Dungeons: wave B loot and
gems").

The game checks its own ceilings with DUNGEON LOOT CHECK: every quality
rolled at levels 10, 30 and 50 for every class, each piece filled with a
full set of its class's signature stone and of the best stone for it,
against the quality's top share; nothing above its level, bound tiers
always aimed at the receiver, never a weapon for a monk, loot.level_offset
lowering only junk to rare. The Gear Finder then judges saved pieces on its
own: webadmin/server.py's gear_item_score with CLASS_WEIGHTS scores what
the player file holds, gems added from gems.dat, against get_best_gear's
best for the slot. The drops: a guardian's pieces are personal, bind on
pickup and are made for their receiver.
"""
from __future__ import annotations

import asyncio
import datetime
import re
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.build_dungeon_gems import bonuses, parse  # noqa: E402

SKIP = skip_reason()
try:
    import webadmin.server as server
except Exception as error:  # pragma: no cover - environment-dependent
    server = None
    SERVER_SKIP = f"webadmin.server needs its dependencies: {error}"
else:
    SERVER_SKIP = None

PW = "Zdungeon12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
CLASSES = ("mage", "cleric", "thief", "warrior", "monk", "necromancer")   # CLASS_ order
QUALITIES = ("junk", "common", "magic", "rare", "epic", "legendary")
TOP = {"junk": 55, "common": 72, "magic": 82, "rare": 90, "epic": 96, "legendary": 104}
# Item templates: the slot the Gear Finder files each under, and the gem
# place (gems.dat's weapon, fist, armour and jewel rows).
TEMPLATES = {
    39820: ("wield", "weapon"), 39821: ("wield", "weapon"), 39822: ("hands", "fist"),
    39823: ("body", "armour"), 39824: ("head", "armour"), 39825: ("legs", "armour"),
    39826: ("feet", "armour"), 39827: ("hands", "armour"), 39828: ("arms", "armour"),
    39829: ("shield", "armour"), 39830: ("about", "armour"), 39831: ("waist", "armour"),
    39832: ("wrist", "jewel"), 39833: ("finger", "jewel"), 39834: ("neck", "jewel"),
}
APPLY = {"str": 1, "dex": 2, "int": 3, "wis": 4, "con": 5, "mana": 12, "hp": 13,
         "armour": 17, "hitroll": 18, "damroll": 19, "saves": 24}


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 2]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def tuning() -> str:
    return (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")


def signature(cls: str) -> str:
    """aim.gem.<class>'s boss stone: the class's own (the casters' first)."""
    row = re.search(r"^aim\.gem\.%s\s+(.*)$" % cls, tuning(), re.M).group(1).split()
    return row[row.index("boss") + 1]


def pieces(text: str) -> list[dict]:
    """The dungeon pieces in a player file, as the game saved them."""
    out = []
    for rec in text.split("#O\n")[1:]:
        rec = rec[:rec.index("\nEnd\n")]
        vnum = int(re.search(r"^Vnum (\d+)", rec, re.M).group(1))
        if vnum not in TEMPLATES:
            continue
        hist = re.search(r"^ExDe .*?provenance~ (.*?)~", rec, re.M | re.S).group(1)
        affects, sockets = [], 0
        for m in re.finditer(r"^(?:Affect -1|AffD '(\w+)') (-?\d+) (-?\d+) (-?\d+) (-?\d+) "
                             r"(-?\d+) (-?\d+)$", rec, re.M):
            kind, level, _dur, mod, loc, bits = m.group(1), *map(int, m.groups()[1:6])
            if kind == "socket":
                sockets += level == 0
                if level and loc:
                    affects.append({"location": loc, "modifier": mod})
            else:
                affects.append({"location": loc, "modifier": mod})
        val = re.search(r"^Val  (.*)$", rec, re.M)
        out.append({
            "vnum": vnum, "level": int(re.search(r"^Lev  (\d+)", rec, re.M).group(1)),
            "name": re.search(r"^ShD  (.*)~$", rec, re.M).group(1),
            "values": [int(v) for v in val.group(1).split()] if val else [0] * 5,
            "affects": affects, "sockets": sockets,
            "quality": re.search(r"Quality: (\w+)", hist).group(1),
            "aim": re.search(r"made for an? (\w+)", hist).group(1),
            "extf": int((re.search(r"^ExtF (\d+)", rec, re.M) or [0, 0])[1]),
            "serial": re.search(r"serial (\d+)\.", hist).group(1),
        })
    return out


class Obj:
    def __init__(self, affects: list) -> None:
        self.affects = affects
        self.affect_bits = []


def gem_affects(gem: str, level: int, place: str) -> list:
    """The affects one stone of the best grade a level takes adds (gems.dat)."""
    grades, types = parse((ROOT / "area" / "dungeon" / "gems.dat").read_text(encoding="latin-1"))
    grade = [g for g in grades if g["min"] <= level][-1]
    t = next(t for t in types if t["name"] == gem)
    row = t["places"]["fist"] if place == "fist" and t["places"]["fist"] is not None \
        else t["places"]["weapon" if place == "fist" else place]
    return [{"location": APPLY[a], "modifier": n}
            for a, n in bonuses(row, grade["k"], grade["h"])]


def finder_score(piece: dict, extra: list) -> float:
    slot = TEMPLATES[piece["vnum"]][0]
    item_type = 5 if slot == "wield" else 9
    score, _ = server.gear_item_score(Obj(piece["affects"] + extra), item_type, slot,
                                      piece["values"], server.CLASS_WEIGHTS[piece["aim"]])
    return score


class SourceTests(unittest.TestCase):
    def test_drops_are_wired_where_wave_a_marked_them(self) -> None:
        dungeon = src("dungeon.c")
        death = body(dungeon, "void dungeon_death(")
        self.assertIn("dungeon_member_drops( run, f, role == DROLE_BOSS ? DLOOT_BOSS : DLOOT_MINI",
                      death)
        self.assertIn("dungeon_drop( receiver, receiver->level, fl->level, DLOOT_TRASH, victim, NULL );",
                      death)
        self.assertIn("dungeon_member_drops( run, f, DLOOT_VAULT, NULL, obj );",
                      body(dungeon, "static bool dungeon_make_floor("))
        # Each member's roll at their own level.
        self.assertIn("dungeon_drop( gch, gch->level,",
                      body(dungeon, "static void dungeon_member_drops("))
        self.assertIn("dungeon_loot_staff( ch, arg, argument )",
                      body(dungeon, "static bool dungeon_staff("))

    def test_pickup_binding_and_shops(self) -> None:
        act_obj = src("act_obj.c")
        get = body(act_obj, "void get_obj( CHAR_DATA *ch, OBJ_DATA *obj, OBJ_DATA *container )")
        self.assertLess(get.index("dungeon_loot_refused( ch, obj )"), get.index("obj_to_char( obj, ch );"))
        self.assertGreater(get.index("dungeon_loot_taken( ch, obj );"), get.index("obj_to_char( obj, ch );"))
        self.assertIn("dungeon_has_gems( obj )", body(act_obj, "void do_sell( CHAR_DATA *ch"))
        sac = body(act_obj, "void do_sacrifice( CHAR_DATA *ch")
        self.assertIn("dungeon_holds_personal( ch, obj )", sac)
        # A loose personal drop too (spilled by a corpse-consuming spell).
        self.assertLess(sac.index("dungeon_loot_refused( ch, obj )"), sac.index("extract_obj( obj )"))
        # Bound like Hyrule's: remove curse and corpse looting ask this.
        self.assertIn("dungeon_bound_object( obj )",
                      body(src("hyrule.c"), "bool hyrule_bound_object("))

    def test_enchanting_is_refused_and_never_touches_a_socket(self) -> None:
        magic = src("magic.c")
        for spell, guards in (("void spell_enchant_item(", 4), ("void spell_enchant_armor(", 2),
                              ("void spell_enchant_weapon(", 3)):
            with self.subTest(spell=spell):
                fn = body(magic, spell)
                refused = fn.index("dungeon_enchant_refused( ch, obj )")
                self.assertLess(refused, fn.index("result = number_percent();"))
                self.assertEqual(fn.count("gsn_socket"), guards)

    def test_commands_and_build(self) -> None:
        interp = src("interp.c")
        table = interp[re.search(r"cmd_table\s*\[\]\s*=", interp).start():]
        # Below staff's SOCKETS, so SOCK stays theirs; SOCKET typed whole
        # wins for them (whole_name_first).
        self.assertGreater(table.index('{ "socket",         do_socket,'), table.index('"sockets"'))
        first = interp[interp.index("whole_name_first[] ="):]
        self.assertIn('"socket"', first[:first.index("};")])
        self.assertIn('{ "unsocket",       do_unsocket,', table)
        cmake = (ROOT / "CMakeLists.txt").read_text()
        for name in ("src/dungeon_loot.c", "src/jeweler.c"):
            self.assertIn(name, cmake)
        # The socket skill is a row of its own, never index 0, and the table
        # still fits MAX_SKILL.
        const = re.sub(r"/\*.*?\*/", " ", src("const.c"), flags=re.S)
        start = const.index("skill_table     [MAX_SKILL]")
        rows = re.findall(r'\{\s*"([^"]+)",\s*\{', const[start:const.index("\n};", start)])
        self.assertIn("socket", rows)
        self.assertGreater(rows.index("socket"), 0)
        merc = src("merc.h")
        self.assertLessEqual(len(rows), int(re.search(r"#define MAX_SKILL\s+(\d+)", merc).group(1)))


class DataTests(unittest.TestCase):
    def test_weights_rows_are_the_gear_finders(self) -> None:
        text = (ROOT / "webadmin" / "server.py").read_text(encoding="utf-8")
        start = text.index("CLASS_WEIGHTS = {")
        ns: dict = {}
        exec(text[start:text.index("\n}\n", start) + 2], ns)
        names = {"str": "strength", "dex": "dexterity", "wis": "wisdom", "int": "intelligence",
                 "con": "constitution", "hp": "hit points", "saves": "save vs spell",
                 "mana": "mana", "hitroll": "hitroll", "damroll": "damroll"}
        for cls in CLASSES:
            row = re.search(r"^weights\.%s\s+(.*)$" % cls, tuning(), re.M).group(1).split()
            mine = {names[row[i]]: float(row[i + 1]) for i in range(0, len(row), 2)}
            self.assertEqual(mine, {k: float(v) for k, v in ns["CLASS_WEIGHTS"][cls].items()
                                    if k in names.values()}, cls)

    def test_aim_rows_follow_the_design(self) -> None:
        design = (ROOT / "wiki" / "dungeon-design.md").read_text(encoding="utf-8")
        table = design[design.index("| Class | Signature | Type weights"):]
        for cls in CLASSES:
            row = re.search(r"^\| %s \| \w+ \| ([^|]+)\|" % cls.capitalize(), table, re.M)
            want = dict((w.split()[0], float(w.split()[1])) for w in row.group(1).split(","))
            shipped = re.search(r"^aim\.gem\.%s\s+(.*?)\s+boss" % cls, tuning(), re.M).group(1).split()
            self.assertEqual({shipped[i]: float(shipped[i + 1]) for i in range(0, len(shipped), 2)},
                             want, cls)
        self.assertIn("aim.offclass        junk 10 common 10 magic 10 rare 10 epic 0 legendary 0",
                      tuning())
        self.assertIn("aim.base.monk       weapon 0 hands 60 arms 40", tuning())

    def test_name_pools(self) -> None:
        names = ROOT / "area" / "dungeon" / "names"
        legends = [line.split("|") for line in
                   (names / "legendary.dat").read_text(encoding="latin-1").splitlines()
                   if line and not line.startswith("#")]
        self.assertGreaterEqual(len(legends), 30)
        for name, slot, _lore in legends:
            self.assertLessEqual(len(name), 36, name)
        rare = (names / "rare.dat").read_text(encoding="latin-1")
        for slot in ("weapon", "head", "body", "hands", "feet", "finger", "neck", "shield",
                     "about", "legs", "arms", "waist", "wrist"):
            self.assertRegex(rare, r"(?m)^%s \w+" % slot)
        # No Blizzard names.
        text = " ".join(p.read_text(encoding="latin-1") for p in names.glob("*.dat"))
        for word in ("Azeroth", "Thunderfury", "Frostmourne", "Ashbringer", "Sulfuras"):
            self.assertNotIn(word, text)


def check_line(text: str) -> dict:
    m = re.search(r"Loot check: (\d+) pieces, (\d+) over their ceiling, (\d+) above their "
                  r"level, (\d+) bound aimed elsewhere, (\d+) monk weapons, (\d+) socket counts "
                  r"wrong, (\d+) levels off the offset", text)
    assert m, text
    keys = ("pieces", "over", "above", "bound", "monk", "sockets", "offset")
    return dict(zip(keys, map(int, m.groups())))


@unittest.skipIf(SKIP is not None, SKIP or "")
class CeilingTests(unittest.TestCase):
    """Every quality within its share, gems included, for every class at
    10, 30 and 50; loot.level_offset at zero lowers nothing and, set,
    lowers only junk to rare."""

    def test_the_game_checks_its_ceilings(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdlcstaff", Levl=70, Room=HALL)
            with mud.connect() as staff:
                login(staff, "Zdlcstaff", PW)
                said = staff.must("dungeon loot check 25", "Loot check:", timeout=300)
                got = check_line(said)
                self.assertEqual(got["pieces"], 6 * 3 * 6 * 25)
                self.assertEqual({k: v for k, v in got.items() if k != "pieces"},
                                 {"over": 0, "above": 0, "bound": 0, "monk": 0, "sockets": 0,
                                  "offset": 0}, said)
                legendary = re.search(r"legendary top 104\.0%: base at most +([\d.]+)%, with a "
                                      r"full set of gems at most +([\d.]+)%", said)
                self.assertTrue(legendary, said)
                self.assertLessEqual(float(legendary.group(2)), 104.0)
                self.assertGreater(float(legendary.group(2)), 96.0)
                # The offset, switched on: junk to rare a level or two low,
                # epics and legendaries at the member's own level.
                for quality, n in (("junk", 1), ("common", 1), ("magic", 2), ("rare", 2)):
                    staff.must(f"dungeon tune set loot.level_offset {quality} {n}", "Tuning now")
                said = staff.must("dungeon loot check 10", "Loot check:", timeout=300)
                got = check_line(said)
                self.assertEqual((got["over"], got["above"], got["bound"], got["offset"]),
                                 (0, 0, 0, 0), said)
                staff.must("dungeon tune reset loot.level_offset", "")

    @unittest.skipIf(SERVER_SKIP is not None, SERVER_SKIP or "")
    def test_the_gear_finder_agrees(self) -> None:
        """Saved pieces, scored by the Gear Finder itself: the piece alone
        and with every socket holding its class's signature stone stay
        within the quality's share of get_best_gear's best for the slot,
        and the game's own score of a piece is the finder's."""
        server.parser = server.load_area_parser(ROOT / "area")
        today = patch.object(server, "_gear_today", lambda: datetime.date(2026, 8, 15))
        today.start()
        self.addCleanup(today.stop)
        labels = {}
        for key, label in server.GEAR_FINDER_SLOTS:
            labels.setdefault(key, label)
        best: dict = {}
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdlgstaff", Levl=70, Room=HALL)
            with mud.connect() as staff:
                login(staff, "Zdlgstaff", PW)
                checked, seen = 0, set()
                for cls in CLASSES:
                    for level in (10, 30, 50):
                        for quality in QUALITIES:
                            for _ in range(2):
                                staff.must(f"dungeon loot {level} {quality} {cls}", "You make")
                    staff.must("save", "Saving")
                    saved = [p for p in pieces((mud.player_dir / "Zdlgstaff").read_text(
                        encoding="latin-1")) if p["serial"] not in seen]
                    self.assertEqual(len(saved), 36)
                    for piece in saved:
                        seen.add(piece["serial"])
                        with self.subTest(cls=cls, piece=piece["name"], level=piece["level"]):
                            self.assertEqual(piece["aim"], cls)
                            key = (cls, piece["level"])
                            if key not in best:
                                best[key] = asyncio.run(server.get_best_gear(
                                    class_name=cls, race_name="human", level=piece["level"],
                                    limit=1))
                            slot, place = TEMPLATES[piece["vnum"]]
                            top = best[key][labels[slot]][0]["score"]
                            gems = gem_affects(signature(cls), piece["level"], place) * piece["sockets"]
                            share = TOP[piece["quality"]] / 100.0
                            self.assertLessEqual(finder_score(piece, []), share * top + 1e-6)
                            self.assertLessEqual(finder_score(piece, gems), share * top + 1e-6)
                            if cls == "monk":
                                self.assertNotIn(piece["vnum"], (39820, 39821))
                            checked += 1
                    staff.sync("drop all")
                    staff.sync("purge")
                self.assertEqual(checked, 6 * 36)

                # The game's score is the finder's: one legendary at a time.
                for cls in ("warrior", "mage", "monk"):
                    staff.must(f"dungeon loot 40 legendary {cls}", "You make")
                    said = staff.must("dungeon loot score legendary", "score")
                    staff.must("save", "Saving")
                    piece = [p for p in pieces((mud.player_dir / "Zdlgstaff").read_text(
                        encoding="latin-1")) if p["serial"] not in seen][0]
                    seen.add(piece["serial"])
                    game = float(re.search(r"score (-?[\d.]+),", said).group(1))
                    self.assertAlmostEqual(game, finder_score(piece, []), places=1, msg=said)
                    staff.sync("drop all")
                    staff.sync("purge")


def floor_rooms(staff, run: str) -> tuple[str, str]:
    stat = staff.must("dungeon stat " + run, "Run #")
    m = re.search(r"Floor 1: level \d+, \d+ rooms \(entry (\d+), stairs (\d+)\)", stat)
    assert m, stat
    return m.group(1), m.group(2)


def floor_keyword(staff, piece: str, room: str) -> str:
    """A keyword that finds `piece` first on the floor of `room`, where
    staff stands, read from the server: STAT OBJ looks at the room before
    anything carried, as SACRIFICE does. The name's last word with its
    letters only was wrong for a hyphenated one -- "The Cold Crown of
    Mahn-Tor" is keyed "mahn-tor" (dl_keywords keeps hyphens), so
    "sacrifice mahntor" found nothing on the floor."""
    words = [w for w in (re.sub(r"[,']", "", w).lower() for w in piece.split())
             if w and w not in ("a", "an", "of", "the")]
    tried = []
    for word in reversed(words):
        said = staff.sync(f"stat obj {word}")
        names = re.search(r"Name\(s\): (.*)$", said, re.M)      # after the prompt
        if (names and word in names.group(1).split()
                and f"short description: {piece.lower()}" in said.lower()
                and re.search(rf"^In room: {room}\b", said, re.M)):
            return word
        tried.append(word)
    raise AssertionError(f"no keyword of {piece!r} finds it on the floor of {room} "
                         f"first (tried {tried})")


@unittest.skipIf(SKIP is not None, SKIP or "")
class DropTests(unittest.TestCase):
    """A guardian drops one piece a member, each its member's alone until
    taken; epics and legendaries bind on pickup and are made for their
    receiver, never a weapon for a monk, never above their level."""

    def test_personal_drops(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdldstaff", Levl=70, Room=HALL)
            make(mud, "Zdldwar", Levl=20, Room=HALL, Cla=3)
            make(mud, "Zdldmonk", Levl=18, Room=HALL, Cla=4)
            with mud.connect() as staff, mud.connect() as war, mud.connect() as monk:
                login(staff, "Zdldstaff", PW)
                login(war, "Zdldwar", PW)
                login(monk, "Zdldmonk", PW)
                staff.must("dungeon on", "OPEN")
                # Every guardian roll a legendary, and a gem each.
                for quality in ("junk", "common", "magic", "rare", "epic"):
                    staff.must(f"dungeon tune set tier.mini {quality} 0", "Tuning now")
                staff.must("dungeon tune set tier.mini legendary 100", "Tuning now")
                staff.must("dungeon tune set tier.mini gem 100", "Tuning now")
                monk.must("follow zdldwar", "")
                war.must("group zdldmonk", "")
                war.must("dungeon start", "Mind the stairs")
                run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
                entry, stairs = floor_rooms(staff, run)
                staff.sync(f"goto {entry}")
                staff.must("dungeon clear all", "slain")
                staff.sync(f"goto {HALL}")
                staff.sync(f"transfer zdldwar {stairs}")
                staff.sync(f"transfer zdldmonk {stairs}")
                got = war.sync("get all corpse")
                self.assertIn("was found for someone else; it is theirs to take.", got)
                self.assertIn("binds itself to you.", got)
                # Nobody sacrifices another member's drop away.
                self.assertIn("found for someone else; they take it first",
                              war.sync("sacrifice corpse all"))
                got = monk.sync("get all corpse")
                self.assertIn("binds itself to you.", got)
                self.assertNotIn("someone else", got)
                self.assertIn("You can't let go of", war.sync("drop legendary"))
                staff.sync(f"transfer zdldwar {HALL}")
                staff.sync(f"transfer zdldmonk {HALL}")
                war.must("save", "Saving")
                monk.must("save", "Saving")
                for name, cls, level in (("Zdldwar", "warrior", 20), ("Zdldmonk", "monk", 18)):
                    mine = [p for p in pieces((mud.player_dir / name).read_text(encoding="latin-1"))
                            if p["quality"] == "legendary"]
                    self.assertEqual(len(mine), 1, name)
                    piece = mine[0]
                    self.assertEqual(piece["aim"], cls)
                    self.assertEqual(piece["level"], level)
                    self.assertTrue(piece["extf"] & (1 << 7), "NODROP: bound")
                    if cls == "monk":
                        self.assertNotIn(piece["vnum"], (39820, 39821))
                    hist = (mud.player_dir / name).read_text(encoding="latin-1")
                    self.assertIn("Found by %s on floor 1 of" % name, hist)
                    self.assertRegex(hist, r"\(run %s\), \d{4}-\d\d-\d\d; serial \d+\." % run)
                # Gems for both, each its own.
                for name in ("Zdldwar", "Zdldmonk"):
                    text = (mud.player_dir / name).read_text(encoding="latin-1")
                    self.assertTrue(re.search(r"^Vnum 399[0-6]\d$", text, re.M), name)

    def test_spilled_personal_drop_is_its_owners_to_sacrifice(self) -> None:
        """A corpse-consuming spell (BUTCHER) spills a guardian's drops onto
        the floor. The finder may sacrifice theirs; nobody else may, by name
        or by number; ordinary things there still go as always."""
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdlsstaff", Levl=70, Room=HALL)
            make(mud, "Zdlswar", Levl=20, Room=HALL, Cla=3)
            make(mud, "Zdlsmonk", Levl=18, Room=HALL, Cla=4)
            with mud.connect() as staff, mud.connect() as war, mud.connect() as monk:
                login(staff, "Zdlsstaff", PW)
                login(war, "Zdlswar", PW)
                login(monk, "Zdlsmonk", PW)
                staff.must("dungeon on", "OPEN")
                for quality in ("junk", "common", "magic", "rare", "epic"):
                    staff.must(f"dungeon tune set tier.mini {quality} 0", "Tuning now")
                staff.must("dungeon tune set tier.mini legendary 100", "Tuning now")
                staff.must("dungeon tune set tier.mini gem 0", "Tuning now")
                monk.must("follow zdlswar", "")
                war.must("group zdlsmonk", "")
                war.must("dungeon start", "Mind the stairs")
                run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
                entry, stairs = floor_rooms(staff, run)
                staff.sync(f"goto {entry}")
                staff.must("dungeon clear all", "slain")
                staff.sync(f"goto {stairs}")
                staff.sync(f"transfer zdlswar {stairs}")
                staff.sync(f"transfer zdlsmonk {stairs}")
                staff.must("cast butcher corpse", "rusty cleaver")
                # The warrior takes his own from the floor; the monk's stays.
                got = war.sync("get all")
                self.assertIn("binds itself to you.", got)
                # (the reply's first line follows the prompt)
                m = re.search(r"^(?:<[^>\n]*>\s*)?(.+?) was found for someone else; "
                              r"it is theirs to take\.", got, re.M)
                self.assertIsNotNone(m, got)
                piece = m.group(1).strip()
                self.assertIn(piece, monk.sync("look"))
                word = floor_keyword(staff, piece, stairs)
                # Another member cannot sacrifice it, by name or by number.
                for line in (f"sacrifice {word}", f"sacrifice 1.{word}", f"junk {word}"):
                    got = war.sync(line)
                    self.assertIn("found for someone else", got, line)
                    self.assertNotIn("The Gods give you", got, line)
                self.assertIn(piece, monk.sync("look"))
                # Ordinary things on that floor still go.
                staff.must("load obj 601", "cleaver")
                staff.must("drop cleaver", "You drop")
                self.assertIn("The Gods give you", war.sync("sacrifice cleaver"))
                # Its finder may.
                got = monk.sync(f"sacrifice {word}")
                self.assertIn("The Gods give you", got)
                self.assertNotIn(piece, monk.sync("look"))


if __name__ == "__main__":
    unittest.main()
