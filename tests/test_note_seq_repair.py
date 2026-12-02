"""A note board's Seq repair never hides a note from a saved cursor
(review finding 12, 2026-12-02; previously live-reproduced).

A reader's place on the board is (Note, NoteSeq) in their file, compared
as (stamp, seq) with every note's (Stamp, Seq). The load repair numbers
the notes that have no Seq above the highest, and NOTE READ walked the
board in its own order, so a note given a new Seq ahead of a later note
of the same second moved the cursor past that later note, which was never
shown. A repeated Seq hid the second note of the pair the same way, and a
note posted while the clock was behind (a lower stamp, a higher Seq) was
behind every cursor that had passed the note before it.

Now existing Seqs stay as they are; a missing, bad or repeated one gets a
new Seq above the highest; a note posted after a later-stamped one (board
order and Seq agree it came after) is moved up to that stamp; a new note
never takes a stamp below the board's newest; and NOTE READ takes the
first unread note in (stamp, seq) order. Synthetic Z characters in
disposable worlds, each checked across a save and a real restart.
"""
from __future__ import annotations

import re
import unittest

from live_mud import LiveMud, login, skip_reason
from test_note_board_order import PW, TEMPLE, make, note, queue_replies

SKIP = skip_reason()
T = 1795946400
DONE = "You have no unread notes."


def with_seq(block: str, seq: int | None) -> str:
    """note()'s block, with a Seq line after its Stamp (None: no Seq)."""
    if seq is None:
        return block
    return re.sub(r"(Stamp   \d+\n)", lambda m: m.group(1) + f"Seq     {seq}\n", block, count=1)


def board(*notes: tuple[str, int, int | None]) -> bytes:
    return "".join(with_seq(note("Zwriter", "all", subject, [subject + " body"], stamp), seq)
                   for subject, stamp, seq in notes).encode("latin-1")


# Board order is posting order. Seq 4 is gone (a removed note).
BOARD = (
    ("zr old read", T, 1),
    ("zr missing old", T + 5, None),             # no Seq, before the cursor's second
    ("zr cursor note", T + 10, 2),
    ("zr missing same second", T + 10, None),    # no Seq, in the cursor's second
    ("zr same second after", T + 10, 3),         # posted after the cursor's note
    ("zr duplicate first", T + 20, 5),
    ("zr duplicate second", T + 20, 5),          # the same Seq again
    ("zr before the clock went back", T + 40, 6),
    ("zr after the clock went back", T + 30, 7),  # posted later, stamped earlier
)


def read_all(client, limit: int = 15) -> list[str]:
    """NOTE READ until nothing is left: the subjects, in the order shown."""
    shown = []
    for _ in range(limit):
        said = client.sync("note read")
        if DONE in said:
            return shown
        m = re.search(r"Subject: (zr [^\r\n]+)", said)
        assert m, said[-400:]
        shown.append(m.group(1).strip())
    raise AssertionError(f"NOTE READ never ran out: {shown}")


def session(mud, name: str):
    c = mud.connect(timeout=120)
    c.__enter__()
    login(c, name, PW)
    c.sync("scroll 0")
    return c


def leave(c) -> None:
    c.send("quit")
    assert c.wait_closed()
    c.__exit__(None, None, None)


@unittest.skipIf(SKIP is not None, SKIP or "")
class SeqRepairTests(unittest.TestCase):
    def test_every_unread_note_is_read_once_across_a_restart(self) -> None:
        with LiveMud() as mud:
            # A cursor on a note's own second, one past the clock's jump
            # back, one from before NoteSeq, one on the repeated Seq.
            make(mud, "Zrsame", Levl=5, Room=TEMPLE, Note=T + 10, NoteSeq=2)
            make(mud, "Zrclock", Levl=5, Room=TEMPLE, Note=T + 40, NoteSeq=6)
            make(mud, "Zrlegacy", Levl=5, Room=TEMPLE, Note=T + 10)
            make(mud, "Zrdup", Levl=5, Room=TEMPLE, Note=T + 20, NoteSeq=5)
            self.assertNotIn("NoteSeq", (mud.player_dir / "Zrlegacy").read_text(encoding="latin-1"))
            (mud.root / "area" / "notes.txt").write_bytes(board(*BOARD))
            mud.restart()

            # Part of the way, a save, a restart, the rest.
            c = session(mud, "Zrsame")
            first = [re.search(r"Subject: (zr [^\r\n]+)", c.sync("note read")).group(1).strip()
                     for _ in range(3)]
            leave(c)
            self.assertEqual(first, ["zr same second after", "zr missing same second",
                                     "zr duplicate first"])
            mud.restart()
            c = session(mud, "Zrsame")
            unread = c.sync("note unread")
            for subject in ("zr old read", "zr missing old", "zr cursor note",
                            "zr same second after", "zr missing same second"):
                self.assertNotIn(subject, unread)
            self.assertEqual(read_all(c), ["zr duplicate second", "zr before the clock went back",
                                           "zr after the clock went back"])
            leave(c)

            expected = {
                "Zrclock": ["zr after the clock went back"],
                "Zrlegacy": ["zr duplicate first", "zr duplicate second",
                             "zr before the clock went back", "zr after the clock went back"],
                "Zrdup": ["zr duplicate second", "zr before the clock went back",
                          "zr after the clock went back"],
            }
            for name, wanted in expected.items():
                c = session(mud, name)
                self.assertEqual(read_all(c), wanted, name)
                leave(c)

            mud.restart()
            for name in ("Zrsame", *expected):
                c = session(mud, name)
                self.assertIn(DONE, c.sync("note read"), name)
                self.assertNotIn("zr ", c.sync("note unread"), name)
                leave(c)

            # Loading writes nothing (the same board, the same repair at
            # every boot); the next save of the board writes the repair as
            # it was made: Seqs unique, the old ones kept, the new ones
            # above them, the late note's stamp up.
            self.assertEqual((mud.root / "area" / "notes.txt").read_bytes(), board(*BOARD))
            make(mud, "Zrposter", Levl=5, Room=TEMPLE)
            queue_replies(mud, ("zr-saved", "Zrposter", "The board is saved."))
            text = (mud.root / "area" / "notes.txt").read_text(encoding="latin-1")
            seqs = {}
            for block in text.split("Sender  ")[1:]:
                subject = re.search(r"^Subject (.+)~$", block, re.M).group(1)
                seqs[subject] = (int(re.search(r"^Stamp\s+(\d+)", block, re.M).group(1)),
                                 int(re.search(r"^Seq\s+(\d+)", block, re.M).group(1)))
            self.assertEqual(len({s for _, s in seqs.values()}), len(seqs), seqs)
            for subject, stamp, seq in BOARD:
                if seq is not None and subject != "zr duplicate second":
                    self.assertEqual(seqs[subject][1], seq, subject)
            for subject in ("zr missing old", "zr missing same second", "zr duplicate second"):
                self.assertGreater(seqs[subject][1], 7, subject)
            self.assertEqual(seqs["zr missing old"][0], T + 5, "a note's stamp moves only up")
            self.assertEqual(seqs["zr after the clock went back"], (T + 40, 7))

    def test_a_note_posted_behind_the_boards_newest_is_still_new(self) -> None:
        future = 2114380800                     # 2037: ahead of any test clock
        with LiveMud() as mud:
            make(mud, "Zrahead", Levl=5, Room=TEMPLE, Note=future, NoteSeq=1)
            (mud.root / "area" / "notes.txt").write_bytes(
                board(("zr stamped ahead", future, 1)))
            mud.restart()
            queue_replies(mud, ("zr-behind", "Zrahead", "Posted with the clock behind."))
            text = (mud.root / "area" / "notes.txt").read_text(encoding="latin-1")
            block = text.split("[zr-behind]")[0].rsplit("Sender", 1)[1]
            self.assertGreaterEqual(int(re.search(r"^Stamp\s+(\d+)", block, re.M).group(1)),
                                    future)
            c = session(mud, "Zrahead")
            said = c.sync("note read")
            self.assertIn("Posted with the clock behind.", said)
            self.assertIn(DONE, c.sync("note read"))
            leave(c)


if __name__ == "__main__":
    unittest.main()
