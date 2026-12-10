"""Player QoL fixes from play logs (Dec 9, 2026):

1. `drop all <keyword>`, `put all <keyword> [in] <container>`,
   `get all <keyword> [from] <container>`, `get all <keyword>` on floor,
   and `stash put/get all <keyword>` work alongside `all.<keyword>` so
   `drop all sword` never dumps the whole inventory.
2. `sacrifice all`, `sacrifice all.<keyword>`, and `sacrifice all <keyword>`
   clean up loose floor items while skipping player corpses and non-empty
   containers.
3. `where corpse` prints the area name and WALKTO route for non-dungeon
   corpses.
4. `areas <level>`, `areas <min> <max>`, `areas <min> to <max>`, and
   `areas <min>-<max>` filter areas by level range.
5. Friendlier hints: `drop <worn>` tells you to REMOVE it first, `open` on
   a scroll suggests RECITE/READ, `list`/`heal`/`gain` explain what NPC is
   missing, and new characters start with color ON.
"""
from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zqoltest1"
TEMPLE = 4207
AZEROTH_BUILDING = 28108
# Standard world prototypes: pie (3009), sword (3022), bag (3032), scroll (90).
PIE_VNUM = 3009
SWORD_VNUM = 3022
BAG_VNUM = 3032
SCROLL_VNUM = 90


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


class SourceTests(unittest.TestCase):
    def test_new_characters_start_with_color_enabled(self) -> None:
        save_c = (ROOT / "src" / "save.c").read_text(encoding="latin-1")
        comm_c = (ROOT / "src" / "comm.c").read_text(encoding="latin-1")
        self.assertIn("ch->pcdata->color\t\t= true;", save_c)
        self.assertIn("dnew->color = true;", comm_c)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_all_keyword_commands_and_friendly_replies(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zqolstaff", Levl=70, Room=TEMPLE)
            make(mud, "Zqolhero", Levl=15, Room=TEMPLE,
                 HMV="500 500 200 200 300 300")

            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as me:
                login(staff, "Zqolstaff", PW)
                login(me, "Zqolhero", PW)
                me.sync("scroll 0")

                # 1. Color is ON by default for a freshly created character, and
                #    `set char <name> color defaults` resets silently (no FORCE).
                color_out = me.sync("color")
                self.assertIn("ON", color_out)
                me.sync("color regular blue")
                me.sync("color off")
                mark = len(me.transcript)
                res = staff.sync("set char Zqolhero color defaults")
                self.assertIn("reset to defaults", res)
                self.assertNotIn("forces you", me.transcript[mark:])
                color_after = me.sync("color")
                self.assertIn("ON", color_after)
                self.assertIn("bright_grey", color_after)

                # Load two swords, a pie, a bag, and a scroll, and hand them to Zqolhero.
                for vnum in (SWORD_VNUM, SWORD_VNUM, PIE_VNUM, BAG_VNUM, SCROLL_VNUM):
                    staff.sync(f"load obj {vnum}")
                for kw in ("sword", "sword", "pie", "bag", "scroll"):
                    staff.sync(f"give {kw} Zqolhero")

                # 2. `drop all sword` drops ONLY the swords, keeping pie & bag.
                dropped = me.sync("drop all sword")
                self.assertIn("sword", dropped.lower())
                self.assertNotIn("pie", dropped.lower())
                inv = me.sync("inventory")
                self.assertIn("pie", inv.lower())
                self.assertIn("bag", inv.lower())
                self.assertNotIn("long sword", inv.lower())

                # 3. `get all sword` from the floor picks up both swords.
                got = me.sync("get all sword")
                self.assertIn("sword", got.lower())
                inv = me.sync("inventory")
                self.assertIn("sword", inv.lower())

                # 4. `put all sword in bag` and `get all sword from bag`.
                put_out = me.sync("put all sword in bag")
                self.assertIn("sword", put_out.lower())
                inv_after_put = me.sync("inventory")
                self.assertIn("pie", inv_after_put.lower())
                self.assertNotIn("long sword", inv_after_put.lower())

                get_out = me.sync("get all sword from bag")
                self.assertIn("sword", get_out.lower())

                # 5. `drop <worn>` tells you to REMOVE it first.
                me.sync("wield sword")
                me.sync("drop all sword")
                drop_worn = me.sync("drop sword")
                self.assertIn("REMOVE it first", drop_worn)
                me.sync("remove sword")
                me.sync("get all sword")

                # 6. `sacrifice all sword` cleans up loose swords on the floor
                #    while skipping a non-empty bag on the floor.
                me.sync("drop all sword")
                me.sync("put pie bag")
                me.sync("drop bag")
                sac_out = me.sync("sacrifice all sword")
                self.assertIn("You sacrifice", sac_out)
                # Non-empty bag must still be on the floor after `sacrifice all` too.
                sac_all = me.sync("sacrifice all")
                self.assertNotIn("You sacrifice", sac_all)
                room_look = me.sync("look")
                self.assertIn("bag", room_look.lower())

                # 7. `open scroll` gives a helpful RECITE/READ hint.
                open_scroll = me.sync("open scroll")
                self.assertIn("RECITE", open_scroll)

                # 8. `list`, `heal`, `gain` in a room without those NPCs give clear hints.
                self.assertIn("no shopkeeper", me.sync("list"))
                self.assertIn("no healer", me.sync("heal"))
                self.assertIn("WALKTO TRAINERS", me.sync("gain"))

                # 9. `areas 10 to 20`, `areas 10`, and `areas 10-20` filter cleanly.
                a_range = me.sync("areas 10 to 20")
                self.assertIn("Areas covering levels 10 to 20:", a_range)
                self.assertNotIn("No argument is used", a_range)
                a_single = me.sync("areas 10")
                self.assertIn("Areas covering level 10:", a_single)
                a_dash = me.sync("areas 10-20")
                self.assertIn("Areas covering levels 10 to 20:", a_dash)
                a_bad = me.sync("areas banana")
                self.assertIn("Syntax: areas", a_bad)

                # 10. `where corpse` includes the area name and WALKTO route.
                staff.sync(f"transfer Zqolhero {AZEROTH_BUILDING}")
                staff.sync(f"goto {AZEROTH_BUILDING}")
                staff.sync("slay Zqolhero")
                corpse_out = me.sync("where corpse")
                self.assertIn("Your corpse lies in Inside a Building.", corpse_out)
                self.assertIn("Area:", corpse_out)
                self.assertIn("WALKTO", corpse_out)


if __name__ == "__main__":
    unittest.main()
