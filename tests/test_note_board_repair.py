"""The note board keeps every note through a lost terminator, and nobody is
told a note went out that the disk never got (review, 2026-11-30).

1. A note whose text was never ended by a "~" line ran on into the next
   one: the loader read the next note's header as text, so its subject and
   recipients were lost from NOTE LIST. A whole next header -- Sender,
   Date, Stamp, To and Subject, each ending in a tilde, then Text -- now
   ends the text before it. A body line that only starts "Sender" or "To"
   is still text.
2. save_notes said nothing when it could not write, and NOTE SEND, REPORTS
   REPLY and a queued reply all said the note was sent; it was gone at the
   next boot. Now each one asks: a failed write keeps the draft, posts no
   reply, tells no player, and a retry posts it once. The boot's own
   writes -- bug_replies.dat and the repair of a damaged board -- leave
   things for the next boot instead of half done.

A write is made to fail by putting a directory where save_notes writes
notes.txt.tmp. Synthetic Z characters in disposable worlds; each case is
checked across a real restart.
"""
from __future__ import annotations

import datetime
import time
import unittest

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
PW = "Zboardpw1"
TEMPLE = 4207


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def log_text(mud) -> str:
    return (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")


def note(sender: str, to: str, subject: str, body: list[str], stamp: int, ended: bool = True) -> str:
    text = "".join(line + "\n" for line in body)
    return (f"Sender  {sender}~\nDate    Sun Nov 29 10:00:00 2026~\nStamp   {stamp}\n"
            f"To      {to}~\nSubject {subject}~\nText\n{text}" + ("~\n\n" if ended else ""))


@unittest.skipIf(SKIP is not None, SKIP or "")
class MissingTerminatorTests(unittest.TestCase):
    def test_the_next_note_keeps_its_subject_and_recipients(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zreadone", Levl=5, Room=TEMPLE)
            make(mud, "Zreadtwo", Levl=5, Room=TEMPLE)
            area = mud.root / "area"
            board = (
                # Its "~" was lost. Its body has lines that look like a
                # header's first words but are not a header.
                note("Zwriter", "Zreadone", "first subject",
                     ["Sender of this: me.", "To whom it may concern:",
                      "Subject to change.", "Text follows"], 1795946400, ended=False)
                + note("Zwriter", "Zreadtwo", "second subject", ["second body"], 1795946460)
                + note("Zwriter", "all", "third subject", ["third body"], 1795946520))
            (area / "notes.txt").write_bytes(board.encode("latin-1"))
            mud.restart()

            def check() -> None:
                with mud.connect(timeout=120) as one:
                    login(one, "Zreadone", PW)
                    one.sync("scroll 0")
                    listed = one.sync("note list")
                    self.assertIn("first subject", listed)
                    self.assertIn("third subject", listed)
                    self.assertNotIn("second subject", listed, "addressed to Zreadtwo only")
                    first = one.sync("note read 1")
                    for line in ("Sender of this: me.", "To whom it may concern:",
                                 "Subject to change.", "Text follows"):
                        self.assertIn(line, first)
                    self.assertNotIn("second body", first, "the next note is not its text")
                    one.send("quit")
                    self.assertTrue(one.wait_closed())
                with mud.connect(timeout=120) as two:
                    login(two, "Zreadtwo", PW)
                    two.sync("scroll 0")
                    listed = two.sync("note list")
                    self.assertIn("second subject", listed, listed)
                    self.assertIn("third subject", listed)
                    self.assertNotIn("first subject", listed, "addressed to Zreadone only")
                    self.assertIn("second body", two.sync("note read 1"))
                    two.send("quit")
                    self.assertTrue(two.wait_closed())

            check()
            aside = list(area.glob("notes.txt.malformed-*"))
            self.assertEqual(len(aside), 1, "the damaged board is kept")
            self.assertEqual(aside[0].read_bytes(), board.encode("latin-1"))
            clean = (area / "notes.txt").read_text(encoding="latin-1")
            self.assertEqual(clean.count("Sender  Zwriter~"), 3)
            self.assertIn("Load_notes: notes.txt was malformed; read 3 notes", log_text(mud))

            mud.restart()                     # the clean board loads as it is
            check()
            self.assertEqual(log_text(mud).count("Load_notes: notes.txt was malformed"), 1)
            self.assertEqual(len(list(area.glob("notes.txt.malformed-*"))), 1)


@unittest.skipIf(SKIP is not None, SKIP or "")
class FailedWriteTests(unittest.TestCase):
    def test_send_reply_and_queue_say_so_then_retry_once(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zsender", Levl=5, Room=TEMPLE)
            make(mud, "Zboardstaff", Levl=70, Room=TEMPLE)
            area = mud.root / "area"
            blocker = area / "notes.txt.tmp"
            queue = area / "webadmin.queue"
            with mud.connect(timeout=120) as pc, mud.connect(timeout=120) as staff:
                login(pc, "Zsender", PW)
                login(staff, "Zboardstaff", PW)
                pc.sync("scroll 0")
                staff.sync("scroll 0")
                pc.sync("note to zboardstaff")
                pc.sync("note subject zboard retry")
                pc.sync("note + kept as a draft")

                blocker.mkdir()
                sent = pc.sync("note send")
                self.assertNotIn("Note sent.", sent)
                self.assertIn("could not be saved, so your note was not sent", sent)
                self.assertIn("kept as a draft", pc.sync("note show"), "the draft is kept")

                mark = len(pc.transcript)
                said = staff.sync("reports reply zsender The fix is in.")
                self.assertNotIn("Sent to Zsender", said)
                self.assertIn("nothing was sent to Zsender", said)
                with queue.open("a", encoding="latin-1") as f:
                    f.write("reply|zt-board-q|Zsender|Queued answer.\n")
                deadline = time.time() + 15
                while time.time() < deadline and "zt-board-q" not in log_text(mud):
                    time.sleep(0.5)
                self.assertIn("queued reply 'zt-board-q' to Zsender not sent: The note board "
                              "could not be saved", log_text(mud))
                pc.drain(1.0)
                self.assertNotIn("answered your report", pc.transcript[mark:],
                                 "no player is told of a reply that was not saved")
                self.assertNotIn("Re: your report", pc.sync("note list"))

                blocker.rmdir()
                self.assertIn("Note sent.", pc.sync("note send"))
                self.assertIn("Sent to Zsender as a note.",
                              staff.sync("reports reply zsender The fix is in."))
                with queue.open("a", encoding="latin-1") as f:
                    f.write("reply|zt-board-q|Zsender|Queued answer.\n")
                deadline = time.time() + 15
                while time.time() < deadline and "zt-board-q" not in \
                        (area / "notes.txt").read_text(encoding="latin-1"):
                    time.sleep(0.5)
                pc.send("quit")
                self.assertTrue(pc.wait_closed())
            mud.restart()
            board = (area / "notes.txt").read_text(encoding="latin-1")
            self.assertEqual(board.count("Subject zboard retry~"), 1, "sent once")
            self.assertEqual(board.count("The fix is in."), 1, "replied once")
            self.assertEqual(board.count("[zt-board-q]"), 1, "queued reply posted once")
            with mud.connect(timeout=120) as pc:
                login(pc, "Zsender", PW)
                pc.sync("scroll 0")
                listed = pc.sync("note list")
                self.assertIn("zboard retry", listed)
                self.assertIn("Re: your report [zt-board-q]", listed)

    def test_boot_replies_and_repair_wait_for_a_board_that_can_be_written(self) -> None:
        today = datetime.datetime.now(datetime.timezone.utc).date().isoformat()
        with LiveMud() as mud:
            make(mud, "Zbootreader", Levl=5, Room=TEMPLE)
            area = mud.root / "area"
            board = note("Zwriter", "all", "damaged board", ["no end mark"], 1795946400, ended=False)
            (area / "notes.txt").write_bytes(board.encode("latin-1"))
            (area / "bug_replies.dat").write_text(
                f"@ zt-boot-wait {today} Zbootreader\nPosted at a boot that can save.\n",
                encoding="latin-1")
            blocker = area / "notes.txt.tmp"
            blocker.mkdir()
            mud.restart()
            log = log_text(mud)
            self.assertIn("the clean board could not be written, so the file is left as it was",
                          log)
            self.assertIn("the board could not be saved, so 1 reply was not posted", log)
            self.assertEqual((area / "notes.txt").read_bytes(), board.encode("latin-1"),
                             "the board is left exactly as it was")
            self.assertEqual(list(area.glob("notes.txt.malformed-*")), [])
            with mud.connect(timeout=120) as pc:
                login(pc, "Zbootreader", PW)
                pc.sync("scroll 0")
                listed = pc.sync("note list")
                self.assertIn("damaged board", listed)
                self.assertNotIn("zt-boot-wait", listed, "not shown before it is saved")
                pc.send("quit")
                self.assertTrue(pc.wait_closed())

            blocker.rmdir()
            mud.restart()
            self.assertEqual(len(list(area.glob("notes.txt.malformed-*"))), 1)
            mud.restart()
            board_now = (area / "notes.txt").read_text(encoding="latin-1")
            self.assertEqual(board_now.count("[zt-boot-wait]"), 1, "posted once")
            self.assertEqual(board_now.count("Subject damaged board~"), 1)
            with mud.connect(timeout=120) as pc:
                login(pc, "Zbootreader", PW)
                pc.sync("scroll 0")
                listed = pc.sync("note list")
                self.assertIn("Re: your report [zt-boot-wait]", listed)
                self.assertIn("damaged board", listed)


if __name__ == "__main__":
    unittest.main()
