"""Answering players' reports, and what Trentlin's reports of 2026-11-21 found.

- Owner, 2026-11-22: "when players report bug reports, reply to them with
  the fixes also". An entry in area/bug_replies.dat is posted at boot as a
  note from the Immortals to that player, once: a second boot finds the
  id on the board and posts nothing.
- FISTS OF FURY's strikes each carry an element; the message now names it
  ("blazing fists of fury"), so an immune foe reads as immune to fire.
- IRON SKIN says when a cast turns no blow aside, and BUY says it takes a
  count on the third identical purchase; quest coin is halved.

Synthetic Z characters in a throwaway world.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import (SPARRING_GUARD, LiveMud, create_character, login,
                      patch_player_file, skip_reason)

SKIP = skip_reason()
ROOT = Path(__file__).resolve().parents[1]
PW = "Zbrpass1"
TEMPLE = 4207
QUIET = 32703


def make(mud, name, **fields) -> None:
    with mud.connect(timeout=120) as client:
        create_character(client, name, PW)
        client.send("quit")
        assert client.wait_closed(), name
    patch_player_file(mud, name, **fields)


@unittest.skipIf(SKIP is not None, SKIP or "")
class BugReplyTests(unittest.TestCase):
    def test_a_reply_is_posted_once_to_its_player(self) -> None:
        import datetime
        today = datetime.date.today().isoformat()
        with LiveMud() as mud:
            make(mud, "Zreporter", Levl=10, Room=TEMPLE)
            replies = mud.root / "area" / "bug_replies.dat"
            replies.write_text(
                "# test\n"
                f"@ zt-fixed {today} Zreporter\n"
                "Thank you for the report.\n\nIt is fixed now.\n"
                f"@ zt-nobody {today} Znosuchone\n"
                "Nobody reads this.\n"
                "@ zt-old 2020-01-01 Zreporter\n"
                "Too old to post.\n")
            mud.restart()
            with mud.connect(timeout=120) as hero:
                login(hero, "Zreporter", PW)
                hero.sync("scroll 0")
                listed = hero.sync("note list")
                self.assertIn("Re: your report [zt-fixed]", listed)
                self.assertNotIn("zt-old", listed)
                self.assertNotIn("zt-nobody", listed)
                read = hero.sync("note read 1")
                self.assertIn("Immortals", read)
                self.assertIn("It is fixed now.", read)
                hero.send("quit")
                self.assertTrue(hero.wait_closed())
            mud.restart()
            notes = (mud.root / "area" / "notes.txt").read_text(encoding="latin-1")
            self.assertEqual(notes.count("[zt-fixed]"), 1, "posted once, not at every boot")
            log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")
            self.assertIn("Bug replies: no character Znosuchone for 'zt-nobody'; skipped.", log)

    def test_fists_name_their_element(self) -> None:
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zbrstaff", Levl=70, Room=TEMPLE)
            make(mud, "Zbrmonk", Levl=50, Cla=4, Room=TEMPLE,
                 HMV="9000 9000 900 900 900 900", HMVP="9000 900 900")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as hero:
                login(staff, "Zbrstaff", PW)
                login(hero, "Zbrmonk", PW)
                for client in (staff, hero):
                    client.sync("scroll 0")
                staff.must("set skill zbrmonk 'fists of fury' 100", "")
                hero.sync("remove all")
                staff.must(f"goto {QUIET}", "")
                staff.must(f"transfer zbrmonk {QUIET}", "")
                staff.must(f"load mob {SPARRING_GUARD}", "You create")
                hero.sync("look")
                # At level 50 a fury is four to seven strikes, the first an
                # element (its count, four or more, is its damage type).
                said = hero.sync("fists sparring", timeout=30)
                self.assertRegex(said, r"(acid-slick|crackling|frost-wreathed|blazing) fists of fury",
                                 said[-1500:])


class SourceTests(unittest.TestCase):
    def test_iron_skin_buy_and_quest_coin(self) -> None:
        fight = (ROOT / "src" / "fight.c").read_text(encoding="latin-1")
        self.assertIn("This time it turns no kind of blow aside", fight)
        const = (ROOT / "src" / "const.c").read_text(encoding="latin-1")
        self.assertIn("Your skin loses its hardness; blows hurt you as before.", const)
        act_obj = (ROOT / "src" / "act_obj.c").read_text(encoding="latin-1")
        self.assertIn("(Tip: BUY <number> <item> buys several at once.)", act_obj)
        merc = (ROOT / "src" / "merc.h").read_text(encoding="latin-1")
        coin = dict(re.findall(r"#define (QUEST_COIN_\w+)\s+(\d+)", merc))
        self.assertEqual(coin, {"QUEST_COIN_HUNT_MIN": "2", "QUEST_COIN_HUNT_MAX": "6",
                                "QUEST_COIN_RECOVER_MIN": "3", "QUEST_COIN_RECOVER_MAX": "6"})
        quest = (ROOT / "src" / "quest.c").read_text(encoding="latin-1")
        self.assertNotIn("complete_automatic_quest(ch, questman, 4, 12)", quest)

    def test_the_shipped_replies_are_well_formed(self) -> None:
        text = (ROOT / "area" / "bug_replies.dat").read_text(encoding="latin-1")
        ids = re.findall(r"^@ (\S+) (\d{4}-\d{2}-\d{2}) ([A-Za-z]{2,12})$", text, re.M)
        headers = [line for line in text.splitlines() if line.startswith("@")]
        self.assertEqual(len(ids), len(headers), "every header is '@ <id> <date> <Player>'")
        names = [i for i, _, _ in ids]
        self.assertEqual(len(names), len(set(names)), "ids are never reused")
        self.assertTrue(all(ord(c) < 128 for c in text), "ASCII only")



@unittest.skipIf(SKIP is not None, SKIP or "")
class ReplyNowTests(unittest.TestCase):
    """Owner, 2026-11-29: "the game needs a built-in reply system for bug
    reports". REPORTS REPLY answers from inside the game at once, and the
    admin queue's reply|<id>|<player>|<text> (tools/reports.py --now)
    answers under a bug_replies.dat entry's id, so its boot posts nothing
    twice."""

    def test_reports_reply_and_the_queue_post_a_note_at_once(self) -> None:
        import time
        with LiveMud() as mud:
            make(mud, "Zstaffer", Levl=70, Room=TEMPLE)
            make(mud, "Zreporter", Levl=10, Room=TEMPLE)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as hero:
                login(staff, "Zstaffer", PW)
                login(hero, "Zreporter", PW)
                staff.sync("scroll 0")
                hero.sync("scroll 0")
                self.assertIn("reports reply <player>", staff.sync("reports"))
                self.assertIn("Syntax: reports reply", staff.sync("reports reply zreporter"))
                self.assertIn("There is no character named Znobodyhere",
                              staff.sync("reports reply znobodyhere Thanks."))
                mark = len(hero.transcript)
                self.assertIn("Sent to Zreporter as a note.",
                              staff.sync("reports reply zreporter Thanks, that is fixed now."))
                hero.drain(1.0)
                self.assertIn("The Immortals have answered your report", hero.transcript[mark:])
                listed = hero.sync("note list")
                self.assertRegex(listed, r"Re: your report \[\d{8}-\d{6}-Zstaffer\]")
                self.assertIn("Thanks, that is fixed now.", hero.sync("note read"))

                queue = mud.root / "area" / "webadmin.queue"
                line = "reply|20261129-000001-zreporter-bug|Zreporter|Short and plain. | Really.\n"
                mark = len(hero.transcript)
                with queue.open("a", encoding="latin-1") as f:
                    f.write(line)
                deadline = time.time() + 15
                while time.time() < deadline and "answered your report" not in hero.transcript[mark:]:
                    hero.drain(1.0)
                self.assertIn("answered your report", hero.transcript[mark:])
                self.assertIn("Re: your report [20261129-000001-zreporter-bug]", hero.sync("note list"))
                self.assertIn("Short and plain. | Really.", hero.sync("note read"))
                with queue.open("a", encoding="latin-1") as f:
                    f.write(line)
                hero.drain(3.0)
                hero.send("quit")
                self.assertTrue(hero.wait_closed())
            # The same id from bug_replies.dat at the next boot: already posted.
            import datetime
            (mud.root / "area" / "bug_replies.dat").write_text(
                f"@ 20261129-000001-zreporter-bug {datetime.date.today().isoformat()} Zreporter\n"
                "Short and plain.\n", encoding="latin-1")
            mud.restart()
            notes = (mud.root / "area" / "notes.txt").read_text(encoding="latin-1")
            log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")
        self.assertEqual(notes.count("[20261129-000001-zreporter-bug]"), 1)
        self.assertIn("Bug replies: Zstaffer answered Zreporter", log)
        self.assertIn("not sent: Zreporter already has that reply.", log)


if __name__ == "__main__":
    unittest.main()
