"""An unknown word that is a help keyword points at that help page.

Play journal, 2026-12-05: a player typed GUILDS and was answered a bare
"Huh?", though HELP GUILDS explains them.  A word the game has no command
for, that is exactly the whole keyword of a help page the player may read,
is now answered "Huh? Try HELP <WORD>."  Only an exact keyword counts --
not a prefix -- and the play journal still writes the unknown word alone.
"""
from __future__ import annotations

import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PASSWORD = "Zhelpword1"
TEMPLE = 4207


def source(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


class UnknownWordHelpSourceTests(unittest.TestCase):
    def test_hint_uses_the_exact_keyword_pass_only(self) -> None:
        act_info = source("act_info.c")
        fn = act_info[act_info.index("bool help_word_is_keyword("):]
        fn = fn[:fn.index("\n}\n")]
        self.assertIn("help_find( ch, asked, 0, 0 )", fn, "pass 0 only: never a prefix")

    def test_hint_comes_from_command_not_found_hint(self) -> None:
        interp = source("interp.c")
        fn = interp[interp.index("static void command_not_found_hint("):]
        fn = fn[:fn.index("\n}\n")]
        self.assertIn("help_word_is_keyword( ch, word )", fn)
        self.assertIn('"Huh? Try HELP %s.\\n\\r"', fn)

    def test_journal_still_writes_the_unknown_word_alone(self) -> None:
        self.assertIn('play_note( ch, "(unknown)", command, false, true );', source("interp.c"))

    def test_guilds_is_a_whole_help_keyword(self) -> None:
        toc = source("../area/toc.are")
        self.assertIn("\n-1 GUILDS~\n", toc)


@unittest.skipIf(SKIP is not None, SKIP or "")
class UnknownWordHelpLiveTests(unittest.TestCase):
    def test_guilds_points_at_help(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as c:
                create_character(c, "Zhelpword", PASSWORD)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            patch_player_file(mud, "Zhelpword", Levl=10, Room=TEMPLE)
            with mud.connect(timeout=120) as mortal:
                login(mortal, "Zhelpword", PASSWORD)
                mortal.sync("scroll 0")
                said = " ".join(mortal.sync("guilds", timeout=60).split())
                self.assertIn("Huh? Try HELP GUILDS.", said)
                said = " ".join(mortal.sync("GuIlDs zsecretword", timeout=60).split())
                self.assertIn("Huh? Try HELP GUILDS.", said)
                # A prefix of a keyword is no keyword.
                said = " ".join(mortal.sync("guil", timeout=60).split())
                self.assertNotIn("Try HELP", said)
                # A word that is no help keyword gets no help hint.
                said = " ".join(mortal.sync("zqxwvplonk", timeout=60).split())
                self.assertIn("Huh?", said)
                self.assertNotIn("Try HELP", said)
                mortal.send("quit")
                self.assertTrue(mortal.wait_closed())
            journal = (mud.root / "log" / "play.tsv").read_text(encoding="latin-1")
            self.assertIn("(unknown)", journal)
            self.assertNotIn("zsecretword", journal, "an unknown word is written alone")


if __name__ == "__main__":
    unittest.main()
