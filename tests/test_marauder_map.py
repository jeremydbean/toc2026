"""Tests for the immortal-awarded Marauder's Map (src/marauder.c)."""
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
PASSWORD = "Zmaptest1"
OAK_SQUARE = 2401
OAK_WEST = 2405
OAK_EAST = 2402
MARAUDER_VNUM = 20307


class MarauderSourceTests(unittest.TestCase):
    def test_prototype_is_immortal_prize_only_and_holdable(self) -> None:
        parser = AreaParser(ROOT / "area")
        parser.parse_area_file(ROOT / "area" / "quest1.are")
        self.assertIn(MARAUDER_VNUM, parser.objects)
        obj = parser.objects[MARAUDER_VNUM]
        self.assertEqual(obj.item_type, "28", "must be ITEM_MAP")
        self.assertEqual(str(obj.values[0]), "93", "value[0] must be MAP_ITEM_MARAUDER (93)")
        self.assertIn("A", obj.wear_flags, "must be ITEM_TAKE")
        self.assertIn("O", obj.wear_flags, "must be ITEM_HOLD")
        self.assertIn("G", obj.extra_flags)
        self.assertIn("O", obj.extra_flags)
        self.assertIn("V", obj.extra_flags)
        self.assertIn("marauder", obj.keywords.lower())

        # Must NOT be sold in the mortal Quest Shop.
        quest_c = (ROOT / "src" / "quest.c").read_text(encoding="latin-1")
        self.assertNotIn("20307", quest_c)
        self.assertNotIn("MARAUDER", quest_c)

    def test_help_entry_and_cmake_registered(self) -> None:
        cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("src/marauder.c", cmake)
        helps = (ROOT / "area" / "commands.are").read_text(encoding="latin-1")
        self.assertIn("0 MARAUDER MARAUDERS 'MARAUDERS MAP'~", helps)


@unittest.skipIf(SKIP is not None, SKIP or "")
class MarauderLiveTests(unittest.TestCase):
    def test_marauder_map_lifecycle_and_stealth_reveal(self) -> None:
        with LiveMud() as mud:
            # Create an immortal to award the prize, a mortal scout, a hidden mortal,
            # and a stealthed mortal.
            for name in ("Zimm", "Zscout", "Zhider", "Zstealth"):
                with mud.connect(timeout=120) as c:
                    create_character(c, name, PASSWORD)
                    c.send("quit")
                    self.assertTrue(c.wait_closed())

            patch_player_file(mud, "Zimm", Levl=70, Room=OAK_SQUARE)
            patch_player_file(mud, "Zscout", Levl=20, Room=OAK_SQUARE)
            # AFF2_STEALTH = (G) = 64; Zhider hides via real `hide` command below.
            patch_player_file(mud, "Zhider", Levl=20, Room=OAK_EAST)
            # Stack all four tags to catch a truncated final label.
            patch_player_file(mud, "Zstealth", Levl=20, Room=OAK_WEST,
                              AfBy=2 | (1 << 15), AfBy2=64)

            with (
                mud.connect(timeout=120) as imm,
                mud.connect(timeout=120) as scout,
                mud.connect(timeout=120) as hider,
                mud.connect(timeout=120) as stealther,
            ):
                login(imm, "Zimm", PASSWORD)
                login(scout, "Zscout", PASSWORD)
                login(hider, "Zhider", PASSWORD)
                login(stealther, "Zstealth", PASSWORD)

                imm.command("wizinvis 70", settle=1.0)
                imm.command("load obj %d" % MARAUDER_VNUM, settle=1.0)
                imm.command("give marauder Zscout", settle=1.0)
                # Login commands break hiding. HIDE must be the last command
                # (even a TIME barrier breaks it), and a natural miss can occur.
                imm.must("holylight", "Holy light mode on")  # target the invisible fixture
                for client, name in ((hider, "Zhider"), (stealther, "Zstealth")):
                    imm.must(f"set skill {name} hide 100", "100")
                    for _ in range(5):
                        if "slip into the shadows" in client.command("hide", settle=1.0):
                            break
                    else:
                        self.fail(f"{name} could not hide")

                # 1) Default 9x9 look works immediately from inventory, flags nearby
                # Dresden trainer (Rakar at 2405), and shows hidden Zhider and
                # stealthed, invisible Zstealth unawakened (owner, Dec 11, 2026:
                # "you should see invisible and hidden either way on the map,
                # stealth as well") -- never wizinvis Zimm.
                out = scout.command("look marauder", settle=1.0)
                self.assertIn("The Marauder's Map", out)
                self.assertIn("9x9", out)
                self.assertIn("[@]", out)
                self.assertIn("Rakar", out)
                self.assertNotIn("@}", out, "no stray braces in color legend")
                self.assertIn("Zhider", out, "a hidden mortal shows unawakened")
                self.assertIn("hidden", out)
                self.assertIn("Zstealth", out, "a stealthed, invisible mortal shows unawakened")
                self.assertIn("stealthed", out)
                self.assertIn(", stealthed, hidden, sneaking, invisible", out)
                self.assertNotIn("Zimm", out, "wizinvis immortal must never appear")

                # 2) Carried, not held, the vow still awakens it (owner,
                # Dec 11, 2026: "you shouldn't have to wear the maurader's
                # map to do the triggers with says"), and MISCHIEF MANAGED
                # folds it back -- then answers that there is nothing to fold.
                carried = scout.command(
                    "say I solemnly swear that I am up to no good", settle=1.0
                )
                self.assertIn("11x11", carried)
                self.assertNotIn("hold it in your hand", carried)
                self.assertIn("11x11", scout.command("read marauder", settle=1.0))
                self.assertIn("9x9", scout.command("say Mischief managed", settle=1.0))
                self.assertIn("no mischief to manage",
                              scout.command("say Mischief managed", settle=1.0))
                still_small = scout.command("read marauder", settle=1.0)
                self.assertIn("9x9", still_small)
                self.assertIn("Zhider", still_small)
                self.assertIn("Zstealth", still_small)

                # 3) Holding the map and saying the exact HP phrase awakens it to 11x11
                # and reveals hidden Zhider & stealthed Zstealth (still hiding wizinvis Zimm!).
                scout.command("hold marauder", settle=1.0)
                awake_msg = scout.command(
                    "say I solemnly swear that I am up to no good.", settle=1.0
                )
                self.assertIn("11x11", awake_msg)

                awake_map = scout.command("look marauder", settle=1.0)
                self.assertIn("11x11", awake_map)
                self.assertIn("awakened", awake_map)
                self.assertIn("Zhider", awake_map)
                self.assertIn("hidden", awake_map)
                self.assertIn("Zstealth", awake_map)
                self.assertIn("stealthed", awake_map)
                self.assertNotIn("Zimm", awake_map, "wizinvis immortal must never appear even when awakened")

                # 3b) A Hyrule dungeon map in the pack also answers to "map":
                # the Marauder's Map in hand comes first (Dec 11, 2026: LOOK
                # MAP drew the Level 7 dungeon wherever its owner stood).
                imm.command("load obj 30486", settle=1.0)
                imm.command("give demon Zscout", settle=1.0)
                for verb in ("look map", "read map"):
                    held_first = scout.command(verb, settle=1.0)
                    self.assertIn("The Marauder's Map", held_first, verb)
                    self.assertNotIn("Demon", held_first, verb)
                self.assertIn("Demon", scout.command("look demon", settle=1.0))

                # 4) Screenreader mode prints plain text without ASCII grid boxes.
                scout.command("screenreader on", settle=1.0)
                sr_map = scout.command("look marauder", settle=1.0)
                self.assertIn("11x11", sr_map)
                self.assertIn("Zhider", sr_map)
                self.assertIn("Zstealth", sr_map)
                self.assertNotIn("[@]", sr_map)
                scout.command("screenreader off", settle=1.0)

                # 5) "Mischief managed" while holding folds it back to 9x9; the
                # hidden and stealthed still show.
                fold_msg = scout.command("say Mischief managed", settle=1.0)
                self.assertIn("9x9", fold_msg)
                self.assertIn("no mischief to manage",
                              scout.command("say Mischief managed", settle=1.0))
                folded_map = scout.command("look marauder", settle=1.0)
                self.assertIn("9x9", folded_map)
                self.assertIn("Zhider", folded_map)
                self.assertIn("Zstealth", folded_map)

                # 6) Re-awaken, quit, and log back in: item persists, awakening resets to 9x9.
                scout.command("say I solemnly swear that I am up to no good", settle=1.0)
                self.assertIn("11x11", scout.command("look marauder", settle=1.0))
                scout.send("quit")
                self.assertTrue(scout.wait_closed())

                with mud.connect(timeout=120) as scout2:
                    login(scout2, "Zscout", PASSWORD)
                    relog_map = scout2.command("look marauder", settle=1.0)
                    self.assertIn("The Marauder's Map", relog_map, "item must survive save/load")
                    self.assertIn("9x9", relog_map, "awakening must reset on new login session")
                    self.assertIn("Zhider", relog_map)
                    self.assertIn("Zstealth", relog_map)
                    scout2.send("quit")

                imm.send("quit")
                hider.send("quit")
                stealther.send("quit")


GANON = 30225
GOHMA = 30223           # a Hyrule dungeon guardian (spec_hyrule_guardian)
BLUE_LEEVER = 31076     # an ordinary Hyrule enemy with over 4,000 hit points
SPARRING_FLOOR = 32700  # fixture room


class MarauderBossKindSourceTests(unittest.TestCase):
    """Dec 11, 2026 (owner): in the Zelda dungeons only the final boss is a
    boss; guardians and the random dungeons' special foes are mini bosses,
    drawn as an orange '!'."""

    def test_classification_by_role_not_health(self) -> None:
        src = (ROOT / "src" / "marauder.c").read_text(encoding="latin-1")
        self.assertIn("MKIND_MINIBOSS", src)
        self.assertIn("vnum == HYRULE_GANON_VNUM", src)
        self.assertIn("is_hyrule_guardian( rch )", src)
        self.assertIn("dungeon_boss_mob( rch )", src)
        self.assertIn("DEV_CHAMPION", src)
        self.assertIn("DEV_ELITE", src)
        self.assertIn("!hyrule_native( rch ) && !dungeon_creature( rch )", src)
        self.assertNotIn("dungeon_room( room ) && rch->max_hit >= 1000", src)
        self.assertIn("dungeon_quality_colour( ch, DQUALITY_LEGENDARY )", src)
        self.assertIn("Mini Boss", src)
        # Danger by colour (owner, Dec 11, 2026): hostile yellow, mini boss
        # orange, boss red.
        self.assertIn('case MKIND_HOSTILE:      return "{0D"; /* yellow */', src)
        self.assertIn('case MKIND_BOSS:         return "{12"; /* bright red */', src)
        # The legend draws the hostile ! in the map's own colour, not red.
        self.assertNotIn("{0A!{00 Hostile", src)
        self.assertIn("marauder_kind_colour( ch, MKIND_HOSTILE ) );", src)


@unittest.skipIf(SKIP is not None, SKIP or "")
class MarauderBossKindLiveTests(unittest.TestCase):
    def test_hyrule_ganon_is_the_boss_guardians_mini_enemies_neither(self) -> None:
        with LiveMud(fixtures=True, clock="freeze") as mud:
            for name in ("Zbossimm", "Zbossscout"):
                with mud.connect(timeout=120) as c:
                    create_character(c, name, PASSWORD)
                    c.send("quit")
                    self.assertTrue(c.wait_closed())
            patch_player_file(mud, "Zbossimm", Levl=70, Room=SPARRING_FLOOR)
            patch_player_file(mud, "Zbossscout", Levl=59, Room=SPARRING_FLOOR)
            with mud.connect(timeout=120) as imm, mud.connect(timeout=120) as scout:
                login(imm, "Zbossimm", PASSWORD)
                login(scout, "Zbossscout", PASSWORD)
                imm.must("wizinvis 70", "invisib", "vanish", "fade")
                for vnum in (GANON, GOHMA, BLUE_LEEVER):
                    imm.sync("load mob %d" % vnum)
                imm.sync("load obj %d" % MARAUDER_VNUM)
                imm.sync("give marauder Zbossscout")
                out = scout.sync("look marauder")
                lines = {}
                for line in out.splitlines():
                    for word in ("Ganon", "Gohma", "leever"):
                        if word.lower() in line.lower() and "[" in line:
                            lines[word] = line
                self.assertIn("Ganon", lines, out)
                self.assertRegex(lines["Ganon"], r"\[Boss", out)
                self.assertIn("Gohma", lines, out)
                self.assertRegex(lines["Gohma"], r"\[Mini Boss", out)
                self.assertNotIn("Boss", lines.get("leever", ""), out)
                self.assertIn("Mini Boss", out)  # the legend


    def test_a_recovery_quests_item_is_marked(self) -> None:
        """Owner, Dec 11, 2026: "add where the item is on the map". The map
        marked a hunt's quarry (Quest Target) but not a recovery's prize."""
        QUESTMASTER_ROOM = 2497
        with LiveMud(extra_env={"TOC_QUEST_KIND": "item"}) as mud:
            for name in ("Zqitimm", "Zqitscout"):
                with mud.connect(timeout=120) as c:
                    create_character(c, name, PASSWORD)
                    c.send("quit")
                    self.assertTrue(c.wait_closed())
            patch_player_file(mud, "Zqitimm", Levl=70, Room=QUESTMASTER_ROOM)
            patch_player_file(mud, "Zqitscout", Levl=30, Room=QUESTMASTER_ROOM)
            with mud.connect(timeout=120) as imm, mud.connect(timeout=120) as scout:
                login(imm, "Zqitimm", PASSWORD)
                login(scout, "Zqitscout", PASSWORD)
                imm.must("wizinvis 70", "invisib", "vanish", "fade")
                imm.sync("load obj %d" % MARAUDER_VNUM)
                imm.sync("give marauder Zqitscout")
                said = scout.sync("aquest request", timeout=60)
                room = None
                for vnum in range(25038, 25044):
                    m = re.search(r"[Rr]oom \[\s*(\d+)\]", imm.sync("owhere %d" % vnum))
                    if m:
                        room = int(m.group(1))
                        break
                self.assertIsNotNone(room, said)
                # Away from it, the map does not name it; beside it, it does.
                self.assertNotIn("Quest Item", scout.sync("look marauder"))
                imm.sync("transfer Zqitscout %d" % room)
                out = scout.sync("look marauder")
                self.assertIn("Quest Item", out, out)
                self.assertIn("Boss/Quest", out)  # the legend's mark for it


if __name__ == "__main__":
    unittest.main()
