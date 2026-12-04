"""The leftovers the reviews noted (2026-12-01).

- ENERGY DRAIN killed a victim of level 2 or below outright (old ROM: the
  caster's own hit points plus one). Such a victim takes the drain's
  damage now, and nothing else.
- Fire and frost shield gave clerics a level (25) and sat in no cleric
  group, so no cleric could learn them. They are in cleric elemental.
- Staff pages read below their commands' levels: each is at its command's
  level now, except HOLYLIGHT (58, for the Triforce's wearers), the
  public pages HERMIE and ORACLE share, and PLACE, which RESETS (68)
  shares.
- HELP HERO reached the hero channel's page for heroes; it reaches
  HEROLEVELS for everyone, and the channel is 'HERO CHANNEL'.
- The Herbie page claimed ANGEL, the level 65 rank's page.
- HELP TIFARAH explained nothing.
- HELP STRENGTH and its kin landed on ATTRIBUTE, which says nothing about
  what a stat does; the STATS page does.
- DESPAIR was passive, a FLEE answered by the foe's flight (owner: "maybe
  just typing despair and the mob makes them attempt to flee"). It is a
  command: on a landed roll the foe tries the ordinary FLEE.

Synthetic Z characters in a throwaway world.
"""
from __future__ import annotations

import json
import re
import sys
import unittest
from pathlib import Path

from live_mud import (EAST_PADDOCK, SKITTISH_RECRUIT, SPARRING_GUARD, WEST_PADDOCK,
                      LiveMud, create_character, login, patch_player_file, room_of,
                      skip_reason)

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "webadmin"))
sys.path.insert(0, str(ROOT / "tools"))
import help_audit  # noqa: E402
import help_index  # noqa: E402

SKIP = skip_reason()
PW = "Znoted1pass"
ROOM = 32703            # fixture room: nothing walks in
GUARD = SPARRING_GUARD  # sentinel, starts nothing
STAT_WORDS = ("STATS", "STATISTICS", "STRENGTH", "INTELLIGENCE", "WISDOM",
              "DEXTERITY", "CONSTITUTION", "STR", "INT", "WIS", "DEX", "CON")


def body(source: str, start: str, end: str) -> str:
    return source[source.index(start):source.index(end, source.index(start))]


class HelpTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.entries = help_index.load_helps(help_audit.AREA)
        cls.shared = json.loads((ROOT / "data" / "help_coverage.json")
                                .read_text())["shared_keywords"]

    def page(self, word: str, trust: int):
        res = help_index.resolve(self.entries, word, trust)
        return res.entry if res.how == "exact" else None

    def test_staff_pages_are_at_their_commands_level(self) -> None:
        # HOLYLIGHT on purpose; HERMIE and ORACLE are the players' pages
        # (data/help_coverage.json); PLACE and UNPLACE share a page with
        # RESETS, a level 68 command.
        kept = {"holylight", "hermie", "oracle", "place", "unplace"}
        low, seen = [], set()
        for name, level, _show, _fun in help_audit.commands():
            if name in seen or level < help_audit.LEVEL_IMMORTAL or name in kept:
                continue
            seen.add(name)
            entry = self.page(name, level)
            if entry is not None and entry.level < level:
                low.append("%s %d: page %d" % (name, level, entry.level))
        self.assertEqual([], low)
        for word, level in (("questdiag", 65), ("blackmarket", 65),
                            ("disaster", 65), ("ban", 72), ("shutdown", 72),
                            ("wizlock", 72), ("newlock", 72), ("undeny", 72),
                            ("gecho", 66), ("clone", 65)):
            self.assertEqual(self.page(word, 72).level, level, word)
        self.assertEqual(self.page("holylight", 72).level, 58)

    def test_hero_is_herolevels_and_the_channel_has_its_own_keyword(self) -> None:
        for trust in (1, 51, 60, 72):
            entry = self.page("hero", trust)
            self.assertIn("Hero status is reached", entry.text, trust)
            self.assertIn("HERO <message>", entry.text)
        channel = self.page("hero channel", 51)
        self.assertIn("Syntax: hero <message>", channel.text)
        self.assertIsNone(self.page("hero channel", 50))
        self.assertNotIn("hero", self.shared)

    def test_angel_is_the_rank_page_only(self) -> None:
        herbie = self.page("herbie", 1)
        self.assertIn("wonder angel", herbie.text)
        self.assertNotIn("ANGEL", [w.upper() for w in herbie.words])
        self.assertIsNone(self.page("angel", 1))
        self.assertIn("socialize with the players", self.page("angel", 65).text)
        self.assertNotIn("angel", self.shared)

    def test_tifarah_is_explained(self) -> None:
        entry = self.page("tifarah", 1)
        self.assertIn("Heart of\nTifarah", entry.text)
        mountain = (ROOT / "area" / "mountain.are").read_text(encoding="latin-1")
        self.assertIn("The Heart of Tifarah~", mountain)

    def test_stats_page(self) -> None:
        for word in STAT_WORDS:
            entry = self.page(word, 1)
            self.assertIsNotNone(entry, word)
            self.assertIn("What each of your five attributes does", entry.text, word)
        attribute = self.page("attribute", 1)
        self.assertEqual(sorted(w.upper() for w in attribute.words),
                         ["ATTRIBUTE", "ATTRIBUTES"])
        # What the page says each one does, held to the code.
        merc = (ROOT / "src" / "merc.h").read_text(encoding="latin-1")
        self.assertIn("str_app[get_curr_stat(ch,STAT_STR)].tohit", merc)
        self.assertIn("str_app[get_curr_stat(ch,STAT_STR)].todam", merc)
        self.assertIn("dex_app[get_curr_stat(ch,STAT_DEX)].defensive", merc)
        handler = (ROOT / "src" / "handler.c").read_text(encoding="latin-1")
        self.assertIn("str_app[get_curr_stat(ch,STAT_STR)].carry", handler)
        self.assertIn("2 * get_curr_stat(ch,STAT_DEX)", handler)
        update = (ROOT / "src" / "update.c").read_text(encoding="latin-1")
        self.assertIn("con_app[get_level_stat(ch,STAT_CON)].hitp", update)
        self.assertIn("wis_app[get_level_stat(ch,STAT_WIS)].practice", update)
        self.assertIn("int_app[get_level_stat(ch,STAT_INT)].mana_gain", update)
        skills = (ROOT / "src" / "skills.c").read_text(encoding="latin-1")
        self.assertIn("int_app[get_curr_stat( ch, STAT_INT )].learn", skills)

    def test_shield_pages_name_the_clerics(self) -> None:
        entry = self.page("fire shield", 1)
        self.assertIn("full\n    clerics from 25 (cleric elemental)", entry.text)
        self.assertIn("fire and frost shield",
                      self.page("elemental", 1).text)


class SourceTests(unittest.TestCase):
    def test_despair_is_a_command_and_flee_is_only_yours(self) -> None:
        fight = (ROOT / "src" / "fight.c").read_text(encoding="latin-1")
        flee = body(fight, "void do_flee(", "void do_rescue(")
        self.assertNotIn("despair", flee)
        source = (ROOT / "src" / "abilities_round.c").read_text(encoding="latin-1")
        despair = body(source, "void do_despair(", "void do_sweep(")
        lag = despair.index("WAIT_STATE( ch, skill_table[gsn_despair].beats );")
        self.assertLess(lag, despair.index("ability_roll( ch, gsn_despair )"),
                        "lag on a hit or a miss")
        # Between players the ordinary PK window (strike_refused's is_safe),
        # not blindness's level gap (review, 2026-12-01).
        self.assertNotIn("pvp_level_gap_refuses", despair)
        self.assertLess(despair.index("strike_refused( ch, victim )"), lag)
        self.assertLess(despair.index("hyrule_native( victim )"), lag)
        self.assertIn("ACT_SENTINEL", despair)
        self.assertLess(despair.index("ACT_SENTINEL"), despair.index("do_flee( victim"))
        const = (ROOT / "src" / "const.c").read_text(encoding="latin-1")
        self.assertIn("&gsn_despair,           SLOT( 0),       0,      24,", const)
        interp = (ROOT / "src" / "interp.c").read_text(encoding="latin-1")
        self.assertRegex(interp, r'\{ "despair",\s+do_despair,\s+POS_FIGHTING,')
        self.assertIn("do_despair", body(source, "bool bulwark_refuses", "\n}\n"))

    def test_energy_drain_has_no_instant_kill(self) -> None:
        magic = (ROOT / "src" / "magic.c").read_text(encoding="latin-1")
        drain = body(magic, "void spell_energy_drain", "void spell_fireball")
        self.assertNotIn("ch->hit + 1", drain)
        self.assertNotIn("victim->level <= 2", drain)
        self.assertIn("if ( victim->level > 2 )", drain)
        self.assertIn("damage( ch, victim, dam, sn, DAM_NEGATIVE );", drain)

    def test_cleric_elemental_holds_the_shields(self) -> None:
        const = re.sub(r"/\*.*?\*/", " ",
                       (ROOT / "src" / "const.c").read_text(encoding="latin-1"),
                       flags=re.S)
        groups = const[const.index("group_table"):]
        group = body(groups, '"cleric elemental",', "}\n    },")
        self.assertIn('"fire shield"', group)
        self.assertIn('"frost shield"', group)
        for name in ("fire shield", "frost shield"):
            row = re.search(r'"%s",\s*\{([^}]*)\}' % name, const)
            self.assertEqual(int(row.group(1).split(",")[1]), 25, name)
        # The High Priest of Breas, who sells the group, practises them.
        priest = body(const, "37,     CLASS_CLERIC,     GUILD_CLERIC", '"cleric elemental", "benedictions"')
        self.assertIn('"fire shield"', priest)
        self.assertIn('"frost shield"', priest)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_drain_hurts_a_low_victim_and_a_cleric_knows_the_shields(self) -> None:
        # Frozen clock: the drain starts a fight, and on a CI runner a
        # combat round's melee landed between CAST, PEACE and STAT, so the
        # guard's loss was more than the spell's (2026-12-04). Frozen, no
        # round runs, and what the guard loses is the drain alone.
        with LiveMud(fixtures=True, clock="freeze") as mud:
            for name, fields in (("Znotedgod", dict(Levl=70, Room=4207)),
                                 ("Znotedcleric", dict(Levl=51, Cla=1, Room=4207))):
                with mud.connect(timeout=120) as c:
                    create_character(c, name, PW)
                    c.send("quit")
                    self.assertTrue(c.wait_closed())
                patch_player_file(mud, name, **fields)
            # Bought cleric elemental before the shields were in it: they
            # come with the group at the next login.
            path = mud.player_dir / "Znotedcleric"
            text = path.read_text(encoding="latin-1")
            path.write_text(text.replace("\nEnd\n", "\nGr 'cleric elemental'\nEnd\n", 1),
                            encoding="latin-1", newline="")
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as cleric:
                login(god, "Znotedgod", PW)
                login(cleric, "Znotedcleric", PW)
                god.sync("scroll 0")
                cleric.sync("scroll 0")
                spells = cleric.sync("spells").lower()
                self.assertIn("fire shield", spells)
                self.assertIn("frost shield", spells)

                said = cleric.sync("help hero")
                self.assertIn("Hero status is reached", said)
                self.assertIn("Syntax: hero <message>", cleric.sync("help 'hero channel'"))
                self.assertIn("What each of your five attributes does",
                              cleric.sync("help str"))
                self.assertIn("early immortals and builders", cleric.sync("help tifarah"))
                self.assertNotIn("wonder angel", cleric.sync("help angel"))

                # A level 2 victim, and a caster whose hit points the old
                # code would have dealt it: 30,001, against 5,000.
                god.must("set skill znotedgod 'energy drain' 100", "is now 100")
                god.must("set char znotedgod hp 30000", "")
                god.must("set char znotedgod mana 30000", "")
                god.sync("restore znotedgod")
                god.must("goto %d" % ROOM, "")
                god.must("load mob %d" % GUARD, "")
                god.must("set char sparring level 2", "")
                god.must("set char sparring hp 5000", "")
                god.sync("restore sparring")
                mana = self.guard(god)[2]
                hurt = False
                for _ in range(10):
                    hp_before = self.guard(god)[0]
                    god.sync("cast 'energy drain' sparring", timeout=60)
                    god.sync("peace")
                    hp, most, mana_now = self.guard(god)
                    self.assertGreater(hp, 0)
                    # dice(3, 70 / 3): never more than 69.
                    self.assertLessEqual(hp_before - hp, 69)
                    self.assertEqual(mana_now, mana, "no mana drained")
                    if hp < hp_before:
                        hurt = True
                        break
                self.assertTrue(hurt, "the drain never landed in ten casts")
                self.assertIn("sparring guard", god.sync("look"))

    def test_despair_drives_a_foe_to_flee(self) -> None:
        with LiveMud(fixtures=True) as mud:
            for name, fields in (("Zdespgod", dict(Levl=70, Room=4207)),
                                 ("Zdespwar", dict(Levl=40, Cla=3, Room=4207,
                                                   HMV="30000 30000 900 900 900 900",
                                                   HMVP="30000 900 900",
                                                   AfBy=512))):  # infravision: dark nights
                with mud.connect(timeout=120) as c:
                    create_character(c, name, PW)
                    c.send("quit")
                    self.assertTrue(c.wait_closed())
                patch_player_file(mud, name, **fields)
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as war:
                login(god, "Zdespgod", PW)
                login(war, "Zdespwar", PW)
                god.sync("scroll 0")
                war.sync("scroll 0")
                self.assertIn("don't know how to use despair", war.sync("despair"))
                god.must("set skill zdespwar despair 100", "skill set")
                god.must("goto %d" % WEST_PADDOCK, "")
                god.must("transfer zdespwar %d" % WEST_PADDOCK, "")
                god.must("load mob %d" % SKITTISH_RECRUIT, "You create")
                war.sync("look")
                self.assertIn("Despair whom?", war.sync("despair"))
                self.assertIn("is in no fight to flee from", war.sync("despair recruit"))

                # The only way out is east, and a flight draws among ten
                # directions, so it can find none; try until it goes.
                war.sync("kill recruit")
                mark = len(war.transcript)
                fled = False
                for _ in range(15):
                    said = war.sync("despair", timeout=60)
                    if room_of(god, "recruit") == EAST_PADDOCK:
                        fled = True
                        break
                    if "whom?" in said:
                        war.sync("kill recruit")
                said = war.transcript[mark:]
                self.assertTrue(fled, said[-2000:])
                self.assertIn("A skittish recruit is overcome with a feeling of despair.", said)
                self.assertNotIn("You flee", said)
                self.assertEqual(room_of(god, "zdespwar"), WEST_PADDOCK, "the warrior stayed")

                # A sentinel holds its post.
                god.must("load mob %d" % GUARD, "You create")
                war.sync("kill sparring")
                mark = len(war.transcript)
                for _ in range(5):
                    said = war.sync("despair sparring", timeout=60)
                    if "holds his post" in said:
                        break
                said = war.transcript[mark:]
                self.assertIn("But a sparring guard holds his post!", said, said[-1500:])
                self.assertEqual(room_of(god, "sparring"), WEST_PADDOCK)

    @staticmethod
    def guard(god) -> tuple[int, int, int]:
        said = god.sync("stat mob sparring")
        found = re.search(r"Hp: (\d+)/(\d+)\s+Mana: (\d+)", said)
        assert found, said
        return int(found.group(1)), int(found.group(2)), int(found.group(3))


if __name__ == "__main__":
    unittest.main()
