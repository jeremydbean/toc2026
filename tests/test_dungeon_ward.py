"""Why players kept dying in Normal dungeons, and the warding shrine
(owner, Dec 6, 2026).

Every death in Normal since Dec 3 was to two or three creatures at once: a
level 14 monk to a pair of ambushers and the creature already in the room,
then to a patrol of three that followed him through three flights; a level
51 thief barely lived through four ambushers in his first seconds. The
creatures' curve had them striking 1.5 times the world's typical blow at
level 10 and 2.5 times it at 50 (on 0.55 of its hit points), so one at a
time they were about a world creature's worth, but any group hit two and
three times as hard as anything a player had met at that level. The
owner: "Just figure out why people keep dying so bad and fix that.  Let's
just add haste and sanc to the shrine at the beginning and make sure people
see it."

- Normal's ordinary creatures (an event's too: they are made the same way)
  strike at most the world's typical blow at their level
  (dummy_typical_blow: the median of the dice and bonus of every mobile
  within a level), times the party and gear multiplier. Hard, Nightmare,
  guardians and bosses keep the curve (but see below).
- A warding shrine stands in each Normal floor's entry: DUNGEON SHRINE
  gives haste and sanctuary for an hour (60 ticks; it was 30, and ran out
  before most floors' guardian), once a floor for each member,
  and a bright line says so to every member who arrives there without it.
  Hard and Nightmare floors have none.

Then (owner, same day: "we just need ot make sure the entry level normal
dungeon is completable by the players who have tried thusfar"): no boss had
ever been killed. In the test world a warded level 14 monk with a player's
damage fell to a 1,224 hit point boss striking 31 at a third of its life.
A Normal boss now has 0.4 of the tuning's hit points (2.4 times a world
creature's; the guardian has 2), its guardians and boss strike at most
1.15 times the world's typical blow, and its boss has no affix below
level 20 and one at most from it. Warded, that monk then won five fights
in five with a third to a half of his life left. Hard and Nightmare keep
all of it.

Live tests boot a disposable world on a frozen test clock with synthetic Z
characters.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zward1234"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1", "TOC_NO_DUNGEON_HERMIE": "1"}
NOTICE = "A warding shrine stands here."


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, head: str) -> str:
    start = text.index(head)
    return text[start:text.index("\n}\n", start)]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def trash_blows(mud, staff) -> list[tuple[int, int]]:
    """(level, dmg) of every ordinary creature made so far (a tick flushes
    the run detail files)."""
    advance(staff, ticks=1)
    found = []
    for path in sorted((mud.root / "log" / "dungeons").rglob("*.tsv")):
        for line in path.read_text(encoding="latin-1").splitlines():
            m = re.search(r"\tmob\t.*role=trash look=\d+ level=(\d+) hp=\d+ dmg=(\d+)", line)
            if m:
                found.append((int(m.group(1)), int(m.group(2))))
    return found


class SourceTests(unittest.TestCase):
    def test_normal_trash_is_held_to_the_worlds_blow(self) -> None:
        made = body(src("dungeon.c"), "static CHAR_DATA *dungeon_mob_new(")
        self.assertIn("role == DROLE_TRASH && normal", made)
        self.assertIn("normal = !run->hard && dungeon_run_tier( run->id ) == 0;", made)
        self.assertIn("dummy_typical_blow( level ) * DUNGEON_TRASH_WORLD_BLOW * dmg_mult", made)
        # Capped before the dice and damroll are set from it.
        self.assertLess(made.index("dummy_typical_blow"), made.index("mob->damroll ="))
        blow = body(src("dummy.c"), "long dummy_typical_blow(")
        self.assertIn("proto->level < level - 1 || proto->level > level + 1", blow)
        self.assertIn("qsort", blow)

    def test_the_ward_is_normals_and_a_fixture(self) -> None:
        dungeon = src("dungeon.c")
        self.assertRegex(dungeon, r"case DFEAT_ENTRY:\s*/\*[^*]*(\*[^/][^*]*)*\*/\s*if \( !run->hard "
                                  r"&& dungeon_run_tier\( run->id \) == 0 && f != DUNGEON_BONUS_FLOOR")
        self.assertIn("|| vnum == OBJ_VNUM_DUNGEON_WARD", body(dungeon, "bool dungeon_is_fixture("))
        self.assertIn("dungeon_ward_notice( ch );", body(src("act_move.c"), "void move_char("))
        are = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        self.assertIn("#39809\nshrine warding ward white stone~\na warding shrine~", are)


class SoloSourceTests(unittest.TestCase):
    """Owner, Dec 6, 2026: "maybe no ambushes unless in a group?", "or
    ambushes can happen in hard or nightmare", "the 2 creatures that attack
    you at the same time should only start appearing on floor 4"."""

    def test_normal_alone_meets_no_ambush(self) -> None:
        ev = src("dungeon_events.c")
        solo = body(ev, "static bool dev_solo_normal(")
        self.assertIn("!fi->hard && !fi->test && dungeon_run_tier( fi->run_id ) == 0", solo)
        self.assertIn("dungeon_event_members( fi->run_id, who, DUNGEON_MAX_PARTY ) <= 1", solo)
        self.assertIn("dist[i] > (int) tu->ambush_near && !solo", ev)
        ambush = body(ev, "static void dev_ambush(")
        self.assertLess(ambush.index("if ( dev_solo_normal( fi ) )"),
                        ambush.index("dev_group_new( df, DEV_AMBUSH, idx )"))

    def test_groups_are_one_until_floor_four(self) -> None:
        ev = src("dungeon_events.c")
        self.assertIn("#define DEV_SOLO_PAIR_FLOOR     4", ev)
        size = body(ev, "static int dev_size(")
        self.assertIn("fi->floor + 1 >= DEV_SOLO_PAIR_FLOOR ? tu->s_solo[1] : tu->s_solo[0]", size)
        for row in ("tu->s_champion_first, 0", "tu->s_champion, 0", "tu->s_elite, 1",
                    "tu->s_patrol, 0", "tu->s_alarm, 0"):
            self.assertIn(f"dev_size( fi, ", ev)
            self.assertIn(row + " )", ev)
        tuning = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        self.assertIn("ambush_solo 1 2 solo 1 2 ", tuning)

    def test_one_strikes_at_a_time_until_floor_four(self) -> None:
        dungeon = src("dungeon.c")
        self.assertIn("#define DUNGEON_SOLO_PAIR_FLOOR     4", dungeon)
        wait = body(dungeon, "bool dungeon_waits_turn(")
        for need in ("run->hard || run->test || dungeon_run_tier( run->id ) != 0", "dungeon_party_size( run ) > 1",
                     "foe == ch", "f + 1 < DUNGEON_SOLO_PAIR_FLOOR"):
            self.assertIn(need, wait)
        hit = body(src("fight.c"), "void multi_hit(")
        self.assertIn("if ( dungeon_waits_turn( ch, victim ) )\n\treturn;", hit)


@unittest.skipIf(SKIP, SKIP)
class BlowLiveTests(unittest.TestCase):
    def _run(self, level: int, hard: bool) -> list[tuple[int, int]]:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zwardstaff", Levl=70, Room=HALL)
            make(mud, "Zwardmort", Levl=level, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zwardstaff", PW)
                login(mort, "Zwardmort", PW)
                for c in (staff, mort):
                    c.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                mort.must("dungeon start hard" if hard else "dungeon start", "Mind the stairs")
                blows = trash_blows(mud, staff)
                self.assertGreater(len(blows), 5, blows)
                return blows

    def test_normal_strikes_like_the_world_and_hard_keeps_the_curve(self) -> None:
        # Level 51: the curve's trash struck about 108; the world's level
        # 47-51 creatures strike about 40-53.
        normal = self._run(51, hard=False)
        self.assertLessEqual(max(d for _, d in normal), 70, normal)
        hard = self._run(51, hard=True)
        self.assertGreaterEqual(min(d for _, d in hard), 95, hard)

    def test_a_low_level_run_keeps_its_blows(self) -> None:
        # Level 14: the curve's trash (11-17) already strikes about as the
        # world's level 10-14 creatures do (as loaded, damroll at least 3/4
        # of the level: 13-18), so the cap leaves it be.
        normal = self._run(14, hard=False)
        curve = {10: 11, 11: 13, 12: 14, 13: 15, 14: 17}     # as before, level by level
        for level, dmg in normal:
            self.assertEqual(dmg, curve[level], normal)


class BossSourceTests(unittest.TestCase):
    def test_normal_bosses_and_guardians_are_eased(self) -> None:
        dungeon = src("dungeon.c")
        self.assertIn("#define DUNGEON_NORMAL_BIG_BLOW     1.15", dungeon)
        self.assertIn("#define DUNGEON_NORMAL_BOSS_HP      0.4", dungeon)
        self.assertIn("#define DUNGEON_WARD_TICKS          60", dungeon)
        made = body(dungeon, "static CHAR_DATA *dungeon_mob_new(")
        self.assertIn("normal = !run->hard && dungeon_run_tier( run->id ) == 0;", made)
        self.assertIn("if ( role == DROLE_BOSS && normal )\n        scale *= DUNGEON_NORMAL_BOSS_HP;", made)
        self.assertIn("( role == DROLE_MINI || role == DROLE_BOSS ) && normal", made)
        self.assertLess(made.index("DUNGEON_NORMAL_BIG_BLOW"), made.index("mob->damroll ="))
        self.assertIn("run->naffix = foe < DUNGEON_NORMAL_AFFIX_LEVEL ? 0 : UMIN( run->naffix, 1 );",
                      dungeon)


@unittest.skipIf(SKIP, SKIP)
class BossLiveTests(unittest.TestCase):
    """A one-floor run at level 51 (its boss made with the first floor)."""

    def _big(self, level: int, hard: bool) -> dict[str, dict[str, str]]:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zwardstaff", Levl=70, Room=HALL)
            make(mud, "Zwardmort", Levl=level, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zwardstaff", PW)
                login(mort, "Zwardmort", PW)
                for c in (staff, mort):
                    c.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                staff.must("dungeon tune set floors normal 1", "Tuning now")
                staff.must("dungeon tune set floors hard 1", "Tuning now")
                mort.must("dungeon start hard" if hard else "dungeon start", "Mind the stairs")
                advance(staff, ticks=1)
                found: dict[str, dict[str, str]] = {}
                for path in sorted((mud.root / "log" / "dungeons").rglob("*.tsv")):
                    for line in path.read_text(encoding="latin-1").splitlines():
                        m = re.search(r"\tmob\t.*role=(mini|boss) (.*)", line)
                        if m:
                            found[m.group(1)] = dict(kv.split("=", 1) for kv in m.group(2).split())
                self.assertEqual(set(found), {"mini", "boss"}, found)
                return found

    def test_a_normal_boss_can_be_beaten_and_hard_keeps_its_own(self) -> None:
        normal = self._big(51, hard=False)
        hard = self._big(51, hard=True)
        # Hard: 6 times a creature's hit points (times 1.1 alone), the curve's
        # blow, three affixes from level 40.
        self.assertGreaterEqual(int(hard["boss"]["dmg"]), 150, hard)
        self.assertEqual(len(hard["boss"]["affixes"].split(",")), 3, hard)
        # Normal: 2.4 times (the guardian's 1.75), the world's blow and a
        # little, one affix at most.
        boss, mini = normal["boss"], normal["mini"]
        self.assertAlmostEqual(int(boss["hp"]) / int(mini["hp"]), 2.4 / 1.75, delta=0.02)
        # 6 / 2.4 x 1.1 is 2.75; affixes and the seed move it a little.
        self.assertLess(int(boss["hp"]) * 2.3, int(hard["boss"]["hp"]), (normal, hard))
        # The seed comes from number_range, so a change that draws one more
        # random number can roll "strong" (affix.strong dmg 1.3, the boss's
        # blow only): allow for it rather than for one lucky seed.
        limit = 70 * (1.3 if "strong" in boss["affixes"].split(",") else 1)
        self.assertLessEqual(int(boss["dmg"]), limit, normal)
        self.assertLessEqual(int(mini["dmg"]), 70, normal)
        self.assertNotIn(",", boss["affixes"], normal)

    def test_no_affix_below_level_twenty(self) -> None:
        normal = self._big(14, hard=False)
        self.assertEqual(normal["boss"]["affixes"], "-", normal)


@unittest.skipIf(SKIP, SKIP)
class WardLiveTests(unittest.TestCase):
    def test_haste_and_sanctuary_once_a_floor_and_told_on_arrival(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zwardstaff", Levl=70, Room=HALL)
            make(mud, "Zwardmort", Levl=20, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zwardstaff", PW)
                login(mort, "Zwardmort", PW)
                for c in (staff, mort):
                    c.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                mark = len(mort.transcript)
                mort.must("dungeon start", "Mind the stairs")
                staff.must("dungeon clear", "")         # nothing fights them meanwhile
                said = " ".join(mort.heard(mark).split())
                self.assertIn(NOTICE, said)
                self.assertIn("DUNGEON SHRINE", said)
                look = " ".join(mort.must("look", "warding shrine").split())
                self.assertIn("A warding shrine burns white by the stair: DUNGEON SHRINE for "
                              "haste and sanctuary.", look)

                mort.must("dungeon shrine", "The ward will hold for an hour")
                affects = mort.must("affects", "")
                self.assertIn("haste", affects.lower())
                self.assertIn("sanctuary", affects.lower())
                durations = [int(n) for n in re.findall(r"for\s+(\d+)\s+hours?", affects)]
                self.assertTrue(durations and max(durations) >= 59, affects)
                mort.must("dungeon shrine", "once on this floor already")

                # Taken: no more notice in that room.
                mark = len(mort.transcript)
                exits = re.findall(r"\[Exits:([^\]]*)\]", mort.sync("look"))[-1].split()
                way = next(w for w in exits if w in ("north", "south", "east", "west"))
                back = {"north": "south", "south": "north", "east": "west", "west": "east"}[way]
                mort.sync(way)
                mort.sync(back)
                self.assertNotIn(NOTICE, mort.heard(mark))

    def test_one_creature_at_a_time_on_floor_one(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zwardstaff", Levl=70, Room=HALL)
            make(mud, "Zwardmort", Levl=20, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zwardstaff", PW)
                login(mort, "Zwardmort", PW)
                for c in (staff, mort):
                    c.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                mort.must("dungeon start", "Mind the stairs")
                staff.must("dungeon clear", "")
                staff.sync("wizinvis")
                staff.sync("goto zwardmort")
                staff.must("set char zwardmort hp 30000", "Hit Points")
                staff.must("restore zwardmort", "restored")
                # Two champion packs (one each, alone on floor 1) in their room.
                staff.must("dungeon event champion", "Done")
                staff.must("dungeon event champion", "Done")
                advance(staff, rounds=4)

                def fighting(n: int) -> str:
                    out = staff.must(f"stat mob {n}.foe", "Fighting:")
                    return re.search(r"Fighting: (\S+)", out).group(1).lower()

                who = [fighting(1), fighting(2)]
                self.assertEqual(sorted(who), ["(none)", "zwardmort"], who)
                # The first slain, the other takes its turn.
                first = who.index("zwardmort") + 1
                staff.must(f"slay {first}.foe", "")
                advance(staff, rounds=3)
                self.assertEqual(fighting(1), "zwardmort")

    def test_none_in_hard_mode(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zwardstaff", Levl=70, Room=HALL)
            make(mud, "Zwardmort", Levl=20, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zwardstaff", PW)
                login(mort, "Zwardmort", PW)
                for c in (staff, mort):
                    c.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                mark = len(mort.transcript)
                mort.must("dungeon start hard", "Mind the stairs")
                staff.must("dungeon clear", "")
                self.assertNotIn(NOTICE, mort.heard(mark))
                self.assertNotIn("warding shrine", mort.sync("look"))
                mort.must("dungeon shrine", "no shrine here")


if __name__ == "__main__":
    unittest.main()
