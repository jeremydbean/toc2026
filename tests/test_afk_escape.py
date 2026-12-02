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

from live_mud import (LiveMud, advance, create_character, login, patch_player_file,
                      skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zafkesc12"
FIELD = 4202            # east of the Temple: not safe
WORKER = 12002          # a Factory Worker: sentinel, not wimpy
FLED = "you flee (WIMPY AFK)"
RECALLED = "you recall (WIMPY AFK)"


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


class SourceTests(unittest.TestCase):
    def test_it_runs_before_the_ordinary_wimpy_for_every_blow(self) -> None:
        fight = (ROOT / "src" / "fight.c").read_text(encoding="latin-1")
        at = fight.index("if ( afk_escape_attack( victim, ch ) )")
        self.assertLess(at, fight.index("victim->hit <= victim->wimpy", at))
        save = (ROOT / "src" / "save.c").read_text(encoding="latin-1")
        self.assertIn('fprintf( fp, "WimpAfk %d\\n", ch->pcdata->afk_escape );', save)
        self.assertIn('!str_cmp( word, "WimpAfk" )', save)


@unittest.skipIf(SKIP is not None, SKIP or "")
class AfkEscapeTests(unittest.TestCase):
    def attacked(self, warden, pc, rounds: int = 2) -> str:
        """A worker set on the player, then `rounds` combat rounds run by
        the test clock (the clock is frozen: no others); the player's
        screen after. Every swing, missed or landed, tries the escape, so
        the murder's first swing and each round's are one try each."""
        mark = len(pc.transcript)
        warden.sync("goto %d" % FIELD)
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
            self.assertIn(line, said, said)
            if not self.here(warden):
                return said, True
            self.reset(warden, pc)
        return said, False

    def reset(self, warden, pc) -> None:
        warden.sync("goto %d" % FIELD)
        warden.sync("purge")
        warden.sync("transfer zafkpc %d" % FIELD)
        warden.sync("restore zafkpc")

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


if __name__ == "__main__":
    unittest.main()
