"""The note board is never missing during a repair, and notes posted in the
same second are each read (review, 2026-12-02).

1. A damaged board's repair renamed notes.txt to its malformed-archive name
   before the clean board was written. A crash, a kill or a full disk
   between the two left a boot with no notes.txt: NOTE LIST was empty
   though every note was in the archive. The original is now copied aside
   and flushed, the clean board written to a temp, flushed and renamed
   over notes.txt; and a boot that finds the half-state an older binary
   could leave -- no notes.txt, an archive -- reads the newest archive,
   keeps it, and writes a clean board from it. The interruption is
   injected with the test-only fault file (TOC_FAULT_FILE,
   "notes-repair-crash": the game exits after the copy, before the clean
   board).
2. Two replies queued together are posted in the same pulse and share a
   date stamp. NOTE READ moved the reader's cursor to the first one's
   stamp and skipped the second. Each note now has a Seq, its place in the
   posting order, and the cursor is (stamp, seq), saved in the player
   file as NoteSeq beside Note. A file with no NoteSeq reads everything at
   its stamp, as before, and a board with no Seq lines loads unmended.

Synthetic Z characters in disposable worlds; each case is checked across a
real restart.
"""
from __future__ import annotations

import re
import time
import unittest

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
PW = "Zorderpw12"
TEMPLE = 4207


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def log_text(mud) -> str:
    return (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")


def note(sender: str, to: str, subject: str, body: list[str], stamp: int,
         ended: bool = True) -> str:
    text = "".join(line + "\n" for line in body)
    return (f"Sender  {sender}~\nDate    Wed Dec  2 10:00:00 2026~\nStamp   {stamp}\n"
            f"To      {to}~\nSubject {subject}~\nText\n{text}" + ("~\n\n" if ended else ""))


def damaged_board() -> bytes:
    return (note("Zwriter", "all", "kept through the stop", ["first body"], 1795946400,
                 ended=False)
            + note("Zwriter", "all", "second of the damaged", ["second body"], 1795946460)
            ).encode("latin-1")


def boot_expecting_exit(mud) -> int:
    """restart() into a boot the fault ends; the exit status."""
    try:
        mud.restart()
    except AssertionError:
        pass                                  # it died before the port opened
    assert mud.proc is not None
    status = mud.proc.wait(timeout=120)
    mud.proc = None
    return status


def listed_for(mud, name: str) -> str:
    with mud.connect(timeout=120) as c:
        login(c, name, PW)
        c.sync("scroll 0")
        listed = c.sync("note list")
        c.send("quit")
        assert c.wait_closed()
    return listed


@unittest.skipIf(SKIP is not None, SKIP or "")
class RepairNeverLeavesNoBoardTests(unittest.TestCase):
    def test_a_stop_between_the_copy_and_the_clean_board(self) -> None:
        fault = None
        with LiveMud() as mud:
            make(mud, "Zstopreader", Levl=5, Room=TEMPLE)
            area = mud.root / "area"
            fault = mud.root / "fault.once"
            mud.extra_env["TOC_FAULT_FILE"] = str(fault)
            original = damaged_board()
            (area / "notes.txt").write_bytes(original)
            fault.write_text("notes-repair-crash\n")
            self.assertEqual(boot_expecting_exit(mud), 3)
            self.assertFalse(fault.exists(), "the fault fired")
            # Stopped there, the board is still the board.
            self.assertEqual((area / "notes.txt").read_bytes(), original)
            aside = sorted(area.glob("notes.txt.malformed-*"))
            self.assertEqual(len(aside), 1)
            self.assertEqual(aside[0].read_bytes(), original, "the copy is whole")

            mud.restart()
            listed = listed_for(mud, "Zstopreader")
            self.assertIn("kept through the stop", listed)
            self.assertIn("second of the damaged", listed)
            aside = sorted(area.glob("notes.txt.malformed-*"))
            self.assertEqual(len(aside), 2, "each repair keeps its copy")
            for path in aside:
                self.assertEqual(path.read_bytes(), original)
            clean = (area / "notes.txt").read_text(encoding="latin-1")
            self.assertEqual(clean.count("Sender  Zwriter~"), 2)
            self.assertIn("Seq     1\n", clean)
            self.assertIn("Seq     2\n", clean)

            mud.restart()                       # the clean board loads as it is
            self.assertIn("second of the damaged", listed_for(mud, "Zstopreader"))
            self.assertEqual(len(list(area.glob("notes.txt.malformed-*"))), 2)

    def test_the_half_state_an_older_binary_left(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zhalfreader", Levl=5, Room=TEMPLE)
            area = mud.root / "area"
            original = damaged_board()
            # An older aside, and the newest one, which is the board.
            (area / "notes.txt.malformed-1795940000").write_bytes(
                note("Zwriter", "all", "an older board", ["old"], 1795940000).encode("latin-1"))
            newest = area / "notes.txt.malformed-1795946500"
            newest.write_bytes(original)
            self.assertFalse((area / "notes.txt").exists())
            mud.restart()
            listed = listed_for(mud, "Zhalfreader")
            self.assertIn("kept through the stop", listed)
            self.assertIn("second of the damaged", listed)
            self.assertNotIn("an older board", listed)
            self.assertIn("there was no notes.txt, so the board was read from "
                          "notes.txt.malformed-1795946500 (2 notes)", log_text(mud))
            self.assertEqual(newest.read_bytes(), original, "the archive is kept")
            self.assertTrue((area / "notes.txt").exists(), "a clean board is written")

            mud.restart()
            self.assertIn("second of the damaged", listed_for(mud, "Zhalfreader"))
            self.assertEqual(log_text(mud).count("there was no notes.txt"), 1)
            self.assertEqual(len(list(area.glob("notes.txt.malformed-*"))), 2)


def queue_replies(mud, *entries: tuple[str, str, str]) -> None:
    """Every entry in one write, so the game posts them in one pulse."""
    queue = mud.root / "area" / "webadmin.queue"
    with queue.open("a", encoding="latin-1") as f:
        f.write("".join(f"reply|{rid}|{who}|{text}\n" for rid, who, text in entries))
    board = mud.root / "area" / "notes.txt"
    deadline = time.time() + 20
    while time.time() < deadline:
        if board.exists():
            text = board.read_text(encoding="latin-1")
            if all(f"[{rid}]" in text for rid, _, _ in entries):
                return
        time.sleep(0.3)
    raise AssertionError("the replies never reached the board")


def stamps_and_seqs(mud, ids: tuple[str, ...]) -> list[tuple[int, int]]:
    board = (mud.root / "area" / "notes.txt").read_text(encoding="latin-1")
    found = []
    for rid in ids:
        block = board.split(f"Subject Re: your report [{rid}]~")[0].rsplit("Sender", 1)[1]
        found.append((int(re.search(r"^Stamp\s+(\d+)", block, re.M).group(1)),
                      int(re.search(r"^Seq\s+(\d+)", block, re.M).group(1))))
    return found


@unittest.skipIf(SKIP is not None, SKIP or "")
class SameSecondTests(unittest.TestCase):
    def test_two_replies_in_one_second_are_both_read_across_a_restart(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zsamesec", Levl=5, Room=TEMPLE)
            queue_replies(mud, ("zt-same-a", "Zsamesec", "Answer number one."),
                          ("zt-same-b", "Zsamesec", "Answer number two."))
            (a, b) = stamps_and_seqs(mud, ("zt-same-a", "zt-same-b"))
            self.assertEqual(a[0], b[0], "posted in the same second")
            self.assertLess(a[1], b[1], "and in order")

            with mud.connect(timeout=120) as c:
                login(c, "Zsamesec", PW)
                c.sync("scroll 0")
                self.assertIn("Answer number one.", c.sync("note read"))
                self.assertIn("Answer number two.", c.sync("note read"))
                self.assertIn("You have no unread notes.", c.sync("note read"))

                # Two more in one second; the first read, then a restart.
                queue_replies(mud, ("zt-same-c", "Zsamesec", "Answer number three."),
                              ("zt-same-d", "Zsamesec", "Answer number four."))
                (cc, d) = stamps_and_seqs(mud, ("zt-same-c", "zt-same-d"))
                self.assertEqual(cc[0], d[0])
                self.assertIn("Answer number three.", c.sync("note read"))
                c.send("quit")
                self.assertTrue(c.wait_closed())
            saved = (mud.player_dir / "Zsamesec").read_text(encoding="latin-1")
            self.assertIn(f"Note {cc[0]}\n", saved)
            self.assertIn(f"NoteSeq {cc[1]}\n", saved)

            mud.restart()
            with mud.connect(timeout=120) as c:
                login(c, "Zsamesec", PW)
                c.sync("scroll 0")
                self.assertIn("unread note waiting.", "".join(c.transcript),
                              "the login count is one")
                unread = c.sync("note unread")
                self.assertIn("zt-same-d", unread)
                self.assertNotIn("zt-same-c", unread)
                self.assertIn("Answer number four.", c.sync("note read"))
                self.assertIn("You have no unread notes.", c.sync("note read"))

                # CATCHUP marks the board read, not the clock's second: a
                # reply posted after it in the same second is still new.
                queue_replies(mud, ("zt-same-e", "Zsamesec", "Answer number five."))
                c.sync("note catchup")
                queue_replies(mud, ("zt-same-f", "Zsamesec", "Answer number six."))
                self.assertIn("Answer number six.", c.sync("note read"))

    def test_a_file_and_a_board_from_before_seq(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zoldcursor", Levl=5, Room=TEMPLE, Note=1795946400)
            area = mud.root / "area"
            # Saved by an older binary: no Seq lines, and two notes at the
            # stamp the reader's cursor stands on.
            board = (note("Zwriter", "all", "read before at the stamp", ["one"], 1795946400)
                     + note("Zwriter", "all", "also at the stamp", ["two"], 1795946400)
                     + note("Zwriter", "all", "after the stamp", ["three"], 1795946401))
            (area / "notes.txt").write_bytes(board.encode("latin-1"))
            mud.restart()
            self.assertEqual(list(area.glob("notes.txt.malformed-*")), [], "not mended")
            self.assertNotIn("Load_notes: notes.txt was malformed", log_text(mud))
            with mud.connect(timeout=120) as c:
                login(c, "Zoldcursor", PW)
                c.sync("scroll 0")
                unread = c.sync("note unread")
                self.assertIn("after the stamp", unread)
                self.assertNotIn("read before at the stamp", unread)
                self.assertNotIn("also at the stamp", unread)
                self.assertIn("three", c.sync("note read"))
                self.assertIn("You have no unread notes.", c.sync("note read"))
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertIn("NoteSeq 3\n",
                          (mud.player_dir / "Zoldcursor").read_text(encoding="latin-1"))

    def test_new_character_starts_with_no_pending_notes(self) -> None:
        with LiveMud() as mud:
            area = mud.root / "area"
            board = (note("Zwriter", "all", "old announcement", ["before you joined"], 1795946400)
                     + note("Zwriter", "all", "second old note", ["also before"], 1795946401))
            (area / "notes.txt").write_bytes(board.encode("latin-1"))
            mud.restart()

            with mud.connect(timeout=120) as c:
                create_character(c, "Zfreshnote", PW)
                self.assertNotIn("unread note", "".join(c.transcript).lower())
                c.sync("scroll 0")
                self.assertIn("You have no unread notes.", c.sync("note read"))
                # A note posted after creation still arrives as unread.
                queue_replies(mud, ("zt-fresh-after", "Zfreshnote", "Welcome after creation."))
                self.assertIn("Welcome after creation.", c.sync("note read"))
                self.assertIn("You have no unread notes.", c.sync("note read"))
                c.send("quit")
                self.assertTrue(c.wait_closed())


if __name__ == "__main__":
    unittest.main()
