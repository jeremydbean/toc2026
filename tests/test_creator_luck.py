"""The creator's dice (owner, 2026-11-17).

FATE <player> MISRECALL [room] | EMERGENCY | RUSH | MAP | CLEAR, DISASTER
<kind> AREA <area> and DISASTER <kind> <player> (a sure strike), and
GRANTPSI, are the creator's alone: an implementor is answered "Huh?" (or,
for DISASTER, told aiming is the creator's). A fated misrecall throws the
next prayer into the named room; a fated rush is the next quest's
contract; a sure earthquake lands with no saving throw and never kills; a
sandstorm in a room with no desert is refused with the kinds that would
reach; a fated map comes out of the next kill's corpse. A clover's luck is
read by the rolls it is meant to bend (source).

Synthetic characters in a throwaway world: the creator is a synthetic
Killuminati, as test_creator_rank's is.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import (
    LiveMud,
    create_character,
    login,
    patch_player_file,
    pin_luck,
    place_sparring_guard,
    room_of,
    skip_reason,
)

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zluckpass1"
QUIET_ROOM = 32703          # fixture: not safe, nothing walks in
HALL_OF_HEROES = 4649
QUESTMASTER = 2497
MAP_ROOM = 5905             # a grassy clearing in an area a map can come from


def make(mud, name, **fields) -> None:
    with mud.connect(timeout=120) as client:
        create_character(client, name, PW)
        client.send("quit")
        if not client.wait_closed():
            raise AssertionError(f"{name} did not leave the world")
    patch_player_file(mud, name, **fields)
    pin_luck(mud, name)       # neutral: a clover's +3 is then a step


@unittest.skipIf(SKIP is not None, SKIP or "")
class CreatorLuckTests(unittest.TestCase):
    def test_fate_and_aimed_disasters(self) -> None:
        with LiveMud(fixtures=True) as mud:
            make(mud, "Killuminati", Levl=70, Room=4207)
            make(mud, "Zluckimpl", Levl=70, Room=4207)
            make(mud, "Zlucky", Levl=50, Room=QUIET_ROOM)
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as impl, \
                    mud.connect(timeout=120) as hero:
                login(god, "Killuminati", PW)
                login(impl, "Zluckimpl", PW)
                login(hero, "Zlucky", PW)

                # An implementor has none of it.
                self.assertIn("Huh?", impl.sync("fate zlucky"))
                self.assertIn("Huh?", impl.sync("grantpsi zlucky level"))
                self.assertIn("creator's alone", impl.sync("disaster earthquake zlucky"))
                self.assertIn("creator's alone", impl.sync("disaster flood area ztestfix"))

                self.assertIn("Nothing: their dice", god.sync("fate zlucky"))
                self.assertIn("next time they gain a level", god.sync("grantpsi zlucky level"))

                # A fated misrecall, into the named room.
                self.assertIn("No room has that vnum", god.sync("fate zlucky misrecall 999999"))
                god.must("fate zlucky misrecall %d" % HALL_OF_HEROES, "will misfire")
                self.assertIn("room %d" % HALL_OF_HEROES, god.sync("fate zlucky"))
                said = hero.sync("recall")
                self.assertIn("Something is very wrong", said, said)
                self.assertEqual(room_of(god, "zlucky"), HALL_OF_HEROES)
                self.assertIn("Nothing: their dice", god.sync("fate zlucky"))
                log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")
                self.assertIn("Fate: Killuminati fated Zlucky a misfired recall into room 4649.", log)
                self.assertIn("Fate: Zlucky's recall misfired as fated.", log)

                # A sure strike, and a kind the room rules out.
                god.must("transfer zlucky %d" % QUIET_ROOM, "")
                hero.sync("look")
                said = god.sync("disaster sandstorm zlucky")
                self.assertIn("cannot reach them", said, said)
                self.assertIn("earthquake", said.split("Kinds that would:", 1)[1], said)
                mark = len(hero.transcript)
                god.must("disaster earthquake zlucky", "struck Zlucky")
                hero.sync("look")
                felt = hero.transcript[mark:]
                self.assertIn("The earth heaves under your feet", felt, felt)
                self.assertNotIn("keep your footing", felt, felt)
                self.assertNotIn("DEAD", felt)

                # An area struck from afar.
                said = god.sync("disaster flood area ztestfix")
                self.assertIn("strikes", said, said)
                self.assertIn("next cycle", said, said)
                god.sync("goto %d" % QUIET_ROOM)
                god.sync("disaster stop")
                god.sync("goto 4207")

                # A fated rush is the next quest's contract.
                god.must("fate zlucky rush", "rush contract")
                god.must("transfer zlucky %d" % QUESTMASTER, "")
                said = hero.sync("aquest request", timeout=60)
                self.assertIn("RUSH CONTRACT", said, said)
                self.assertNotIn("rush contract", god.sync("fate zlucky"))
                hero.sync("aquest abort")

                # A fated map, out of the next kill's corpse.
                god.must("fate zlucky map", "drops its area's map")
                god.must("transfer zlucky %d" % MAP_ROOM, "")
                place_sparring_guard(god, "Killuminati", MAP_ROOM)
                # A guard of one hit point: the kill is what is being tested.
                god.must("set char sparring hp 1", "now set to 1")
                god.sync("restore sparring")
                self.assertIn("1/1", god.sync("stat mob sparring"))
                god.sync("goto 4207")
                hero.sync("stand")                 # the earthquake knocked them down
                hero.send("kill sparring")
                hero.expect("is DEAD", timeout=180)
                # The fixture may sacrifice the corpse on its own (AUTOSAC):
                # the log line is written only once the map is in it.
                hero.sync("look")
                self.assertIn("Nothing: their dice", god.sync("fate zlucky"))
                log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")
                self.assertIn("Fate: Zlucky's kill dropped its area's map, as fated.", log)

                self.assertIn("online or saved", god.sync("fate znobody rush"))
                god.must("fate zlucky emergency", "emergency contract")
                god.must("fate zlucky clear", "Nothing is fated")
                hero.send("quit")
                self.assertTrue(hero.wait_closed())

            # Offline: fated and saved, and it waits for them. A queued
            # disaster strikes once they stand where it can reach them.
            text = (mud.player_dir / "Zlucky").read_text(encoding="latin-1")
            self.assertNotRegex(text, r"(?m)^Fate ")
            with mud.connect(timeout=120) as god:
                login(god, "Killuminati", PW)
                god.must("fate zlucky rush", "rush contract", "waits for them")
                god.must("disaster earthquake zlucky", "waits for Zlucky")
                said = god.sync("fate zlucky")
                self.assertIn("rush contract", said, said)
                self.assertIn("earthquake strikes them", said, said)
                text = (mud.player_dir / "Zlucky").read_text(encoding="latin-1")
                self.assertRegex(text, r"(?m)^Fate 0 0 2 0 3$")
                patch_player_file(mud, "Zlucky", Room=QUIET_ROOM)
                with mud.connect(timeout=120) as hero:
                    login(hero, "Zlucky", PW)
                    # It may land while login is still reading the MOTD
                    # (login's own sync then swallows it), so look in the
                    # whole transcript, not only what comes after.
                    for _ in range(60):
                        if "The earth heaves under your feet" in hero.transcript:
                            break
                        hero.drain(1.0)
                    self.assertIn("The earth heaves under your feet", hero.transcript)
                    hero.sync("look")
                    self.assertNotIn("keep your footing", hero.transcript)
                    said = god.sync("fate zlucky")
                    self.assertIn("rush contract", said, said)
                    self.assertNotIn("earthquake", said, said)
                    log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")
                    self.assertIn("Fate: Zlucky's fated earthquake struck.", log)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LuckAffectTests(unittest.TestCase):
    def test_fate_luck_shows_in_affects_and_gives_a_second_spin(self) -> None:
        # Luck is the one timed 'luck' affect (owner, 2026-11-20): the
        # creator gives it with FATE <player> LUCK, and a losing casino play
        # is played once more. TOC_LUCK_ROLLS=always makes every luck roll
        # land, so a losing straight-up roulette bet is spun again.
        env = {"TOC_LUCK_ROLLS": "always"}
        with LiveMud(extra_env=env, fixtures=True) as mud:
            make(mud, "Killuminati", Levl=70, Room=4207)
            make(mud, "Zluckimpl", Levl=70, Room=4207)
            make(mud, "Zlucky", Levl=30, Room=4207)
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as impl, \
                    mud.connect(timeout=120) as hero:
                login(god, "Killuminati", PW)
                login(impl, "Zluckimpl", PW)
                login(hero, "Zlucky", PW)
                self.assertIn("Huh?", impl.sync("fate zlucky luck 20"))
                self.assertIn("Syntax: fate <player> luck", god.sync("fate zlucky luck soon"))
                god.must("fate zlucky luck 20 6", "lucky: +6 luck for 20 hours")
                # A tick can fall between the grant and the look, and takes
                # an hour off: a slow runner read 14 of 15 (CI, 2026-11-22).
                self.assertRegex(god.sync("fate zlucky"),
                                 r"They are lucky: \+6 luck for (19|20) more hours")
                self.assertRegex(hero.sync("affects"),
                                 r"Spell: 'luck' -- \+6 luck \(at most \+9\), for (19|20) more hours")

                # A losing spin goes again; luck never makes a play cost twice.
                god.must("set char zlucky gold 100", "")
                god.must("transfer zlucky 4812", "")
                hero.sync("look")
                spun = ""
                for _ in range(5):
                    spun = hero.sync("roulette 1 17", timeout=30)
                    if "Luck is with you: the wheel goes again!" in spun:
                        break
                self.assertIn("Luck is with you: the wheel goes again!", spun, spun)
                self.assertEqual(spun.count("The wheel spins"), 2, spun)

                god.must("fate zlucky luck off", "luck is ended")
                self.assertNotIn("'luck'", hero.sync("affects"))
                spun = hero.sync("roulette 1 17", timeout=30)
                self.assertNotIn("Luck is with you", spun)
                log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1", errors="replace")
                self.assertIn("Fate: Killuminati fated Zlucky luck of +6 for 20 hours.", log)
                hero.send("quit")
                self.assertTrue(hero.wait_closed())

            # Offline: given, saved, and in their AFFECTS when they come back.
            with mud.connect(timeout=120) as god:
                login(god, "Killuminati", PW)
                god.must("fate zlucky luck 15", "lucky: +9 luck for 15 hours", "waits for them")
            with mud.connect(timeout=120) as hero:
                login(hero, "Zlucky", PW)
                self.assertRegex(hero.sync("affects"),
                                 r"\+9 luck \(at most \+9\), for (14|15) more hours")


class CreatorLuckSourceTests(unittest.TestCase):
    def test_commands_are_the_creators(self) -> None:
        interp = (ROOT / "src" / "interp.c").read_text(encoding="utf-8")
        for name in ("fate", "grantpsi"):
            row = re.search(r'\{\s*"%s",[^}]*\}' % name, interp).group(0)
            self.assertRegex(row, r",\s*CR,", name)
        disaster = (ROOT / "src" / "disaster.c").read_text(encoding="latin-1")
        self.assertIn("get_trust( ch ) < LEVEL_CREATOR", disaster)
        # A fated misrecall may name a death trap (owner, 2026-11-17): the
        # creator is warned, never refused.
        fate = (ROOT / "src" / "fate.c").read_text(encoding="latin-1")
        self.assertIn("the misfire will kill them", fate)
        self.assertNotIn("a misfire is not a death", fate)

    def test_clover_luck_bends_the_rolls(self) -> None:
        reads = {
            "quest.c": "CLOVER_RUSH_STEP * luck",
            "goblin.c": "CLOVER_RARE_STEP * clover_luck( ch )",
            "disaster.c": "CLOVER_RARE_STEP * clover_luck( ch )",
            "special.c": "CLOVER_HERBIE_STEP * clover_luck( most_hurt )",
            "fight.c": "map_corpse_drop_lucky( corpse, victim, kill_luck )",
            "magic2.c": "CLOVER_FARSLAY_STEP * ( clover_luck( ch ) - clover_luck( victim ) )",
            "act_move.c": "RECALL_MISFIRE_BASE - CLOVER_RECALL_STEP * clover_luck( ch )",
        }
        fight = (ROOT / "src" / "fight.c").read_text(encoding="latin-1")
        self.assertIn("CLOVER_FATALITY_STEP", fight)
        disaster = (ROOT / "src" / "disaster.c").read_text(encoding="latin-1")
        self.assertEqual(disaster.count("CLOVER_DISASTER_STEP * clover_luck( vch )"), 2)
        # A fated misrecall misfires whatever luck the player holds.
        act_move = (ROOT / "src" / "act_move.c").read_text(encoding="latin-1")
        self.assertEqual(act_move.count("if ( recall_misfires( ch, chance, fated, sure ) )"), 2)
        misfires = act_move[act_move.index("static bool recall_misfires( CHAR_DATA *ch, int chance, bool fated, bool sure )\n{"):]
        self.assertIn("if ( fated || chance < recall_misfire_odds( ch ) )", misfires[:misfires.index("\n}\n")])
        for name, needle in reads.items():
            self.assertIn(needle, (ROOT / "src" / name).read_text(encoding="latin-1"), name)
        fight = (ROOT / "src" / "fight.c").read_text(encoding="latin-1")
        # Read before the pot of gold spends a point of it.
        self.assertLess(fight.index("kill_luck = clover_luck( ch );"),
                        fight.index("holiday_kill( ch, victim );"))

    def test_luck_is_one_affect_read_everywhere(self) -> None:
        # Luck is the LCK stat now (2026-12-03): the old points are read
        # from it, and the timed 'luck' affect lends it through APPLY_LCK.
        source = (ROOT / "src" / "luck.c").read_text(encoding="latin-1")
        luck = source[source.index("int clover_luck( CHAR_DATA *ch )"):]
        luck = luck[:luck.index("\n}\n")]
        self.assertIn("luck_bonus( ch ) / LUCK_PER_POINT", luck)
        bonus = source[source.index("int luck_bonus( CHAR_DATA *ch )"):]
        self.assertIn("get_curr_stat( who, STAT_LCK )", bonus[:bonus.index("\n}\n")])
        self.assertIn("af.location  = APPLY_LCK;", source)
        self.assertNotIn("holiday_luck", (ROOT / "src" / "merc.h").read_text(encoding="latin-1"))
        act_obj = (ROOT / "src" / "act_obj.c").read_text(encoding="latin-1")
        for game in ("the slot machine", "the throw", "the wheel", "the old man's game"):
            self.assertIn('luck_second_chance( ch, "%s" )' % game, act_obj)
        self.assertIn("luck_roll( ch, LUCK_RETRY_STEP )", act_obj)      # poker's redeal
        quest = (ROOT / "src" / "quest.c").read_text(encoding="latin-1")
        # A lucky gamble is a second toss, never a win by itself (review,
        # 2026-11-20; tests/test_luck_review.py plays it).
        self.assertIn('if (!won && luck_second_chance(ch, "the questmaster\'s coin"))\n'
                      '                won = quest_gamble_toss();', quest)
        self.assertNotIn('chance(50) || luck_second_chance', quest)

    def test_no_public_change_entry(self) -> None:
        changes = (ROOT / "area" / "changes.dat").read_text(encoding="latin-1")
        self.assertNotRegex(changes, r"(?im)^.*\bFATE\b")


if __name__ == "__main__":
    unittest.main()
