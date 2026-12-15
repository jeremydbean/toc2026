"""Staff SET SKILL buckets: regular, class, psionics/psi, all, and reset
(src/act_wiz.c do_sset, src/abilities.c abilities_sset_mask).

Synthetic Z-named characters only.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zsset123"


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 2]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def saved_skills(mud, name: str) -> dict[str, int]:
    """Read Sk <pct> '<name>' entries from the disposable world's player file."""
    p = mud.root / "player" / name[0].upper() / name.capitalize()
    if not p.exists():
        p = mud.root / "player" / name.capitalize()
    text = p.read_text(encoding="latin-1")
    return {
        m.group(2): int(m.group(1))
        for m in re.finditer(r"^Sk\s+(\d+)\s+'([^']+)'$", text, re.M)
    }


class SourceTests(unittest.TestCase):
    def test_sset_modes_and_playable_filter(self) -> None:
        sset = body(src("act_wiz.c"), "void do_sset(")
        for mode in ("all", "class", "regular", "psionics", "psi", "reset"):
            self.assertIn(f'"{mode}"', sset)
        self.assertIn("abilities_sset_mask(", sset)

        playable = body(src("abilities.c"), "static bool sset_playable_skill(")
        self.assertIn("gsn_phase", playable)
        self.assertIn("skill_level[cls] >= 1", playable)
        self.assertIn("LEVEL_IMMORTAL", playable)
        self.assertIn("rating[cls] > 0", playable)

        mask = body(src("abilities.c"), "int abilities_sset_mask(")
        self.assertIn("MOB_VNUM_TRAINING_GURU", mask)
        self.assertIn("gsn_shadowmeld", mask)
        self.assertIn("gsn_ascendance", mask)
        self.assertIn("is_psionic_sn", mask)


@unittest.skipIf(SKIP is not None, SKIP or "")
class SetSkillModesLiveTests(unittest.TestCase):
    def test_regular_class_psionics_all_and_reset(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zssgod", Levl=70, Room=4207)
            # Level 55 Warrior of Warrior guild (Cla=3, Gui=3).
            make(mud, "Zsswar", Levl=55, Cla=3, Gui=3, Room=4207)
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as war:
                login(god, "Zssgod", PW)
                login(war, "Zsswar", PW)

                # Reset clears everything to 0.
                god.must("set skill zsswar reset", "skills reset to 0")
                war.sync("save")
                self.assertEqual(saved_skills(mud, "Zsswar"), {})

                # `regular` (default 100): mortal warrior skills only — no hero
                # skills, no psionics, no remort capstones, no mage spells, no engine skills.
                god.must("set skill zsswar regular", "regular skills set to 100")
                war.sync("save")
                reg = saved_skills(mud, "Zsswar")
                self.assertEqual(reg.get("sword"), 100)
                self.assertEqual(reg.get("bash"), 100)
                self.assertEqual(reg.get("heroic grip"), 100)
                self.assertEqual(reg.get("recall"), 100)
                for excluded in (
                    "bladestorm", "heroism", "war cry",
                    "mindblast", "torment", "fireball", "create skeleton",
                    "shadowmeld", "ascendance", "petrify", "socket", "set bonus", "phase",
                ):
                    self.assertNotIn(excluded, reg, excluded)

                # `class` keeps existing skills and adds warrior's hero-tier skills
                # (explicit percent 85 works too).
                god.must("set skill zsswar class 85", "class skills set to 85")
                war.sync("save")
                cls_sk = saved_skills(mud, "Zsswar")
                self.assertEqual(cls_sk.get("bladestorm"), 85)
                self.assertEqual(cls_sk.get("heroism"), 85)
                self.assertEqual(cls_sk.get("war cry"), 85)
                self.assertEqual(cls_sk.get("heroic grip"), 85)
                self.assertEqual(cls_sk.get("bash"), 85)
                for excluded in (
                    "frozen tomb", "vanish", "mindblast", "fireball",
                    "shadowmeld", "ascendance", "petrify", "socket", "set bonus", "phase",
                ):
                    self.assertNotIn(excluded, cls_sk, excluded)

                # `psi` (shorthand for `psionics`, default 100) keeps existing warrior
                # skills untouched and adds psionic powers.
                god.must("set skill zsswar psi", "psionic skills set to 100")
                war.sync("save")
                psi_sk = saved_skills(mud, "Zsswar")
                self.assertEqual(psi_sk.get("bash"), 85, "existing class skills kept")
                self.assertEqual(psi_sk.get("mindblast"), 100)
                self.assertEqual(psi_sk.get("torment"), 100)
                self.assertEqual(psi_sk.get("psionic storm"), 100)
                self.assertNotIn("fireball", psi_sk)

                # `all` (default 100) grants all playable skills including hero abilities
                # across classes, while excluding internal -1, monster-only, and dead phase.
                god.must("set skill zsswar all", "All Zsswar skills set to 100")
                war.sync("save")
                all_sk = saved_skills(mud, "Zsswar")
                self.assertEqual(all_sk.get("fireball"), 100)
                self.assertEqual(all_sk.get("frozen tomb"), 100)
                self.assertEqual(all_sk.get("bladestorm"), 100)
                self.assertEqual(all_sk.get("mindblast"), 100)
                self.assertEqual(all_sk.get("shadowmeld"), 100)
                self.assertEqual(all_sk.get("ascendance"), 100)
                for never in ("petrify", "socket", "set bonus", "phase", "dshield", "baura"):
                    self.assertNotIn(never, all_sk, never)

                # Changing class + reset must clear old class groups (e.g. mage basics/default)
                # and sync group_known to the new class.
                god.must("set char zsswar class mage", "Class now set to mage")
                war.sync("save")
                pfile_mage = (mud.player_dir / "Zsswar").read_text(encoding="latin-1")
                self.assertIn("Gr 'mage basics'", pfile_mage)
                self.assertIn("Gr 'mage default'", pfile_mage)
                self.assertNotIn("Gr 'warrior basics'", pfile_mage)
                self.assertNotIn("Gr 'warrior default'", pfile_mage)

                god.must("set char zsswar class warrior", "Class now set to warrior")
                god.must("set skill zsswar reset", "skills reset to 0")
                war.sync("save")
                pfile_war = (mud.player_dir / "Zsswar").read_text(encoding="latin-1")
                self.assertEqual(saved_skills(mud, "Zsswar"), {})
                self.assertIn("Gr 'warrior basics'", pfile_war)
                self.assertIn("Gr 'warrior default'", pfile_war)
                self.assertNotIn("Gr 'mage basics'", pfile_war)
                self.assertNotIn("Gr 'mage default'", pfile_war)


if __name__ == "__main__":
    unittest.main()
