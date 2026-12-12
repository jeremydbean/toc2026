"""Skills staff grant with SET SKILL work whatever the class (Dec 11, 2026).

Owner: "i granted him identify but he still can't cast it. make sure
skills given by immortals work regardless of your class/guild, etc."
Alaric, a level-57 monk, was set identify 100 twice: monks have it at 62,
so CAST said he did not know it, SPELLS left it out and the (Upgrade) tag
(which asks get_skill) never showed. A skill SET SKILL gives is now
granted (pcdata->granted, saved as Grant '<skill>'): class_skill_level
opens it at the lowest level any class has it, or at once. SET SKILL 0
and SET SKILL RESET take it back; a remort or guild switch forgets it.
Synthetic Z characters in a disposable world.
"""
from __future__ import annotations

import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
SKIP = skip_reason()
PW = "Zgrantpw123"
TEMPLE = 4207
MONK = 4


def src(name: str) -> str:
    return (SRC / name).read_text(encoding="latin-1")


def body(text: str, head: str) -> str:
    start = text.index(head)
    return text[start:text.index("\n}\n", start)]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


class SourceTests(unittest.TestCase):
    def test_every_gate_reads_the_grant(self) -> None:
        level = body(src("legacy.c"), "int class_skill_level( const CHAR_DATA *ch, int sn )")
        self.assertIn("skill_granted( ch, sn )", level)
        # The gates all come through class_skill_level.
        self.assertIn("ch->level >= class_skill_level( ch, sn )",
                      body(src("handler.c"), "bool skill_level_reached( const CHAR_DATA *ch, int sn )"))

    def test_set_skill_grants_and_takes_back(self) -> None:
        sset = src("act_wiz.c")
        self.assertIn("victim->pcdata->granted[sn] = value > 0;", sset)
        self.assertIn("skill_grants_forget( victim );", sset)

    def test_it_is_saved_and_forgotten_with_the_skills(self) -> None:
        save = src("save.c")
        self.assertIn("fprintf( fp, \"Grant '%s'\\n\", skill_table[sn].name );", save)
        self.assertIn('!str_cmp( word, "Grant" )', save)
        self.assertIn("skill_grants_forget( ch );   /* staff grants went with them */", src("act_info.c"))
        self.assertIn("skill_grants_forget( ch );  /* and staff grants */", src("abilities.c"))


@unittest.skipIf(SKIP, SKIP)
class GrantLiveTests(unittest.TestCase):
    def test_a_monk_granted_identify_casts_it(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zgrstaff", Levl=70, Room=TEMPLE)
            make(mud, "Zgrmonk", Levl=57, Cla=MONK, Room=TEMPLE)
            with mud.connect(timeout=120) as staff:
                login(staff, "Zgrstaff", PW)
                with mud.connect(timeout=120) as monk:
                    login(monk, "Zgrmonk", PW)
                    monk.sync("scroll 0")
                    self.assertIn("You don't know any spells of that name",
                                  monk.sync("cast identify"))

                    said = staff.sync("set skill zgrmonk identify 100")
                    self.assertIn("identify skill set to 100", said)
                    self.assertIn("Granted", said)
                    self.assertIn("identify", monk.sync("spells"))
                    cast = monk.sync("cast identify")
                    self.assertNotIn("don't know", cast)
                    monk.sync("save")
                    monk.send("quit")
                    self.assertTrue(monk.wait_closed())
                self.assertIn("Grant 'identify'",
                              (mud.player_dir / "Zgrmonk").read_text(encoding="latin-1"))

                # A relog keeps it.
                with mud.connect(timeout=120) as monk:
                    login(monk, "Zgrmonk", PW)
                    monk.sync("scroll 0")
                    self.assertNotIn("don't know", monk.sync("cast identify"))
                    # 0 takes the grant back.
                    staff.must("set skill zgrmonk identify 0", "set to 0")
                    self.assertIn("You don't know any spells of that name",
                                  monk.sync("cast identify"))
                    # A skill the class already has at their level is not
                    # called a grant.
                    self.assertNotIn("Granted", staff.sync("set skill zgrmonk kick 90"))


if __name__ == "__main__":
    unittest.main()
