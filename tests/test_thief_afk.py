"""Thieves pass over a player marked AFK (src/special.c spec_thief).

Owner, 2026-11-29 ("Yes, skip AFK"): a player left idle where the giant
turkey dropped them was picked clean four times over by a citizen of
Dresden. A pickpocket now skips anyone marked AFK -- by themselves or by
the game's auto-AFK -- and goes back to work when they return (a new
command or a step lifts AFK, so it is no place to hide). Synthetic
characters only.
"""
from __future__ import annotations

import re
import time
import unittest

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
PW = "Zthiefpw1"
QUIET_ROOM = 32700      # the fixture world's sparring floor: joined to nothing
THIEF = 2425            # the thieves in Dresden (spec_thief)
GOLD = 1_000_000


def gold_of(client) -> int:
    said = re.sub(r"\x1b\[[0-9;]*m", "", client.sync("worth"))
    found = re.search(r"([\d,]+) gold", said)
    if not found:
        raise AssertionError(said)
    return int(found.group(1).replace(",", ""))


@unittest.skipIf(SKIP is not None, SKIP or "")
class ThiefAfkTests(unittest.TestCase):
    def test_a_room_of_thieves_leaves_the_afk_alone_and_robs_the_rest(self) -> None:
        with LiveMud(fixtures=True) as mud:
            for name in ("Zfence", "Zmark"):
                with mud.connect(timeout=120) as setup:
                    create_character(setup, name, PW)
                    setup.send("quit")
                    self.assertTrue(setup.wait_closed())
            patch_player_file(mud, "Zfence", Levl=70, Room=QUIET_ROOM)
            patch_player_file(mud, "Zmark", Levl=10, Room=QUIET_ROOM, NewGold=GOLD)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mark:
                login(staff, "Zfence", PW)
                login(mark, "Zmark", PW)
                staff.sync("scroll 0")
                mark.sync("scroll 0")
                for _ in range(25):
                    staff.sync(f"load mob {THIEF}")
                staff.sync("goto 2401")
                # WORTH, TIME and LOOK first: once AFK, repeats of them do
                # not lift it, as a new command would.
                gold_of(mark)
                mark.sync("look")
                mark.must("afk", "AFK")
                start = gold_of(mark)
                self.assertIn("[*AFK*]", mark.sync("look"))
                # 25 thieves, a one-in-32 try each every four seconds: a few
                # dozen chances in 45 seconds.
                mark.drain(45.0)
                self.assertEqual(gold_of(mark), start, "nothing taken while AFK")
                self.assertIn("AFK mode removed", mark.sync("afk"))
                deadline = time.time() + 90
                while time.time() < deadline and gold_of(mark) == start:
                    mark.drain(5.0)
                self.assertLess(gold_of(mark), start, "back at the keyboard, fair game again")


if __name__ == "__main__":
    unittest.main()
