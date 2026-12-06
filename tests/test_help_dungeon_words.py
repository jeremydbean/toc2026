"""HELP DUN and HELP DUNG reach the dungeon help, not Hyrule's (play
journal, Sat Dec 5, 2026: a player in the Dungeon Warden's Hall typed
HELP DUN and HELP DUNG four times and read the Hyrule dungeons page each
time).

do_help tries every page's exact keywords first, then a keyword the word
begins, in load order, and commands.are loads first. The Hyrule page was
keyed HYRULE DUNGEONS -- two keywords -- so DUNGEONS caught every short
form of "dungeon", and the Hyrule items page's 'DUNGEON MAP' (one phrase,
but is_name reads a phrase's start too) caught them next.

- commands.are: HYRULE 'HYRULE DUNGEONS' (HYRULE stays an exact word).
- The Hyrule items page moved to hyrule.are, which loads after
  dungeon.are; its words are unchanged, so HELP 'DUNGEON MAP' and
  HELP 'HYRULE ITEMS' still find it exactly.
- dungeon.are: 0 DUNGEON DUNGEONS~.

Read with webadmin/help_index.py (the game's lookup, held to it by
test_help_live), and played against a live server.
"""
from __future__ import annotations

import sys
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "webadmin"))
import help_index  # noqa: E402

SKIP = skip_reason()
PASSWORD = "Zhelpdun1"
DUNGEON_WORDS = ("dun", "dung", "dunge", "dungeo", "dungeon", "dungeons")
HYRULE = {
    "hyrule": "'HYRULE DUNGEONS'",
    "hyrule dungeons": "'HYRULE DUNGEONS'",
    "hyrule items": "'HYRULE ITEMS'",
    "dungeon map": "'HYRULE ITEMS'",
    "hyrule guardians": "HYRULE GUARDIANS",
    "hyrule secrets": "'HYRULE SECRETS'",
    "hyrule order": "HYRULE ORDER",
}


def entries() -> list:
    return help_index.load_helps(ROOT / "area")


class HelpOrderTests(unittest.TestCase):
    def test_every_short_dungeon_word_reaches_the_dungeon_help(self) -> None:
        helps = entries()
        for word in DUNGEON_WORDS:
            page = help_index.lookup(helps, word, 1)
            self.assertIsNotNone(page, word)
            self.assertEqual((page.source, page.keyword), ("dungeon.are", "DUNGEON DUNGEONS"),
                             "HELP " + word)

    def test_hyrule_paths_still_reach_hyrule(self) -> None:
        helps = entries()
        for asked, keyword in HYRULE.items():
            page = help_index.lookup(helps, asked, 1)
            self.assertIsNotNone(page, asked)
            self.assertIn(keyword, page.keyword.upper(), "HELP " + asked)
            self.assertIn(page.source, ("commands.are", "hyrule.are"), "HELP " + asked)

    def test_the_keywords(self) -> None:
        commands = (ROOT / "area" / "commands.are").read_text(encoding="latin-1")
        self.assertIn("\n0 HYRULE 'HYRULE DUNGEONS'~\n", commands)
        self.assertNotIn("\n0 HYRULE DUNGEONS~\n", commands)
        self.assertNotIn("\n0 'HYRULE ITEMS'", commands)
        hyrule = (ROOT / "area" / "hyrule.are").read_text(encoding="latin-1")
        self.assertIn("\n0 'HYRULE ITEMS' 'DUNGEON MAP' COMPASS", hyrule)
        dungeon = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        self.assertIn("\n0 DUNGEON DUNGEONS~\n", dungeon)
        order = (ROOT / "area" / "area.lst").read_text().split()
        self.assertLess(order.index("dungeon.are"), order.index("hyrule.are"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class HelpLiveTests(unittest.TestCase):
    def test_help_answers_in_game(self) -> None:
        helps = entries()
        with LiveMud() as mud:
            with mud.connect(timeout=120) as c:
                create_character(c, "Zhelpdun", PASSWORD)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            patch_player_file(mud, "Zhelpdun", Levl=10, Room=39800)
            with mud.connect(timeout=120) as mortal:
                login(mortal, "Zhelpdun", PASSWORD)
                mortal.sync("scroll 0")
                dungeon = help_index.lookup(helps, "dungeon", 10)
                body = next(l.strip() for l in dungeon.text.split("\n") if l.strip())
                for word in DUNGEON_WORDS:
                    said = mortal.sync("help " + word, timeout=60)
                    self.assertIn(body, said, "HELP " + word)
                    self.assertNotIn("Hyrule lies inside the arcade cabinet", said, "HELP " + word)
                for asked, keyword in HYRULE.items():
                    said = mortal.sync("help " + asked, timeout=60)
                    self.assertIn(keyword, said.upper(), "HELP " + asked)


if __name__ == "__main__":
    unittest.main()
