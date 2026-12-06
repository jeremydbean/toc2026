"""The timesofchaos.com notice at login (owner, Dec 6, 2026).

A small box pointing players at the website's accounts, Armory, Play
button, board and Help & Bugs. Every character sees it -- a new one too --
at its first three logins, then never: the count is saved as WebNotice.
HELP WEBSITE has the rest. Synthetic Z characters in a disposable world.
"""
from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from live_mud import LiveMud, create_character, login, skip_reason  # noqa: E402

SKIP = skip_reason()
NAME = "Zwebnotice"
PW = "Zwebnote1"
NOTICE = "make an account at timesofchaos.com"


def saved_count(mud: LiveMud) -> int | None:
    m = re.search(r"(?m)^WebNotice (\d+)$", (mud.player_dir / NAME).read_text(encoding="latin-1"))
    return int(m.group(1)) if m else None


@unittest.skipIf(SKIP is not None, SKIP or "")
class WebNoticeTests(unittest.TestCase):
    def test_three_logins_then_never(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as c:
                create_character(c, NAME, PW)
                self.assertIn(NOTICE, " ".join(c.transcript.split()), "a new character too")
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertEqual(saved_count(mud), 1)

            for expected in (2, 3):
                with mud.connect(timeout=120) as c:
                    login(c, NAME, PW)
                    said = " ".join(c.transcript.split())
                    self.assertEqual(said.count(NOTICE), 1, said[-2000:])
                    self.assertIn("HELP WEBSITE for more.", said)
                    if expected == 3:
                        page = " ".join(c.sync("help website", timeout=30).split())
                        self.assertIn("Play button", page)
                        self.assertIn("changing that password in game undoes the link", page)
                    c.send("quit")
                    self.assertTrue(c.wait_closed())
                self.assertEqual(saved_count(mud), expected)

            with mud.connect(timeout=120) as c:
                login(c, NAME, PW)
                self.assertNotIn(NOTICE, " ".join(c.transcript.split()), "not a fourth time")
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertEqual(saved_count(mud), 3)


if __name__ == "__main__":
    unittest.main()
