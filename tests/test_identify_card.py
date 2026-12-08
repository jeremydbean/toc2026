"""IDENTIFY as a tooltip card, and foresight for those who know it (Dec 8, 2026).

Owner: "make output of casting identify something more attractive like the
compare looks ... like a World of Warcraft or Diablo identify", and "it
could also tell you if it's an upgrade and when you know identify as a
spell you will see upgrades before picking them up or looting them".

spell_identify (src/magic.c) wakes a hidden power, then draws
identify_card (src/dungeon_compare.c): rules, the name, type and slot, item
level, numbers, bonuses a stat a line, what it does when used, what it
asks, weight and worth, COMPARE's verdict for gear. A screen reader gets
plain lines and no rules. CAST IDENTIFY reads an item on the floor too.
identify_upgrade marks "(Upgrade)" in lists for a character who knows the
spell (format_obj_to_char, src/act_info.c).
"""
from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zidcard123"
HALL = 39800
SCROLL_IDENTIFY = 3040
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
ANSI = re.compile(r"\x1b\[[0-9;]*m")


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def plain(text: str) -> str:
    return ANSI.sub("", text)


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


class SourceTests(unittest.TestCase):
    def test_identify_draws_the_card(self) -> None:
        magic = src("magic.c")
        body = magic[magic.index("void spell_identify("):]
        body = body[:body.index("\n}\n")]
        self.assertIn("identify_card( ch, obj )", body)
        self.assertLess(body.index("dloot_reveal_hidden"), body.index("identify_card"))
        self.assertIn("identify_upgrade( ch, obj )", src("act_info.c"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_card_floor_foresight_and_reader(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zicstaff", Levl=70, Room=HALL)
            make(mud, "Zicmage", Levl=30, Room=HALL, Cla=0)
            make(mud, "Zicfight", Levl=30, Room=HALL, Cla=3)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as me, \
                    mud.connect(timeout=120) as other:
                login(staff, "Zicstaff", PW)
                login(me, "Zicmage", PW)
                login(other, "Zicfight", PW)
                staff.sync("set skill zicmage identify 100")
                staff.sync("set char zicmage mana 2000")
                staff.sync("restore zicmage")

                # The card, for a carried piece: rules, name, slot, level,
                # bonuses, requirements, weight, the verdict.
                staff.must("dungeon loot 30 rare body mage", "You make")
                staff.must("give rare zicmage", "You give")
                card = plain(me.must("cast identify rare", "Item level 30"))
                self.assertIn("-" * 44, card)
                self.assertRegex(card, r"Rare Armor +Body")
                self.assertRegex(card, r"(?m)^[+-]\d+ \w")
                self.assertIn("Requires level 30", card)
                self.assertIn("Weight ", card)
                self.assertRegex(card, r"Upgrade: \+\d+% [\w ]+ over ")
                self.assertNotIn("Object '", card)

                # Foresight: in the pack, and only for one who knows identify.
                self.assertIn("(Upgrade)", plain(me.sync("inventory")))
                staff.must("dungeon loot 30 rare body warrior", "You make")
                staff.must("give rare zicfight", "You give")
                self.assertNotIn("(Upgrade)", plain(other.sync("inventory")))

                # On the floor: the card reads it before it is taken.
                me.sync("drop rare")
                floor = plain(me.must("cast identify rare", "Item level 30"))
                self.assertIn("Requires level 30", floor)
                self.assertIn("(Upgrade)", plain(me.sync("look")))

                # A scroll: what it does, and no verdict.
                staff.must(f"load obj {SCROLL_IDENTIFY}", "You create")
                staff.must("give scroll zicmage", "You give")
                scroll = plain(me.must("cast identify scroll", "Item level"))
                self.assertIn("Use: recite for identify", scroll)
                self.assertNotIn("About the same", scroll)
                self.assertNotIn("Upgrade:", scroll)

                # A screen reader: the same facts, plain lines, no rules.
                me.sync("screenreader on")
                staff.sync("set char zicmage screenreader on")
                reader = me.must("cast identify scroll", "item level")
                self.assertNotIn("-" * 20, reader)
                self.assertIsNone(ANSI.search(reader))
                self.assertIn("Use: recite for identify", reader)


if __name__ == "__main__":
    unittest.main()
