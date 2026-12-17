"""The owner's calls on what the help review left open (2026-12-01: "fix
all that").

1. Dawn the Wand Maker sells to any guild (const.c) but stood inside the
   University, whose guards admit only mages. She now stands outside its
   south doors (room 4319), and WALKTO DAWN goes there.
2. Ventriloquate had class levels and no seller: Dawn sold it (Vesper
   the illusionist does since stage 3b).
3. A TRAITOR was refused only at PRACTICE; GAIN and TRAIN refuse too.
4. GREETING no longer gives the 1990s implementors' e-mail addresses.

Synthetic Z characters in a disposable world.
"""
from __future__ import annotations

import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zfollow12"
DAWN_ROOM = 4319
QUIET = 4207          # the Temple: no guild guard
PLR_TRAITOR = 1 << 27
REFUSED = "I don't train TRAITORS!!!"


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


class SourceTests(unittest.TestCase):
    def test_dawn_ventriloquate_and_the_greeting(self) -> None:
        dresden = (ROOT / "area" / "dresden.are").read_text(encoding="latin-1")
        self.assertIn("M 0 40    1  4319 ", dresden)
        walkto = (ROOT / "area" / "walkto.dat").read_text(encoding="latin-1")
        self.assertIn("trainer\t4319\tDawn the Wand Maker", walkto)
        const = (ROOT / "src" / "const.c").read_text(encoding="latin-1")
        dawn = const[const.index("/* 21 Dawn the Wand Maker"):]
        # Trickery moved to Vesper in the Dark Alley (stage 3b).
        self.assertNotIn('"trickery"', dawn[:dawn.index("/* 22")])
        self.assertIn('"arcane studies"', dawn[:dawn.index("/* 22")])
        toc = (ROOT / "area" / "toc.are").read_text(encoding="latin-1")
        greeting = toc[toc.index("-1 GREETING~"):]
        greeting = greeting[:greeting.index("\n~")]
        for gone in ("kersur.net", "wxs.nl", "starlink.com", "eudoramail.com"):
            self.assertNotIn(gone, greeting)
        self.assertIn("BUG, TYPO or IDEA", greeting)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_any_guild_buys_from_dawn_and_a_traitor_is_refused(self) -> None:
        with LiveMud() as mud:
            # A mage in the warriors' guild: Dawn serves any guild, and arcane
            # studies is for mages and clerics only (owner, 2026-12-16).
            make(mud, "Zfmage", Cla=0, Gui=3, Levl=10, Trai=20, Room=DAWN_ROOM)
            # A warrior in the warriors' guild: Dawn serves any guild, but
            # arcane studies is not offered to warriors.
            make(mud, "Zfwarrior", Cla=3, Gui=3, Levl=10, Trai=20, Room=DAWN_ROOM)
            # Away from the guild guard at DAWN_ROOM, who knocks a traitor
            # into the wall before any trainer could refuse one.
            make(mud, "Zftraitor", Cla=3, Gui=3, Levl=10, Trai=20, Prac=10,
                 Room=QUIET, Act=PLR_TRAITOR)
            make(mud, "Zfstaff", Levl=70, Room=QUIET)
            with mud.connect(timeout=120) as pc:
                login(pc, "Zfmage", PW)
                pc.sync("scroll 0")
                self.assertIn("The wand maker is here", pc.sync("look"))
                listed = pc.sync("gain list")
                self.assertIn("arcane studies", listed, listed)
                # Trickery is Vesper's now (tests/test_new_abilities_stage3b.py).
                self.assertNotIn("trickery", listed, listed)
                self.assertNotIn("only train members", listed)
                said = pc.sync("gain arcane studies")
                self.assertNotIn("can't", said.lower(), said)
                pc.send("quit")
                self.assertTrue(pc.wait_closed())
            self.assertIn("'vortex'",
                          (mud.player_dir / "Zfmage").read_text(encoding="latin-1"))

            with mud.connect(timeout=120) as pc:
                login(pc, "Zfwarrior", PW)
                pc.sync("scroll 0")
                listed = pc.sync("gain list")
                self.assertNotIn("only train members", listed)
                self.assertNotIn("arcane studies", listed, listed)
                pc.send("quit")
                self.assertTrue(pc.wait_closed())

            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as pc:
                login(staff, "Zfstaff", PW)
                staff.sync("load mob 40")
                login(pc, "Zftraitor", PW)
                pc.sync("scroll 0")
                for command in ("gain list", "train str", "practice"):
                    said = pc.sync(command)
                    self.assertIn(REFUSED, said, (command, said))
                    self.assertNotIn("You train", said)
                pc.send("quit")
                self.assertTrue(pc.wait_closed())
            self.assertIn("\nTrai 20\n", (mud.player_dir / "Zftraitor").read_text(encoding="latin-1"))


if __name__ == "__main__":
    unittest.main()
