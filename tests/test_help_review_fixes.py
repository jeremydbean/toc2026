"""Code the help review found wrong (owner, 2026-12-01: "dive deeply into
the in-game help ... actually fix it").

1. GTELL's ";" shortcut could not be typed: the typed-line splitter cut
   ";on my way" into nothing and "on my way". A line that starts with ";"
   is now one group tell, in the game and in the web client.
2. NONOTE set a flag nothing read. NOTE SEND now refuses and keeps the
   draft.
3. ORACLE alone (staff) answered with the ban syntax, or with no argument
   at all would have matched DISMISS next: it now shows the status.
4. STRING OBJ <obj> EXTENDED appended its newline with sizeof(a pointer).

Synthetic Z characters in a disposable world.
"""
from __future__ import annotations

import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zhelprev12"
TEMPLE = 4207


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


class SourceTests(unittest.TestCase):
    def test_the_fixes_are_in_place(self) -> None:
        comm = (ROOT / "src" / "comm.c").read_text(encoding="latin-1")
        whole = comm[comm.index("static bool typed_line_whole"):]
        self.assertIn("if ( *line == ';' )", whole[:900])
        js = (ROOT / "webadmin" / "static" / "command-sequence.js").read_text(encoding="utf-8")
        self.assertIn('trimStart().startsWith(";")', js)
        self.assertIn('"remort", "pkill"]', js, "the client's list matches the game's")
        wiz = (ROOT / "src" / "act_wiz.c").read_text(encoding="latin-1")
        self.assertNotIn('toc_strlcat(argument,"\\n\\r", sizeof(argument))', wiz)
        oracle = (ROOT / "src" / "oracle.c").read_text(encoding="latin-1")
        self.assertIn("arg[0] != '\\0'\n         && ( !str_prefix( arg, \"dismiss\" )", oracle)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_gtell_shortcut_nonote_and_oracle_status(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zhrlead", Levl=10, Room=TEMPLE)
            make(mud, "Zhrmate", Levl=10, Room=TEMPLE)
            make(mud, "Zhrstaff", Levl=70, Room=TEMPLE)
            with mud.connect(timeout=120) as lead, mud.connect(timeout=120) as mate, \
                    mud.connect(timeout=120) as staff:
                login(lead, "Zhrlead", PW)
                login(mate, "Zhrmate", PW)
                login(staff, "Zhrstaff", PW)
                for c in (lead, mate, staff):
                    c.sync("scroll 0")

                # 1. ";" is GTELL, semicolons and all.
                mate.must("follow zhrlead", "You now follow")
                lead.must("group zhrmate", "joins")
                mark = len(mate.transcript)
                said = lead.sync(";on my way; wait here")
                self.assertIn("You tell the group 'on my way; wait here'", said)
                self.assertNotIn("Huh?", said)
                mate.drain(1.0)
                self.assertIn("tells the group 'on my way; wait here'", mate.transcript[mark:])

                # 2. NONOTE stops NOTE SEND and keeps the draft.
                lead.sync("note to zhrstaff")
                lead.sync("note subject zhr kept")
                lead.sync("note + still a draft")
                staff.sync("nonote zhrlead")
                said = lead.sync("note send")
                self.assertIn("note privileges have been revoked", said)
                self.assertNotIn("Note sent.", said)
                self.assertIn("still a draft", lead.sync("note show"))
                staff.sync("nonote zhrlead")
                self.assertIn("Note sent.", lead.sync("note send"))

                # 3. ORACLE alone is the status, not the ban syntax.
                said = staff.sync("oracle")
                self.assertIn("The Oracle is not currently summoned", said)
                self.assertNotIn("Syntax", said)


if __name__ == "__main__":
    unittest.main()
