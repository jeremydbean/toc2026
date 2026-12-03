"""The big update login alert and UPDATE (owner, 2026-12-02).

A character who played before the big update is shown a short box at every
login -- the update's name, HELP UPDATE for the page, UPDATE CLEAR (or
UPDATE OK) to stop it -- until they clear it; the cleared id is saved as
UpdateSeen. A character made after it is marked at creation and never
shown it. The id lives in one place (changes.c, BIG_UPDATE_ID);
TOC_UPDATE_ID stands in for it, which is how these tests bump it. HELP
UPDATE (WHATSNEW) lists the release with a HELP page for each line.
Synthetic Z characters in disposable worlds.
"""
from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "webadmin"))
sys.path.insert(0, str(ROOT / "tools"))
import help_index  # noqa: E402
import help_audit  # noqa: E402

SKIP = skip_reason()
PW = "Zupdatepw1"
ALERT = "BIG UPDATE:"
RULE = re.compile(r"^[\s\-=_*~+#|:.<>]{4,}$")


def changes_src() -> str:
    return (ROOT / "src" / "changes.c").read_text(encoding="latin-1")


def shipped_id() -> str:
    m = re.search(r'#define BIG_UPDATE_ID\s+"([^"]+)"', changes_src())
    assert m, "BIG_UPDATE_ID not found in src/changes.c"
    return m.group(1)


def make(mud: LiveMud, name: str) -> str:
    """A new character, quit at once; what its creation login showed."""
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
        return c.transcript


def from_before(mud: LiveMud, name: str) -> None:
    """Make the saved file one from before the update: no UpdateSeen."""
    path = mud.player_dir / name
    lines = [line for line in path.read_text(encoding="latin-1").split("\n")
             if line.split(" ")[0] != "UpdateSeen"]
    path.write_text("\n".join(lines), encoding="latin-1", newline="")


def saved_seen(mud: LiveMud, name: str) -> str | None:
    m = re.search(r"(?m)^UpdateSeen (\S+)$",
                  (mud.player_dir / name).read_text(encoding="latin-1"))
    return m.group(1) if m else None


def visit(mud: LiveMud, name: str, *commands: str) -> tuple[str, bytes, list[str]]:
    """Log in, run commands, quit: the login's text and raw bytes, and each
    command's answer."""
    with mud.connect(timeout=120) as c:
        login(c, name, PW)
        shown, raw = c.transcript, c.raw
        answers = [c.sync(cmd, timeout=30) for cmd in commands]
        c.send("quit")
        assert c.wait_closed(), name
        return shown, raw, answers


def alert_lines(text: str) -> list[str]:
    """The alert's lines, from its top rule to its bottom one."""
    lines = text.replace("\r", "").split("\n")
    at = next(i for i, line in enumerate(lines) if ALERT in line)
    top = at
    while top > 0 and lines[top - 1].strip() and not RULE.match(lines[top]):
        top -= 1
    bottom = at
    while bottom + 1 < len(lines) and lines[bottom + 1].strip() and not RULE.match(lines[bottom]):
        bottom += 1
    return lines[top:bottom + 1]


def words(text: str) -> str:
    return " ".join(text.split())


@unittest.skipIf(SKIP is not None, SKIP or "")
class UpdateAlertLiveTests(unittest.TestCase):
    def test_alert_until_cleared_saved_and_bumped(self) -> None:
        with LiveMud() as mud:
            # Made after the update: marked at creation, never shown.
            made = make(mud, "Zupdold")
            self.assertNotIn(ALERT, made)
            self.assertEqual(saved_seen(mud, "Zupdold"), shipped_id())
            shown, _, _ = visit(mud, "Zupdold")
            self.assertNotIn(ALERT, shown)

            # A character from before it is shown it at every login.
            from_before(mud, "Zupdold")
            for _ in range(2):
                shown, _, _ = visit(mud, "Zupdold")
                self.assertEqual(shown.count(ALERT), 1, shown[-3000:])
                box = alert_lines(shown)
                self.assertLessEqual(len(box), 8, box)
                self.assertTrue(all(len(line) <= 79 for line in box), box)
                said = words(" ".join(box))
                self.assertIn("HELP UPDATE for what's new.", said)
                # The dungeons have a line of their own (owner, Dec 3, 2026).
                self.assertIn("NEW: random dungeons, levels 5 to 59 -- HELP DUNGEON.", said)
                self.assertIn("UPDATE CLEAR (or UPDATE OK) to stop this notice.", said)
                self.assertIsNone(saved_seen(mud, "Zupdold"))

            # UPDATE alone is the page; UPDATE CLEAR stops it, saved.
            shown, _, (page, nonsense, cleared, again) = visit(
                mud, "Zupdold", "update", "update maybe", "update clear", "update clear")
            self.assertIn(ALERT, shown)
            self.assertIn("HELP NEW ABILITIES", page)
            self.assertIn("Syntax", nonsense)
            self.assertIn("will not show at login again", cleared)
            self.assertIn("already off", again)
            self.assertEqual(saved_seen(mud, "Zupdold"), shipped_id())
            shown, _, _ = visit(mud, "Zupdold")
            self.assertNotIn(ALERT, shown)

            # UPDATE OK does the same.
            make(mud, "Zupdok")
            from_before(mud, "Zupdok")
            shown, _, (ok,) = visit(mud, "Zupdok", "update ok")
            self.assertIn(ALERT, shown)
            self.assertIn("will not show at login again", ok)
            shown, _, _ = visit(mud, "Zupdok")
            self.assertNotIn(ALERT, shown)

            # Staff are shown it too.
            make(mud, "Zupdstaff")
            from_before(mud, "Zupdstaff")
            patch_player_file(mud, "Zupdstaff", Levl=61)
            shown, _, _ = visit(mud, "Zupdstaff")
            self.assertIn(ALERT, shown)

            # The next big update: a new id, and it shows again until
            # cleared -- and a file saved before stays as it was.
            mud.extra_env["TOC_UPDATE_ID"] = "2027-01-next"
            mud.restart()
            shown, _, (cleared,) = visit(mud, "Zupdold", "update clear")
            self.assertIn(ALERT, shown)
            self.assertEqual(saved_seen(mud, "Zupdold"), "2027-01-next")
            shown, _, _ = visit(mud, "Zupdold")
            self.assertNotIn(ALERT, shown)
            shown, _, _ = visit(mud, "Zupdok")
            self.assertIn(ALERT, shown)

    def test_colour_off_and_screenreader(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zupdplain")
            visit(mud, "Zupdplain", "color off")
            from_before(mud, "Zupdplain")
            shown, raw, _ = visit(mud, "Zupdplain")
            self.assertIn(ALERT, shown)
            self.assertNotIn(b"\x1b[", raw)
            box = alert_lines(shown)
            self.assertTrue(all(line.isascii() for line in box), box)
            self.assertNotIn("{0", shown)

            make(mud, "Zupdreader")
            visit(mud, "Zupdreader", "screenreader")
            from_before(mud, "Zupdreader")
            shown, raw, _ = visit(mud, "Zupdreader")
            self.assertNotIn(b"\x1b[", raw)
            lines = shown.replace("\r", "").split("\n")
            at = next(i for i, line in enumerate(lines) if ALERT in line)
            near = lines[max(0, at - 2):at + 6]
            for line in near:
                self.assertIsNone(RULE.match(line), near)
                self.assertFalse(line.strip().startswith(("|", "+")), near)
            said = words(" ".join(near))
            self.assertIn("HELP UPDATE for what's new.", said)
            self.assertIn("UPDATE CLEAR (or UPDATE OK) to stop this notice.", said)

    def test_help_update_and_whatsnew(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zupdhelp")
            # HELP UPDATE fits one screen at the default page length.
            _, _, answers = visit(mud, "Zupdhelp", "help update", "help whatsnew",
                                  "help what's new", "scroll 0", "help news", "help changes")
            update, whatsnew, whats, _, news, changes = answers
            self.assertNotIn("Hit Return", update)
            for page in (update, whatsnew, whats):
                self.assertIn("big update of December 2026", page)
                self.assertIn("HELP LEGACY", page)
            self.assertIn("HELP UPDATE", news)
            self.assertIn("UPDATE", changes.split("See also:", 1)[1])


class UpdateAlertSourceTests(unittest.TestCase):
    def entries(self):
        return help_index.load_helps(ROOT / "area")

    def page(self, entries):
        res = help_index.resolve(entries, "update", 1)
        self.assertIsNotNone(res.entry)
        return res.entry

    def test_every_help_ref_on_the_page_reaches_a_mortal_page(self) -> None:
        entries = self.entries()
        page = self.page(entries)
        for word in ("whatsnew", "whats new", "what's new", "big update"):
            self.assertIs(help_index.resolve(entries, word, 1).entry, page, word)
        refs = [m.group(1).strip("'") for m in help_audit.HELP_REF.finditer(page.text)]
        for wanted in ("NEW ABILITIES", "HEROISM", "VESPER", "PRANKS", "LEGACY", "PSIONICS",
                       "ASCENDANCE", "COOLDOWNS", "BESTIARY", "GEAR", "GEAR FOCUS"):
            self.assertIn(wanted, refs)
        for ref in refs:
            res = help_index.resolve(entries, ref.lower(), 1)
            self.assertIsNotNone(res.entry, ref)
            self.assertLessEqual(res.entry.level, 1, ref)
            self.assertIn(ref.lower(), res.entry.words, ref)
        for line in page.text.splitlines():
            self.assertLessEqual(len(line), 79, line)
            self.assertTrue(line.isascii(), line)

    def test_one_place_saved_key_and_command(self) -> None:
        text = changes_src()
        self.assertEqual(text.count("#define BIG_UPDATE_ID "), 1)
        self.assertIn('getenv( "TOC_UPDATE_ID" )', text)
        save = (ROOT / "src" / "save.c").read_text(encoding="latin-1")
        self.assertIn('fprintf( fp, "UpdateSeen %s\\n", ch->pcdata->update_seen );', save)
        self.assertIn('!str_cmp( word, "UpdateSeen" )', save)
        interp = (ROOT / "src" / "interp.c").read_text(encoding="latin-1")
        self.assertRegex(interp, r'\{ "update",\s+do_update,\s+POS_DEAD,\s+0,')
        comm = (ROOT / "src" / "comm.c").read_text(encoding="latin-1")
        login_seq = comm.split("legacy_login( ch );", 1)[1]
        self.assertIn("update_alert_login( ch, is_new_character );", login_seq.split("report_login_notice", 1)[0])


if __name__ == "__main__":
    unittest.main()
