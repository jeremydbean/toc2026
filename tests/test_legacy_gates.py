"""A Legacy pick passes every class gate, the spells' own too (review,
2026-12-02).

LEGACY keeps a past life's class-exclusive ability and counts it as the
present class's own (class_skill_level / class_skill_rating, legacy.c). A
cleric who remorted to a warrior outside the cleric guild could keep
RESURRECTION -- shown, kept at 100% -- and then never cast it:
spell_resurrection asked only the present class, guild and staff. Each
spell or skill with a hard-coded class or guild refusal now also asks
legacy_kept; every other refusal (the corpse, where it lies, its owner,
the mana) stands. Synthetic Z characters in disposable worlds.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, login, patch_player_file, skip_reason
from test_new_abilities_phase1 import make, PW

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
TEMPLE = 4207
FIELD = 4202            # east of the Temple
WORKER = 12002          # a Factory Worker
CLERIC, WARRIOR = 1, 3


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, head: str) -> str:
    at = text.index(head)
    end = text.find("\n}\n", at)
    return text[at:end]


def add_lines(mud, name: str, lines: list) -> None:
    path = mud.player_dir / name
    text = path.read_text(encoding="latin-1")
    at = text.index("\nEnd\n")
    path.write_text(text[:at] + "\n" + "\n".join(lines) + text[at:], encoding="latin-1")


def quit_out(client) -> None:
    client.send("quit")
    assert client.wait_closed()


class SourceTests(unittest.TestCase):
    def test_the_spell_gates_ask_for_a_kept_pick(self) -> None:
        res = body(src("resurrect.c"), "void spell_resurrection(")
        gate = res[res.index("ch->pcdata->guild != GUILD_CLERIC"):]
        gate = gate[:gate.index("{")]
        self.assertIn("!legacy_kept( ch, sn )", gate)
        # Every other refusal is still there, after the class gate.
        for refusal in ("You see no such body here.", "never held a soul",
                        "No name binds", "already among the living",
                        "not in this world to hear it"):
            self.assertIn(refusal, res[res.index("!legacy_kept( ch, sn )"):])
        stone = body(src("magic.c"), "void spell_stone_skin(")
        gate = stone[:stone.index("Stone skin never takes")]
        self.assertIn("!legacy_kept( ch, sn )", gate)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LegacyResurrectionTests(unittest.TestCase):
    def test_a_warrior_who_kept_resurrection_casts_it_and_the_refusals_stand(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zlrstaff", Levl=70, Room=TEMPLE)
            make(mud, "Zlrcler", Cla=CLERIC, Gui=CLERIC, Levl=54, Room=TEMPLE, AbilVer=4)
            add_lines(mud, "Zlrcler", ["Sk 100 'resurrection'"])
            make(mud, "Zlrfall", Levl=20, Room=TEMPLE)
            make(mud, "Zlrgone", Levl=20, Room=TEMPLE)

            # A cleric's life, then a warrior's outside the cleric guild.
            with mud.connect(timeout=120) as c:
                login(c, "Zlrcler", PW)
                c.sync("scroll 0")
                said = " ".join(c.sync("remort %s warrior warrior human" % PW).split())
                self.assertIn("remorted to level 3", said)
                page = c.sync("legacy")
                self.assertIn("a cleric of the clerics' guild", page)
                self.assertRegex(page, r"(?i)\d+\) resurrection\s+level\s+40\s+100%")
                self.assertIn("Keep Resurrection from your cleric life?",
                              c.sync("resurrection"))
                self.assertIn("You keep Resurrection from your cleric life, at 100%.",
                              c.sync("yes"))
                self.assertIn("kept Resurrection (level 40, 100%)", c.sync("legacy list"))
                quit_out(c)
            text = (mud.player_dir / "Zlrcler").read_text(encoding="latin-1")
            self.assertRegex(text, r"\nCla 3\n|\nCla  3\n")
            self.assertIn("\nLegacy 1 'resurrection'\n", text)
            # Grown to the spell's level, with too little mana to start with.
            patch_player_file(mud, "Zlrcler", Levl=45,
                              HMV="900 900 20 2000 500 500", HMVP="900 2000 500")

            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as c, \
                    mud.connect(timeout=120) as fallen, mud.connect(timeout=120) as gone:
                login(st, "Zlrstaff", PW)
                login(c, "Zlrcler", PW)
                login(fallen, "Zlrfall", PW)
                login(gone, "Zlrgone", PW)
                for client in (st, c, fallen, gone):
                    client.sync("scroll 0")
                self.assertRegex(c.sync("spells"), r"resurrection\s+\d+ mana")

                st.sync("slay zlrfall")
                self.assertIn("corpse", c.sync("look"))

                # No mana: refused before the spell, as for anyone.
                said = c.sync("cast resurrection corpse")
                self.assertIn("You don't have enough mana.", said, said)
                st.sync("restore zlrcler")

                # The wrong place: no body here.
                st.sync("transfer zlrcler %d" % FIELD)
                said = c.sync("cast resurrection corpse")
                self.assertIn("You see no such body here.", said, said)
                self.assertNotIn("Only a cleric", said)

                # A mobile's corpse never held a soul.
                st.sync("goto %d" % FIELD)
                st.sync("load mob %d" % WORKER)
                st.sync("slay worker")
                said = c.sync("cast resurrection corpse")
                self.assertIn("never held a soul that could answer", said, said)

                # A player's corpse whose owner has left the world.
                st.sync("transfer zlrgone %d" % FIELD)
                st.sync("slay zlrgone")
                gone.drain(1.0)
                quit_out(gone)
                said = c.sync("cast resurrection corpse")
                self.assertIn("is not in this world to hear it", said, said)

                # Its own corpse, in the Temple, with its owner here: cast.
                st.sync("transfer zlrcler %d" % TEMPLE)
                st.sync("restore zlrcler")
                said = c.sync("cast resurrection corpse")
                self.assertNotIn("Only a cleric", said, said)
                self.assertIn("call its soul home", said, said)
                fallen.drain(1.5)
                self.assertIn("Type ACCEPT", fallen.transcript)
                rose = fallen.sync("accept")
                self.assertIn("edge of life", rose, rose)
                self.assertNotIn("corpse", c.sync("look"))


if __name__ == "__main__":
    unittest.main()
