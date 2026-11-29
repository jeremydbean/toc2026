"""GAIN says what a skill costs when you cannot afford it (src/skills.c).

Player BUG, 2026-11-29: a level 10 monk with no training sessions left
asked the monk trainers for parry and second attack and was told "You are
not yet ready for that skill" -- which reads as a level gate -- and
reported that monks could not learn them. It meant "not enough trains".
GAIN now names the cost and what you have, and how to get more; GAIN LIST
ends with your sessions and practices. Synthetic characters only.
"""
from __future__ import annotations

import re
import unittest

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
PW = "Zgainpw1"
MOVEMENT = 4807     # the Master of Movement, who teaches monks second attack


def plain(text: str) -> str:
    return re.sub(r"\s+", " ", re.sub(r"\x1b\[[0-9;]*m", "", text))


@unittest.skipIf(SKIP is not None, SKIP or "")
class GainTrainsTests(unittest.TestCase):
    def test_short_of_trains_is_said_plainly_and_convert_and_gain_work(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as setup:
                create_character(setup, "Zmonkey", PW)
                setup.send("quit")
                self.assertTrue(setup.wait_closed())
            patch_player_file(mud, "Zmonkey", Levl=10, Cla=4, Gui=4, Trai=0, Prac=11,
                              Room=MOVEMENT)
            with mud.connect(timeout=120) as pc:
                login(pc, "Zmonkey", PW)
                pc.sync("scroll 0")
                said = plain(pc.sync("gain second attack"))
                self.assertIn("That costs 3 training sessions, and you have 0.", said)
                self.assertIn("You have 11 practices: GAIN CONVERT here", said)
                self.assertNotIn("not yet ready", said)
                listed = plain(pc.sync("gain list"))
                self.assertIn("second attack", listed)
                self.assertIn("You have 0 training sessions and 11 practices", listed)
                self.assertIn("helps you apply your practice", pc.sync("gain convert"))
                self.assertIn("That takes 10 practices, and you have 1.",
                              plain(pc.sync("gain convert")))
                said = plain(pc.sync("gain second attack"))
                self.assertIn("That costs 3 training sessions, and you have 1.", said)
                self.assertIn("Training sessions come with each level", said)
                pc.send("quit")
                self.assertTrue(pc.wait_closed())
            patch_player_file(mud, "Zmonkey", Trai=3)
            with mud.connect(timeout=120) as pc:
                login(pc, "Zmonkey", PW)
                pc.sync("scroll 0")
                self.assertIn("trains you in the art of second attack",
                              plain(pc.sync("gain second attack")))


if __name__ == "__main__":
    unittest.main()
