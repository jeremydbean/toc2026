"""Luck never rescues a skill the character has not trained (review,
Dec 4, 2026).

skill_roll_landed/missed give a lucky player's failed roll a second
chance (luck_skill_rescue). A caller whose skill is 0% must not reach
them at all, or high LCK alone lets anyone sneak, hide, pick, bash,
steal, rescue, kick or palm things they never learned.

- Source: every caller the review found unguarded now checks the skill
  (or its chance) with skill_untrained() before the luck-backed roll;
  staff still never miss, trained or not (owner, 2026-11-10).
- Live: with TOC_LUCK_RESCUE=always (every failed roll rescued while luck
  is above neutral), a 0% hide still fails and a 0% sneak gives no sneak,
  while a 1% hide lands, so the switch is known to work.

Synthetic Z characters in a throwaway world.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, pin_luck, skip_reason

SKIP = skip_reason()
ROOT = Path(__file__).resolve().parents[1]
PW = "Zluntrpass1"
HALL = 3001
HIDDEN = "You slip into the shadows, hidden."
NOWHERE = "You look for somewhere to hide, and find nowhere that would cover you."


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, head: str) -> str:
    start = text.index(head)
    return text[start:text.index("\n}\n", start)]


def make(mud, name: str, skills: dict, luck: int) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, Levl=30, Room=HALL)
    path = mud.player_dir / name
    text = path.read_text(encoding="latin-1")
    # Drop whatever the class started with for these skills, then set them.
    for sk in skills:
        text = re.sub(r"\nSk +\d+ +'%s'" % re.escape(sk), "", text)
    end = text.index("\nEnd\n")
    lines = "".join(f"\nSk {pct} '{sk}'" for sk, pct in skills.items())
    path.write_text(text[:end] + lines + text[end:], encoding="latin-1")
    pin_luck(mud, name, luck)


class SourceTests(unittest.TestCase):
    def test_every_unguarded_caller_checks_the_skill_first(self) -> None:
        move = src("act_move.c")
        self.assertIn("skill_untrained( ch, ch->pcdata->learned[gsn_doorbash] )",
                      body(move, "void do_doorbash("))
        self.assertIn("skill_untrained( ch, ch->pcdata->learned[gsn_pick_lock] )",
                      body(move, "static bool pick_lock_roll_fails("))
        self.assertIn("!skill_untrained( ch, chance ) && skill_roll_landed", body(move, "void do_sneak("))
        self.assertIn("!skill_untrained( ch, chance ) && skill_roll_landed", body(move, "void do_stealth("))
        self.assertIn("!skill_untrained( ch, ch->pcdata->learned[gsn_hide] )", body(move, "void do_hide("))
        fight = src("fight.c")
        self.assertIn("skill_untrained( ch, ch->pcdata->learned[gsn_rescue] )",
                      body(fight, "void do_rescue("))
        self.assertIn("!skill_untrained( ch, ch->pcdata->learned[gsn_kick] )\n"
                      "           && skill_roll_landed", body(fight, "void do_kick("))
        obj = src("act_obj.c")
        self.assertIn("skill_untrained( ch, chance )", body(obj, "void do_steal("))
        self.assertIn("!skill_untrained( ch, chance ) && skill_roll_landed", body(obj, "void get_obj("))
        self.assertEqual(body(obj, "void do_put(").count("!skill_untrained( ch, chance ) && skill_roll_landed"), 2)

    def test_staff_still_never_miss_an_untrained_roll(self) -> None:
        # Staff never miss a skill's roll, trained or not (owner,
        # 2026-11-10; test_direction_abbrev_and_staff_rolls runs it live).
        helper = body(src("handler.c"), "bool skill_untrained(")
        self.assertIn("learned <= 0 && !skill_roll_sure( ch )", helper)

    def test_the_test_switch_is_only_for_failed_rolls_above_neutral(self) -> None:
        rescue = body(src("luck.c"), "bool luck_skill_rescue(")
        self.assertIn('getenv( "TOC_LUCK_RESCUE" )', rescue)
        self.assertIn("bonus > 0 && forced != NULL", rescue)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_luck_cannot_stand_in_for_training(self) -> None:
        with LiveMud(clock="freeze", extra_env={"TOC_LUCK_RESCUE": "always"}) as mud:
            make(mud, "Zluntrained", {"hide": 0, "sneak": 0}, luck=25)
            make(mud, "Zlutrained", {"hide": 1}, luck=25)
            with mud.connect(timeout=120) as raw, mud.connect(timeout=120) as one:
                login(raw, "Zluntrained", PW)
                login(one, "Zlutrained", PW)
                for c in (raw, one):
                    c.sync("scroll 0")

                for _ in range(3):
                    said = raw.sync("hide")
                    self.assertIn(NOWHERE, said)
                    self.assertNotIn(HIDDEN, said)
                raw.sync("sneak")
                self.assertNotRegex(raw.sync("affects"), r"(?i)\bsneak\b")

                # The control: the same luck rescues a 1% hide every time.
                self.assertIn(HIDDEN, one.sync("hide"))


if __name__ == "__main__":
    unittest.main()
