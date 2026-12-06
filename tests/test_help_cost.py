"""HELP COST finds the page that explains GAIN's cost column (play journal,
Sat Dec 5, 2026: a player typed GAIN at a trainer, saw the "cost" columns,
and HELP COST found nothing).

The GAIN page explains the column, so it answers to COST and COSTS too,
and says what the cost is paid in: training sessions, one or two a level,
shown on SCORE, or GAIN CONVERT's ten practices each.
"""
from __future__ import annotations

import sys
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "webadmin"))
import help_index  # noqa: E402

SKIP = skip_reason()
PASSWORD = "Zhelpcost1"
PAID_IN = "The cost is paid in training sessions"


class CostHelpTests(unittest.TestCase):
    def test_cost_reaches_the_gain_page(self) -> None:
        helps = help_index.load_helps(ROOT / "area")
        for word in ("cost", "costs", "gain"):
            page = help_index.lookup(helps, word, 1)
            self.assertIsNotNone(page, word)
            self.assertEqual(page.keyword, "GAIN COST COSTS", "HELP " + word)
            self.assertIn(PAID_IN, " ".join(page.text.split()))
            self.assertIn("SCORE", page.text)


@unittest.skipIf(SKIP is not None, SKIP or "")
class CostHelpLiveTests(unittest.TestCase):
    def test_help_cost_in_game(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as c:
                create_character(c, "Zhelpcost", PASSWORD)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            patch_player_file(mud, "Zhelpcost", Levl=10)
            with mud.connect(timeout=120) as mortal:
                login(mortal, "Zhelpcost", PASSWORD)
                mortal.sync("scroll 0")
                for word in ("cost", "costs"):
                    said = " ".join(mortal.sync("help " + word, timeout=60).split())
                    self.assertIn("GAIN COST COSTS", said, word)
                    self.assertIn(PAID_IN, said, word)


if __name__ == "__main__":
    unittest.main()
