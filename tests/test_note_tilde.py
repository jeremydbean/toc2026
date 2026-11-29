"""A tilde in a note can no longer stop the game from booting.

Review, 2026-11-29: notes.txt ends each field at a tilde (fread_string),
and the loader exited on the first keyword out of place, so a mortal's
`note + before~after` -- or a tilde in a subject, a REPORTS REPLY or a
queued reply -- saved a board the next boot refused. Every writer now
writes a tilde as '-', every input path smashes it, and the loader reads a
damaged board a line at a time: every note kept, the file as it was set
aside, a clean board written. Synthetic Z characters in disposable worlds;
each case is checked across a real restart.
"""
from __future__ import annotations

import time
import unittest

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
PW = "Ztilder12"
TEMPLE = 4207


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def fields_clean(board: str) -> list[str]:
    """Lines where a tilde sits anywhere but a field's own end, or a text
    end line that is not alone."""
    bad = []
    for line in board.split("\n"):
        if line.split(" ", 1)[0] in ("Sender", "Date", "To", "Subject"):
            if line.count("~") != 1 or not line.endswith("~"):
                bad.append(line)
        elif "~" in line and line != "~":
            bad.append(line)
    return bad


@unittest.skipIf(SKIP is not None, SKIP or "")
class NoteTildeTests(unittest.TestCase):
    def test_a_mortal_staff_and_a_queued_reply_cannot_break_the_board(self) -> None:
        with LiveMud() as mud:
            make(mud, "Ztilder", Levl=5, Room=TEMPLE)
            make(mud, "Zstaffer", Levl=70, Room=TEMPLE)
            with mud.connect(timeout=120) as pc, mud.connect(timeout=120) as staff:
                login(pc, "Ztilder", PW)
                login(staff, "Zstaffer", PW)
                pc.sync("scroll 0")
                staff.sync("scroll 0")
                pc.sync("note to all~zstaffer")
                pc.sync("note subject sub~ject")
                pc.sync("note + before~after")
                pc.sync("note + ~")
                self.assertIn("Note sent.", pc.sync("note send"))
                self.assertIn("Sent to Ztilder as a note.",
                              staff.sync("reports reply ztilder fixed~now"))
                queue = mud.root / "area" / "webadmin.queue"
                with queue.open("a", encoding="latin-1") as f:
                    f.write("reply|zt-queued|Ztilder|queued~reply\n")
                deadline = time.time() + 15
                while time.time() < deadline and "zt-queued" not in \
                        (mud.root / "area" / "notes.txt").read_text(encoding="latin-1"):
                    time.sleep(0.5)
                pc.send("quit")
                self.assertTrue(pc.wait_closed())
            board = (mud.root / "area" / "notes.txt").read_text(encoding="latin-1")
            self.assertEqual(fields_clean(board), [])
            self.assertIn("Subject sub-ject~", board)
            self.assertIn("before-after", board)
            self.assertIn("fixed-now", board)
            self.assertIn("queued-reply", board)
            mud.restart()                     # used to exit 1 here
            with mud.connect(timeout=120) as pc:
                login(pc, "Ztilder", PW)
                pc.sync("scroll 0")
                listed = pc.sync("note list")
                self.assertIn("sub-ject", listed)
                self.assertIn("Re: your report [zt-queued]", listed)
            log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")
            self.assertNotIn("Load_notes: notes.txt was malformed", log, "the board was clean")

    def test_an_already_damaged_board_loads_every_note_and_is_rewritten(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zreader", Levl=5, Room=TEMPLE)
            area = mud.root / "area"
            board = (
                "Sender  Zfirst~\nDate    Sun Nov 29 10:00:00 2026~\nStamp   1795946400\n"
                "To      all~\nSubject first note~\nText\nfirst body\n\r\n~\n\n"
                # A tilde in the subject and in the text, and an early "~"
                # that cut the text short, leaving its tail between notes.
                "Sender  Zsecond~\nDate    Sun Nov 29 10:01:00 2026~\nStamp   1795946460\n"
                "To      all~\nSubject before~after~\nText\nline one~with tilde\n~\n"
                "the tail of the second text\n\n"
                "Sender  Zthird~\nDate    Sun Nov 29 10:02:00 2026~\nStamp   1795946520\n"
                "To      all~\nSubject third note~\nText\nthird body\n~\n\n")
            (area / "notes.txt").write_bytes(board.encode("latin-1"))
            mud.restart()
            with mud.connect(timeout=120) as pc:
                login(pc, "Zreader", PW)
                pc.sync("scroll 0")
                listed = pc.sync("note list")
                for subject in ("first note", "before-after", "third note"):
                    self.assertIn(subject, listed)
                second = pc.sync("note read 2")
                self.assertIn("line one-with tilde", second)
                self.assertIn("the tail of the second text", second)
            aside = list(area.glob("notes.txt.malformed-*"))
            self.assertEqual(len(aside), 1, "the damaged board is kept as it was")
            self.assertEqual(aside[0].read_bytes(), board.encode("latin-1"))
            clean = (area / "notes.txt").read_text(encoding="latin-1")
            self.assertEqual(fields_clean(clean), [])
            self.assertEqual(clean.count("\nSender") + clean.startswith("Sender"), 3)
            log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")
            self.assertIn("Load_notes: notes.txt was malformed; read 3 notes", log)
            mud.restart()                     # and the rewritten board loads cleanly
            log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")
            self.assertEqual(log.count("Load_notes: notes.txt was malformed"), 1)


if __name__ == "__main__":
    unittest.main()
