"""A Legacy record that cannot be read just now is not a missing one
(review finding 10, 2026-12-02).

legacy.c reads a past life's percents from its pre-remort snapshot
(PLAYER_VER_DIR/<Name>/<Name>.<stamp>.remort) the first time they are
asked for, and writes what it found into the character's file. It used to
write LEGACY_SRC_MISSING -- every ability 20%, for good -- whenever the
read came back empty, so a snapshot unreadable for a moment (a permission
slip, an I/O error, a copy half written) cost the player their percents
permanently. Now only true absence is missing: an I/O failure leaves the
life unknown, keeps nothing at the floor, and is read again before a pick
is kept. Synthetic Z characters in disposable worlds; the failures are an
unreadable file, a truncated snapshot and the test-only fault file
(TOC_FAULT_FILE, "legacy-read").

A missing snapshot DIRECTORY (review, 2026-12-02, live-reproduced) is not
missing either: a versions directory away for a moment lowered a pick to
20% for good. It is unknown now (never saved), a pick is kept at the floor
meanwhile, and a pick at the floor -- unknown, or recorded missing by an
older binary -- is looked for again at login and LEGACY LIST and rises to
the remembered percent when the snapshot is there (never lowered).
"""
from __future__ import annotations

import os
import re
import shutil
import unittest

from live_mud import LiveMud, login, skip_reason
from test_new_abilities_phase1 import make, PW
from test_new_abilities_stage4 import (SNAPSHOT, add_lines, file_text, numbered, quit_out,
                                      skills_in_file)

SKIP = skip_reason()
WARRIOR = 3
ROOM = 4207
UNREAD = "could not be read just now"


def snapshot_path(mud, name: str):
    vdir = mud.player_dir / "versions" / name
    vdir.mkdir(parents=True, exist_ok=True)
    return vdir / ("%s.20261101_120000.remort" % name)


def write_snapshot(mud, name: str, truncated: bool = False) -> None:
    text = SNAPSHOT.format(name=name)
    if truncated:
        text = text[:text.index("Sk 77")]       # cut before the player section's End
    snapshot_path(mud, name).write_text(text, encoding="latin-1")


def one_life(mud, name: str) -> None:
    """A warrior whose one past life was a mage of the mages' guild."""
    make(mud, name, Cla=WARRIOR, Gui=WARRIOR, Levl=30, NumRemorts=1,
         ListRemorts="0 0 ~", Room=ROOM, AbilVer=4)


def options(client) -> str:
    client.sync("scroll 0")
    return client.sync("legacy")


def hide_dir(mud, name: str):
    """The character's snapshot directory taken away; where it went."""
    vdir = mud.player_dir / "versions" / name
    away = mud.root / ("hidden-" + name)
    vdir.rename(away)
    return away


def restore_dir(mud, name: str, away) -> None:
    """Put back what was hidden; saves meanwhile made a new directory."""
    vdir = mud.player_dir / "versions" / name
    vdir.mkdir(parents=True, exist_ok=True)
    for entry in away.iterdir():
        shutil.move(str(entry), str(vdir / entry.name))
    away.rmdir()


def no_record(test, mud, name: str) -> None:
    text = file_text(mud, name)
    test.assertNotRegex(text, r"\nLegacyLife 1 ", "an unreadable record was saved")
    test.assertNotIn("\nLegacy 1 ", text)


@unittest.skipIf(SKIP is not None, SKIP or "")
class TransientReadTests(unittest.TestCase):
    @unittest.skipIf(hasattr(os, "geteuid") and os.geteuid() == 0, "root reads a mode-000 file")
    def test_an_unreadable_snapshot_is_read_again_before_the_pick(self) -> None:
        with LiveMud() as mud:
            one_life(mud, "Zlgunread")
            write_snapshot(mud, "Zlgunread")
            path = snapshot_path(mud, "Zlgunread")
            path.chmod(0)
            try:
                with mud.connect(timeout=120) as c:
                    login(c, "Zlgunread", PW)
                    shown = options(c)
                    self.assertIn(UNREAD, shown)
                    self.assertIn("Keep Fireball from your mage life?", c.sync("fireball"))
                    said = c.sync("yes")
                    self.assertIn(UNREAD, said)
                    self.assertNotIn("You keep", said)
                    quit_out(c)
                no_record(self, mud, "Zlgunread")
                self.assertNotIn("fireball", skills_in_file(mud, "Zlgunread"))
            finally:
                path.chmod(0o644)

            with mud.connect(timeout=120) as c:
                login(c, "Zlgunread", PW)
                shown = options(c)
                self.assertNotIn(UNREAD, shown)
                self.assertEqual(numbered(shown)["fireball"][2], 55)
                c.sync("fireball")
                self.assertIn("You keep Fireball from your mage life, at 55%.", c.sync("yes"))
                quit_out(c)
            self.assertEqual(skills_in_file(mud, "Zlgunread").get("fireball"), 55)
            self.assertRegex(file_text(mud, "Zlgunread"), r"\nLegacyLife 1 2 ")

    def test_a_fault_and_a_truncated_copy_record_nothing_then_the_percent(self) -> None:
        with LiveMud() as mud:
            one_life(mud, "Zlgfault")
            write_snapshot(mud, "Zlgfault")
            fault = mud.root / "fault.once"
            mud.extra_env["TOC_FAULT_FILE"] = str(fault)
            mud.restart()

            # An I/O error reading the snapshot directory: once.
            fault.write_text("legacy-read\n")
            with mud.connect(timeout=120) as c:
                login(c, "Zlgfault", PW)
                shown = options(c)
                self.assertFalse(fault.exists(), "the fault fired")
                self.assertIn(UNREAD, shown)
                self.assertEqual(numbered(shown)["fireball"][2], 20)    # the floor, for now
                # Read again at the pick: failing again keeps nothing.
                c.sync("fireball")
                fault.write_text("legacy-read\n")
                said = c.sync("yes")
                self.assertFalse(fault.exists())
                self.assertIn(UNREAD, said)
                c.sync("save")
                no_record(self, mud, "Zlgfault")
                # The retry answers: CONFIRM again keeps it at what it was.
                self.assertIn("You keep Fireball from your mage life, at 55%.", c.sync("yes"))
                quit_out(c)
            self.assertEqual(skills_in_file(mud, "Zlgfault").get("fireball"), 55)

            # A snapshot cut short is a copy half made, not an absent one.
            one_life(mud, "Zlgtrunc")
            write_snapshot(mud, "Zlgtrunc", truncated=True)
            with mud.connect(timeout=120) as c:
                login(c, "Zlgtrunc", PW)
                self.assertIn(UNREAD, options(c))
                quit_out(c)
            no_record(self, mud, "Zlgtrunc")
            write_snapshot(mud, "Zlgtrunc")
            with mud.connect(timeout=120) as c:
                login(c, "Zlgtrunc", PW)
                self.assertEqual(numbered(options(c))["fireball"][2], 55)
                quit_out(c)
            self.assertRegex(file_text(mud, "Zlgtrunc"), r"\nLegacyLife 1 2 ")

    def test_true_absence_is_still_twenty_percent(self) -> None:
        with LiveMud() as mud:
            one_life(mud, "Zlgabsent")          # its saves' directory, no .remort in it
            one_life(mud, "Zlgother")           # a directory, but no snapshot of that life
            other = snapshot_path(mud, "Zlgother").parent
            (other / "Zlgother.20261101_120000.save").write_text("#PLAYER\nEnd\n")
            for name in ("Zlgabsent", "Zlgother"):
                with mud.connect(timeout=120) as c:
                    login(c, name, PW)
                    shown = options(c)
                    self.assertNotIn(UNREAD, shown)
                    self.assertEqual({p for _, _, p in numbered(shown).values()}, {20})
                    c.sync("fireball")
                    self.assertIn("You keep Fireball from your mage life, at 20%.", c.sync("yes"))
                    quit_out(c)
                self.assertRegex(file_text(mud, name), r"\nLegacyLife 1 3 ", name)
                self.assertEqual(skills_in_file(mud, name).get("fireball"), 20)
                # Looked for again at the next login: still none, still 20%.
                with mud.connect(timeout=120) as c:
                    login(c, name, PW)
                    self.assertNotIn("record has been found", c.transcript)
                    self.assertIn("kept Fireball (level", c.sync("legacy list"))
                    quit_out(c)
                self.assertRegex(file_text(mud, name), r"\nLegacyLife 1 3 ", name)
                self.assertEqual(skills_in_file(mud, name).get("fireball"), 20)


@unittest.skipIf(SKIP is not None, SKIP or "")
class MissingDirectoryTests(unittest.TestCase):
    def test_a_hidden_directory_is_unknown_and_the_pick_rises_when_it_returns(self) -> None:
        with LiveMud() as mud:
            one_life(mud, "Zlghidden")
            write_snapshot(mud, "Zlghidden")
            with mud.connect(timeout=120) as c:
                login(c, "Zlghidden", PW)
                away = hide_dir(mud, "Zlghidden")
                shown = options(c)
                self.assertNotIn(UNREAD, shown)
                self.assertEqual(numbered(shown)["fireball"][2], 20)
                c.sync("fireball")
                self.assertIn("You keep Fireball from your mage life, at 20%.", c.sync("yes"))
                quit_out(c)
            # Unknown, not missing: nothing recorded of the life, the pick kept.
            text = file_text(mud, "Zlghidden")
            self.assertNotRegex(text, r"\nLegacyLife 1 ")
            self.assertIn("\nLegacy 1 'fireball'", text)
            self.assertEqual(skills_in_file(mud, "Zlghidden").get("fireball"), 20)

            restore_dir(mud, "Zlghidden", away)
            with mud.connect(timeout=120) as c:
                login(c, "Zlghidden", PW)
                c.sync("look")
                self.assertIn("Fireball, kept from it, rises to 55%", c.transcript)
                self.assertIn("kept Fireball (level", c.sync("legacy list"))
                quit_out(c)
            self.assertEqual(skills_in_file(mud, "Zlghidden").get("fireball"), 55)
            self.assertRegex(file_text(mud, "Zlghidden"), r"\nLegacyLife 1 2 ")

    def test_a_pick_saved_missing_rises_never_falls(self) -> None:
        with LiveMud() as mud:
            # Saves an older binary wrote with the directory away: the life
            # recorded missing and the pick at the floor. Then the snapshot
            # directory is back.
            for name, had in (("Zlgfloor", 20), ("Zlgearned", 70)):
                one_life(mud, name)
                add_lines(mud, name, ["LegacyLife 1 3 0", "Legacy 1 'fireball'",
                                      "Sk %d 'fireball'" % had])
                write_snapshot(mud, name)
            with mud.connect(timeout=120) as c:
                login(c, "Zlgfloor", PW)
                c.sync("look")
                self.assertIn("Fireball, kept from it, rises to 55%", c.transcript)
                quit_out(c)
            self.assertEqual(skills_in_file(mud, "Zlgfloor").get("fireball"), 55)
            self.assertRegex(file_text(mud, "Zlgfloor"), r"\nLegacyLife 1 2 ")
            # Practised past the record meanwhile: never lowered.
            with mud.connect(timeout=120) as c:
                login(c, "Zlgearned", PW)
                c.sync("look")
                self.assertNotIn("rises to", c.transcript)
                self.assertIn("70%", c.sync("legacy list"))
                quit_out(c)
            self.assertEqual(skills_in_file(mud, "Zlgearned").get("fireball"), 70)

    def test_a_pick_saved_missing_waits_while_the_directory_is_away(self) -> None:
        with LiveMud() as mud:
            one_life(mud, "Zlgaway")
            add_lines(mud, "Zlgaway", ["LegacyLife 1 3 0", "Legacy 1 'fireball'",
                                       "Sk 20 'fireball'"])
            write_snapshot(mud, "Zlgaway")
            away = hide_dir(mud, "Zlgaway")
            with mud.connect(timeout=120) as c:
                login(c, "Zlgaway", PW)
                self.assertIn("20%", c.sync("legacy list"))
                quit_out(c)
            self.assertRegex(file_text(mud, "Zlgaway"), r"\nLegacyLife 1 3 ")
            self.assertEqual(skills_in_file(mud, "Zlgaway").get("fireball"), 20)
            restore_dir(mud, "Zlgaway", away)
            with mud.connect(timeout=120) as c:
                login(c, "Zlgaway", PW)
                # LEGACY LIST looks again too.
                self.assertIn("55%", c.sync("legacy list"))
                quit_out(c)
            self.assertEqual(skills_in_file(mud, "Zlgaway").get("fireball"), 55)


class SourceTests(unittest.TestCase):
    def test_only_absence_is_recorded_as_missing(self) -> None:
        from test_new_abilities_phase1 import src
        text = src("legacy.c")
        self.assertIn('recovery_fault( "legacy-read" )', text)
        self.assertIn("errno == ENOENT", text)
        self.assertEqual(len(re.findall(r"= LEGACY_SRC_MISSING;", text)), 1)
        # A missing directory is unknown, never recorded as missing.
        self.assertIn("return LEGACY_READ_NODIR;", text)
        self.assertIn("legacy_picks_recheck( ch );", text)


if __name__ == "__main__":
    unittest.main()
