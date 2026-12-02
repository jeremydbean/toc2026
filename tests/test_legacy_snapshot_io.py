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
"""
from __future__ import annotations

import os
import re
import unittest

from live_mud import LiveMud, login, skip_reason
from test_new_abilities_phase1 import make, PW
from test_new_abilities_stage4 import SNAPSHOT, file_text, numbered, quit_out, skills_in_file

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
            one_life(mud, "Zlgabsent")          # no snapshot directory at all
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


class SourceTests(unittest.TestCase):
    def test_only_absence_is_recorded_as_missing(self) -> None:
        from test_new_abilities_phase1 import src
        text = src("legacy.c")
        self.assertIn('recovery_fault( "legacy-read" )', text)
        self.assertIn("errno == ENOENT", text)
        self.assertEqual(len(re.findall(r"= LEGACY_SRC_MISSING;", text)), 1)


if __name__ == "__main__":
    unittest.main()
