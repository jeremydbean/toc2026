"""GOTO, GATE, PORTAL and EARTH TRAVEL to an area by name (owner, 2026-12-01).

WALKTO's own list (area/walkto.dat 'area' rows, walkto_area_entrance in
src/walkto.c) names an area's entrance. GOTO goes there when no character,
object or room has the name; the travel spells when no character answers
to it (travel_destination, magic.c), and the entrance must pass every rule
the spell keeps for a character's room. A player's name always wins.
Synthetic Z characters in disposable worlds.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, room_of, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zareapw123"
TEMPLE = 4207
POOLS = dict(HMV="5000 5000 5000 5000 5000 5000", HMVP="5000 5000 5000")


def walkto_area(name: str) -> int:
    for line in (ROOT / "area" / "walkto.dat").read_text(encoding="latin-1").splitlines():
        cols = line.split("\t")
        if cols[0] == "area" and cols[2].lower().startswith(name.lower()):
            return int(cols[1])
    raise AssertionError(name)


HYRULE = walkto_area("Hyrule")
ANCALADOR = walkto_area("Ancalador")          # an entrance with no flags
BATTLEGROUND = walkto_area("Battleground")    # a no-recall entrance


class SourceTests(unittest.TestCase):
    def test_one_list_and_one_finder(self) -> None:
        walkto = (ROOT / "src" / "walkto.c").read_text(encoding="latin-1")
        self.assertIn("ROOM_INDEX_DATA *walkto_area_entrance(", walkto)
        magic = (ROOT / "src" / "magic.c").read_text(encoding="latin-1")
        finder = magic[magic.index("ROOM_INDEX_DATA *travel_destination("):]
        finder = finder[:finder.index("\n}\n")]
        # A character first, a player's name next, the area last, and the
        # entrance through the same rules as a character's room.
        self.assertLess(finder.index("travel_target("), finder.index("travel_player_named("))
        self.assertLess(finder.index("travel_player_named("), finder.index("walkto_area_entrance("))
        self.assertIn("travel_room_refuses( ch, room, mode )", finder)
        target = magic[magic.index("CHAR_DATA *travel_target("):]
        self.assertIn("travel_room_refuses( ch, room, mode )", target[:target.index("\n}\n")])
        self.assertIn("walkto_area_entrance(", (ROOT / "src" / "act_wiz.c").read_text(encoding="latin-1"))


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_goto_gate_portal_and_earth_travel_to_areas(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zareagod", Levl=70, Room=TEMPLE)
            make(mud, "Zareamage", Cla=0, Gui=0, Levl=30, Room=TEMPLE,
                 Sk="100 'gate'", **POOLS)
            make(mud, "Zareanecro", Cla=5, Gui=5, Levl=30, Room=TEMPLE,
                 Sk="100 'earth travel'", **POOLS)
            make(mud, "Zareacler", Cla=1, Gui=1, Levl=35, Room=TEMPLE,
                 Sk="100 'portal'", **POOLS)
            make(mud, "Zareafriend", Levl=28, Room=1100)
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as mage, \
                    mud.connect(timeout=120) as necro, mud.connect(timeout=120) as cler, \
                    mud.connect(timeout=120) as friend:
                login(god, "Zareagod", PW)
                login(mage, "Zareamage", PW)
                login(necro, "Zareanecro", PW)
                login(cler, "Zareacler", PW)
                login(friend, "Zareafriend", PW)
                friend.must("nosummon", "no longer immune")

                # GOTO an area's name: its WALKTO entrance.
                god.sync("goto hyrule")
                self.assertEqual(room_of(god, "Zareagod"), HYRULE)
                god.sync("goto ancalador")
                self.assertEqual(room_of(god, "Zareagod"), ANCALADOR)
                self.assertIn("No place like that", god.sync("goto zzqqxnowhere"))
                god.sync(f"goto {TEMPLE}")

                # GATE to a legal entrance; refused at a no-recall one.
                for vnum, no_recall in ((ANCALADOR, False), (BATTLEGROUND, True)):
                    flags = re.search(r"Room flags: (\d+)\.", god.must(f"at {vnum} stat room", "Room flags"))
                    self.assertEqual(bool(int(flags.group(1)) & 8192), no_recall, vnum)
                said = mage.sync("cast gate ancalador", timeout=60)
                self.assertNotIn("You failed", said)
                self.assertEqual(room_of(god, "Zareamage"), ANCALADOR)
                god.sync(f"transfer zareamage {TEMPLE}")
                god.sync("restore zareamage")
                said = mage.sync("cast gate battleground", timeout=60)
                self.assertIn("You failed", said)
                self.assertEqual(room_of(god, "Zareamage"), TEMPLE)

                # A player's name still takes the gate to the player.
                god.sync("restore zareamage")
                mage.sync("cast gate zareafriend", timeout=60)
                self.assertEqual(room_of(god, "Zareamage"), 1100)

                # EARTH TRAVEL the same.
                necro.sync("cast 'earth travel' ancalador", timeout=60)
                self.assertEqual(room_of(god, "Zareanecro"), ANCALADOR)
                god.sync(f"transfer zareanecro {TEMPLE}")
                god.sync("restore zareanecro")
                self.assertIn("You failed", necro.sync("cast 'earth travel' battleground", timeout=60))
                self.assertEqual(room_of(god, "Zareanecro"), TEMPLE)

                # PORTAL opens onto the entrance; ENTER goes through.
                said = cler.sync("cast portal ancalador", timeout=60)
                self.assertIn("A portal has opened at your target.", said)
                cler.sync("enter portal")
                self.assertEqual(room_of(god, "Zareacler"), ANCALADOR)
                god.sync(f"transfer zareacler {TEMPLE}")
                god.sync("restore zareacler")
                self.assertIn("You failed", cler.sync("cast portal battleground", timeout=60))

                for c in (mage, necro, cler, friend):
                    c.send("quit")


if __name__ == "__main__":
    unittest.main()
