"""Game commands sent from the website, as the game runs them.

The dashboard queues `command_as|<id>|<account/character>|<rank>|<command>`
(webadmin/server.py). The game runs it through interpret() as a stand-in
at that rank -- what that immortal could do in game, and no more -- and
writes what it printed to area/webcmd/<id>.txt for the page to fetch
(comm.c, run_web_command). A few commands that only make sense for a
connected character are refused outright.
"""
from __future__ import annotations

import secrets
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from live_mud import LiveMud, skip_reason  # noqa: E402

SKIP = skip_reason()
LABEL = "fixture_acct/Zwebstaff"


@unittest.skipIf(SKIP is not None, SKIP or "")
class WebCommandTests(unittest.TestCase):
    def run_as(self, mud: LiveMud, rank: object, command: str, wait: float = 20.0) -> str | None:
        rid = secrets.token_hex(16)
        queue = mud.root / "area" / "webadmin.queue"
        with queue.open("a", encoding="latin-1") as handle:
            handle.write(f"command_as|{rid}|{LABEL}|{rank}|{command}\n")
        path = mud.root / "area" / "webcmd" / f"{rid}.txt"
        deadline = time.time() + wait
        while time.time() < deadline:
            if path.exists():
                text = path.read_text(encoding="latin-1")
                path.unlink()
                return text
            time.sleep(0.2)
        return None

    def test_commands_run_at_the_rank_they_were_sent_with(self) -> None:
        with LiveMud() as mud:
            out = self.run_as(mud, 60, "who")
            self.assertIsNotNone(out, "the game wrote no result")
            self.assertTrue(out.strip(), "who printed nothing")
            self.assertNotIn("Huh?", out)
            self.assertRegex(mud.server_output(), r"Web command by fixture_acct/Zwebstaff \(rank 60\): who")

            # Above the rank: the game does not know the command.
            self.assertIn("Huh?", self.run_as(mud, 63, "announce testing"))
            self.assertNotIn("Huh?", self.run_as(mud, 64, "announce"))
            self.assertIn("Huh?", self.run_as(mud, 71, "shutdown"))

            # Only for a connected character: refused, even for the creator.
            for command in ("snoop self", "switch someone", "quit", "password a b"):
                self.assertIn("cannot be used from the website", self.run_as(mud, 72, command), command)

            # A rank outside 60..72, or a bad id, is not run at all.
            self.assertIsNone(self.run_as(mud, 59, "who", wait=3))
            self.assertIsNone(self.run_as(mud, 73, "who", wait=3))

            # And the game is still up, with nothing left behind.
            self.assertIsNotNone(self.run_as(mud, 60, "time"))
            leftovers = list((mud.root / "area" / "webcmd").glob("*"))
            self.assertEqual(leftovers, [])


if __name__ == "__main__":
    unittest.main()
