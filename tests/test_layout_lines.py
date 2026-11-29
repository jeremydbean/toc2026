"""Lines that ran together, and staff notices that reached the public log.

Owner, 2026-11-29, pasting a session: two gangsters printed on one line,
a command's answer printed after a prompt that went out while it waited,
and a black market dealer missing from the room WIZINFO had named.

- A mobile's long description that lacks its own line end (19 in the area
  files, prison.are's gangster among them) is ended when shown.
- A command answered after a later prompt went out (a tick, a tell)
  starts on a line of its own.
- The dealer moves about every minute; staff now hear where he went, and
  the rooms of the dealer, the treasure goblin and a waiting turkey go to
  staff online only, never to log/webadmin-events.tsv, which is published.

Synthetic Z characters in disposable worlds.
"""
from __future__ import annotations

import re
import unittest

from live_mud import (SPARRING_FLOOR, LiveMud, create_character, login, patch_player_file,
                      skip_reason)

SKIP = skip_reason()
PW = "Zlines123"
GANGSTER = 20109


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LayoutTests(unittest.TestCase):
    def test_each_mobile_on_its_own_line_and_answers_after_a_prompt(self) -> None:
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zliner", Levl=70, Room=SPARRING_FLOOR)
            with mud.connect(timeout=120) as staff:
                login(staff, "Zliner", PW)
                staff.sync("scroll 0")
                staff.sync(f"load mob {GANGSTER}")
                staff.sync(f"load mob {GANGSTER}")
                seen = staff.sync("look")
                self.assertNotIn("flunkies.The gangster", seen)
                self.assertEqual(len(re.findall(r"yelling orders to his flunkies\.\r?\n", seen)), 2,
                                 seen)

                # Two commands in one write: the second is answered after the
                # first's prompt went out, so it starts a line of its own.
                mark = len(staff.transcript)
                staff.send("time\ntime")
                staff.drain(2.5)
                both = staff.transcript[mark:]
                self.assertEqual(both.count("It is "), 2, both)
                self.assertNotRegex(both, r"mv> It is", "an answer glued to a prompt")


@unittest.skipIf(SKIP is not None, SKIP or "")
class StaffOnlyNoticeTests(unittest.TestCase):
    def test_where_the_dealer_is_reaches_staff_not_the_published_log(self) -> None:
        with LiveMud(extra_env={"TOC_BLACK_MARKET_STILL": None}) as mud:
            make(mud, "Zfixer", Levl=70)
            with mud.connect(timeout=120) as staff:
                login(staff, "Zfixer", PW)
                staff.sync("scroll 0")
                here = re.search(r"The dealer is in room (\d+)", staff.sync("blackmarket here"))
                self.assertIsNotNone(here, staff.transcript[-800:])
                staff.drain(1.0)
                self.assertIn(f"[WIZINFO] Black market: the dealer appeared in room {here.group(1)}",
                              staff.transcript)
                self.assertIn("BLACKMARKET says where he is now", staff.transcript)
            events = mud.root / "log" / "webadmin-events.tsv"
            published = events.read_text(encoding="latin-1") if events.exists() else ""
            self.assertNotIn("dealer appeared in room", published)
            self.assertNotIn("dealer moved to", published)

    def test_the_notices_that_name_a_room_are_staff_only(self) -> None:
        from pathlib import Path
        src = Path(__file__).resolve().parents[1] / "src"
        market = (src / "blackmarket.c").read_text(encoding="latin-1")
        self.assertIn('"Black market: the dealer moved to %s (%s)."', market)
        self.assertEqual(market.count("wizinfo_unpublished( line, LEVEL_IMMORTAL );"), 2)
        goblin = (src / "goblin.c").read_text(encoding="latin-1")
        self.assertRegex(goblin, r'"Treasure goblin: appeared in %s\.", where \);\n\s+wizinfo_unpublished')
        disaster = (src / "disaster.c").read_text(encoding="latin-1")
        self.assertRegex(disaster, r'from room %d to room %d\.",[^;]*;\n\s+wizinfo_unpublished')


if __name__ == "__main__":
    unittest.main()
