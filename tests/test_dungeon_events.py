"""Random dungeons: encounters and events (src/dungeon_events.c, HELP
DUNGEON EVENTS).

Champion packs (one shared boss affix at lesser strength, cyan "(rare) "/
[Champion]/"(champion)"; two or three on a run's first floor, their blows
scaled by event.power champion_dmg), rare elites (a named leader with two
or three affixes and followers, yellow "(rare) "/[Elite]/"(elite)"), patrols that walk their floor,
ambushes that fire once, mimic and cursed chests, the treasure runner,
blessing shrines, corridor traps (DETECT TRAPS and SEARCH), the wandering
merchant, lore books and the challenge room; their tuning rows refused
when bad; their rows in the run's detail log; a collapse that takes every
one of them away.

Synthetic Z characters in disposable worlds on a frozen test clock.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, advance_until, create_character, login, \
    patch_player_file, room_of, skip_reason
from test_dungeon_rarity_lists import raw_sync

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
LO, HI = 40000, 59999
SLOT, FLOOR_ROOMS = 160, 30
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
TOUGH = {"HMV": "900 900 500 500 500 500", "HMVP": "900 500 500"}
CYAN, GOLD = "\x1b[36m", "\x1b[38;5;178m"   # the magic and rare colours
EARNED = "ACHIEVEMENT EARNED"
DIRS = ("north", "east", "south", "west")
BACK = {"north": "south", "south": "north", "east": "west", "west": "east"}
# Every event off, so a floor holds only what a test makes on it.
QUIET = ["event.floor champion 0", "event.floor elite 0", "event.floor patrol 0",
         "event.floor runner 0", "event.floor merchant 0", "event.floor challenge 0",
         "event.floor lore 0", "event.floor chest 0", "event.room ambush 0", "event.room trap 0"]
EVENT_ROWS = ["event.floor", "event.room", "event.size", "event.power", "event.timers",
              "event.reward", "event.shrine"]


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def make(mud, name: str, **fields) -> None:
    fields = {**TOUGH, **fields}
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def run_of(staff) -> str:
    found = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)
    assert found
    return found[-1]


def floor_of(text: str, n: int) -> dict:
    m = re.search(r"Floor %d: level (\d+), (\d+) rooms \(entry (\d+), stairs (\d+)\)" % n, text)
    assert m, text
    slot = int(re.search(r"slot (\d+)", text).group(1))
    lo = LO + slot * SLOT + (n - 1) * FLOOR_ROOMS
    return {"level": int(m.group(1)), "rooms": int(m.group(2)), "entry": int(m.group(3)),
            "stairs": int(m.group(4)), "lo": lo, "hi": lo + FLOOR_ROOMS - 1}


def events(staff) -> tuple[list[dict], str]:
    """DUNGEON EVENTS where staff stand: each group, and the whole text."""
    said = staff.must("dungeon events", "Events of run")
    groups = []
    for m in re.finditer(r"\[\s*(\d+)\] (\S+)\s+room (\d+), (\w+), (\d+) of (\d+) standing"
                         r"(?:, affixes (\S+))?, now in (\d+), clock (-?\d+)", said):
        groups.append({"id": int(m.group(1)), "kind": m.group(2), "room": int(m.group(3)),
                       "state": m.group(4), "standing": int(m.group(5)),
                       "made": int(m.group(6)), "affixes": m.group(7) or "",
                       "now": int(m.group(8)), "clock": int(m.group(9))})
    return groups, said


def of_kind(groups: list[dict], kind: str) -> list[dict]:
    return [g for g in groups if g["kind"] == kind]


def event_rows(mud, staff) -> list[str]:
    """The run detail files' event rows (a tick flushes them)."""
    advance(staff, ticks=1)
    rows = []
    for path in sorted((mud.root / "log" / "dungeons").rglob("*.tsv")):
        rows += [line for line in path.read_text(encoding="latin-1").splitlines()
                 if "\tevent\t" in line]
    return rows


def detail_rows(mud, kind: str) -> list[str]:
    rows = []
    for path in sorted((mud.root / "log" / "dungeons").rglob("*.tsv")):
        rows += [line for line in path.read_text(encoding="latin-1").splitlines()
                 if "\t%s\t" % kind in line]
    return rows


def exits(client) -> list[str]:
    found = re.findall(r"\[Exits:([^\]]*)\]", client.sync("look"))
    assert found
    return [w for w in found[-1].split() if w in DIRS]


def hp_of(staff, name: str) -> tuple[int, int]:
    m = re.search(r"Hp: (\d+)/(\d+)", staff.must(f"stat char {name}", "Hp:"))
    assert m
    return int(m.group(1)), int(m.group(2))


class SourceTests(unittest.TestCase):
    def test_floor_one_packs_are_smaller_and_lighter(self) -> None:
        # Owner, 2026-12-04: a floor-1 pack of three at full strength took a
        # well-geared level 51 thief from 93% to 24% in ten rounds.
        events_c = src("dungeon_events.c")
        pack = events_c[events_c.index("static void dev_make_pack("):]
        pack = pack[:pack.index("\n}\n")]
        self.assertIn("if ( fi->floor == 0 )", pack)
        self.assertIn("dev_size( fi, r, tu->s_champion_first, 0 )", pack)
        self.assertIn("dev_scale( pack[k], tu->champion_hp, tu->champion_dmg );", pack)
        shipped = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        self.assertIn(" champion_first 2 3 ", shipped)
        self.assertIn(" champion_dmg 0.85 ", shipped)
        label = events_c[events_c.index("const char *dungeon_event_list_name("):]
        self.assertIn('toc_strlcat( out, "(rare) ", size );', label[:label.index("\n}\n")])

    def test_ambushes_keep_off_the_start_and_shrink_for_one(self) -> None:
        """Owner, Dec 5, 2026: a solo level 51 thief met four ambushers
        four seconds into a run. No ambush within event.room ambush_near
        steps of the entry; one member inside meets event.size
        ambush_solo."""
        events_c = src("dungeon_events.c")
        made = events_c[events_c.index("void dungeon_events_floor_made("):]
        made = made[:made.index("\n}\n")]
        self.assertIn("dev_steps( &fi, dist );", made)
        self.assertIn("dist[i] > (int) tu->ambush_near", made)
        spring = events_c[events_c.index("static void dev_ambush("):]
        spring = spring[:spring.index("\n}\n")]
        self.assertIn("size = party <= 1 ? tu->s_ambush_solo : tu->s_ambush;", spring)
        tuning = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        self.assertIn("ambush_max 2 ambush_near 3 ", tuning)
        self.assertIn("ambush 2 4 ambush_solo 1 2 ", tuning)

    def test_builtin_rows_are_the_shipped_rows(self) -> None:
        events_c = src("dungeon_events.c")
        block = events_c[events_c.index("devent_builtin_rows[] ="):]
        block = block[:block.index(";")]
        builtin = re.findall(r'"(.*?)\\n"', block)
        shipped = [line for line in (ROOT / "area" / "dungeon" / "tuning.dat")
                   .read_text(encoding="latin-1").splitlines() if line.startswith("event.")]
        self.assertEqual(builtin, shipped)
        self.assertEqual([line.split()[0] for line in shipped], EVENT_ROWS)
        rows = [line for line in (ROOT / "area" / "dungeon" / "tuning.dat")
                .read_text(encoding="latin-1").splitlines()
                if line and not line.startswith("#") and not line.startswith("version")]
        cap = int(re.search(r"#define DTUNE_MAX_ROWS\s+(\d+)", src("dungeon_rules.h")).group(1))
        self.assertLessEqual(len(rows), cap, "DTUNE_MAX_ROWS")
        self.assertIn("#define DRNG_EVENTS   26u", src("dungeon_rules.h"))
        self.assertIn("#define DEVENT_STREAM  DRNG_EVENTS", src("dungeon_events.h"))

    def test_hooks_are_marked_single_calls(self) -> None:
        wanted = {
            "dungeon.c": ["dungeon_events_floor_made( run->id, f );",
                          "dungeon_events_floor_freed( run->id, f );",
                          "dungeon_events_death( victim, receiver, run->id, f );",
                          "dungeon_events_fight_round( ch );",
                          "dungeon_events_bless( gch, obj )",
                          "dungeon_events_status( ch );",
                          "dungeon_events_cleared( id, f );",
                          "dungeon_events_command( ch, arg, argument )",
                          "dungeon_events_tune_check( eff, err, errsz )",
                          "dungeon_events_boot();"],
            "dungeon_events.c": ["dungeon_renown_enable_elites();",
                                 "dungeon_renown_kill( who[i], DRENOWN_KILL_ELITE );"],
            "update.c": ["dungeon_events_round( );"],
            "act_move.c": ["dungeon_events_entered( ch );", "dungeon_events_open( ch, obj )",
                           "dungeon_events_search( ch, arg, chance )"],
            "magic2.c": ["dungeon_events_detect_traps( ch )"],
            "act_info.c": ["dungeon_event_list_name( ch, victim, victim->long_descr",
                           "dungeon_event_list_name( ch, victim, buf, tagged"],
            "fight.c": ["dungeon_event_harmless( ch )"],
            "goblin.c": ["dungeon_event_refuses_hold( ch, victim )"],
            "abilities_trick.c": ["dungeon_event_runner( rch )"],
            "dungeon_autotune.c": ["dungeon_events_tune_check( eff, err, sizeof(err) )"],
        }
        for name, calls in wanted.items():
            text = src(name)
            for call in calls:
                self.assertIn(call, text, name)
        self.assertEqual(src("goblin.c").count("dungeon_event_refuses_hold("), 2)
        self.assertIn("src/dungeon_events.c", (ROOT / "CMakeLists.txt").read_text())
        # Nothing here keeps a character or object past a call.
        state = src("dungeon_events.c")
        state = state[state.index("typedef struct dev_group"):state.index("static DEV_FLOOR dev_floors")]
        self.assertNotIn("CHAR_DATA", state)
        self.assertNotIn("OBJ_DATA", state)

    def test_templates_help_and_lore(self) -> None:
        are = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        mobs = are[are.index("#MOBILES"):are.index("#OBJECTS")]
        objs = are[are.index("#OBJECTS"):are.index("#ROOMS")]
        for vnum in (39870, 39871):
            self.assertIn("#%d\n" % vnum, mobs)
        for vnum in range(39870, 39876):
            self.assertIn("#%d\n" % vnum, objs)
        self.assertIn("#SHOPS\n39870 0 0 0 0 0 100 0 0 23", are)
        helps = are[:are.index("#MOBILES")]
        self.assertIn("0 'DUNGEON EVENTS'", helps)
        self.assertIn("DUNGEON EVENTS", helps[helps.index("0 DUNGEON DUNGEONS~"):helps.index("0 'DUNGEON EVENTS'")])
        self.assertIn("dungeon events", helps[helps.index("'DUNGEON STAFF'"):])
        # The three chests look alike: the mimic and the curse are a surprise.
        chests = [objs[objs.index("#%d\n" % v):objs.index("#%d\n" % (v + 1))] for v in (39870, 39871, 39872)]
        self.assertEqual(chests[0].split("\n", 1)[1], chests[1].split("\n", 1)[1])
        self.assertEqual(chests[0].split("\n", 1)[1], chests[2].split("\n", 1)[1])
        lore = (ROOT / "area" / "dungeon" / "lore.dat").read_text(encoding="latin-1")
        keys = re.findall(r"^#(\w+)$", lore, re.M)
        themes = [p.stem for p in (ROOT / "area" / "dungeon" / "themes").glob("*.dat")]
        for key in ["any"] + themes:
            self.assertIn(key, keys, "a lore page for %s" % key)
        self.assertTrue(all(len(line) < 76 for line in lore.splitlines()))

    def test_achievement_rows(self) -> None:
        ach = src("achievements.c")
        for key, title in (("champion-pack", "Feeling Blue"), ("rare-elite", "Known by Name"),
                           ("mimic", "Not a Chest"), ("treasure-runner", "Caught Red-Handed")):
            self.assertIn('{ "%s", "%s",' % (key, title), ach)
        merc = src("merc.h")
        enum = merc[merc.index("ACHIEVEMENT_EVENT_DUNGEON_FAST_HARD,"):merc.index("} achievement_event_type;")]
        for name in ("CHAMPIONS", "ELITE", "MIMIC", "RUNNER"):
            self.assertIn("ACHIEVEMENT_EVENT_DUNGEON_" + name, enum)


@unittest.skipIf(SKIP is not None, SKIP or "")
class RolledFloorTests(unittest.TestCase):
    """Every chance at 100: a floor holds each event; the bad rows refused;
    the champions' and the elite's tags in all three modes; a patrol walks
    only its floor; a collapse takes everything."""

    def test_a_floor_of_every_event(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdevstaff", Levl=70, Room=HALL)
            with mud.connect(timeout=120) as staff:
                login(staff, "Zdevstaff", PW)
                staff.must("dungeon on", "OPEN")
                before = staff.must("dungeon tune show", "Tuning")
                for bad, why in (("event.floor champion 101", "0 to 100, not 101"),
                                 ("event.size champion 5 3", "least is above its most"),
                                 ("event.power lesser nan", "not nan"),
                                 ("event.power elite_hp inf", "not inf"),
                                 ("event.timers runner 2.5", "a whole number"),
                                 ("event.room chest_mimic 80", "over 100"),
                                 ("event.floor champoin 5", "no field champoin"),
                                 ("event.size alarm 0 2", "1 to 8, not 0")):
                    said = staff.must("dungeon tune set " + bad, "Refused")
                    self.assertIn(why, said, bad)
                self.assertEqual(staff.must("dungeon tune show", "Tuning").split("\n")[0],
                                 before.split("\n")[0])
                # A shrine must be able to bless with something.
                for field in ("bless", "speed", "protection", "power"):
                    staff.must(f"dungeon tune set event.shrine {field} 0", "Tuning now")
                self.assertIn("no blessing has a weight",
                              staff.must("dungeon tune set event.shrine fortune 0", "Refused"))
                staff.must("dungeon tune reset event.shrine", "cleared")
                for field in ("champion", "elite", "patrol", "runner", "merchant", "challenge",
                              "lore", "chest"):
                    staff.must(f"dungeon tune set event.floor {field} 100", "Tuning now")
                staff.must("dungeon tune set event.room ambush 100", "Tuning now")
                staff.must("dungeon tune set event.room trap 100", "Tuning now")
                staff.must("dungeon seed 777", "seed 777")
                staff.must("dungeon start test 20", "Mind the stairs")
                run = run_of(staff)
                f1 = floor_of(staff.must(f"dungeon stat {run}", "Run #"), 1)
                groups, said = events(staff)
                kinds = {g["kind"] for g in groups}
                for kind in ("champion", "elite", "patrol", "runner", "merchant", "challenge",
                             "lore"):
                    self.assertIn(kind, kinds, said)
                self.assertTrue(kinds & {"chest", "mimic-chest", "cursed-chest"}, said)
                self.assertRegex(said, r"ambush room \d+")
                steps = [int(n) for n in re.findall(r"ambush room \d+, (-?\d+) steps in", said)]
                self.assertTrue(steps, said)
                self.assertTrue(all(n > 3 for n in steps), said)   # event.room ambush_near
                self.assertRegex(said, r"trap room \d+, (dart|fire|pit|alarm)")
                for g in groups:
                    self.assertTrue(f1["lo"] <= g["room"] <= f1["hi"], g)
                    self.assertNotIn(g["room"], (f1["entry"], f1["stairs"]), g)

                # The champions share one affix; the elite leads 2-4 more.
                pack = of_kind(groups, "champion")[0]
                # Floor 1's pack is the smaller one (event.size champion_first).
                self.assertTrue(2 <= pack["made"] <= 3, pack)
                self.assertEqual(len(pack["affixes"].split(",")), 1, pack)
                elite = of_kind(groups, "elite")[0]
                self.assertTrue(3 <= elite["made"] <= 5, elite)
                self.assertIn(len(elite["affixes"].split(",")), (2, 3), elite)
                staff.sync(f"goto {pack['room']}")
                shared = set()
                for n in range(1, pack["made"] + 1):
                    look = staff.must(f"look {n}.champion", "champion pack")
                    shared.add(re.search(r"sharing one power: ([^.]+)\.", look).group(1))
                self.assertEqual(len(shared), 1, shared)
                staff.must("color on", "")
                on = raw_sync(staff, "look")
                self.assertIn(CYAN + "(rare) A champion ", on)
                staff.must("color off", "")
                off = raw_sync(staff, "look")
                self.assertNotIn("\x1b[", off)
                self.assertIn("[Champion] A champion ", off)
                staff.must("screenreader", "")
                sr = raw_sync(staff, "look")
                self.assertRegex(sr, r"A champion [^\n]* stands here with its pack \(champion\)\.")
                self.assertNotIn("[Champion]", sr)
                staff.must("screenreader", "")
                staff.sync(f"goto {elite['room']}")
                off = staff.sync("look")
                self.assertRegex(off, r"\[Elite\] [A-Z][a-z]+ the [A-Z][\w-]+, a rare .+, leads a "
                                      r"band here\.")
                self.assertEqual(off.count("follows its leader here"), elite["made"] - 1, off)
                staff.must("color on", "")
                self.assertIn(GOLD + "(rare) ", raw_sync(staff, "look"))

                # The patrol walks, a step at a time, only on its floor.
                staff.sync(f"goto {f1['entry']}")
                patrol = of_kind(groups, "patrol")[0]
                seen = {patrol["now"]}
                for _ in range(10):
                    advance(staff, rounds=4)
                    now = of_kind(events(staff)[0], "patrol")[0]
                    self.assertEqual(now["standing"], patrol["made"])
                    seen.add(now["now"])
                self.assertGreater(len(seen), 1, "the patrol never moved")
                for room in seen:
                    self.assertTrue(f1["lo"] <= room <= f1["hi"], seen)
                    self.assertNotIn(room, (f1["entry"], f1["stairs"]), seen)

                rows = event_rows(mud, staff)
                for kind in ("champion", "elite", "patrol", "runner", "merchant", "challenge",
                             "lore", "rooms"):
                    self.assertTrue([r for r in rows if "kind=%s " % kind in r], kind)
                self.assertTrue([r for r in detail_rows(mud, "mob") if "role=trash" in r])

                # A collapse takes every event's creature and object away.
                self.assertRegex(staff.sync("mwhere hoard"), r"\[\s*[45]\d{4}\]")
                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")
                self.assertNotRegex(staff.sync("mwhere hoard"), r"\[\s*[45]\d{4}\]")
                for vnum in range(39870, 39876):
                    self.assertNotRegex(staff.sync(f"owhere {vnum}"), r"\[%d\]" % vnum)
                self.assertNotRegex(staff.sync("mwhere pedlar"), r"\[\s*[45]\d{4}\]")
                staff.must("dungeon list", "Dungeons are")


@unittest.skipIf(SKIP is not None, SKIP or "")
class EncounterTests(unittest.TestCase):
    """A mortal's run with no events rolled; staff make each one beside
    the mortal and watch it behave."""

    def test_each_event_with_a_mortal(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdevboss", Levl=70, Room=HALL)
            make(mud, "Zdevmort", Levl=20, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zdevboss", PW)
                login(mort, "Zdevmort", PW)
                staff.must("dungeon on", "OPEN")
                for line in QUIET:
                    staff.must("dungeon tune set " + line, "Tuning now")
                staff.must("dungeon tune set event.timers runner 4", "Tuning now")
                staff.must("dungeon tune set event.timers wave 2", "Tuning now")
                staff.must("dungeon tune set event.timers challenge 2", "Tuning now")
                staff.must("dungeon tune set event.timers merchant 3", "Tuning now")
                staff.must("dungeon tune set event.room trap_damage 50", "Tuning now")
                # No vaults, shrines or trapped corridors: the room beside
                # the entry is an ordinary one.
                staff.must("dungeon tune set features vaults 0 0", "Tuning now")
                staff.must("dungeon tune set features traps 0 0", "Tuning now")
                staff.must("dungeon tune set features shrine 0", "Tuning now")
                mort.must("color off", "")
                mort.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                f1 = floor_of(staff.must(f"dungeon stat {run}", "Run #"), 1)
                entry = f1["entry"]
                self.assertEqual(room_of(staff, "Zdevmort"), entry)
                staff.must("holylight", "")
                staff.sync(f"goto {entry}")
                staff.must("dungeon clear", "slain")
                staff.must("set skill zdevboss 'detect traps' 100", "")
                staff.must("set skill zdevboss search 100", "")
                groups, said = events(staff)
                self.assertEqual(groups, [], said)
                self.assertNotIn("ambush room", said)
                way = exits(staff)[0]
                staff.sync(way)
                beside = room_of(staff, "Zdevboss")
                self.assertTrue(f1["lo"] <= beside <= f1["hi"])

                # An ambush room, but alone in a Normal run nothing drops on
                # them (owner, Dec 6, 2026: "maybe no ambushes unless in a
                # group?"), and the room is spent.
                staff.must("dungeon event ambush", "Done")
                self.assertIn(f"ambush room {beside}", events(staff)[1])
                staff.sync(f"goto {HALL}")
                said = mort.sync(way)
                self.assertNotIn("An ambush!", said)
                staff.sync(f"goto {beside}")
                groups, said = events(staff)
                self.assertEqual(of_kind(groups, "ambush"), [], said)
                self.assertNotIn("ambush room", said)
                mort.sync(BACK[way])
                staff.must("restore zdevmort", "restored")

                # A fire trap and a pit, each a share of the hit points, never
                # below 30%; DETECT TRAPS warns of a dart trap; SEARCH
                # disarms an alarm.
                staff.sync(f"goto {beside}")
                staff.must("dungeon event trap fire", "Done")
                staff.sync(f"goto {entry}")
                staff.must("dungeon event trap pit", "Done")
                staff.sync(f"goto {HALL}")
                self.assertEqual(hp_of(staff, "Zdevmort"), (900, 900))
                self.assertIn("fire roars up around you", mort.sync(way))
                self.assertEqual(hp_of(staff, "Zdevmort"), (450, 900))
                self.assertIn("into a pit", mort.sync(BACK[way]))
                self.assertEqual(hp_of(staff, "Zdevmort"), (270, 900))
                staff.must("restore zdevmort", "restored")
                staff.sync(f"goto {beside}")
                staff.must("dungeon event trap dart", "Done")
                staff.sync(f"goto {entry}")
                for _ in range(5):
                    said = staff.sync("cast 'detect traps'")
                    if "trap in the way" in said:
                        break
                self.assertIn(f"There is a dart trap in the way {way}!", said)
                staff.sync(f"goto {HALL}")
                said = mort.sync(way)
                self.assertIn("around the dart trap you were warned of", said)
                self.assertEqual(hp_of(staff, "Zdevmort"), (900, 900))
                staff.sync(f"goto {entry}")
                staff.must("dungeon event trap alarm", "Done")
                staff.sync(f"goto {beside}")
                for _ in range(20):
                    said = staff.sync(f"search {BACK[way]}")
                    if "disarm it" in said:
                        break
                self.assertIn("You find an alarm trap that way and disarm it.", said)
                self.assertNotIn("trap room", events(staff)[1])
                staff.sync(f"goto {HALL}")
                said = mort.sync(BACK[way])
                self.assertNotIn("alarm bell", said)
                staff.sync(f"goto {beside}")
                staff.must("dungeon event trap alarm", "Done")
                staff.sync(f"goto {HALL}")
                self.assertIn("an alarm bell clangs", mort.sync(way))
                staff.sync(f"goto {beside}")
                # Alone on floor 1 of a Normal run, an alarm brings one
                # (event.size solo; owner, Dec 6, 2026).
                self.assertEqual(of_kind(events(staff)[0], "alarm")[0]["standing"], 1)
                staff.must("dungeon clear", "slain")
                mort.sync(BACK[way])
                staff.must("restore zdevmort", "restored")

                # The treasure runner: seen, it squeals; struck, it bolts; it
                # never strikes back; it is gone in four rounds.
                staff.sync(f"goto {entry}")
                staff.must("dungeon event runner", "Done")
                staff.sync(f"goto {HALL}")
                mark = len(mort.transcript)
                mort.heard(mark)
                mark = len(mort.transcript)
                advance(staff, rounds=1)
                self.assertIn("squeals and clutches its sack", mort.heard(mark))
                mort.sync("kill runner")
                said = advance_until(staff, mort, "bolts", limit=1, since=mark)
                self.assertNotRegex(said, r"hoard-runner('s)? \w+ (hits|misses|scratches) you")
                advance(staff, rounds=4)
                staff.sync(f"goto {entry}")
                self.assertEqual(of_kind(events(staff)[0], "runner")[0]["state"], "gone")
                staff.sync(f"goto {HALL}")
                self.assertEqual(hp_of(staff, "Zdevmort"), (900, 900))

                # A cursed chest whose wave outlasts its rounds crumbles; a
                # challenge not met goes dark with no prize.
                staff.sync(f"goto {beside}")
                staff.must("dungeon event cursed", "Done")
                staff.must("dungeon event challenge", "Done")
                staff.sync(f"goto {HALL}")
                mort.sync(way)
                said = mort.sync("open chest")
                self.assertIn("A curse lies on an old chest", said)
                self.assertIn("Slay them within 2 rounds", said)
                self.assertIn("The curse holds an old chest shut", mort.sync("open chest"))
                mark = len(mort.transcript)
                advance(staff, rounds=2)
                self.assertIn("the chest crumbles to dust", mort.heard(mark))
                self.assertNotIn("old chest", mort.sync("look"))
                staff.sync(f"goto {beside}")
                staff.must("dungeon clear", "slain")
                staff.sync(f"goto {HALL}")
                said = mort.sync("dungeon challenge")
                self.assertRegex(said, r"(\d) challengers rise from the stone: slay them all "
                                       r"within 2 rounds")
                self.assertIn("The challenge is on", mort.sync("dungeon challenge"))
                self.assertIn("The runes' challenge:", mort.sync("dungeon"))
                mark = len(mort.transcript)
                advance(staff, rounds=2)
                self.assertIn("The runes gutter and go dark", mort.heard(mark))
                self.assertNotIn("rune-carved chest", mort.sync("look"))
                self.assertIn("challenge was failed", mort.sync("dungeon challenge"))
                staff.must("restore zdevmort", "restored")

                # The merchant: seen, he speaks; LIST and BUY; nobody harms
                # him; he leaves after his rounds.
                staff.sync(f"goto {beside}")
                staff.must("dungeon event merchant", "Done")
                staff.must("set char zdevmort gold 5000", "")
                staff.sync(f"goto {HALL}")
                mark = len(mort.transcript)
                advance(staff, rounds=1)
                self.assertIn("Wares for the brave", mort.heard(mark))
                listing = mort.must("list", "healing draught")
                self.assertRegex(listing, r"healing draught")
                self.assertIn("You buy", mort.sync("buy draught"))
                self.assertIn("draught", mort.sync("inventory"))
                # A shopkeeper: is_safe and is_safe_spell refuse every attack.
                self.assertIn("The shopkeeper wouldn't like that", mort.sync("kill merchant"))
                mark = len(mort.transcript)
                advance(staff, rounds=3)
                self.assertIn("slips away into the dark", mort.heard(mark))

                # A lore book.
                staff.sync(f"goto {beside}")
                staff.must("dungeon event lore", "Done")
                staff.sync(f"goto {HALL}")
                page = mort.sync("read book")
                lore = (ROOT / "area" / "dungeon" / "lore.dat").read_text(encoding="latin-1")
                lines = [line.strip() for line in lore.splitlines()
                         if len(line.strip()) > 30 and not line.startswith("#")]
                self.assertTrue(any(line in page for line in lines), page)
                # Its margin: who holds the way on, and the first step to it
                # (owner, Dec 3, 2026: "make them have a hint or something").
                self.assertIn("Scrawled in the margin, in a hurried hand:", page)
                self.assertRegex(page, r'"[^"]+ (holds the stair down|waits)[^"]*"')

                # Shrines: speed once; fortune, and coin on a kill.
                staff.sync(f"goto {beside}")
                staff.must("dungeon event shrine speed", "Done")
                staff.sync(f"goto {HALL}")
                self.assertIn("you move faster", mort.sync("dungeon shrine"))
                self.assertIn("haste", mort.sync("affects"))
                self.assertIn("blessing is spent", mort.sync("dungeon shrine"))
                mort.sync(BACK[way])
                staff.sync(f"goto {entry}")
                staff.must("dungeon event shrine fortune", "Done")
                staff.sync(f"goto {HALL}")
                # The entry's warding shrine first (Dec 6, 2026), then this one.
                self.assertIn("The ward will hold", mort.sync("dungeon shrine"))
                self.assertIn("fortune favours your kills", mort.sync("dungeon shrine"))
                self.assertIn("Fortune favours your kills for about 10 more minutes",
                              mort.sync("dungeon"))

                # The mortal made sure to live and hit (none of it changes
                # what is tested).
                staff.must("set char zdevmort hp 30000", "Hit Points")
                staff.must("restore zdevmort", "restored")
                staff.must("set char zdevmort hitroll 100", "hitroll set to 100")
                staff.must("set char zdevmort damroll 50", "damroll set to 50")
                staff.must("set skill zdevmort 'hand to hand' 100", "100")

                # A mimic: OPEN wakes it; slain, it pays a vault's piece.
                staff.sync(f"goto {entry}")
                staff.must("dungeon event mimic", "Done")
                staff.sync(f"goto {HALL}")
                mark = len(mort.transcript)
                said = mort.sync("open chest")
                self.assertIn("it is a mimic!", said)
                staff.sync(f"goto {entry}")
                staff.must("set char mimic hp 1", "Hit Points")
                staff.must("restore mimic", "restored.")
                staff.must("set char mimic ac 2000", "armour set to 2000")
                staff.sync(f"goto {HALL}")
                said = advance_until(staff, mort, "Not a Chest", limit=20, since=mark)
                self.assertIn(EARNED, said)
                # A vault's roll for its killer (its corpse may be autolooted
                # or torn apart: the find is named as it lands).
                self.assertIn("Found for you", said)

                # A champion pack, every one slain with the mortal there.
                staff.sync(f"goto {entry}")
                staff.must("dungeon event champion vampiric", "Done")
                pack = of_kind(events(staff)[0], "champion")[0]
                self.assertEqual(pack["affixes"], "vampiric")
                for n in range(1, pack["made"] + 1):
                    self.assertIn("sharing one power: Vampiric",
                                  staff.must(f"look {n}.champion", "champion pack"))
                # Fighting the mortal already: the fight line keeps the tag.
                self.assertIn("[Champion] A champion", mort.sync("look"))
                mark = len(mort.transcript)
                for _ in range(pack["made"]):
                    staff.sync("slay champion")
                said = mort.heard(mark)
                self.assertIn("Feeling Blue", said)
                self.assertEqual(said.count("Feeling Blue"), 1)

                # A rare elite: named, tagged, and the mortal in at its death.
                staff.must("dungeon event elite", "Done")
                self.assertRegex(mort.sync("look"), r"\[Elite\] [A-Z]\w+ the ")
                mark = len(mort.transcript)
                staff.sync("slay elite")
                self.assertIn("Known by Name", mort.heard(mark))
                staff.must("dungeon clear", "slain")

                # The runner caught: its sack bursts.
                staff.must("dungeon event runner", "Done")
                mark = len(mort.transcript)
                staff.sync("slay runner")
                said = mort.heard(mark)
                self.assertIn("sack bursts", said)
                self.assertIn("Caught Red-Handed", said)

                # A cursed chest whose wave falls in time opens with a find
                # for the mortal; a challenge met gives a prize chest.
                staff.must("dungeon event cursed", "Done")
                mort.must("open chest", "A curse lies on")
                mark = len(mort.transcript)
                staff.must("dungeon clear", "slain")
                said = mort.heard(mark)
                self.assertIn("The curse breaks", said)
                self.assertIn("Found for you", said)
                staff.must("dungeon event challenge", "Done")
                mort.must("dungeon challenge", "challengers rise")
                mark = len(mort.transcript)
                staff.must("dungeon clear", "slain")
                said = mort.heard(mark)
                self.assertIn("the challenge is won", said)
                self.assertIn("Found for you", said)
                self.assertIn("rune-carved chest", mort.sync("look"))
                self.assertIn("challenge is won", mort.sync("dungeon challenge"))

                rows = event_rows(mud, staff)
                # Alone in Normal no ambush sprang, and none is logged.
                self.assertFalse([r for r in rows if "kind=ambush " in r], rows)
                for want in ("kind=trap action=sprung trap=fire",
                             "kind=trap action=sprung trap=pit", "kind=trap action=avoided how=detect",
                             "kind=trap action=disarmed trap=alarm", "kind=trap action=sprung trap=alarm",
                             "kind=runner action=seen", "kind=runner action=fled",
                             "kind=runner action=escaped", "kind=runner action=slain",
                             "kind=cursed-chest action=wave", "kind=cursed-chest action=lost",
                             "kind=cursed-chest action=won", "kind=challenge action=started",
                             "kind=challenge action=lost", "kind=challenge action=won",
                             "kind=merchant action=seen", "kind=merchant action=left",
                             "kind=mimic action=woke", "kind=mimic action=slain",
                             "kind=fortune action=coin", "kind=champion action=slain",
                             "kind=elite action=slain"):
                    self.assertTrue([r for r in rows if want in r], want)
                self.assertTrue(detail_rows(mud, "loot"), "drops are logged")
                self.assertNotIn("Zdev", "\n".join(rows))
                shrine = [r for r in detail_rows(mud, "shrine")]
                self.assertTrue([r for r in shrine if "blessing=speed" in r], shrine)
                self.assertTrue([r for r in shrine if "blessing=fortune" in r], shrine)

                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")
                self.assertEqual(room_of(staff, "Zdevmort"), HALL)


if __name__ == "__main__":
    unittest.main()
