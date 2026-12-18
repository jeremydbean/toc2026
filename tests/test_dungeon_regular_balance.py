"""The regular (normal) dungeon run, eased (owner, Dec 4, 2026: "we need to
make the regular dungeon balance way better").

Six solo runs had been made and none finished: the best cleared three of
four floors in the 90 minutes; a Frenzied first floor (every creature
hasted) beat a geared level 51 thief at the first door, and his flee failed
three times running from a one-exit room.

- tuning.dat (values only, still version 16): fewer and softer trash
  (per_room 0.7, role.hp trash 0.55, role.dmg trash 0.85), and gear buys
  little extra toughness (gearscale hp 0.15 dmg 0.10). The built-in
  defaults in dungeon_rules.c are the same numbers.
- dmod_roll: a normal run's first floor rolls no modifier; Hard keeps its.
- do_flee: in a dungeon room every try is a real exit (smoke_flee_door).
Source checks only; the rules harness and test_dungeon_layouts run them.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, head: str) -> str:
    start = text.index(head)
    return text[start:text.index("\n}\n", start)]


ROWS = {
    "trash": "per_room 0.7  levels -4 0",
    "role.hp": "trash 0.48 mini 1.75 boss 6",  # 0.55/2.0 -> 0.48/1.75 (Dec 18, 2026)
    "role.dmg": "trash 0.85 mini 1.3 boss 1.5",
    "gearscale": "hp 0.15 dmg 0.10 floor 0 cap 1",
}


class RegularBalanceTests(unittest.TestCase):
    def test_the_shipped_rows_and_the_built_in_defaults_agree(self) -> None:
        tuning = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        wiki = (ROOT / "wiki" / "dungeon-design.md").read_text(encoding="utf-8")
        for key, value in ROWS.items():
            line = re.compile(r"(?m)^" + re.escape(key) + r" +" + re.escape(value) + r"$")
            self.assertRegex(tuning, line, key)
            self.assertRegex(wiki, line, key)
        self.assertRegex(tuning, r"(?m)^version 17$")   # 16 until Dec 5, 2026
        rules = src("dungeon_rules.c")
        for field in ('"trash", "per_room", 0, 0, 3, 0.7,', '"role.hp", "trash", 0, 0.1, 20, 0.48,',
                      '"role.dmg", "trash", 0, 0.1, 10, 0.85,', '"gearscale", "hp", 0, 0, 2, 0.15,',
                      '"gearscale", "dmg", 0, 0, 2, 0.10,'):
            self.assertIn(field, rules)

    def test_a_normal_first_floor_has_no_modifier(self) -> None:
        roll = body(src("dungeon_rules.c"), "int dmod_roll(")
        guard = roll.index("if ( floor == 0 && !hard )")
        self.assertLess(guard, roll.index("drng_seed( &r, seed, DRNG_MODIFIER"))
        # Staff's DUNGEON MODIFIER still decides first.
        pick = body(src("dungeon.c"), "static int dungeon_floor_modifier(")
        self.assertLess(pick.index("run->forced_modifier"), pick.index("dmod_roll("))

    def test_flee_in_a_dungeon_tries_real_exits(self) -> None:
        flee = body(src("fight.c"), "void do_flee(")
        self.assertIn("( smoke_fills( was_in ) || dungeon_room( was_in ) )", flee)
        self.assertIn("? smoke_flee_door( ch, was_in ) : number_door( );", flee)

    def test_help_tells_players(self) -> None:
        text = " ".join((ROOT / "area" / "dungeon.are").read_text(encoding="latin-1").split())
        self.assertIn("never on a normal run's first floor", text)
        self.assertIn("up to +15% hit points and +10% damage", text)


if __name__ == "__main__":
    unittest.main()
