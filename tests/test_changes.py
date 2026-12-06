"""CHANGES shows what is new, and stops showing an entry after three times.

Owner, 2026-10-04: the list had grown too long to read. CHANGES (src/changes.c)
shows the last two weeks' entries a character has been shown fewer than
three times, and counts each showing in the player file (ChangesSeen).
Owner, 2026-12-01: still too long. CHANGES shows at most the ten newest of
those, each in full the first time and as a one-line headline after, then
how many older ones there are; CHANGES ALL is one numbered line an entry
(date and headline); CHANGES <number> reads one in full.
Owner, 2026-12-02: now a little too brief. CHANGES (FULL, the default)
shows the ten newest in full every time, "(new)" on one not shown before;
CHANGES BRIEF is the 2026-12-01 way (full once, then headlines, then gone)
and is saved as ChangesBrief; CHANGES FULL goes back. A file without the
key is FULL.

The live test does not assume any entry is still recent -- the window moves
with the clock -- only that what is shown stops being shown after three
showings, including across a relog.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PASSWORD = "Zchangepw1"
DATA = (ROOT / "area" / "changes.dat").read_text(encoding="latin-1")
ENTRIES = re.findall(r"(?m)^@ (\w+) (\d{4}-\d\d-\d\d)\n(.+)$", DATA)
# Changes only staff can use: "@ <id> <date> staff", shown to staff alone
# (owner, 2026-10-23).
STAFF = re.findall(r"(?m)^@ (\w+) (\d{4}-\d\d-\d\d) staff\n(.+)$", DATA)


def _later_paragraphs() -> list[str]:
    """The first words of every paragraph after an entry's first, in the
    public entries."""
    found, entry, gap = [], None, False
    for line in DATA.splitlines():
        if line.startswith("#"):
            continue
        if line.startswith("@"):
            entry, gap = ("staff" not in line.split()[3:4]), False
            continue
        if entry is None:
            continue
        if not line.strip():
            gap = True
            continue
        if gap and entry:
            found.append(" ".join(line.split()[:6]))
        gap = False
    return found


LATER_PARAGRAPHS = _later_paragraphs()
ANSI = re.compile(r"\x1b\[[0-9;]*m")


class SourceTests(unittest.TestCase):
    def test_every_entry_fits_the_table(self) -> None:
        """Dec 5, 2026: the 401st entry went unread -- load_changes stopped
        at CHANGES_MAX (400) without a word. Room to spare, and a bug line
        if it is ever reached."""
        code = (ROOT / "src" / "changes.c").read_text(encoding="latin-1")
        cap = int(re.search(r"#define CHANGES_MAX\s+(\d+)", code).group(1))
        self.assertLess(len(re.findall(r"(?m)^@ ", DATA)) * 2, cap)
        self.assertIn("more than CHANGES_MAX entries", code)

    def test_some_entry_has_a_second_paragraph(self) -> None:
        self.assertTrue(LATER_PARAGRAPHS, "the live check below would test nothing")

    def test_ids_are_unique_and_dated(self) -> None:
        ids = [entry_id for entry_id, _date, _first in ENTRIES + STAFF]
        self.assertGreater(len(ids), 20)
        # changes.c reads an id with %47s: a longer one ran into the date
        # (20261115killuminatisignet, 25 letters, was read as dated "et"
        # while the limit was 23).
        limit = int(re.search(r'sscanf\( line \+ 1, "%(\d+)s',
                              (ROOT / "src" / "changes.c").read_text(encoding="latin-1")).group(1))
        for entry_id in ids:
            self.assertLessEqual(len(entry_id), limit, entry_id)
        self.assertEqual(len(ids), len(set(ids)), "an id was reused")
        # Every header is one of the two shapes: a malformed one is
        # read as an entry of its own or dropped with what follows it.
        headers = re.findall(r"(?m)^@.*$", DATA)
        self.assertEqual(len(headers), len(ids), headers)
        dates = sorted(((date, entry_id) for entry_id, date, _first in ENTRIES + STAFF),
                       key=lambda pair: DATA.index("@ " + pair[1] + " "))
        dates = [date for date, _id in dates]
        self.assertEqual(dates, sorted(dates, reverse=True), "entries are newest first")

    def test_the_count_is_saved_under_its_letter(self) -> None:
        save = (ROOT / "src" / "save.c").read_text(encoding="latin-1")
        case_c = save.split("case 'C':", 1)[1].split("case 'D':", 1)[0]
        self.assertIn('"ChangesSeen"', case_c)
        self.assertIn('"ChangesSeen %s~', save)

    def test_the_choice_is_saved_under_its_letter(self) -> None:
        save = (ROOT / "src" / "save.c").read_text(encoding="latin-1")
        case_c = save.split("case 'C':", 1)[1].split("case 'D':", 1)[0]
        self.assertIn('"ChangesBrief"', case_c)
        self.assertIn('"ChangesBrief 1', save)

    def test_the_file_is_loaded_at_boot_and_built(self) -> None:
        self.assertIn("changes_load( );", (ROOT / "src" / "db.c").read_text(encoding="latin-1"))
        self.assertIn("src/changes.c", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))


def entry_text(entry_id: str) -> str:
    """An entry's whole text, as one line."""
    block = DATA.split("@ " + entry_id + " ", 1)[1].split("\n", 1)[1]
    lines = []
    for line in block.splitlines():
        if line.startswith("@"):
            break
        if not line.startswith("#"):
            lines.append(line)
    return " ".join(" ".join(lines).split())


def headline(entry_id: str, staff: bool = False) -> str:
    """What changes.c's change_headline makes of it: the first sentence,
    in at most 59 characters (51 for a staff entry), cut at a word with
    '...'."""
    width = 52 if staff else 60
    text = entry_text(entry_id)
    m = re.search(r"[.!?](?= |$)", text)
    if m and m.end() <= width - 1:
        return text[:m.end()]
    if len(text) <= width - 1:
        return text
    cut = text[:width - 4]
    cut = cut[:cut.rfind(" ") + 1] if " " in cut else ""
    return cut.rstrip() + "..."


# How much of an entry's end must be on screen to count it shown. 50 was
# not enough: "boss" and "ward" (Dec 6, 2026) end in the same 50
# characters, so one shown counted the other.
TAIL = 90


def ids_in_full(text: str) -> set[str]:
    """The entries shown in full: their last line is there."""
    flat = " ".join(text.split())
    found = set()
    for entry_id, _date, _first in ENTRIES:
        body = entry_text(entry_id)
        if len(body) > 120 and body[-TAIL:] in flat:
            found.add(entry_id)
    return found


# The ten newest a player is shown in full by plain CHANGES, as far as
# ids_in_full can tell them (a body of more than 120 characters).
NEWEST = {entry_id for entry_id, _date, _first in ENTRIES[:10]
          if len(entry_text(entry_id)) > 120}


def ids_headlined(text: str) -> set[str]:
    return {entry_id for entry_id, _date, _first in ENTRIES
            if headline(entry_id) in text and entry_text(entry_id)[-TAIL:] not in " ".join(text.split())}


class HeadlineTests(unittest.TestCase):
    def test_every_public_headline_is_one_line(self) -> None:
        for entry_id, _date, _first in ENTRIES:
            with self.subTest(entry_id=entry_id):
                self.assertLessEqual(len(headline(entry_id)), 59)
                self.assertTrue(headline(entry_id))

    def test_the_newest_entry_is_short_and_ends_on_its_help(self) -> None:
        entry_id = "20261201newabilities"
        text = entry_text(entry_id)
        self.assertLessEqual(len(re.findall(r"[.!?](?= |$)", text)), 3)
        self.assertTrue(text.endswith("HELP NEW ABILITIES lists them with their trainers."), text)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_changes_all_is_a_numbered_line_each_and_a_number_reads_one(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as client:
                create_character(client, "Zchangeall", PASSWORD)
                client.send("scroll 0")
                client.drain(1.0)
                # The client strips colour a read at a time: a code split
                # across two reads is left in (a row of 337 was missed so).
                everything = ANSI.sub("", client.command("changes all", settle=3.0))
                rows = re.findall(r"(?m)^ *(\d+)  (\d{4}-\d\d-\d\d)  (.+)$", everything)
                self.assertEqual(len(rows), len(ENTRIES), everything[-500:])
                for n, (entry_id, date, _first) in enumerate(ENTRIES, start=1):
                    self.assertEqual(rows[n - 1], (str(n), date, headline(entry_id)), entry_id)
                # One line each: a fraction of the old 80K.
                self.assertLess(len(everything), 90 * (len(ENTRIES) + 5))
                # CHANGES <number>: that entry in full, later paragraphs too
                # (review, 2026-11-13).
                for n, (entry_id, _date, _first) in enumerate(ENTRIES, start=1):
                    if "\n\n" not in DATA.split("@ " + entry_id + " ", 1)[1].split("\n@", 1)[0].strip():
                        continue
                    one = " ".join(client.command(f"changes {n}", settle=2.0).split())
                    self.assertIn(entry_text(entry_id)[-60:], one)
                    break
                said = client.command("changes 9999", settle=1.5)
                self.assertIn("There is no change 9999", said)
                self.assertIn("Syntax", client.command("changes nonsense", settle=1.5))

    def test_full_by_default_every_time_and_the_choice_is_kept(self) -> None:
        self.assertGreaterEqual(len(NEWEST), 5)
        with LiveMud() as mud:
            with mud.connect(timeout=120) as client:
                create_character(client, "Zchgfull", PASSWORD)
                client.must("scroll 0", "Paging disabled")
                first = client.sync("changes")
                second = client.sync("changes")
                # FULL: the ten newest in full, both times; "(new)" only
                # on the first showing.
                self.assertEqual(ids_in_full(first), NEWEST, first[-800:])
                self.assertEqual(first.count("(new)"), 10, first[-800:])
                self.assertEqual(ids_in_full(second), NEWEST, second[-800:])
                self.assertNotIn("(new)", second)
                self.assertIn("CHANGES BRIEF", second)
                said = client.must("changes brief", "CHANGES is BRIEF now")
                self.assertIn("CHANGES FULL", said)
                # BRIEF: read before, so a headline (or gone), not in full.
                third = client.sync("changes")
                self.assertEqual(set(), ids_in_full(third) & NEWEST, third[-800:])
                self.assertIn("CHANGES FULL", third)
                client.must("save", "Saving", "saved", "Ok")
                client.send("quit")
                self.assertTrue(client.wait_closed())
            pfile = (mud.player_dir / "Zchgfull").read_text(encoding="latin-1")
            self.assertIn("\nChangesBrief 1\n", pfile)
            with mud.connect(timeout=120) as client:
                login(client, "Zchgfull", PASSWORD)
                client.must("scroll 0", "Paging disabled")
                kept = client.sync("changes")
                self.assertEqual(set(), ids_in_full(kept) & NEWEST, kept[-800:])
                said = client.must("changes full", "CHANGES is FULL now")
                self.assertIn("CHANGES BRIEF", said)
                back = client.sync("changes")
                self.assertEqual(ids_in_full(back), NEWEST, back[-800:])
                client.must("save", "Saving", "saved", "Ok")
                client.send("quit")
                self.assertTrue(client.wait_closed())
            pfile = (mud.player_dir / "Zchgfull").read_text(encoding="latin-1")
            self.assertNotIn("ChangesBrief", pfile)

    def test_an_old_save_without_the_key_is_full(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as client:
                create_character(client, "Zchgold", PASSWORD)
                client.must("scroll 0", "Paging disabled")
                self.assertEqual(ids_in_full(client.sync("changes")), NEWEST)
                client.must("changes brief", "CHANGES is BRIEF now")
                client.must("save", "Saving", "saved", "Ok")
                client.send("quit")
                self.assertTrue(client.wait_closed())
            # As a file saved before the key was: the line taken out.
            path = mud.player_dir / "Zchgold"
            lines = path.read_text(encoding="latin-1").split("\n")
            self.assertIn("ChangesBrief 1", lines)
            path.write_text("\n".join(l for l in lines if not l.startswith("ChangesBrief")),
                            encoding="latin-1", newline="")
            with mud.connect(timeout=120) as client:
                login(client, "Zchgold", PASSWORD)
                client.must("scroll 0", "Paging disabled")
                # Seen once already: BRIEF would make these headlines.
                said = client.sync("changes")
                self.assertEqual(ids_in_full(said), NEWEST, said[-800:])
                self.assertIn("CHANGES BRIEF", said)
                client.send("quit")

    def test_brief_is_full_once_then_headlines_then_gone(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as client:
                create_character(client, "Zchanger", PASSWORD)
                client.send("scroll 0")
                client.drain(1.0)
                client.must("changes brief", "CHANGES is BRIEF now")
                first = client.command("changes", settle=3.0)
                full = ids_in_full(first)
                second = client.command("changes", settle=3.0)
                client.command("save", settle=1.0)
                client.send("quit")
                self.assertTrue(client.wait_closed())
            with mud.connect(timeout=120) as client:
                login(client, "Zchanger", PASSWORD)
                client.send("scroll 0")
                client.drain(1.0)
                third = client.command("changes", settle=3.0)
                fourth = client.command("changes", settle=3.0)
                client.send("quit")
            self.assertLessEqual(len(full), 10)
            if "Nothing new" not in first:
                self.assertIn("CHANGES ALL lists them, CHANGES <number> reads one.", first)
                self.assertRegex(first, r"\d+ older changes?:")
                # The second and third showings are headlines, no more.
                self.assertEqual(set(), ids_in_full(second) & full, second)
                self.assertTrue(full <= ids_headlined(second), second)
                self.assertTrue(full <= ids_headlined(third), third)
            # Seen three times, they are gone; the next ten, if any are
            # recent enough, take their place.
            self.assertEqual(set(), (ids_in_full(fourth) | ids_headlined(fourth)) & full, fourth)
            self.assertLessEqual(len(ids_in_full(fourth)), 10)
            self.assertIn("CHANGES ALL lists them, CHANGES <number> reads one.", fourth)

    def test_staff_changes_are_shown_to_staff_alone(self) -> None:
        self.assertTrue(STAFF)
        with LiveMud() as mud:
            for name in ("Zmortalchg", "Zstaffchg"):
                with mud.connect(timeout=120) as client:
                    create_character(client, name, PASSWORD)
                    client.send("quit")
                    self.assertTrue(client.wait_closed())
            patch_player_file(mud, "Zstaffchg", Levl=70)
            with mud.connect(timeout=120) as mortal, mud.connect(timeout=120) as imm:
                login(mortal, "Zmortalchg", PASSWORD)
                login(imm, "Zstaffchg", PASSWORD)
                for client in (mortal, imm):
                    client.send("scroll 0")
                    client.drain(1.0)
                said = mortal.command("changes all", settle=3.0)
                said += mortal.command("changes", settle=3.0)
                for entry_id, _date, _first in STAFF:
                    self.assertNotIn(headline(entry_id, staff=True), said)
                    self.assertNotIn(entry_text(entry_id)[-TAIL:], " ".join(said.split()))
                self.assertNotIn("(staff", said)
                self.assertIn(headline(ENTRIES[0][0]), said)
                seen = re.sub(r"\x1b\[[0-9;]*m", "", imm.command("changes all", settle=3.0))
                for entry_id, _date, _first in STAFF:
                    self.assertIn("(staff) " + headline(entry_id, staff=True), seen)
                rows = re.findall(r"(?m)^ *(\d+)  \d{4}-\d\d-\d\d  ", seen)
                self.assertEqual(len(rows), len(ENTRIES) + len(STAFF))

    def test_a_list_past_the_buffer_is_neither_a_crash_nor_a_disconnect(self) -> None:
        """2026-10-21: CHANGES ALL grew past 32,704 bytes. With paging on
        the pager asked alloc_mem for one block that big, and alloc_mem
        aborts the game; with paging off write_to_buffer closed the
        connection at 32,000. Neither may happen for any long output."""
        with LiveMud() as mud:
            with mud.connect(timeout=120) as client:
                create_character(client, "Zreader", PASSWORD)
                client.drain(1.0)
                client.send("scroll 40")
                client.drain(1.0)
                # Paged now (one line an entry is under the pager's
                # 32,000): Return shows the next page, to the oldest.
                said = client.command("changes all", settle=3.0)
                self.assertIn(headline(ENTRIES[0][0]), said)
                for _ in range(20):
                    if headline(ENTRIES[-1][0]) in said:
                        break
                    said += client.command("", settle=1.0)
                self.assertIn(headline(ENTRIES[-1][0]), said, "the oldest arrives too")
                client.send("scroll 0")
                client.drain(1.0)
                said = client.command("changes all", settle=3.0)
                self.assertIn(headline(ENTRIES[-1][0]), said)
                self.assertIn("You say", client.command("say still here", settle=1.5))
            self.assertIsNone(mud.proc.poll(), "the game is still running")


if __name__ == "__main__":
    unittest.main()
