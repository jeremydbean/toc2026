"""The quest streak bonus is +10% a quest in a row, at most +50%.

The owner confirmed it on Dec 3, 2026: AQUEST INFO always said "max
+50%", while the code had climbed to +300% for long streaks. This pins
the rule in the code, the screen and the help.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="latin-1")


def body(text: str, head: str) -> str:
    start = text.index(head)
    return text[start:text.index("\n}\n", start) + 3]


class QuestStreakCapTests(unittest.TestCase):
    def test_the_bonus_is_ten_a_quest_five_deep(self) -> None:
        fn = body(read("src/quest.c"), "static int quest_streak_bonus(")
        self.assertIn("UMIN( ch->queststreak, 5 ) * 10", fn)
        self.assertNotRegex(fn, r"\* *[2-5]\b(?! *\))", "no steeper or shallower tiers")
        self.assertRegex(read("src/merc.h"), r"#define QUEST_STREAK_BONUS_MAX\s+50\b")

    def test_every_place_says_fifty(self) -> None:
        self.assertIn("(max +50%)", read("src/quest.c"))
        self.assertIn("+10% each, up to 50%", read("area/commands.are"))
        self.assertIn("up to 50% more points", read("wiki/player-guide.md"))
        oracle = read("wiki/oracle-reference-progression.md")
        self.assertIn("up to +50% at five in a row", oracle)
        for rel in ("area/commands.are", "wiki/player-guide.md",
                    "wiki/oracle-reference-progression.md"):
            self.assertNotRegex(read(rel), re.compile(r"streak[^\n]*300%", re.I), rel)


if __name__ == "__main__":
    unittest.main()
