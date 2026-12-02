"""SKILLS and SPELLS for an immortal holding the full kit (2026-12-01).

The kit set every skill_table row to 100%, petrify among them, whose level
is -1 for every class. SKILLS indexes its lists by the skill's level, so
it wrote before the array; the hardened Linux build aborted the game the
moment the owner typed SKILLS. Rows with no class level are no skill to
hold, and the lists skip any level they cannot index. The sanitizer build
in CI catches the old write in the live test below.

Synthetic Z characters in a disposable world.
"""
from __future__ import annotations

import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zkitlist1"


class SourceTests(unittest.TestCase):
    def test_lists_and_kit_are_guarded(self) -> None:
        skills = (ROOT / "src" / "skills.c").read_text(encoding="latin-1")
        # Every level a mortal learns at, 0-59, since the stage 3a review
        # (tests/test_new_abilities_stage3a.py); the guard is the same.
        self.assertIn("#define SKILL_LIST_LEVELS   LEVEL_IMMORTAL", skills)
        self.assertEqual(skills.count("if ( lev < 0 || lev >= SKILL_LIST_SLOTS )"), 2)
        # A full-kit immortal's list is by the lowest level any class has
        # each one (SPELLS showed a level-70 immortal only RESURRECTION,
        # 2026-12-02).
        slot = skills[skills.index("static int skill_list_slot("):]
        self.assertIn("has_full_kit( ch )", slot[:900])
        self.assertIn("full_kit_skill( sn )", slot[:900])
        handler = (ROOT / "src" / "handler.c").read_text(encoding="latin-1")
        # The guard is full_kit_skill (2026-12-01), which the grant asks.
        rows = handler[handler.index("bool full_kit_skill( int sn )"):]
        self.assertIn("skill_level[cl] >= 0", rows[:600])
        kit = handler[handler.index("void grant_full_kit"):]
        self.assertIn("!full_kit_skill( sn )", kit[:900])


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_skills_and_spells_for_the_full_kit(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as c:
                create_character(c, "Zkitlist", PW)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            # A warrior in the warriors' guild: a class that learns almost
            # no spells, so the kit's spells must be listed by other
            # classes' levels.
            patch_player_file(mud, "Zkitlist", Levl=72, Cla=3, Gui=3, Room=4207)
            with mud.connect(timeout=120) as c:
                login(c, "Zkitlist", PW)
                c.sync("scroll 0")
                skills = c.sync("skills", timeout=30)
                self.assertIn("Level", skills)
                self.assertNotIn("petrify", skills)
                spells = c.sync("spells", timeout=30)
                self.assertIn("Level", spells)
                for name in ("magic missile", "fireball", "heal", "sanctuary", "resurrection"):
                    self.assertIn(name, spells.lower())
                self.assertNotIn("n/a", spells)
                # Still answering: the game is up.
                c.must("score", "Zkitlist")
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertNotIn("'petrify'", (mud.player_dir / "Zkitlist").read_text(encoding="latin-1"))


if __name__ == "__main__":
    unittest.main()
