"""Bugs a code review found (2026-12-01).

1. SHOUT typed alone toggled the bit staff NOSHOUT and MUTE set, so a
   banned player lifted the ban themselves. The ban is COMM_SHOUTBAN now;
   COMM_NOSHOUT stays the player's own shouts-off.
2. DUEL, FLING, DRAG, ITRANS, EMPOWER, TITANIC, DUMP, TRANSFER, GATHER
   <obj> <char> and STRING CHAR had no rank check; DUEL fetched a jailed
   player out of the cell.
5. SLOW's hostile haste branch asked is_affected() about AFF_HASTE, a bit,
   as a skill number, and never ran.
9. FISTS OF FURY rolled the miss twice against anything not of Hyrule.
10/11. PHASE and recheck_sneak handed out stealth they should not have.
12. GAIN POINTS spent two trains for nothing.

Synthetic Z characters in a disposable world.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zcodrev12"
TEMPLE = 4207
FIELD = 4202            # east of the Temple: not safe
WORKER = 12002          # a Factory Worker
MOVEMENT = 4807         # the Master of Movement, a monk trainer


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def give_skills(mud, name: str, *skills: str) -> None:
    path = mud.player_dir / name
    lines = path.read_text(encoding="latin-1").split("\n")
    at = next(i for i, line in enumerate(lines) if line.startswith("Sk "))
    for skill in skills:
        lines.insert(at, "Sk 100 '%s'" % skill)
    path.write_text("\n".join(lines), encoding="latin-1", newline="")


def plain(text: str) -> str:
    return re.sub(r"\s+", " ", re.sub(r"\x1b\[[0-9;]*m", "", text))


def function_body(source: str, signature: str) -> str:
    start = source.index(signature)
    end = source.index("\n}\n", start)
    return source[start:end]


class SourceTests(unittest.TestCase):
    def test_fists_of_fury_rolls_a_miss_once(self) -> None:
        fight = (ROOT / "src" / "fight.c").read_text(encoding="latin-1")
        body = function_body(fight, "void do_fists_of_fury(")
        self.assertEqual(body.count("skill_roll_missed"), 1, body)
        self.assertIn("missed = skill_roll_missed( ch, number_percent( ) > chance );", body)
        self.assertIn("else if( missed )", body)

    def test_recheck_sneak_rolls_stealth_only_for_who_had_it(self) -> None:
        move = (ROOT / "src" / "act_move.c").read_text(encoding="latin-1")
        body = function_body(move, "void recheck_sneak(")
        self.assertIn("bool had_stealth = IS_AFFECTED2( ch, AFF2_STEALTH );", body)
        guard = body.index("if ( !had_stealth )")
        self.assertLess(guard, body.index("affect_strip( ch, gsn_stealth );"))
        self.assertLess(guard, body.index("af.type      = gsn_stealth;"))

    def test_phase_is_a_timed_stealth_affect_and_only_on_falling_asleep(self) -> None:
        move = (ROOT / "src" / "act_move.c").read_text(encoding="latin-1")
        body = function_body(move, "void do_sleep(")
        self.assertNotIn("SET_BIT(ch->affected_by2, AFF2_STEALTH)", body)
        self.assertLess(body.index("if ( !fell_asleep )"), body.index("gsn_phase"))
        self.assertIn("af.type      = gsn_stealth;", body)
        self.assertIn("af.duration  = 12;", body)

    def test_shout_ban_is_its_own_bit(self) -> None:
        merc = (ROOT / "src" / "merc.h").read_text(encoding="latin-1")
        self.assertIn("#define COMM_SHOUTBAN           (ee)", merc)
        wiz = (ROOT / "src" / "act_wiz.c").read_text(encoding="latin-1")
        noshout = function_body(wiz, "void do_noshout(")
        self.assertNotIn("COMM_NOSHOUT", noshout)
        mute = function_body(wiz, "void do_mute(")
        # MUTE is its own bit since the second review (2026-12-01) and
        # bars shouting through COMM_BARRED; it sets neither shout bit.
        self.assertIn("SET_BIT( victim->comm, COMM_MUTE );", mute)
        self.assertNotIn("SET_BIT( victim->comm, COMM_SHOUTBAN );", mute)
        self.assertNotIn("SET_BIT( victim->comm, COMM_NOSHOUT );", mute)

    def test_slow_checks_safety_before_taking_haste_from_a_stranger(self) -> None:
        magic = (ROOT / "src" / "magic.c").read_text(encoding="latin-1")
        body = function_body(magic, "void spell_slow(")
        self.assertNotIn("is_affected(victim,AFF_HASTE)", body)
        self.assertLess(body.index("is_safe_spell(ch,victim,false)"),
                        body.index("IS_AFFECTED( victim, AFF_HASTE )"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_shout_ban_survives_shout_alone(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zcrstaff", Levl=69, Room=TEMPLE)
            make(mud, "Zcrshout", Levl=10, Room=TEMPLE)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as pc:
                login(staff, "Zcrstaff", PW)
                login(pc, "Zcrshout", PW)
                staff.sync("scroll 0")
                pc.sync("scroll 0")
                self.assertIn("You shout 'one'", pc.sync("shout one"))

                staff.must("noshout zcrshout", "NO_SHOUT flag set on Zcrshout")
                self.assertIn("You can't shout.", pc.sync("shout two"))
                self.assertIn("You cannot shout.", pc.sync("channels"))
                # The player's own toggle, twice, leaves the ban alone.
                self.assertIn("no longer hear shouts", pc.sync("shout"))
                self.assertIn("hear shouts again", pc.sync("shout"))
                self.assertIn("You can't shout.", pc.sync("shout three"))
                self.assertIn("You can't yell.", pc.sync("yell three"))
                staff.must("noshout zcrshout", "NO_SHOUT flag removed from Zcrshout")
                self.assertIn("You shout 'four'", pc.sync("shout four"))

                staff.must("mute zcrshout", "has been muted")
                pc.sync("shout")
                pc.sync("shout")
                self.assertIn("You can't shout.", pc.sync("shout five"))
                staff.must("mute zcrshout", "Mute removed")
                self.assertIn("You shout 'six'", pc.sync("shout six"))

    def test_lower_staff_cannot_move_or_dump_higher(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zcrlow", Levl=68, Room=TEMPLE)
            make(mud, "Zcrhigh", Levl=69, Room=FIELD)
            make(mud, "Zcrmort", Levl=10, Room=FIELD)
            with mud.connect(timeout=120) as low, mud.connect(timeout=120) as high, \
                    mud.connect(timeout=120) as mort:
                login(low, "Zcrlow", PW)
                login(high, "Zcrhigh", PW)
                login(mort, "Zcrmort", PW)
                for c in (low, high, mort):
                    c.sync("scroll 0")
                for command in ("transfer zcrhigh", "drag zcrhigh", "itrans zcrhigh",
                                "fling zcrhigh", "empower zcrhigh", "titanic zcrhigh",
                                "string char zcrhigh short a fool",
                                "gather sword zcrhigh", "dump zcrhigh"):
                    self.assertIn("You failed.", low.sync(command), command)
                self.assertNotIn("drags you", high.sync("look"))
                self.assertNotIn("a fool", high.sync("score"))
                # Still connected after DUMP was refused.
                self.assertIn("Zcrhigh", high.sync("who"))
                # A mortal is moved as before.
                self.assertIn("Ok.", low.sync("transfer zcrmort"))
                # And the higher moves the lower.
                self.assertIn("Ok.", high.sync("transfer zcrlow"))

    def test_duel_refuses_a_jailed_player(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zcrjudge", Levl=69, Room=TEMPLE)
            make(mud, "Zcrfree", Levl=20, Room=TEMPLE)
            make(mud, "Zcrcon", Levl=20, Room=TEMPLE)
            with mud.connect(timeout=120) as judge, mud.connect(timeout=120) as free, \
                    mud.connect(timeout=120) as con:
                login(judge, "Zcrjudge", PW)
                login(free, "Zcrfree", PW)
                login(con, "Zcrcon", PW)
                for c in (judge, free, con):
                    c.sync("scroll 0")
                said = judge.sync("jail zcrcon 7")
                self.assertTrue("now in jail" in said or "now in Jail" in said, said)
                self.assertIn("Not while one of them is jailed.",
                              judge.sync("duel zcrfree zcrcon"))
                self.assertIn("Not while one of them is jailed.",
                              judge.sync("duel zcrcon zcrfree"))
                self.assertNotIn("forced a duel", free.drain(1.0))

    def test_slow_takes_spell_haste_from_a_mobile_only_past_the_checks(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zcrslow", Levl=69, Room=FIELD,
                 HMV="2000 2000 2000 2000 500 500", HMVP="2000 2000 500")
            give_skills(mud, "Zcrslow", "haste", "slow")
            make(mud, "Zcrbait", Levl=30, Room=FIELD,
                 HMV="3000 3000 500 500 500 500", HMVP="3000 500 500")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as bait:
                login(staff, "Zcrslow", PW)
                login(bait, "Zcrbait", PW)
                staff.sync("scroll 0")
                bait.sync("scroll 0")
                staff.sync("load mob %d" % WORKER)
                staff.sync("cast haste worker")
                self.assertIn("'haste'", staff.sync("stat mob worker").lower())

                # Fighting somebody outside the caster's group: refused, and
                # the haste stays (it used to go before any check).
                staff.sync("force worker murder zcrbait")
                bait.drain(1.0)
                self.assertIn("Kill stealing is not permitted.",
                              staff.sync("cast slow worker"))
                self.assertIn("'haste'", staff.sync("stat mob worker").lower())

                staff.sync("peace")
                staff.drain(1.0)
                said = staff.sync("cast slow worker")
                self.assertIn("slows down", said)
                stat = staff.sync("stat mob worker").lower()
                self.assertNotIn("'haste'", stat)
                self.assertNotIn("'slow'", stat)

    def test_gain_points_refuses_and_changes_nothing(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zcrgain", Levl=10, Cla=4, Gui=4, Trai=5, Pnts=60, Room=MOVEMENT)
            with mud.connect(timeout=120) as pc:
                login(pc, "Zcrgain", PW)
                pc.sync("scroll 0")
                before = plain(pc.sync("worth"))
                said = plain(pc.sync("gain points"))
                self.assertIn("Points no longer change anything", said)
                self.assertIn("You have 5 training sessions", plain(pc.sync("gain list")))
                self.assertEqual(before, plain(pc.sync("worth")))


if __name__ == "__main__":
    unittest.main()
