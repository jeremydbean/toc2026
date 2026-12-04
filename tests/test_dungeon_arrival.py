"""Walking into a dungeon room, the guardian's name, the floor-1 map and a
backstab's pause (owner, Dec 3, 2026).

- "the mobs attack you instantly when walking in, you don't even have
  time to backstab": a player who walks into a dungeon room has about
  four seconds (five aggression passes) before its creatures strike
  first. Walking out past them, though, one may lunge into the way (a
  chance, less with luck): no running through to farm the guardians.
- "the guardian is just named 'a giant'?": each floor's guardian has a
  name of its own and a title, "Vorgath the Grim, a giant, stands guard
  here".
- "i've cleared the first floor and have yet to find a map": the map is
  out by a kill about halfway through floor 1's creatures, wherever the
  seed put it.
- "the 5 second wait after a backstab when it kills is too long": a
  backstab that kills leaves a second's pause.
- "he's barely being hit by these mobs that are supposedly his level":
  a creature's damage bonus was never its damroll, so it struck for its
  dice alone.

Live tests boot a disposable world on a frozen test clock with synthetic
Z characters.
"""
from __future__ import annotations

import re
import time
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdarrv12"
HALL = 39800
LO = 40000
MAP = 39804
DAGGER = 3701
BEAR = 3715
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
CARRIED = re.compile(r"a tattered dungeon map\s+\[\s*%d\] carried by (.+?)\. Room" % MAP)


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def make(mud, name: str, skills: dict | None = None, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)
    if skills:
        path = mud.player_dir / name
        text = path.read_text(encoding="latin-1")
        end = text.index("\nEnd\n")
        lines = "".join(f"\nSk {pct} '{sk}'" for sk, pct in skills.items())
        path.write_text(text[:end] + lines + text[end:], encoding="latin-1")


def goto_guardian(staff) -> None:
    """To the floor's stair room, where its guardian keeps its post.  Not
    `goto guardian`: any creature in the world answering to that word
    (a world mob reset in later, a look borrowed from one) can win."""
    run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
    stat = staff.must(f"dungeon stat {run}", "Run #")
    stairs = re.search(r"Floor 1: level \d+, \d+ rooms \(entry \d+, stairs (\d+)\)", stat).group(1)
    staff.sync(f"goto {stairs}")


def fighting(staff, who: str) -> str:
    return re.search(r"Fighting: (\S+)", staff.must(f"stat char {who}", "Fighting:")).group(1)


def run_of(staff) -> str:
    found = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)
    assert found
    return found[-1]


class SourceTests(unittest.TestCase):
    def test_the_grace_is_read_where_creatures_strike_first(self) -> None:
        update = src("update.c").split("void aggr_update( void )", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("dungeon_arrival_tick( wch );", update)
        self.assertIn("!dungeon_arrival_grace( ch, vch )", update)
        self.assertIn("!dungeon_arrival_grace(fch, ch)", src("act_move.c"))
        self.assertIn("dungeon_arrival_mark( ch, pRoomIndex );", src("handler.c"))
        refused = src("dungeon.c").split("bool dungeon_move_refused( CHAR_DATA *ch, int door )", 1)[1]
        self.assertIn("if ( dungeon_held_back( ch, door, run, f, idx ) )", refused.split("\n}\n", 1)[0])
        held = src("dungeon.c").split("static bool dungeon_held_back(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("clover_luck( ch )", held)
        self.assertIn("Luck is with you: you slip past $N", held)

    def test_many_guardian_names(self) -> None:
        dungeon = src("dungeon.c")
        names = dungeon.split("dguardian_names[] =", 1)[1].split("};", 1)[0]
        titles = dungeon.split("dguardian_titles[] =", 1)[1].split("};", 1)[0]
        self.assertGreaterEqual(names.count('"'), 2 * 100)
        self.assertGreaterEqual(titles.count('"'), 2 * 40)

    def test_creatures_strike_for_their_whole_blow(self) -> None:
        """one_hit adds damroll, never damage[DICE_BONUS]: a creature with
        damroll 0 struck for its dice alone, a sixth of its blow."""
        made = src("dungeon.c").split("static CHAR_DATA *dungeon_mob_new(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("mob->damroll = mob->damage[DICE_BONUS];", made)
        self.assertNotIn("mob->damroll = 0;", made)
        self.assertIn("dam += GET_DAMROLL(ch)", src("fight.c"))

    def test_every_kill_pays_at_least_100(self) -> None:
        award = src("dungeon.c").split("bool dungeon_award_kill(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("offered = DUNGEON_XP_KILL_FLOOR / cost;", award)
        self.assertLess(award.index("DUNGEON_XP_KILL_FLOOR / cost"), award.index("dxp_after_cap("),
                        "the floor is still under the run's cap")
        self.assertIn("#define DUNGEON_XP_KILL_FLOOR   100.0", src("dungeon.c"))

    def test_the_kill_wait(self) -> None:
        fight = src("fight.c")
        self.assertIn("#define BACKSTAB_KILL_WAIT      PULSE_PER_SECOND", fight)
        body = fight.split("void do_backstab( CHAR_DATA *ch, char *argument )", 1)[1].split("\n}\n", 1)[0]
        self.assertEqual(body.count("backstab_kill_wait( ch, victim );"), 2)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_arrival_guardian_and_map(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdarstaff", Levl=70, Room=HALL)
            make(mud, "Zdarmort", Levl=30, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zdarstaff", PW)
                login(mort, "Zdarmort", PW)
                for c in (staff, mort):
                    c.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                for key in ("timers start_cooldown 0", "floors normal 2"):
                    staff.must(f"dungeon tune set {key}", "Tuning now")
                mort.must("dungeon start", "Mind the stairs")
                staff.must("set char zdarmort hp 30000", "Hit Points")
                staff.must("restore zdarmort", "restored.")

                # The guardian: a name and a title, then what it is.
                goto_guardian(staff)
                look = staff.sync("look")
                tagged = [ln for ln in look.splitlines() if "(Guardian)" in ln]
                self.assertEqual(len(tagged), 1, look)
                self.assertRegex(tagged[0], r"\(Guardian\) [A-Z][a-z]+ [^,]+, (an?|the|some) [^,]+, "
                                            r"stands guard here")
                self.assertNotRegex(tagged[0], r"\(Guardian\) an? ")
                there = int(re.search(r"Room: (\d+)",
                                      staff.must("stat char guardian", "Room:")).group(1))
                staff.sync(f"goto {HALL}")

                # Walked in: four passes of grace -- nobody strikes first.
                staff.must(f"transfer zdarmort {there}", "")
                advance(staff, aggr=4)
                self.assertEqual(fighting(staff, "zdarmort"), "(none)")

                # Walking out past it: sometimes it lunges into the way.
                way = re.search(r"^(north|east|south|west)\b", mort.sync("exits"), re.M | re.I)
                self.assertTrue(way, "a way out of the guardian's room")
                for _ in range(16):
                    said = mort.sync(way.group(1).lower())
                    if "lunges into your path" in said:
                        break
                    staff.must(f"transfer zdarmort {there}", "")
                else:
                    self.fail("nothing ever lunged")
                self.assertNotEqual(fighting(staff, "zdarmort"), "(none)")
                staff.sync(f"goto {there}")
                staff.sync("slay guardian")
                staff.must(f"transfer zdarmort {HALL}", "")
                staff.must("restore zdarmort", "restored.")

                # The map is out by about half of floor 1's creatures.
                stat = staff.must(f"dungeon stat {run_of(staff)}", "Run #")
                m = re.search(r"Floor 1: level \d+, (\d+) rooms \(entry (\d+)", stat)
                rooms, entry = int(m.group(1)), int(m.group(2))
                lo = entry - (entry - LO) % 30
                kills, found_at = 0, None
                for vnum in range(lo, lo + rooms):
                    staff.sync(f"goto {vnum}")
                    for _ in range(8):
                        said = staff.sync("slay foe")
                        if "aren't here" in said:
                            break
                        kills += 1
                        if found_at is None:
                            line = "".join(ln for ln in staff.sync(f"owhere {MAP}").splitlines()
                                           if "tattered dungeon map" in ln)
                            hold = CARRIED.search(line)
                            if hold is None or hold.group(1).startswith("Zd"):
                                found_at = kills        # out of the creatures' hands
                self.assertGreater(kills, 4, "floor 1 had creatures")
                self.assertIsNotNone(found_at, "the map came out of the creatures' hands")
                self.assertLessEqual(found_at, max(1, kills * 55 // 100) + 1,
                                     f"found at kill {found_at} of {kills}")
                staff.must("dungeon close", "closed")

    def test_backstab_that_kills_leaves_a_second(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdbsstaff", Levl=70, Room=HALL)
            make(mud, "Zdbsthief", {"backstab": 100}, Levl=30, Cla=2, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as thief:
                login(staff, "Zdbsstaff", PW)
                login(thief, "Zdbsthief", PW)
                for c in (staff, thief):
                    c.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                thief.must("dungeon start", "Mind the stairs")
                staff.must("goto zdbsthief", "")
                staff.must("dungeon clear", "slain")
                staff.must(f"load obj {DAGGER}", "")
                staff.must("give dagger zdbsthief", "")
                thief.must("wield dagger", "")
                staff.must("set char zdbsthief damroll 200", "damroll")
                staff.must("set char zdbsthief hitroll 200", "hitroll")

                def stab(hp: int) -> tuple[str, float]:
                    staff.must(f"load mob {BEAR}", "You create")
                    staff.must(f"set char bear hp {hp}", "")
                    staff.must("restore bear", "restored")
                    thief.sync("")
                    # From the blow: the sync after it waits out the pause too.
                    started = time.monotonic()
                    said = thief.sync("backstab bear", timeout=20)
                    thief.must("say still here", "still here", timeout=20)
                    return said, time.monotonic() - started

                said, took = stab(1)
                self.assertIn("DEAD", said)
                self.assertLess(took, 3.0, "a kill leaves about a second")
                staff.must("set char zdbsthief damroll 0", "damroll")
                said, took = stab(30000)
                self.assertNotIn("DEAD", said)
                self.assertGreater(took, 5.0, "a blow that leaves it standing keeps the wait")
                staff.must("dungeon close", "closed")


if __name__ == "__main__":
    unittest.main()
