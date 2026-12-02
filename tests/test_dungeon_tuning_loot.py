"""Wave B's tuning rows are checked like wave A's (src/dungeon_rules.c,
dtune_validate -> dtune_validate_loot).

The loot rows (loot.trash, tier.*, ceiling, sockets, jeweler, cost.kills,
aim.*, weights.*) used to be read with a bare strtod where they are used,
so a trust-65 TUNE SET could keep an infinite loot chance that a roll later
casts to int, or a negative jeweler fee. Now a malformed, negative,
oversized, infinite or NaN number refuses the whole TUNE SET or RELOAD, and
the table in force stays. The pure checks for every row are in
tests/test_dungeon_rules.c (run by test_dungeon_core); this drives the game.
"""
from __future__ import annotations

import re
import unittest

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}

BAD_SETS = (
    "loot.trash chance inf", "loot.trash chance nan", "loot.trash chance 1e999",
    "loot.trash chance -1", "loot.trash chance 101", "loot.trash chance abc",
    "jeweler unsocket -5", "jeweler unsocket inf", "cost.kills gem nan",
    "tier.mini gem 1000", "ceiling legendary 104 96", "sockets weapon 0 1 1 2 2 9",
    "weights.warrior hitroll inf", "aim.gem.mage sapphire nan", "jeweler 5",
)


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def header(staff) -> str:
    return staff.must("dungeon tune show", "Tuning").strip().splitlines()[0]


@unittest.skipIf(SKIP is not None, SKIP or "")
class LootTuningTests(unittest.TestCase):
    def test_bad_numbers_refused_by_set_and_reload(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdtlstaff", Levl=70, Room=HALL)
            overrides = mud.root / "area" / "dungeon" / "tuning.live.dat"
            with mud.connect() as staff:
                login(staff, "Zdtlstaff", PW)
                before = header(staff)
                for line in BAD_SETS:
                    with self.subTest(line=line):
                        said = staff.must("dungeon tune set " + line, "Refused", "Tuning now")
                        self.assertIn("Refused", said)
                        self.assertNotIn("Tuning now", said)
                        self.assertEqual(header(staff), before)
                self.assertIn("No overrides", staff.must("dungeon tune show", "Tuning"))

                # A good wave B change is kept and saved.
                staff.must("dungeon tune set jeweler unsocket 6", "Tuning now")
                staff.must("dungeon tune save", "Saved to tuning.live.dat")
                good = overrides.read_text(encoding="latin-1")
                self.assertIn("jeweler unsocket 6 ", good)
                kept = header(staff)

                # A bad tuning.live.dat is refused whole at RELOAD.
                for bad in (good.replace("unsocket 6", "unsocket -6"),
                            good.replace("unsocket 6", "unsocket inf"),
                            good.replace("unsocket 6", "unsocket nan"),
                            good.replace("unsocket 6", "unsocket abc"),
                            good + "loot.trash chance 1e999 junk 40 common 35 magic 21.5 "
                                   "rare 3 epic 0.5 legendary 0\n",
                            good + "loot.trash chance 1000 junk 40 common 35 magic 21.5 "
                                   "rare 3 epic 0.5 legendary 0\n",
                            good + "ceiling junk 55 30 common 55 72 magic 70 82 rare 82 90 "
                                   "epic 90 96 legendary 96 104\n"):
                    with self.subTest(bad=bad.splitlines()[-1]):
                        overrides.write_text(bad, encoding="latin-1")
                        staff.must("dungeon reload", "Refused, and the old table kept")
                        self.assertEqual(header(staff), kept)
                        self.assertIn("jeweler unsocket 6 ",
                                      staff.must("dungeon tune show", "overrides"))
                overrides.write_text(good, encoding="latin-1")
                staff.must("dungeon reload", "Tuning reloaded")
                self.assertEqual(header(staff), kept)


if __name__ == "__main__":
    unittest.main()
