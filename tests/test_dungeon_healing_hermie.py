"""Healing rooms, Hermie's rescue and longer runs (owner, Dec 5, 2026).

A level 51 solo thief kept running out of time: he never died, but spent
much of each run resting -- 24 minutes on one floor's guardian, ten and
sixteen minute gaps on the next -- and the 90 minutes ran out on floor 3
of 4. The owner: "increase the time for the dungeon completion", "make
just 1-2 rooms on each floor be resting rooms and mark them as such",
"they don't have to have mobs and they can be full regular healing/mana
rooms", "name them as such, include a place to refill water and maybe
include a basket ... with some bread", "only include 1 healing room per
floor", "make it random and make it in the first 15% of the rooms from the
entrance"; and "if someone is severely struggling in a dungeon, maybe have
hermie fly down and give them a spellup of haste and sanc and then pat them
on the head and fly away. don't do this in hard or nightmare", "basically
just any indication they are struggling", "have hermie say something
encouraging about dungeons and recommend to keep going for gear".

- One healing room a floor (not the vault level), DFEAT_HEALING, drawn by
  dheal_pick from the plain rooms among the nearest 15% by steps from the
  entry. Named "A Healing Room", both regeneration flags, a spring
  (fountain), a wicker basket with two loaves a member and one more (each a
  full meal). No creature, event, unique or key is placed in it.
- Hermie, in a standard run only: under a quarter of hit points, three
  flights on a floor, a death in the run, or a floor over half an hour.
  Haste and sanctuary, a cheer about the dungeons' gear, the healing room,
  a pat on the head; once a member a floor.
- Normal runs 120 minutes (90), hard 140 (110), nightmare 130 less 3 a
  tier, at least 90 (100, 70); guardians' hit points 2.0 (2.5).

Live tests boot a disposable world on a frozen test clock with synthetic
Z characters.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zheal1234"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
ROOM_HP_REGEN = 1 << 19      # (T)
ROOM_MANA_REGEN = 1 << 20    # (U)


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


def run_stat(staff) -> str:
    run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
    return staff.must(f"dungeon stat {run}", "Run #")


class SourceTests(unittest.TestCase):
    def test_the_healing_room_is_near_the_entry_and_left_empty(self) -> None:
        pick = body(src("dungeon_rules.c"), "int dheal_pick(")
        self.assertIn("for ( i = 1; i < n && i <= near; i++ )", pick)
        self.assertIn("near = ( l->count * DHEAL_NEAR_PCT + 99 ) / 100;", pick)
        self.assertIn("#define DHEAL_NEAR_PCT 15", src("dungeon_rules.h"))
        make_floor = body(src("dungeon.c"), "static bool dungeon_make_floor(")
        self.assertIn("f != DUNGEON_BONUS_FLOOR && ( i = dheal_pick(", make_floor)
        self.assertIn("&&   fl->layout.room[i].feature != DFEAT_HEALING", make_floor)
        self.assertIn("feat != DFEAT_HEALING",
                      body(src("dungeon.c"), "static int dungeon_floor_open_rooms("))
        # Event creatures walk an allowlist that does not name it.
        walk = body(src("dungeon_events.c"), "static bool dev_walkable(")
        self.assertNotIn("DFEAT_HEALING", walk)
        self.assertIn("fi->feature[i] == DFEAT_NONE", body(src("dungeon_events.c"),
                                                            "static bool dev_plain_room("))

    def test_quitting_in_a_dungeon_still_banks_no_rest(self) -> None:
        ok = body(src("rested.c"), "bool rest_room_ok(")
        self.assertLess(ok.index("dungeon_room( room )"), ok.index("ROOM_HP_REGEN"))

    def test_hermie_is_for_standard_runs_and_any_struggle(self) -> None:
        dungeon = src("dungeon.c")
        rnd = body(dungeon, "void dungeon_hermie_round(")
        for guard in ("run->hard", "dungeon_run_tier( run->id ) != 0", "m->hermie[run->current]",
                      "ch->position <= POS_SLEEPING"):
            self.assertIn(guard, rnd)
        why = body(dungeon, "static const char *dungeon_hermie_why(")
        for sign in ('"low-hp"', '"flees"', '"died"', '"slow-floor"'):
            self.assertIn(sign, why)
        self.assertIn("dungeon_note_flee( ch );", body(src("fight.c"), "void do_flee("))
        self.assertIn("dungeon_hermie_round( );", body(src("update.c"), "void update_round("))

    def test_the_longer_limits_agree_everywhere(self) -> None:
        tuning = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        self.assertRegex(tuning, r"(?m)^version 17$")
        self.assertIn("limit_normal 120 limit_hard 140", tuning)
        self.assertIn("limit 130 limit_step 3 limit_min 90", tuning)
        self.assertRegex(tuning, r"(?m)^role\.hp +trash 0\.55 mini 2\.0 boss 6$")
        rules = src("dungeon_rules.c")
        self.assertIn('TI( "timers", "limit_normal", 0, 1, 600, 120, limit_normal ),', rules)
        self.assertIn('TI( "timers", "limit_hard", 0, 1, 600, 140, limit_hard ),', rules)
        self.assertIn('TD( "role.hp", "mini", 0, 0.1, 20, 2.0, hp_mini ),', rules)
        tiers = src("dungeon_tiers_rules.c")
        self.assertIn("tu->limit = 130;", tiers)
        self.assertIn("tu->limit_min = 90;", tiers)


@unittest.skipIf(SKIP, SKIP)
class HealingRoomLiveTests(unittest.TestCase):
    def test_one_a_floor_named_with_water_and_bread_and_nothing_in_it(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zhealstaff", Levl=70, Room=HALL)
            make(mud, "Zhealmort", Levl=20, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zhealstaff", PW)
                login(mort, "Zhealmort", PW)
                for c in (staff, mort):
                    c.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                for key in ("timers start_cooldown 0", "floors normal 2"):
                    staff.must(f"dungeon tune set {key}", "Tuning now")
                mort.must("dungeon start", "Mind the stairs")
                stat = run_stat(staff)
                heals = re.findall(r"Healing room (\d+)\.", stat)
                self.assertEqual(len(heals), 1, stat)       # floor 1 made, one room on it
                entry = int(re.search(r"Floor 1: level \d+, (\d+) rooms \(entry (\d+)", stat)
                            .group(2))
                self.assertNotEqual(int(heals[0]), entry)

                staff.sync(f"goto {heals[0]}")
                look = " ".join(staff.must("look", "A Healing Room").split())
                self.assertIn("This is a healing room.", look)
                self.assertIn("A clear spring wells up into a stone basin here.", look)
                self.assertIn("A wicker basket of fresh bread sits beside the basin.", look)
                rstat = staff.must("stat room", "Room flags:")
                flags = int(re.search(r"Room flags: (\d+)\.", rstat).group(1))
                self.assertEqual(flags & (ROOM_HP_REGEN | ROOM_MANA_REGEN),
                                 ROOM_HP_REGEN | ROOM_MANA_REGEN)
                people = rstat.split("Characters:", 1)[1].split("\n", 1)[0]
                self.assertEqual(people.strip(" .\r").lower(), "zhealstaff", people)
                inside = staff.must("look in basket", "basket")
                self.assertRegex(inside, r"\(\s*3\)\s*a loaf of hearth bread|"
                                         r"a loaf of hearth bread.*\n.*a loaf of hearth bread")

                # A hungry, thirsty member eats one loaf to full and drinks.
                staff.must(f"transfer zhealmort {heals[0]}", "")
                staff.must("set char zhealmort hunger 0", "Hunger value")
                staff.must("set char zhealmort thirst 0", "Thirst value")
                mort.must("get bread basket", "loaf of hearth bread")
                mort.must("eat bread", "You eat")
                mort.must("get bread basket", "loaf of hearth bread")
                mort.must("eat bread", "too full")
                mort.must("drink spring", "drink")
                full = staff.must("stat char zhealmort", "Full:")
                self.assertGreater(int(re.search(r"Full: (-?\d+)", full).group(1)), 40)
                self.assertGreater(int(re.search(r"Thirst: (-?\d+)", full).group(1)), 0)


@unittest.skipIf(SKIP, SKIP)
class HermieLiveTests(unittest.TestCase):
    def _start(self, mud, hard: bool):
        make(mud, "Zhermstaff", Levl=70, Room=HALL)
        # A cleared Normal run (dungeon_best) opens Hard mode to them.
        make(mud, "Zhermmort", Levl=20, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
        staff = mud.connect(timeout=120)
        mort = mud.connect(timeout=120)
        login(staff, "Zhermstaff", PW)
        login(mort, "Zhermmort", PW)
        for c in (staff, mort):
            c.sync("scroll 0")
        staff.must("dungeon on", "OPEN")
        staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
        mort.must("dungeon start hard" if hard else "dungeon start", "Mind the stairs")
        staff.must("dungeon clear", "")         # nothing fights them meanwhile
        return staff, mort

    def test_she_comes_once_a_floor_to_a_struggling_member(self) -> None:
        env = dict(ENV, TOC_NO_DUNGEON_HERMIE=None)
        with LiveMud(clock="freeze", extra_env=env) as mud:
            staff, mort = self._start(mud, hard=False)
            with staff, mort:
                mark = len(mort.transcript)
                advance(staff, rounds=2)
                self.assertNotIn("pats you on the head", mort.heard(mark))   # not struggling
                # A far higher maximum leaves them under a quarter of it.
                staff.must("set char zhermmort hp 30000", "Hit Points")
                mark = len(mort.transcript)
                advance(staff, rounds=1)
                said = " ".join(mort.heard(mark).split())
                self.assertIn("swoops down out of the dark and lands beside you", said)
                self.assertIn("pats you on the head.", said)
                self.assertIn("flutters back up into the dark and is gone.", said)
                self.assertIn("healing room near the start of every floor", said)
                self.assertRegex(said, r"gear|pieces")
                affects = mort.must("affects", "")
                self.assertIn("haste", affects.lower())
                self.assertIn("sanctuary", affects.lower())
                mark = len(mort.transcript)
                advance(staff, rounds=3)
                self.assertNotIn("pats you on the head", mort.heard(mark))   # once a floor

    def test_never_in_hard_mode(self) -> None:
        env = dict(ENV, TOC_NO_DUNGEON_HERMIE=None)
        with LiveMud(clock="freeze", extra_env=env) as mud:
            staff, mort = self._start(mud, hard=True)
            with staff, mort:
                staff.must("set char zhermmort hp 30000", "Hit Points")
                mark = len(mort.transcript)
                advance(staff, rounds=3)
                self.assertNotIn("pats you on the head", mort.heard(mark))


if __name__ == "__main__":
    unittest.main()
