"""A word that is exactly a social's name is that social.

Reported in play: POKE could not be used, because commands are looked up
first and by prefix, so it was taken as an abbreviation of POKER. COMB
went to COMBINE the same way, and staff lost WHINE to WHINER. A word
that is exactly a command's name is still that command, so the
deliberate abbreviation order the command table encodes is untouched.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zsocialpw1"
TEMPLE = 4207


def read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="latin-1")


def social_names() -> list[str]:
    text = read("area", "social.are").replace("\r", "")
    body = text.split("#SOCIALS", 1)[1].split("\n#0", 1)[0]
    return [rec.strip("\n").split()[0].lower()
            for rec in re.split(r"\n\s*\n", body) if rec.strip()]


def command_names() -> list[str]:
    # Commented-out entries are not commands: COMBINE sat in the table
    # behind /* */ for years, and counting it made COMB look shadowed
    # when it never was.
    source = re.sub(r"/\*.*?\*/", " ", read("src", "interp.c"), flags=re.S)
    return re.findall(r'\{\s*"([^"]+)",\s*\w+,\s*\w+,\s*\w+,', source)


class SocialLookupTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.interp = read("src", "interp.c")

    def test_the_shadowed_socials_are_the_ones_reported(self) -> None:
        """If this list grows, a new command has hidden a social; the
        fix below covers it, but somebody should know it happened."""
        commands = command_names()
        shadowed = sorted(
            social for social in social_names()
            if social not in commands
            and any(c.startswith(social) for c in commands))
        # HEADSMAN (Headsman's Blow, 2026-12-01) shares HEAD's prefix, and
        # HANDSHAKE (the joy-buzzer prank, stage 3b) HAND's; the
        # exact-social rule below keeps HEAD and HAND the socials
        # (LiveTests holds HAND).
        self.assertEqual(shadowed, ["comb", "hand", "head", "poke", "whine"])

    def test_an_exact_social_beats_a_prefix_command(self) -> None:
        body = self.interp.split("void interpret(", 1)[1]
        lookup = body.index("cmd = cmd_tab_sn_lookup(command, trust);")
        guard = body.index("if ( found && !full_name && str_cmp( command, cmd_table[cmd].name )")
        self.assertLess(lookup, guard)
        block = body[guard:guard + 300]
        self.assertIn("social_exact_index( command ) >= 0", block)
        self.assertIn("found = false;", block)
        self.assertIn("cmd = -1;", block)

    def test_an_exact_command_still_wins(self) -> None:
        """The guard only fires when the match was a prefix: str_cmp is
        non-zero exactly when the typed word is not the command's name,
        and a skill typed by its whole name (full_name_command, review
        2026-10-30) is that skill, not a social sharing its first word."""
        body = self.interp.split("void interpret(", 1)[1]
        self.assertIn("if ( found && !full_name && str_cmp( command, cmd_table[cmd].name )",
                      body)

    def test_an_exact_social_beats_a_prefix_social(self) -> None:
        body = self.interp.split("bool check_social(", 1)[1].split("\n}", 1)[0]
        self.assertLess(body.index("social_tab_sn_lookup(command, 0)"),
                        body.index("social_exact_index( command )"))

    def test_the_exact_lookup_walks_the_loaded_table(self) -> None:
        body = self.interp.split("static int social_exact_index(", 1)[1]
        body = body.split("\n}", 1)[0]
        self.assertIn("i < social_count", body)
        self.assertIn("!str_cmp( name, social_table[i].name )", body)


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as client:
        create_character(client, name, PW)
        client.send("quit")
        if not client.wait_closed():
            raise AssertionError(f"{name} did not leave the world")
    patch_player_file(mud, name, **fields)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_hand_is_the_social_and_handshake_the_command(self) -> None:
        """HAND is a prefix of the HANDSHAKE command and exactly the HAND
        social (a kiss on the hand): the social. HANDSHAKE is exactly the
        command (abilities_trick.c do_handshake), never the HANDSHAKE
        social of the same name."""
        with LiveMud() as mud:
            make(mud, "Zhander", Levl=10, Room=TEMPLE)
            make(mud, "Zhandee", Levl=10, Room=TEMPLE)
            with mud.connect(timeout=120) as a, mud.connect(timeout=120) as b:
                login(a, "Zhander", PW)
                login(b, "Zhandee", PW)
                said = a.sync("hand")
                self.assertIn("Kiss whose hand?", said)
                self.assertNotIn("Shake hands with whom?", said)
                mark = len(b.transcript)
                said = a.sync("hand zhandee")
                self.assertRegex(said, r"You kiss (his|her|its) hand\.")
                self.assertIn("Zhander kisses your hand.  How continental!", b.heard(mark))

                said = a.sync("handshake")
                self.assertIn("Shake hands with whom?", said)
                self.assertNotIn("no one in particular", said)
                mark = len(b.transcript)
                said = a.sync("handshake zhandee")
                self.assertIn("You shake Zhandee's hand.", said)
                self.assertIn("Zhander shakes your hand.", b.heard(mark))


if __name__ == "__main__":
    unittest.main()
