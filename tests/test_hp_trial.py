"""Tests for the Trial of Enchantments, Hermione's beaded handbag,
unlimited cooldown prize wands (including the Elder Wand secret),
and the immortal SETRESTED command."""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import (
    LiveMud,
    create_character,
    login,
    patch_player_file,
    skip_reason,
)
from webadmin.area_parser import AreaParser

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PASSWORD = "Ztrialtest1"
OAK_SQUARE = 2401
CHAMBER_VNUM = 71
HANDBAG_VNUM = 20308
ENVELOPE_VNUM = 20309
WAND_HOLLY_VNUM = 20310
WAND_WILLOW_VNUM = 20311
WAND_VINEWOOD_VNUM = 20312
WAND_ELDER_VNUM = 20313

PRIZE_SNIPPETS = (
    "endless snack pack",
    "endless water jug",
    "Marauder's Map",
    "Hermione's beaded handbag",
    "holly and phoenix feather wand",
    "willow and unicorn hair wand",
    "vinewood and dragon heartstring wand",
    "Elder Wand",
)


def _solve_stage1(text: str) -> str:
    low = text.lower()
    if "open at the close" in low:
        return "golden snitch"
    if "deepest, most desperate desire" in low:
        return "mirror of erised"
    if "rise anew from its" in low:
        return "phoenix"
    if "three brothers met death" in low:
        return "invisibility cloak"
    if "walk backward through" in low:
        return "time turner"
    if "cold hooded creatures of azkaban" in low:
        return "patronus"
    raise AssertionError(f"Unrecognized stage 1 riddle:\n{text}")


def _solve_stage2(text: str) -> str:
    low = text.lower()
    if "both ends (vials 1 and 5) hold harmless nettle wine" in low:
        return "3"
    if "both odd-numbered vials after the first" in low:
        return "2"
    if "vials 1 and 3 hold sweet nettle wine" in low:
        return "4"
    if "neither poison stands at an end" in low:
        return "1"
    if "stand side by side starting at" in low:
        return "5"
    if "danger waits at both ends" in low:
        return "3"
    raise AssertionError(f"Unrecognized stage 2 potion puzzle:\n{text}")


def _solve_stage3(text: str) -> str:
    low = text.lower()
    if "unlocking charm" in low:
        return "alohomora"
    if "wand-lighting charm" in low:
        return "lumos"
    if "levitation charm" in low:
        return "wingardium leviosa"
    if "conjures a silver patronus" in low:
        return "expecto patronum"
    if "disarming charm" in low:
        return "expelliarmus"
    if "summoning charm" in low:
        return "accio"
    raise AssertionError(f"Unrecognized stage 3 spell puzzle:\n{text}")


class HpTrialSourceTests(unittest.TestCase):
    def test_prototypes_and_chamber_exist(self) -> None:
        parser = AreaParser(ROOT / "area")
        parser.parse_area_file(ROOT / "area" / "quest1.are")
        parser.parse_area_file(ROOT / "area" / "limbo.are")

        self.assertIn(CHAMBER_VNUM, parser.rooms)
        self.assertEqual(parser.rooms[CHAMBER_VNUM].name, "Chamber of Enchantments")

        self.assertIn(HANDBAG_VNUM, parser.objects)
        bag = parser.objects[HANDBAG_VNUM]
        self.assertEqual(bag.item_type, "15", "handbag must be ITEM_CONTAINER")
        self.assertEqual(str(bag.values[1]), "33", "CONT_CLOSEABLE | CONT_BOTTOMLESS")
        self.assertIn("hermione", bag.keywords.lower())

        self.assertIn(ENVELOPE_VNUM, parser.objects)
        for vnum in (WAND_HOLLY_VNUM, WAND_WILLOW_VNUM, WAND_VINEWOOD_VNUM, WAND_ELDER_VNUM):
            self.assertIn(vnum, parser.objects)
            wand = parser.objects[vnum]
            self.assertEqual(wand.item_type, "3", "prize wand must be ITEM_WAND")
            self.assertIn("A", wand.wear_flags)
            self.assertIn("O", wand.wear_flags)

    def test_help_cmake_and_secret_stays_undocumented(self) -> None:
        cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("src/hp_trial.c", cmake)

        helps = (ROOT / "area" / "commands.are").read_text(encoding="latin-1")
        self.assertIn("0 TRIAL~", helps)
        self.assertIn("65 SETRESTED~", helps)

        # Elder Wand's secret must stay hidden with no hint in player docs.
        for path in (
            ROOT / "area" / "commands.are",
            ROOT / "area" / "changes.dat",
            ROOT / "area" / "quest1.are",
        ):
            txt = path.read_text(encoding="latin-1").lower()
            self.assertNotIn("avada", txt, f"secret leaked in {path}")
            self.assertNotIn("kedavra", txt, f"secret leaked in {path}")


@unittest.skipIf(SKIP is not None, SKIP or "")
class HpTrialLiveTests(unittest.TestCase):
    def test_handbag_trial_wands_and_setrested(self) -> None:
        with LiveMud() as mud:
            for name in ("Zimm", "Zhero", "Zother"):
                with mud.connect(timeout=120) as c:
                    create_character(c, name, PASSWORD)
                    c.send("quit")
                    self.assertTrue(c.wait_closed())

            patch_player_file(mud, "Zimm", Levl=70, Room=OAK_SQUARE)
            patch_player_file(mud, "Zhero", Levl=20, Room=OAK_SQUARE)
            patch_player_file(mud, "Zother", Levl=20, Room=OAK_SQUARE)

            with (
                mud.connect(timeout=120) as imm,
                mud.connect(timeout=120) as hero,
                mud.connect(timeout=120) as other,
            ):
                login(imm, "Zimm", PASSWORD)
                login(hero, "Zhero", PASSWORD)
                login(other, "Zother", PASSWORD)
                hero.command("scroll 0", settle=0.5)

                # --- 1) SETRESTED ---
                out = imm.command("setrested Zhero 10", settle=0.8)
                self.assertIn("50%", out)
                r_out = hero.command("rested", settle=0.6)
                self.assertIn("50% of a level", r_out)

                out = imm.command("setrested Zhero full", settle=0.8)
                self.assertIn("150%", out)
                out = imm.command("setrested Zhero clear", settle=0.8)
                self.assertIn("Cleared", out)
                r_out = hero.command("rested", settle=0.6)
                self.assertIn("not rested", r_out.lower())

                # --- 1b) SET CHAR items / encumbrance overrides ---
                out = imm.command("set char Zhero items 250", settle=0.6)
                self.assertIn("250", out)
                out = imm.command("set char Zhero encumbrance 5000", settle=0.6)
                self.assertIn("5000", out)
                sc_cap = hero.command("score", settle=0.6)
                self.assertRegex(sc_cap, r"Items carried:\s+\d+\s+\(250\)")
                self.assertRegex(sc_cap, r"Encumbrance:\s+\d+\s+\(5000\)")

                # --- 2) Hermione's Beaded Handbag ---
                imm.command(f"load obj {HANDBAG_VNUM}", settle=0.6)
                imm.command("give handbag Zhero", settle=0.6)
                imm.command(f"load obj {HANDBAG_VNUM}", settle=0.6)
                imm.command("give handbag Zhero", settle=0.6)
                # Nesting one extension handbag inside another must be refused.
                nest_out = hero.command("put 2.handbag handbag", settle=0.6)
                self.assertIn("refuses to fold inside another", nest_out)
                hero.command("drop 2.handbag", settle=0.5)
                imm.command("purge", settle=0.5)

                # Load heavy items and stow them inside the handbag; carry count/weight
                # must stay unchanged after stowing.
                score_before = hero.command("score", settle=0.6)
                m_items_b = re.search(r"Items carried:\s+(\d+)", score_before, re.I)
                m_enc_b = re.search(r"Encumbrance:\s+(\d+)", score_before, re.I)
                self.assertIsNotNone(m_items_b, f"Unexpected score output:\n{score_before}")
                self.assertIsNotNone(m_enc_b, f"Unexpected score output:\n{score_before}")
                items_before = int(m_items_b.group(1))
                weight_before = int(m_enc_b.group(1))

                for _ in range(3):
                    imm.command("load obj 3093", settle=0.4)
                    imm.command("give jug Zhero", settle=0.4)
                hero.command("put all.jug handbag", settle=0.6)

                score_after = hero.command("score", settle=0.6)
                m_items_a = re.search(r"Items carried:\s+(\d+)", score_after, re.I)
                m_enc_a = re.search(r"Encumbrance:\s+(\d+)", score_after, re.I)
                self.assertIsNotNone(m_items_a)
                self.assertIsNotNone(m_enc_a)
                self.assertEqual(int(m_items_a.group(1)), items_before)
                self.assertEqual(int(m_enc_a.group(1)), weight_before)

                bag_look = hero.command("look in handbag", settle=0.6)
                self.assertIn("endless water jug", bag_look)

                # Save and relog with the 3 jugs still inside the handbag:
                # fread_obj must NOT count extension-bag contents toward carry_number/carry_weight.
                hero.send("quit")
                self.assertTrue(hero.wait_closed())
                with mud.connect(timeout=120) as hero_relog:
                    login(hero_relog, "Zhero", PASSWORD)
                    hero_relog.command("scroll 0", settle=0.5)
                    score_relog = hero_relog.command("score", settle=0.6)
                    m_items_r = re.search(r"Items carried:\s+(\d+)", score_relog, re.I)
                    m_enc_r = re.search(r"Encumbrance:\s+(\d+)", score_relog, re.I)
                    self.assertIsNotNone(m_items_r)
                    self.assertIsNotNone(m_enc_r)
                    self.assertEqual(int(m_items_r.group(1)), items_before)
                    self.assertEqual(int(m_enc_r.group(1)), weight_before)
                    # CarryN / CarryW overrides must survive save + relog cleanly.
                    self.assertRegex(score_relog, r"Items carried:\s+\d+\s+\(250\)")
                    self.assertRegex(score_relog, r"Encumbrance:\s+\d+\s+\(5000\)")
                    out = imm.command("set char Zhero items 0", settle=0.6)
                    self.assertIn("default", out)
                    out = imm.command("set char Zhero encumbrance 0", settle=0.6)
                    self.assertIn("default", out)
                    hero_relog.command("get all.jug handbag", settle=0.5)
                    hero_relog.command("drop all.jug", settle=0.5)
                    hero_relog.send("quit")
                    self.assertTrue(hero_relog.wait_closed())
                imm.command("purge", settle=0.5)
                hero = mud.connect(timeout=120)
                hero.__enter__()
                login(hero, "Zhero", PASSWORD)
                hero.command("scroll 0", settle=0.5)

                # --- 3) Trial of Enchantments: summon, confinement, forfeit ---
                summon_out = imm.command("trial Zhero", settle=1.0)
                self.assertIn("Summoned Zhero", summon_out)
                hero_arrival = hero.drain(0.8)
                self.assertIn("hippogriff", hero_arrival.lower())
                self.assertIn("Chamber of Enchantments", hero_arrival)
                self.assertIn("Stage 1 of 3", hero_arrival)

                # Recall must be refused while inside the chamber.
                rec_out = hero.command("recall", settle=0.6)
                self.assertIn("TRIAL FORFEIT", rec_out)

                # Forfeit returns them safely via hippogriff.
                forf_out = hero.command("trial forfeit", settle=1.0)
                self.assertIn("hippogriff", forf_out.lower())
                self.assertIn("Oak Tree Square", forf_out)

                # --- 4) Full 3-stage completion + snowy owl hint envelope ---
                imm.command("trial Zhero", settle=1.0)
                s1_text = hero.sync("trial show")
                self.assertIn("Stage 1 of 3", s1_text)

                # Two misses summon the snowy owl with a wax-sealed envelope.
                hero.command("trial answer wrongguess1", settle=0.6)
                miss2 = hero.command("trial answer wrongguess2", settle=0.8)
                self.assertIn("snowy owl", miss2.lower())
                self.assertIn("READ ENVELOPE", miss2)

                env_out = hero.command("read envelope", settle=0.6)
                self.assertIn("Stage 1 Hint", env_out)

                ans1 = _solve_stage1(s1_text)
                s2_text = hero.sync(f"trial answer {ans1}")
                self.assertIn("Stage 2 of 3", s2_text, f"ans1={ans1!r}\ns1_text={s1_text!r}\ns2_text={s2_text!r}")

                # Explicit TRIAL HINT also summons the snowy owl for Stage 2.
                hint2 = hero.sync("trial hint")
                self.assertIn("snowy owl", hint2.lower())
                env2 = hero.sync("open envelope")
                self.assertIn("Stage 2 Hint", env2)

                ans2 = _solve_stage2(s2_text)
                s3_text = hero.sync(f"trial answer {ans2}")
                self.assertIn("Stage 3 of 3", s3_text, f"ans2={ans2!r}\ns2_text={s2_text!r}\ns3_text={s3_text!r}")

                ans3 = _solve_stage3(s3_text)
                win_text = hero.sync(f"trial answer {ans3}")
                self.assertIn("golden sparks", win_text.lower())
                self.assertIn("Oak Tree Square", win_text)
                self.assertTrue(
                    any(p.lower() in win_text.lower() for p in PRIZE_SNIPPETS),
                    f"Expected a named prize in win output:\n{win_text}",
                )

                # --- 5) Cooldown prize wand (Holly Identify) ---
                imm.command(f"load obj {WAND_HOLLY_VNUM}", settle=0.6)
                imm.command("give holly Zhero", settle=0.6)
                hero.command("hold holly", settle=0.5)
                zap1 = hero.sync("zap handbag")
                self.assertIn("Revelio!", zap1)
                self.assertIn("Undetectable Extension Charm", zap1)
                zap2 = hero.sync("zap handbag")
                self.assertIn("gathering its magic", zap2)
                hero.sync("remove holly")

                # --- 6) Elder Wand secret: green glow + instant kill + rebound ---
                imm.command(f"load obj {WAND_ELDER_VNUM}", settle=0.6)
                imm.command("give elder Zhero", settle=0.6)
                say_out = hero.sync("say Avada Kedavra!")
                self.assertIn("sickly green glow", say_out.lower())

                # Load a harmless mortal mob in a non-safe room (2405) to test instant kill.
                hero.sync("west")
                imm.command("goto 2405", settle=0.6)
                imm.command("load mob 3702", settle=0.6)
                hero.sync("hold elder")
                kill_out = hero.sync("zap gremlin")
                self.assertIn("blinding green light", kill_out.lower())
                self.assertIn("experience points", kill_out.lower())

                # Saying it again during the 7-day cooldown stays cold and silent.
                again = hero.sync("say avada kedavra")
                self.assertIn("cold and silent", again.lower())
                hero.sync("remove elder")
                hero.sync("drop elder")

                # Rebound test: fresh Elder Wand aimed at another player kills the caster!
                imm.command(f"load obj {WAND_ELDER_VNUM}", settle=0.6)
                imm.command("give elder Zhero", settle=0.6)
                other.sync("west")
                hero.sync("hold elder")
                glow2 = hero.sync("say avada kedavra")
                self.assertIn("sickly green glow", glow2.lower())
                rebound = hero.sync("zap Zother")
                self.assertIn("rebounds violently", rebound.lower())
                self.assertIn("KILLED", rebound)


if __name__ == "__main__":
    unittest.main()
