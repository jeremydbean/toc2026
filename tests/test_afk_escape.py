"""WIMPY AFK: an AFK player's instant way out (owner, 2026-11-30).

"we should allow AFK players to set an instant 'wimpy' allowing them, if
attacked, to either flee automatically or recall (let them choose)".
WIMPY AFK FLEE flees at the first blow, whatever the hit points and with
no wait; WIMPY AFK RECALL recalls; OFF does nothing. Only while AFK, and
the choice is saved. Synthetic Z characters in a disposable world.
"""
from __future__ import annotations

import unittest
from pathlib import Path

import re

from live_mud import (LiveMud, advance, create_character, login, patch_player_file,
                      skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zafkesc12"
FIELD = 4202            # east of the Temple: not safe
WORKER = 12002          # a Factory Worker: sentinel, not wimpy
NO_RECALL = 5905        # a grassy clearing (mid_ruin.are): no-recall only
MIND_ARENA = 32706      # fixture world: a room joined to nothing
FLED = "you fled (WIMPY AFK)"
RECALLED = "you recalled (WIMPY AFK)"
STUCK = "WIMPY AFK could not get you away"


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def exp_saved(mud, warden) -> int:
    """The player's experience, saved by FORCE: a command the player typed
    would be play, and lift AFK."""
    warden.sync("force zafkpc save")
    text = (mud.player_dir / "Zafkpc").read_text(encoding="latin-1")
    return int(re.search(r"^Exp +(-?\d+)$", text, re.M).group(1))


class SourceTests(unittest.TestCase):
    def test_success_is_said_after_the_move_and_a_recall_is_from_a_fight(self) -> None:
        comm = (ROOT / "src" / "act_comm.c").read_text(encoding="latin-1")
        at = comm.index("bool afk_escape_attack(")
        fn = comm[at:comm.index("\n}\n", at)]
        # In the fight first, for RECALL as for FLEE; then the command; then
        # the line, only if they are somewhere else.
        self.assertLess(fn.index("set_fighting( victim, attacker );"), fn.index("do_recall( victim"))
        self.assertLess(fn.index("do_recall( victim"), fn.index("you recalled (WIMPY AFK)"))
        self.assertLess(fn.index("do_flee( victim"), fn.index("you fled (WIMPY AFK)"))
        self.assertIn("victim->in_room != was_in", fn)
        self.assertNotIn("you flee (WIMPY AFK)", comm)
        self.assertNotIn("you recall (WIMPY AFK)", comm)

    def test_it_runs_before_the_ordinary_wimpy_for_every_blow(self) -> None:
        fight = (ROOT / "src" / "fight.c").read_text(encoding="latin-1")
        at = fight.index("if ( afk_escape_attack( victim, ch ) )")
        self.assertLess(at, fight.index("victim->hit <= victim->wimpy", at))
        save = (ROOT / "src" / "save.c").read_text(encoding="latin-1")
        self.assertIn('fprintf( fp, "WimpAfk %d\\n", ch->pcdata->afk_escape );', save)
        self.assertIn('!str_cmp( word, "WimpAfk" )', save)


class Attacks:
    """What both live classes do to the player."""

    def attacked(self, warden, pc, rounds: int = 2, room: int = FIELD) -> str:
        """A worker set on the player, then `rounds` combat rounds run by
        the test clock (the clock is frozen: no others); the player's
        screen after. Every swing, missed or landed, tries the escape, so
        the murder's first swing and each round's are one try each."""
        mark = len(pc.transcript)
        warden.sync("goto %d" % room)
        warden.sync("load mob %d" % WORKER)
        warden.sync("force worker murder zafkpc")
        advance(warden, rounds=rounds)
        return pc.heard(mark)

    @staticmethod
    def here(warden) -> bool:
        """Whether the player stands in the warden's room. The rounds ran
        before advance() returned, so their messages are all in."""
        return "Zafkpc" in warden.sync("look")

    def escaped(self, warden, pc, line: str, tries: int = 4) -> tuple[str, bool]:
        """Attacked while AFK until the escape works. A flee can fail its
        roll (PANIC) and a recall can fail, as for anyone; each try must
        still be the WIMPY AFK attempt. The rounds are the test clock's, so
        a slow machine no longer runs out of time between them (CI,
        2026-12-01)."""
        said = ""
        for _ in range(tries):
            said = self.attacked(warden, pc)
            if not self.here(warden):
                self.assertIn(line, said, said)
                return said, True
            # Still here: never told it got them away (review, 2026-12-02).
            self.assertNotIn(line, said, said)
            self.assertIn(STUCK, said, said)
            self.reset(warden, pc)
        return said, False

    def reset(self, warden, pc, room: int = FIELD) -> None:
        warden.sync("goto %d" % room)
        warden.sync("purge")
        warden.sync("transfer zafkpc %d" % room)
        warden.sync("restore zafkpc")


@unittest.skipIf(SKIP is not None, SKIP or "")
class AfkEscapeTests(Attacks, unittest.TestCase):
    def test_flee_recall_or_nothing_and_only_while_afk(self) -> None:
        with LiveMud(clock="freeze") as mud:
            make(mud, "Zafkwarden", Levl=70, Room=FIELD)
            make(mud, "Zafkpc", Levl=20, Room=FIELD,
                 HMV="2000 2000 500 500 500 500", HMVP="2000 500 500")
            with mud.connect(timeout=120) as warden, mud.connect(timeout=120) as pc:
                login(warden, "Zafkwarden", PW)
                login(pc, "Zafkpc", PW)
                warden.sync("scroll 0")
                pc.sync("scroll 0")
                self.assertIn("you do nothing", pc.sync("wimpy afk"))
                self.assertIn("Syntax: wimpy afk", pc.sync("wimpy afk sometimes"))

                # FLEE, while AFK: gone at the first blow, at full health.
                self.assertIn("you will flee at once", pc.sync("wimpy afk flee"))
                pc.sync("afk")
                said, gone = self.escaped(warden, pc, FLED)
                self.assertIn(FLED, said, said)
                self.assertTrue(gone, "they left the room")
                self.assertIn("[*AFK*]", said, "still marked AFK")

                # Not AFK: the setting does nothing.
                self.reset(warden, pc)
                pc.sync("afk")              # off
                said = self.attacked(warden, pc)
                self.assertNotIn(FLED, said, said)
                self.assertTrue(self.here(warden))

                # RECALL, while AFK.
                self.reset(warden, pc)
                self.assertIn("you will recall at once", pc.sync("wimpy afk recall"))
                pc.sync("afk")
                said, gone = self.escaped(warden, pc, RECALLED)
                self.assertIn(RECALLED, said, said)
                self.assertTrue(gone)

                # OFF: nothing, AFK or not.
                pc.sync("afk")              # back, a new command anyway
                self.reset(warden, pc)
                self.assertIn("you will do nothing", pc.sync("wimpy afk off"))
                pc.sync("afk")
                said = self.attacked(warden, pc)
                self.assertNotIn(FLED, said)
                self.assertNotIn(RECALLED, said)
                self.assertTrue(self.here(warden))

                # Saved with the character.
                self.reset(warden, pc)
                pc.sync("afk")
                pc.sync("wimpy afk recall")
                pc.send("quit")
                self.assertTrue(pc.wait_closed())
            self.assertIn("\nWimpAfk 2\n", (mud.player_dir / "Zafkpc").read_text(encoding="latin-1"))
            with mud.connect(timeout=120) as pc:
                login(pc, "Zafkpc", PW)
                pc.sync("scroll 0")
                self.assertIn("you recall", pc.sync("wimpy afk"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class AfkEscapeCostTests(Attacks, unittest.TestCase):
    """Review, 2026-12-02: the first blow's recall cost nothing, where a
    recall out of a fight costs 25; and the escape was announced before it
    was tried, so a refused recall or a panicked flee still said it got
    them away."""

    def test_first_blow_recall_costs_a_fight_recall_and_refusals_say_so(self) -> None:
        with LiveMud(clock="freeze", fixtures=True) as mud:
            make(mud, "Zafkwarden", Levl=70, Room=FIELD)
            make(mud, "Zafkpc", Levl=20, Room=FIELD, Exp=60000,
                 HMV="2000 2000 500 500 500 500", HMVP="2000 500 500")
            path = mud.player_dir / "Zafkpc"
            text = path.read_text(encoding="latin-1")
            at = text.index("\nEnd\n")
            path.write_text(text[:at] + "\nSk 100 'recall'" + text[at:], encoding="latin-1")
            with mud.connect(timeout=120) as warden, mud.connect(timeout=120) as pc:
                login(warden, "Zafkwarden", PW)
                login(pc, "Zafkpc", PW)
                warden.sync("scroll 0")
                pc.sync("scroll 0")
                # Every skill at 100%: a skill that improves pays experience
                # (check_improve: twice its rating), and a parry or a sword
                # stroke that improved mid-fight would move the numbers
                # these steps compare. At 100% nothing improves.
                warden.must("set skill zafkpc all 100", "skills set to 100")
                pc.sync("wimpy afk recall")
                pc.sync("afk")

                # The murder's own first swing, no round after it: gone, and
                # charged what a recall out of a fight is charged.
                said, gone = "", False
                for _ in range(4):
                    before = exp_saved(mud, warden)
                    said = self.attacked(warden, pc, rounds=0)
                    if not self.here(warden):
                        gone = True
                        break
                    self.reset(warden, pc)
                self.assertTrue(gone, said)
                self.assertIn(RECALLED, said, said)
                self.assertIn("You lose 25 exps.", said, said)
                self.assertEqual(before - exp_saved(mud, warden), 25)

                # A no-recall room: refused, no escape claimed, still there,
                # and nothing charged. The first swing alone, no round after
                # it: in two rounds the player struck back, and in CI
                # (2026-12-04) came out four experience up -- a skill
                # improving mid-fight, by the source; a level 2 worker's
                # death pays a level 20 player nothing.
                self.reset(warden, pc, NO_RECALL)
                before = exp_saved(mud, warden)
                said = self.attacked(warden, pc, rounds=0, room=NO_RECALL)
                self.assertIn("The Gods have forsaken you.", said, said)
                self.assertNotIn(RECALLED, said, said)
                self.assertIn(STUCK, said, said)
                self.assertIn("Zafkpc", warden.sync("look"))
                self.assertEqual(exp_saved(mud, warden), before)

                # A room joined to nothing: every flee panics; none claimed.
                self.reset(warden, pc, MIND_ARENA)
                pc.sync("afk")              # off: a new command would lift it
                pc.sync("wimpy afk flee")
                pc.sync("afk")
                said = self.attacked(warden, pc, room=MIND_ARENA)
                self.assertIn("PANIC! You couldn't escape!", said, said)
                self.assertNotIn(FLED, said, said)
                self.assertIn(STUCK, said, said)
                self.assertIn("Zafkpc", warden.sync("look"))
                self.assertIn("[*AFK*]", said, "still marked AFK")


if __name__ == "__main__":
    unittest.main()
