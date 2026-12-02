"""SMOKE CLOUD inside a ROPE TRICK pocket that ends (review, 2026-12-02).

abilities_trick.c kept the smoke-filled room as a pointer in its smoke[]
table. A pocket room is the one kind of room that is freed (extract_room,
when room_aff_update ends it), so a mage who threw smoke in a rope trick
left a pointer to freed memory behind, and smoke_rooms_pulse read the
freed room's people list when the cloud cleared three rounds later: the
whole game went down (SIGSEGV). extract_room now tells the smoke table
the room is gone (smoke_room_forget) before it frees it.

A frozen TESTCLOCK moves the tick and the rounds exactly; TOC_POCKET_TICKS
(test-only, tests/test_pocket_rooms.py) makes the pocket last one tick;
the smoke keeps its ordinary three rounds. Synthetic Z characters in a
disposable world; in SANITIZE_MODULES so CI plays it under ASan/UBSan.
"""
from __future__ import annotations

import pathlib
import unittest

from live_mud import LiveMud, advance, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
ROOT = pathlib.Path(__file__).resolve().parents[1]
PW = "Zsmokepw12"
TEMPLE = 4207
SQUARE = 2401           # outdoors, not safe: pockets may be made here


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as client:
        create_character(client, name, PW)
        client.send("quit")
        if not client.wait_closed():
            raise AssertionError(f"{name} did not leave the world")
    patch_player_file(mud, name, **fields)


def until(client, command: str, wanted: str, tries: int = 8) -> str:
    said = ""
    for _ in range(tries):
        said = client.sync(command, timeout=30)
        if wanted in said:
            return said
    raise AssertionError(f"{command!r} never answered {wanted!r}:\n{said[-1500:]}")


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


class SourceTests(unittest.TestCase):
    def test_a_freed_room_leaves_the_smoke_table_first(self) -> None:
        handler = src("handler.c")
        body = handler.split("void extract_room( ROOM_INDEX_DATA *pRoom )\n{", 1)[1]
        body = body.split("\n}\n", 1)[0]
        self.assertIn("smoke_room_forget( pRoom );", body)
        self.assertLess(body.index("smoke_room_forget( pRoom );"),
                        body.index("free_mem( pRoom, sizeof(*pRoom) );"))
        trick = src("abilities_trick.c")
        forget = trick.split("void smoke_room_forget( const ROOM_INDEX_DATA *room )\n{", 1)[1]
        forget = forget.split("\n}\n", 1)[0]
        self.assertIn("smoke[i].room == room", forget)
        self.assertIn("smoke[i].room   = NULL;", forget)
        self.assertNotIn("rooms are never freed", trick)


@unittest.skipIf(SKIP is not None, SKIP or "")
class SmokeInPocketTests(unittest.TestCase):
    def test_smoke_in_a_pocket_that_ends_does_not_crash_the_game(self) -> None:
        with LiveMud(clock="freeze", extra_env={"TOC_POCKET_TICKS": "1"}) as mud:
            make(mud, "Zsmokestaff", Levl=70, Room=TEMPLE)
            # A mortal mage: ROPE TRICK at 31, SMOKE CLOUD at 20 (const.c).
            make(mud, "Zsmokemage", Levl=45, Cla=0, Room=SQUARE,
                 HMV="3000 3000 30000 30000 1000 1000", HMVP="3000 30000 1000")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mage:
                login(staff, "Zsmokestaff", PW)
                login(mage, "Zsmokemage", PW)
                mage.sync("scroll 0")
                staff.must("set skill zsmokemage 'rope trick' 100", "")
                staff.must("set skill zsmokemage 'smoke cloud' 100", "")

                until(mage, "cast 'rope trick'", "climb up it")
                self.assertIn("pocket dimension", mage.sync("look"))
                staff.sync("restore zsmokemage")
                until(mage, "cast 'smoke cloud'", "thick grey smoke billows out")

                # One tick: the pocket ends, the mage is put out in the
                # square and the room is freed.
                mark = len(mage.transcript)
                advance(staff, ticks=1)
                self.assertIn("expelled from the room", mage.heard(mark))
                self.assertIn("Oak Tree", mage.sync("look"))

                # The smoke's ordinary three rounds, and more: when it
                # cleared it read the freed room.
                advance(staff, rounds=3)
                advance(staff, rounds=3)
                self.assertIsNone(mud.proc.poll(), "the game is still running")
                self.assertIn("Oak Tree", staff.sync(f"at {SQUARE} look"))
                self.assertIn("Oak Tree", mage.sync("look"))
                self.assertNotIn("The smoke clears", mage.heard(mark))

                # Smoke may be thrown again, here and in a new pocket.
                staff.sync("restore zsmokemage")
                until(mage, "cast 'rope trick'", "climb up it")
                staff.sync("restore zsmokemage")
                until(mage, "cast 'smoke cloud'", "thick grey smoke billows out")
                advance(staff, rounds=3)
                self.assertIn("The smoke clears", mage.heard(mark))
                self.assertIsNone(mud.proc.poll(), "the game is still running")


if __name__ == "__main__":
    unittest.main()
