"""The immortal full kit (owner, 2026-12-01).

A character whose own level is 66 or more (the level of SET) holds every
skill and spell at 100%, whatever their class, guild or race: learned[] is
set at login and when ADVANCE brings them there, and every gate that would
stop them asks has_full_kit (handler.c). By level, never trust: a level-60
character trusted to 70 gets nothing, and nothing changes below 66.

The kit is undone below 66 (review, 2026-12-01): grant_full_kit remembers
what each skill it raised was (KitSk in the file) and full_kit_revoke puts
it back on an ADVANCE down, so a demoted necromancer no longer bashes. A
file from before the snapshots (no KitVer) gets one at login, or, below 66
with the kit's mark on it, a logged repair. Synthetic Z characters in
disposable worlds.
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
        self.assertIn("full_kit_login( ch, is_new_character );", src("comm.c"))
        self.assertIn("grant_full_kit( ch );", src("update.c"))

    def test_it_is_undone_below_66(self) -> None:
        grant = src("handler.c").split("void grant_full_kit( CHAR_DATA *ch )", 1)[1]
        grant = grant[:grant.index("\n}\n")]
        self.assertIn("kit_prior[sn] =", grant)
        self.assertLess(grant.index("kit_raised[sn] = true"), grant.index("learned[sn] = 100"))
        advance = src("act_wiz.c").split("void do_advance( CHAR_DATA *ch, char *argument )", 1)[1]
        advance = advance[:advance.index("\n}\n")]
        self.assertLess(advance.index("victim->level    = 1;"), advance.index("full_kit_revoke( victim );"))
        remort = src("act_info.c").split("void do_remort( CHAR_DATA *ch, char *arg)", 1)[1]
        self.assertLess(remort.index("full_kit_revoke( ch );"),
                        remort.index("kept_meld = ch->pcdata->learned[gsn_shadowmeld];"))
        save = src("save.c")
        self.assertIn('"KitSk %d \'%s\'\\n"', save)
        self.assertIn('fprintf( fp, "KitVer %d\\n", ch->pcdata->kit_version );', save)


def kit_in_file(mud, name: str) -> dict:
    text = (mud.player_dir / name).read_text(encoding="latin-1")
    return {m.group(2): int(m.group(1)) for m in re.finditer(r"^KitSk (\d+) '(.+)'$", text, re.M)}


def as_before_snapshots(mud, name: str, level: int) -> None:
    """Make a saved file look as the kit left one before snapshots: the
    skills at 100, no KitSk lines and no KitVer."""
    path = mud.player_dir / name
    lines = [line for line in path.read_text(encoding="latin-1").split("\n")
             if not line.startswith(("KitSk ", "KitVer "))]
    path.write_text("\n".join(lines), encoding="latin-1", newline="")
    patch_player_file(mud, name, Levl=level)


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


    def test_demotion_undoes_it_and_promotion_gives_it_again(self) -> None:
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zkitgod", Levl=70, Room=FLOOR)
            make(mud, "Zkitdemo", Cla=5, Gui=5, Levl=50, Room=FLOOR, Wimpy=0,
                 HMV="30000 30000 30000 30000 30000 30000", HMVP="30000 30000 30000")
            own = skills_in_file(mud, "Zkitdemo")
            legit = next(name for name, value in sorted(own.items())
                         if 0 < value < 100 and name != "recall")
            with mud.connect(timeout=120) as god:
                login(god, "Zkitgod", PW)
                place_sparring_guard(god, "Zkitgod", FLOOR)
                with mud.connect(timeout=120) as c:
                    login(c, "Zkitdemo", PW)
                    # Practised up by the character: 77 is theirs to keep.
                    god.must(f"set skill zkitdemo '{legit}' 77", "77")
                    god.must("advance zkitdemo 66", "now level 66")
                    c.sync("save")
                    sk, kit = skills_in_file(mud, "Zkitdemo"), kit_in_file(mud, "Zkitdemo")
                    self.assertEqual(sk.get("bash"), 100)
                    self.assertEqual(sk.get(legit), 100)
                    self.assertEqual(kit.get("bash"), 0)
                    self.assertEqual(kit.get(legit), 77)
                    self.assertEqual(kit.get("recall"), own.get("recall"))
                    c.send("quit")
                    c.wait_closed(10)

                # The snapshot is in the file: a relog keeps it.
                with mud.connect(timeout=120) as c:
                    login(c, "Zkitdemo", PW)
                    c.sync("save")
                    self.assertEqual(kit_in_file(mud, "Zkitdemo").get(legit), 77)
                    god.must("advance zkitdemo 65", "now level 65")
                    c.sync("save")
                    sk = skills_in_file(mud, "Zkitdemo")
                    self.assertNotIn("bash", sk)
                    self.assertNotIn("fireball", sk)
                    self.assertNotIn("provoke", sk)
                    self.assertEqual(sk.get(legit), 77)
                    self.assertEqual(sk.get("recall"), own.get("recall"))
                    self.assertEqual(kit_in_file(mud, "Zkitdemo"), {})
                    c.send("quit")
                    c.wait_closed(10)

                # After a relog at 65 too: no bash, no fireball.
                with mud.connect(timeout=120) as c:
                    login(c, "Zkitdemo", PW)
                    self.assertIn("Bashing? What's that?", c.sync("bash guard"))
                    god.sync("peace")
                    self.assertRegex(c.sync("cast fireball guard"),
                                     "don't know any spells|not skilled enough")
                    god.sync("peace")
                    # Promoted again, the kit comes back with a fresh snapshot.
                    god.must("advance zkitdemo 68", "now level 68")
                    c.sync("save")
                    self.assertEqual(skills_in_file(mud, "Zkitdemo").get("bash"), 100)
                    kit = kit_in_file(mud, "Zkitdemo")
                    self.assertEqual(kit.get("bash"), 0)
                    self.assertEqual(kit.get(legit), 77)
                    self.assertNotIn("Bashing? What's that?", c.sync("bash guard"))
                    god.sync("peace")
                    # And down again.
                    god.must("advance zkitdemo 40", "now level 40")
                    c.sync("save")
                    sk = skills_in_file(mud, "Zkitdemo")
                    self.assertNotIn("bash", sk)
                    self.assertEqual(sk.get(legit), 77)
                    self.assertEqual(kit_in_file(mud, "Zkitdemo"), {})
                    self.assertIn("Bashing? What's that?", c.sync("bash guard"))
                    god.sync("peace")
                    c.send("quit")
                    c.wait_closed(10)

    def test_files_from_before_the_snapshots(self) -> None:
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zkitgod", Levl=70, Room=FLOOR)
            for name in ("Zkitoldhi", "Zkitoldlo"):
                make(mud, name, Cla=5, Gui=5, Levl=66, Room=FLOOR)
            make(mud, "Zkitsset", Cla=5, Gui=5, Levl=40, Room=FLOOR,
                 Sk="100 'bash'", KitVer=0)
            own = skills_in_file(mud, "Zkitoldlo")
            # Kitted by a login, then made to look as the old binary left it.
            for name in ("Zkitoldhi", "Zkitoldlo"):
                with mud.connect(timeout=120) as c:
                    login(c, name, PW)
                    c.sync("save")
                    c.send("quit")
                    c.wait_closed(10)
            as_before_snapshots(mud, "Zkitoldhi", 66)
            as_before_snapshots(mud, "Zkitoldlo", 65)
            self.assertEqual(skills_in_file(mud, "Zkitoldlo").get("bash"), 100)

            with mud.connect(timeout=120) as god:
                login(god, "Zkitgod", PW)
                # Still 66: the snapshot marks what nothing of theirs gives.
                with mud.connect(timeout=120) as c:
                    login(c, "Zkitoldhi", PW)
                    c.sync("save")
                    kit = kit_in_file(mud, "Zkitoldhi")
                    self.assertEqual(kit.get("bash"), 0)
                    self.assertEqual(kit.get("fireball"), 0)
                    self.assertNotIn("recall", kit)
                    self.assertRegex((mud.player_dir / "Zkitoldhi").read_text(encoding="latin-1"),
                                     r"\nKitVer 1\n")
                    god.must("advance zkitoldhi 65", "now level 65")
                    c.sync("save")
                    sk = skills_in_file(mud, "Zkitoldhi")
                    self.assertNotIn("bash", sk)
                    self.assertNotIn("fireball", sk)
                    # What their own class gives is kept, at what the kit left.
                    for name, value in own.items():
                        self.assertIn(name, sk)
                    c.send("quit")
                    c.wait_closed(10)

                # Demoted with the kit before the snapshots: repaired.
                with mud.connect(timeout=120) as c:
                    login(c, "Zkitoldlo", PW)
                    c.drain(1.0)
                    c.sync("save")
                    sk = skills_in_file(mud, "Zkitoldlo")
                    self.assertNotIn("bash", sk)
                    self.assertNotIn("provoke", sk)
                    self.assertNotIn("fireball", sk)
                    for name in own:
                        self.assertIn(name, sk)
                    self.assertIn("immortal kit gave you are gone", c.transcript)
                    self.assertIn("Kit repair: Zkitoldlo (level 65)", (mud.root / "server-output.log").read_text(encoding="latin-1"))
                    c.send("quit")
                    c.wait_closed(10)

                # One skill a staff SET SKILL could have given: no kit's mark.
                with mud.connect(timeout=120) as c:
                    login(c, "Zkitsset", PW)
                    c.sync("save")
                    self.assertEqual(skills_in_file(mud, "Zkitsset").get("bash"), 100)
                    self.assertIn("Kit check: Zkitsset (level 40)", (mud.root / "server-output.log").read_text(encoding="latin-1"))
                    c.send("quit")
                    c.wait_closed(10)


if __name__ == "__main__":
    unittest.main()
