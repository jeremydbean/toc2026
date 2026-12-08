"""Two small fixes from a day's play log (Dec 8, 2026).

1. A login dropped at the MOTD left its "connect" row in log/logins.tsv
   open: close_socket wrote a logout only for CON_PLAYING, so the website
   showed the character still connected. DESCRIPTOR_DATA.login_logged
   (src/comm.c) now closes it as "linkdead".
2. A player read HELP BUFF and typed WALKTO HERMIE: "You know of nowhere
   called 'hermie'". She stands wherever the staff or a restart put her,
   so WALKTO looks for her (walkto_hermie, src/walkto.c).
"""
from __future__ import annotations

import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zmotdwalk1"
TEMPLE = 4207
SQUARE = 3014


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def rows(mud, name: str) -> list[list[str]]:
    path = mud.root / "log" / "logins.tsv"
    text = path.read_text(encoding="latin-1") if path.exists() else ""
    return [r.split("\t") for r in text.splitlines() if f"\t{name}\t" in r]


class SourceTests(unittest.TestCase):
    def test_a_login_short_of_playing_is_closed(self) -> None:
        comm = src("comm.c")
        self.assertEqual(comm.count("d->login_logged = TRUE;"), 2)
        self.assertIn("if ( dclose->login_logged && !IS_NPC(ch) )", comm)

    def test_walkto_knows_hermie(self) -> None:
        self.assertIn('!str_cmp( argument, "hermie" )', src("walkto.c"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_motd_drop_and_walkto_hermie(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zmotddrop")
            make(mud, "Zhermstaff", Levl=70, Room=SQUARE)
            make(mud, "Zhermwalk", Levl=20, Room=TEMPLE,
                 HMV="2000 2000 100 100 500 500")

            # Name and password, then gone at the MOTD.
            with mud.connect(timeout=120) as c:
                c.expect("by what name", "name:")
                c.send("Zmotddrop")
                c.expect("password")
                c.send(PW)
                c.drain(1.5)
            c.wait_closed()
            for _ in range(20):
                events = [r[3] for r in rows(mud, "Zmotddrop")]
                if events and events[-1] != "connect":
                    break
                time.sleep(0.5)
            self.assertEqual(events[-2:], ["connect", "linkdead"], events)

            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as me:
                login(staff, "Zhermstaff", PW)
                login(me, "Zhermwalk", PW)
                me.sync("scroll 0")
                missing = me.sync("walkto hermie")
                self.assertIn("Hermie is not in the world just now", missing)

                self.assertIn("taking requests", staff.sync("spellup"))
                # No sync barrier here: any command would stop the walk.
                mark = len(me.transcript)
                me.send("walkto hermie")
                me.expect("You have arrived", timeout=40)
                walked = me.transcript[mark:]
                self.assertIn("You set off for Hermie", walked)
                self.assertNotIn("nowhere called", walked)
                self.assertIn("Hermie", me.sync("look"))


if __name__ == "__main__":
    unittest.main()
