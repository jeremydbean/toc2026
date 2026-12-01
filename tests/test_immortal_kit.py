"""The immortal full kit (owner, 2026-12-01).

A character whose own level is 66 or more (the level of SET) holds every
skill and spell at 100%, whatever their class, guild or race: learned[] is
set at login and when ADVANCE brings them there, and every gate that would
stop them asks has_full_kit (handler.c). By level, never trust: a level-60
character trusted to 70 gets nothing, and nothing changes below 66.
Synthetic Z characters in disposable worlds.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import (LiveMud, create_character, login, patch_player_file,
                      place_sparring_guard, skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
SKIP = skip_reason()
PW = "Zkitpw1234"
FLOOR = 32700           # fixture world: the sparring floor


def src(name: str) -> str:
    return (SRC / name).read_text(encoding="latin-1")


def skills_in_file(mud, name: str) -> dict:
    text = (mud.player_dir / name).read_text(encoding="latin-1")
    return {m.group(2): int(m.group(1)) for m in re.finditer(r"^Sk (\d+) '(.+)'$", text, re.M)}


class SourceTests(unittest.TestCase):
    def test_the_kit_is_by_level_from_set(self) -> None:
        merc = src("merc.h")
        self.assertIn("#define LEVEL_FULL_KIT          (MAX_LEVEL - 4)", merc)
        self.assertIn('{ "set",            do_set,         POS_DEAD,       L4,', src("interp.c"))
        handler = src("handler.c")
        kit = handler[handler.index("bool has_full_kit("):]
        kit = kit[:kit.index("\n}\n")]
        self.assertIn("ch->level >= LEVEL_FULL_KIT", kit)
        self.assertNotIn("trust", kit)

    def test_every_gate_asks_it(self) -> None:
        get_skill = src("handler.c").split("int get_skill(const CHAR_DATA *ch, int sn)", 1)[1]
        self.assertIn("!skill_level_reached( ch, sn )", get_skill[:600])
        magic = src("magic.c")
        self.assertIn("!skill_level_reached( ch, sn ) ) )", magic)
        self.assertIn("&& skill_level_reached( ch, sn )", magic)
        # No class-level gate on a skill command is left comparing level
        # to the table by hand.
        self.assertNotRegex(src("fight.c"), r"ch->level < skill_table\[gsn_\w+\]\.skill_level")
        self.assertIn("grant_full_kit( ch );", src("comm.c"))
        self.assertIn("grant_full_kit( ch );", src("update.c"))


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_level_66_has_everything_and_65_and_trust_do_not(self) -> None:
        pools = dict(HMV="30000 30000 30000 30000 30000 30000", HMVP="30000 30000 30000")
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zkitstaff", Levl=70, Room=FLOOR)
            make(mud, "Zkitcleric", Cla=1, Gui=1, Levl=66, Room=FLOOR, **pools)
            make(mud, "Zkitlow", Cla=1, Gui=1, Levl=65, Room=FLOOR, **pools)
            make(mud, "Zkittrust", Cla=1, Gui=1, Levl=60, Tru=70, Room=FLOOR,
                 Sk="100 'provoke'", **pools)

            with mud.connect(timeout=120) as staff:
                login(staff, "Zkitstaff", PW)
                place_sparring_guard(staff, "Zkitstaff", FLOOR)
                for name in ("Zkitcleric", "Zkitlow", "Zkittrust"):
                    with self.subTest(name=name), mud.connect(timeout=120) as c:
                        login(c, name, PW)
                        c.send("scroll 0")
                        c.drain(1.0)
                        provoke = c.sync("provoke guard")
                        staff.sync("peace")
                        bash = c.sync("bash guard")
                        staff.sync("peace")
                        fireball = c.sync("cast fireball guard")
                        staff.sync("peace")
                        mind = c.sync("mindblast")
                        staff.sync("peace")
                        c.sync("save")
                        if name == "Zkitcleric":
                            # A warrior's skill, a mage's spell, a psionic.
                            self.assertNotIn("know how to use provoke", provoke)
                            self.assertNotIn("Bashing? What's that?", bash)
                            self.assertNotIn("don't know any spells", fireball)
                            self.assertNotIn("skilled enough", fireball)
                            self.assertNotIn("Do what?", mind)
                        else:
                            # Provoke is the warrior's and the monk's only.
                            self.assertIn("You don't know how to use provoke.", provoke)
                            self.assertRegex(fireball, "don't know any spells|not skilled enough")
                            self.assertIn("Do what?", mind)
                        c.send("quit")
                        c.wait_closed(10)

            sk = skills_in_file(mud, "Zkitcleric")
            for skill in ("provoke", "bash", "fireball", "mindblast", "hamstring",
                          "heal", "backstab", "earth travel", "steel fist"):
                self.assertEqual(sk.get(skill), 100, skill)
            self.assertTrue(all(v == 100 for v in sk.values()), sk)
            low = skills_in_file(mud, "Zkitlow")
            self.assertNotIn("provoke", low)
            self.assertNotIn("fireball", low)
            trusted = skills_in_file(mud, "Zkittrust")
            self.assertNotIn("fireball", trusted)
            self.assertNotIn("mindblast", trusted)

    def test_advance_to_66_hands_it_over(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zkitadv", Levl=70, Room=4207)
            make(mud, "Zkitnecro", Cla=5, Gui=5, Levl=50, Room=4207)
            with mud.connect(timeout=120) as staff:
                login(staff, "Zkitadv", PW)
                with mud.connect(timeout=120) as c:
                    login(c, "Zkitnecro", PW)
                    c.sync("save")
                    self.assertNotIn("bash", skills_in_file(mud, "Zkitnecro"))
                    staff.must("advance zkitnecro 66", "now level 66")
                    c.sync("save")
                    c.send("quit")
                    c.wait_closed(10)
            sk = skills_in_file(mud, "Zkitnecro")
            # Bash is no necromancer's at any level (62).
            self.assertEqual(sk.get("bash"), 100)
            self.assertEqual(sk.get("heal"), 100)


if __name__ == "__main__":
    unittest.main()
