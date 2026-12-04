"""A creature's corpse that rots on a dungeon floor leaves what nobody
looted lying there, until the floor is gone (owner, Dec 3, 2026).

Elsewhere a rotting creature's corpse still takes its contents with it.
On a dungeon floor they drop to the ground, marked (dungeon_spill) so that
dungeon_free_floor destroys them with the floor as it did the corpse --
not carried out to the hall like something a player dropped. Picked up,
the mark goes: the thing is a player's then.

Live tests boot a disposable world on a frozen test clock with synthetic
Z characters.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, \
    skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdcspill12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
BEAR = 3715             # school: a bear, to be slain
WAND = 3044             # a wand of magic missiles: what the corpse holds
BLADE = 3005            # Hassan's scimitar: what a player drops


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


class SourceTests(unittest.TestCase):
    def test_the_spill_and_the_floor(self) -> None:
        update = src("update.c")
        # Kept across the spill: untouched loot (marked at the death,
        # dungeon_corpse_untouched) or a player's (Dec 4 post-fix audit).
        self.assertIn("t_obj->dungeon_spill = untouched;", update)
        self.assertIn("dungeon_corpse_untouched( corpse );", src("fight.c"))
        self.assertIn("dungeon_room( obj->in_room )", update)
        free = src("dungeon.c")
        free = free[free.index("static void dungeon_free_floor("):]
        self.assertIn("if ( obj->dungeon_spill || obj->item_type == ITEM_CORPSE_NPC",
                      free[:free.index("\n}\n")])
        handler = src("handler.c")
        from_room = handler[handler.index("void obj_from_room("):]
        self.assertIn("obj->dungeon_spill = false;", from_room[:from_room.index("\n}\n")])


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_a_rotted_corpse_leaves_its_loot_on_the_floor(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdcsstaff", Levl=70, Room=HALL)
            make(mud, "Zdcslead", Levl=30, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as lead:
                login(staff, "Zdcsstaff", PW)
                login(lead, "Zdcslead", PW)
                staff.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")

                def corpse_with_wand() -> None:
                    staff.must(f"load mob {BEAR}", "You create")
                    staff.must(f"load obj {WAND}", "You create")
                    staff.must("give wand bear", "You give")
                    staff.must("slay bear", "")
                    self.assertIn("wand of magic missiles", staff.sync("look in corpse"))
                    staff.must("set obj corpse timer 1", "Timer on")

                # ---- Outside a dungeon: the corpse takes the wand with it.
                corpse_with_wand()
                mark = len(staff.transcript)
                advance(staff, ticks=1)
                self.assertIn("decays into dust.", staff.heard(mark))
                self.assertNotIn("leaving what it held", staff.heard(mark))
                self.assertNotIn("wand of magic missiles", staff.sync("look"))

                # ---- On a dungeon floor: two corpses rot, their wands stay.
                lead.must("dungeon start", "Mind the stairs")
                run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
                staff.must(f"dungeon goto {run}", "")
                staff.must("dungeon clear", "slain")
                corpse_with_wand()
                corpse_with_wand()
                mark = len(staff.transcript)
                advance(staff, ticks=1)
                self.assertEqual(staff.heard(mark).count(
                    "decays into dust, leaving what it held on the ground."), 2)
                ground = staff.sync("look")
                self.assertNotIn("corpse", ground)
                self.assertRegex(ground.lower(), r"\(\s*2\) a wooden stick lies on the ground")
                advance(staff, ticks=3)                          # still there, ticks on
                self.assertRegex(staff.sync("look").lower(), r"\(\s*2\) a wooden stick lies on the ground")
                # One picked up and put down again is a player's thing now,
                # like the scimitar a player drops beside it.
                staff.must("get wand", "You get")
                staff.must("drop wand", "You drop")
                staff.must(f"load obj {BLADE}", "You create")
                staff.must("drop scimitar", "You drop")

                # ---- The run closes: the wand left lying goes with the floor.
                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")
                hall = staff.sync("look").lower()
                self.assertIn("scimitar", hall, "a player's drop comes out")
                # The one picked up came out; the one left lying went with the floor.
                self.assertEqual(hall.count("wooden stick"), 1, hall)

if __name__ == "__main__":
    unittest.main()
