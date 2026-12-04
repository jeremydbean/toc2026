"""Luck on almost everything chancy (owner, 2026-12-03: "luck should
affect almost all things chance ... including drops, resisting bad things
happening", told "just ... when it's a luck that matters", in green).

- Good chances (dungeon drops and gems) are scaled by luck_chance: more
  a point above neutral, a little less below, never making a sure thing
  of what was not, and a lucky find may come out a tier finer.
- A kill now and then holds a lucky purse (luck_kill_find), told.
- The jackpots (casino and quest-gamble second chances, the pot of gold)
  read clover luck only, never the stat.
- Bad things -- traps, curses, poison, blindness, sleep, the plague,
  weakness, a weapon or shield breaking -- get luck's second chance
  (luck_rescue); a player's own failed skills and spells get half of it,
  never told (luck_skill_rescue in skill_roll_missed/landed).
- "Luck is with you" is said at most once every LUCK_TELL_SECONDS.

TOC_LUCK_ROLLS=always lands every luck roll while luck is held.
Synthetic Z characters in a throwaway world.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, pin_luck, skip_reason

SKIP = skip_reason()
ROOT = Path(__file__).resolve().parents[1]
PW = "Zluckpass1"
SQUARE, FLOOR = 2401, 32700
QUESTMASTER = 2497
SPARRING_GUARD = 32700
PURSE = "Luck is with you: there is more coin on this kill than it looked."


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, head: str) -> str:
    start = text.index(head)
    return text[start:text.index("\n}\n", start)]


def make(mud, name, luck, **fields) -> None:
    with mud.connect(timeout=120) as client:
        create_character(client, name, PW)
        client.send("quit")
        assert client.wait_closed(), name
    patch_player_file(mud, name, **fields)
    pin_luck(mud, name, luck)


def slay_weak_guard(staff, hero, hero_name: str) -> str:
    staff.must(f"goto {FLOOR}", "")
    staff.must(f"load mob {SPARRING_GUARD}", "You create a sparring guard")
    staff.must("set char sparring hp 1", "now set to 1")
    staff.must("restore sparring", "")
    staff.must(f"set char {hero_name} hitroll 300", "hitroll set to 300")
    staff.must(f"transfer {hero_name} {FLOOR}", "Ok.")
    mark = len(hero.transcript)
    reply = hero.sync("kill sparring")
    if "is DEAD" not in reply:
        hero.expect("is DEAD", timeout=30)
        hero.sync("look")
    return hero.transcript[mark:]


class LuckEverywhereSourceTest(unittest.TestCase):
    def test_the_rolls_luck_reads(self) -> None:
        handler = src("handler.c")
        self.assertIn("!luck_skill_rescue( ch )", body(handler, "bool skill_roll_missed("))
        self.assertIn("luck_skill_rescue( ch )", body(handler, "bool skill_roll_landed("))
        magic = src("magic.c")
        for spell in ("spell_blindness", "spell_curse", "spell_plague", "spell_poison",
                      "spell_sleep", "spell_weaken"):
            self.assertIn("saves_spell_luck(", body(magic, "\nvoid %s(" % spell), spell)
        self.assertIn("luck_rescue( ch, NULL )", body(src("act_move.c"), "\nvoid trapped("))
        self.assertIn("how=luck", src("dungeon_events.c"))
        fight = src("fight.c")
        self.assertIn("luck_rescue( victim,", body(fight, "\nbool destroy("))
        self.assertIn("your shield takes the blow without a mark", fight)
        self.assertLess(fight.index("holiday_kill( ch, victim );"),
                        fight.index("luck_kill_find( ch, victim );"))
        self.assertLess(fight.index("luck_kill_find( ch, victim );"),
                        fight.index("OBJ_DATA *corpse = make_corpse( victim );"))
        loot = src("dungeon_loot.c")
        self.assertEqual(loot.count("luck_chance_roll( receiver,"), 2)
        self.assertIn("quality < DQUALITY_EPIC && dl_lucky_tier( receiver )", loot)

    def test_luck_is_reasonable(self) -> None:
        merc = src("merc.h")
        steps = dict(re.findall(r"#define (LUCK_[A-Z_]+)\s+(-?\d+)", merc))
        # At the most luck there is (+12), a good chance is at most a quarter
        # more, and a bad thing passes by one time in eight at most.
        self.assertLessEqual(int(steps["LUCK_GOOD_STEP"]) * int(steps["LUCK_BONUS_MAX"]), 25)
        self.assertLessEqual(int(steps["LUCK_RESCUE_STEP"]) * int(steps["LUCK_BONUS_MAX"]), 12)
        self.assertEqual(steps["LUCK_TELL_SECONDS"], "30")
        luck = src("luck.c")
        chance = body(luck, "int luck_chance(")
        # A sure thing stays sure; luck alone never makes one.
        self.assertIn("chance >= full", chance)
        self.assertIn("(long) full - 1", chance)
        # Low luck never makes a bad thing likelier.
        self.assertIn("if ( bonus <= 0 || forced < 0 )", body(luck, "bool luck_rescue("))
        # The jackpots are clover luck's alone (owner, 2026-12-03).
        self.assertIn("luck_clover_points( ch )", body(luck, "bool luck_roll("))
        self.assertIn("luck_timed( who ) / LUCK_PER_POINT", body(luck, "int luck_clover_points("))
        self.assertIn("luck_clover_points(ch)", src("quest.c"))
        # Green, as the clover's message is.
        self.assertIn('"{0ALuck is with you: %s{00\\n\\r"', body(luck, "void luck_tell("))


@unittest.skipIf(SKIP, SKIP or "")
class LuckEverywhereLiveTest(unittest.TestCase):
    def test_trained_luck_wins_no_jackpot(self) -> None:
        # LCK 22 and no clover: the quest gamble's odds are the coin's, and
        # a kill spills no pot of gold, even with every luck roll forced.
        # The creator (FATE is theirs alone) is a synthetic Killuminati.
        env = {"TOC_LUCK_ROLLS": "always"}
        with LiveMud(extra_env=env, fixtures=True) as mud:
            make(mud, "Killuminati", 10, Levl=70, Room=SQUARE)
            make(mud, "Zluckyhero", 22, Levl=30, Room=QUESTMASTER, QuestGmbl=10,
                 HMV="300 300 300 300 300 300")
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as hero:
                login(god, "Killuminati", PW)
                login(hero, "Zluckyhero", PW)
                offer = hero.sync("aquest gamble")
                self.assertIn("(50.0% chance)", offer, offer)
                # A clover's luck is a jackpot's step, whatever the stat.
                god.must("fate zluckyhero luck 20 3", "lucky: +3 luck")
                self.assertIn("(52.5% chance, with your luck)", hero.sync("aquest gamble"))
                god.must("fate zluckyhero luck off", "luck is ended")
                slain = slay_weak_guard(god, hero, "zluckyhero")
                self.assertNotIn("pot of gold", slain, slain)

    def test_a_lucky_kill_finds_a_purse_and_says_so_once(self) -> None:
        env = {"TOC_LUCK_ROLLS": "always"}
        with LiveMud(extra_env=env, fixtures=True) as mud:
            make(mud, "Zluckstaff", 10, Levl=70, Room=SQUARE)
            make(mud, "Zluckyhero", 22, Levl=20, Room=SQUARE,
                 HMV="300 300 300 300 300 300")
            make(mud, "Zplainhero", 10, Levl=20, Room=SQUARE,
                 HMV="300 300 300 300 300 300")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as hero:
                login(staff, "Zluckstaff", PW)
                login(hero, "Zluckyhero", PW)
                self.assertIn("Lck: 22(22)", hero.sync("attribute"))
                slain = slay_weak_guard(staff, hero, "zluckyhero")
                self.assertIn(PURSE, slain, slain)
                # Within the half minute: found again, not said again.
                staff.must("purge", "")
                slain = slay_weak_guard(staff, hero, "zluckyhero")
                self.assertNotIn(PURSE, slain, slain)
                hero.send("quit")
                self.assertTrue(hero.wait_closed())
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as hero:
                login(staff, "Zluckstaff", PW)
                login(hero, "Zplainhero", PW)
                # Neutral luck: nothing.
                slain = slay_weak_guard(staff, hero, "zplainhero")
                self.assertNotIn("Luck is with you", slain, slain)


if __name__ == "__main__":
    unittest.main()
