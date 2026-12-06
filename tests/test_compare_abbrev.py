"""COM <item> compares; it used to list the commands.

Play journal, 2026-12-05: COMMANDS ran three times, each typed with an
item after it (COM GAU and the like) -- players abbreviating COMPARE.
COMMANDS takes no argument, and COMMANDS was first in the table, so COM
and CO reached it.  COMPARE now comes first; COMM still lists commands.
"""
from __future__ import annotations

import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PASSWORD = "Zcompab1"
TEMPLE = 4207


def table() -> str:
    interp = (ROOT / "src" / "interp.c").read_text(encoding="latin-1")
    return interp[interp.index("const\tstruct\tcmd_type\tcmd_table"):]


class CompareAbbrevSourceTests(unittest.TestCase):
    def test_compare_comes_before_commands(self) -> None:
        t = table()
        self.assertLess(t.index('{ "compare",'), t.index('{ "commands",'))

    def test_no_co_command_before_compare(self) -> None:
        t = table()
        head = t[:t.index('{ "compare",')]
        self.assertNotIn('{ "co', head, "CO and COM reach COMPARE")


@unittest.skipIf(SKIP is not None, SKIP or "")
class CompareAbbrevLiveTests(unittest.TestCase):
    def test_com_item_compares_and_comm_lists_commands(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as c:
                create_character(c, "Zcompab", PASSWORD)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            patch_player_file(mud, "Zcompab", Levl=10, Room=TEMPLE)
            with mud.connect(timeout=120) as mortal:
                login(mortal, "Zcompab", PASSWORD)
                mortal.sync("scroll 0")
                said = " ".join(mortal.sync("com zqxgadget", timeout=60).split())
                self.assertIn("You do not have that item.", said)
                said = " ".join(mortal.sync("comm", timeout=60).split())
                self.assertIn("compare", said.lower())
                self.assertNotIn("You do not have that item.", said)
                mortal.send("quit")
                self.assertTrue(mortal.wait_closed())


if __name__ == "__main__":
    unittest.main()
