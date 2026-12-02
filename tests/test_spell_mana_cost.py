"""SPELLS shows what CAST charges (2026-12-02).

SPELLS lists a full-kit immortal's spells at the lowest level any class
learns each one (skill_list_slot, skills.c) and once figured the mana from
that level, while CAST charges from the caster's own class level: a
level-66 necromancer read 13 mana for magic missile and paid 16. Both now
ask spell_mana_cost (magic.c). The live test reads SPELLS, casts each
spell with the clock frozen (no regeneration) and compares the mana STAT
shows before and after.

Synthetic Z characters in a disposable world.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import (SPARRING_GUARD, LiveMud, create_character, login,
                      patch_player_file, place_sparring_guard, skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
SKIP = skip_reason()
PW = "Zmanacost1"
FLOOR = 32700           # fixture world: the sparring floor
POOLS = dict(HMV="30000 30000 30000 30000 30000 30000", HMVP="30000 30000 30000")


def src(name: str) -> str:
    return (SRC / name).read_text(encoding="latin-1")


def body(text: str, head: str) -> str:
    part = text.split(head, 1)[1]
    return part[:part.index("\n}\n")]


class SourceTests(unittest.TestCase):
    def test_spells_and_cast_share_one_cost(self) -> None:
        magic = src("magic.c")
        self.assertIn("int spell_mana_cost( CHAR_DATA *ch, int sn )", magic)
        self.assertIn("int     spell_mana_cost ( CHAR_DATA *ch, int sn );", src("merc.h"))
        cost = body(magic, "int spell_mana_cost( CHAR_DATA *ch, int sn )")
        self.assertIn("class_skill_level( ch, sn )", cost)
        self.assertIn("has_full_kit( ch ) && spell_level > ch->level", cost)
        self.assertIn("hero_mana_cost( ch, mana )", cost)
        cast = body(magic, "void do_cast( CHAR_DATA *ch, char *argument )")
        self.assertIn("mana = spell_mana_cost( ch, sn );", cast)
        self.assertNotIn("min_mana", cast)
        self.assertNotIn("hero_mana_cost", cast)
        spells = body(src("skills.c"), "void do_spells(CHAR_DATA *ch, char *argument)")
        self.assertIn("mana = spell_mana_cost( ch, sn );", spells)
        self.assertNotIn("min_mana", spells)
        gear = src("gear_compare.c")
        self.assertIn("spell_mana_cost( ch, profile->spell_sn )", gear)


def listed_mana(spells: str, name: str) -> int:
    # Not a longer name ending in it: "mass sanctuary" is listed too.
    match = re.search(r"(?<![a-z])(?<![a-z] )%s\s+(\d+) mana" % re.escape(name), spells)
    assert match, f"{name!r} not listed with a cost in: {' '.join(spells.split())[:1500]!r}"
    return int(match.group(1))


def mana_now(staff, name: str) -> int:
    reply = staff.must(f"stat char {name}", "Mana:")
    match = re.search(r"Mana: (-?\d+)/", reply)
    assert match, reply
    return int(match.group(1))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_spells_shows_what_cast_takes(self) -> None:
        # (character, fields, [(spell, cast line, skill to set)])
        cases = [
            # A full-kit necromancer: magic missile, fireball and cure light
            # are 62 for the class and 1, 22 and 1 at the lowest -- each
            # listed below what it cost before the fix.
            ("Zmananecro", dict(Cla=5, Gui=5, Levl=66),
             [("magic missile", "cast 'magic missile' guard"),
              ("fireball", "cast fireball guard"),
              ("cure light", "cast 'cure light'"),
              ("sanctuary", "cast sanctuary")]),
            # A level-30 mage, no kit: the minimum, and major globe (30)
            # above its minimum.
            ("Zmanamage", dict(Cla=0, Gui=0, Levl=30),
             [("magic missile", "cast 'magic missile' guard"),
              ("fireball", "cast fireball guard"),
              ("major globe", "cast 'major globe'")]),
        ]
        with LiveMud(fixtures=True, clock="freeze") as mud:
            for name, fields in [("Zmanastaff", dict(Levl=70))] + [(n, f) for n, f, _ in cases]:
                with mud.connect(timeout=120) as c:
                    create_character(c, name, PW)
                    c.send("quit")
                    self.assertTrue(c.wait_closed(), name)
                patch_player_file(mud, name, Room=FLOOR, **POOLS, **fields)

            with mud.connect(timeout=120) as staff:
                login(staff, "Zmanastaff", PW)
                place_sparring_guard(staff, "Zmanastaff", FLOOR)
                for _ in range(8):
                    staff.must(f"load mob {SPARRING_GUARD}", "You create a sparring guard")
                for name, _, spells in cases:
                    with self.subTest(name=name), mud.connect(timeout=120) as c:
                        login(c, name, PW)
                        c.sync("scroll 0")
                        for spell, _ in spells:
                            staff.must(f"set skill {name} '{spell}' 100", "100")
                        listing = c.sync("spells", timeout=30)
                        for spell, line in spells:
                            with self.subTest(spell=spell):
                                shown = listed_mana(listing, spell)
                                staff.must(f"restore {name}", "restored.")
                                before = mana_now(staff, name)
                                said = c.sync(line)
                                staff.sync("peace")
                                self.assertNotIn("lost your concentration", said)
                                self.assertNotRegex(said, "don't know|skilled enough|enough mana|"
                                                          "isn't here|Cast the spell on whom")
                                after = mana_now(staff, name)
                                self.assertEqual(before - after, shown,
                                                 f"SPELLS shows {shown} for {spell}; CAST took "
                                                 f"{before - after} ({said.strip()[:300]!r})")
                        c.send("quit")
                        c.wait_closed(10)


if __name__ == "__main__":
    unittest.main()
