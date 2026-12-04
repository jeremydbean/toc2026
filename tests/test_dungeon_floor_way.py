"""Leaving a dungeon floor is told plainly (owner, Dec 3, 2026).

Playing the first floor, the way off it was a puzzle: the guardian looked
like any other creature, its death said the stair was open but not where,
and the stair down came out in a room with one exit and nothing said.

- The guardian shows "(Guardian)" in front of it in the room.
- At its death each member on the floor is told where the stair is and
  the first step towards it; DUNGEON says the same, or that the guardian
  still holds it.
- Arriving on a floor says which, of how many, and the way on.
- No UP in the boss's room: DUNGEON LEAVE takes you home.

Live tests boot a disposable world on a frozen test clock with synthetic
Z characters.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdfway12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def goto_guardian(staff) -> None:
    """To the floor's stair room, where its guardian keeps its post.  Not
    `goto guardian`: any creature in the world answering to that word
    (a world mob reset in later, a look borrowed from one) can win."""
    run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
    stat = staff.must(f"dungeon stat {run}", "Run #")
    stairs = re.search(r"Floor 1: level \d+, \d+ rooms \(entry \d+, stairs (\d+)\)", stat).group(1)
    staff.sync(f"goto {stairs}")


def room_of(staff, who: str) -> int:
    return int(re.search(r"Room: (\d+)", staff.must(f"stat char {who}", "Room:")).group(1))


class SourceTests(unittest.TestCase):
    def test_no_up_in_the_boss_room(self) -> None:
        self.assertNotIn("door == DIR_UP && run->complete", src("dungeon.c"))

    def test_up_and_down_only_the_stair(self) -> None:
        """North, south, east and west inside a run; DOWN only for the
        stair (owner, Dec 3, 2026). The vault level's crawlway is a
        compass way, on a side with no room beyond it on either plan."""
        dungeon = src("dungeon.c")
        self.assertNotIn("DIR_UP", dungeon.replace("door == DIR_UP", ""))
        made = re.findall(r"dungeon_exit_new\( [^,]+, (DIR_\w+)", dungeon)
        self.assertEqual(set(made), {"DIR_DOWN"}, made)
        self.assertEqual(dungeon.count("dungeon_exit_new( stairs, DIR_DOWN"), 2)
        self.assertIn("dungeon_exit_new( room, fl->passage_dir, room, false );", dungeon)

    def test_the_tag_is_shown(self) -> None:
        self.assertIn('dungeon_guardian_mob( victim )', src("act_info.c"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_the_way_off_a_floor(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdfwstaff", Levl=70, Room=HALL)
            make(mud, "Zdfwmort", Levl=20, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zdfwstaff", PW)
                login(mort, "Zdfwmort", PW)
                for c in (staff, mort):
                    c.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                for key in ("timers start_cooldown 0", "floors normal 2"):
                    staff.must(f"dungeon tune set {key}", "Tuning now")
                said = mort.must("dungeon start", "Mind the stairs")
                self.assertIn("Floor 1 of 2.  There is no way back up.", said)
                self.assertIn("(Guardian)", said)
                self.assertIn("This floor's (Guardian) still holds the stair down.",
                              mort.must("dungeon", "floor 1 of 2"))
                staff.must("set char zdfwmort hp 30000", "Hit Points")
                staff.must("restore zdfwmort", "restored.")

                # The guardian, tagged; nothing else is.
                goto_guardian(staff)
                look = staff.sync("look")
                tagged = [ln for ln in look.splitlines() if "(Guardian)" in ln]
                self.assertEqual(len(tagged), 1, look)
                mark = len(mort.transcript)
                staff.must("slay guardian", "")
                mort.sync("")
                heard = mort.heard(mark)
                self.assertIn("the stair down lies open", heard)
                self.assertRegex(heard, r"The stair down is in .+, \d+ rooms? away: head "
                                        r"(north|east|south|west) from here, then go DOWN\.")
                staff.must("dungeon clear", "slain")      # nobody blocks a doorway on the way
                staff.sync(f"goto {HALL}")

                # Following the way, one step at a time, reaches the stair.
                for _ in range(40):
                    way = mort.must("dungeon", "floor 1 of 2")
                    if "The stair down is right here: go DOWN." in way:
                        break
                    step = re.search(r"head (north|east|south|west) from here", way)
                    self.assertTrue(step, way)
                    mort.sync(step.group(1))
                else:
                    self.fail("never reached the stair")
                said = mort.sync("down")
                self.assertIn("Floor 2 of 2, the last:", said)
                self.assertIn("waits here", said)


if __name__ == "__main__":
    unittest.main()
