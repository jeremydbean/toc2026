"""WHO and WHOIS tag a stealthed player [STEALTH] (owner, Dec 3, 2026).

Stealth hides a player from everyone but holylight, the Triforce and
themselves (can_see); those who still see them on WHO were shown nothing
to say why. The tag sits beside shadowmeld's [SHADOW]. Live tests boot a
disposable world with synthetic Z characters.
"""
from __future__ import annotations

import unittest

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
PW = "Zwhostealth12"
TAG = "[STEALTH]"


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def line_of(text: str, name: str) -> str:
    return next((line for line in text.splitlines() if name in line), "")


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_the_stealth_tag(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zwsstaff", Levl=70)
            make(mud, "Zwsthief", Levl=20, Cla=2, Wimpy=0)
            make(mud, "Zwspeer", Levl=20)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as thief, \
                    mud.connect(timeout=120) as peer:
                login(staff, "Zwsstaff", PW)
                login(thief, "Zwsthief", PW)
                login(peer, "Zwspeer", PW)
                staff.sync("scroll 0")
                if "Holy light mode on" not in staff.sync("holylight"):
                    staff.must("holylight", "Holy light mode on")
                staff.must("set skill zwsthief stealth 100", "set to")
                for c in (staff, thief, peer):
                    c.sync("scroll 0")

                # Before: listed, no tag.
                self.assertNotIn(TAG, line_of(peer.sync("who"), "Zwsthief"))
                self.assertIn("Zwsthief", peer.sync("who"))

                for _ in range(5):                      # a 1-in-100 miss
                    if "blend into the shadows" in thief.sync("stealth"):
                        break
                self.assertIn("stealth", thief.sync("affects").lower())

                # Those who can see them: tagged, on WHO and WHOIS.
                self.assertIn(TAG, line_of(thief.sync("who"), "Zwsthief"))
                self.assertIn(TAG, line_of(staff.sync("who"), "Zwsthief"))
                self.assertIn(TAG, line_of(staff.sync("whois zwsthief"), "Zwsthief"))
                # Everyone else: not listed at all, as before.
                self.assertNotIn("Zwsthief", peer.sync("who"))
                # Nobody else is tagged.
                self.assertNotIn(TAG, line_of(staff.sync("who"), "Zwspeer"))


if __name__ == "__main__":
    unittest.main()
