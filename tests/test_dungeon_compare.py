"""Diablo-style COMPARE for dungeon items (wiki/dungeon-design.md,
section 6; the agent notes, "Dungeons: wave B compare, scaling, logging").

A dungeon item -- one dungeon_item_quality() gives a quality -- compares
stat by stat against what is worn in its slot, in three ways: colour (the
name in its quality's colour, gains in BETTER, losses in WORSE), colour
off (a [Rare] tag, "+1 better" / "-20 worse") and SCREENREADER (a sentence
a stat). LOOK shows its card, GET says whether it is an upgrade. Other
gear compares exactly as before (tests/test_compare_colour.py and
test_compare_live.py keep that). Synthetic characters only.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import (LiveMud, create_character, login, patch_player_file,
                      skip_reason)

ROOT = Path(__file__).resolve().parents[1]
PW = "testpw12"
ME = "Zdcmpme"
IMM = "Zdcmpimm"
GREEN = "\x1b[92m"
RED = "\x1b[91m"
YELLOW = "\x1b[93m"        # rare
ANSI = re.compile(r"\x1b\[[0-9;]*m")
SKIP = skip_reason()


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 2]


def raw_reply(client, line: str, settle: float = 1.5) -> str:
    start = len(client.raw)
    client.command(line, settle)
    return client.raw[start:].decode("latin-1").replace("\r", "")


def line_with(text: str, needle: str) -> str:
    return next(line for line in text.split("\n") if needle in line)


class SourceTests(unittest.TestCase):
    def test_hooks(self) -> None:
        compare = body(src("gear_compare.c"), "void do_compare( CHAR_DATA *ch, char *argument )")
        # The Diablo layout only for a dungeon item, after the measuring and
        # before today's layout, which stays as it was for everything else.
        self.assertLess(compare.index("gear_evaluate( ch, &profile, obj1, obj2, slot, &a, &b );"),
                        compare.index("dungeon_compare_show( ch, obj1, obj2, &fa, &fb,"))
        self.assertLess(compare.index("dungeon_compare_show("),
                        compare.index("gear_send_item( ch, 'A', obj1, usable1, why1 );"))
        self.assertIn("dungeon_item_quality( obj1 ) >= 0", compare)
        look = body(src("act_move.c"), "void do_look( CHAR_DATA *ch, char *argument )")
        self.assertEqual(look.count("dungeon_tooltip( ch, obj );"), 6)
        get = body(src("act_obj.c"), "void get_obj( CHAR_DATA *ch, OBJ_DATA *obj, OBJ_DATA *container )")
        self.assertIn("dungeon_upgrade_line( ch, obj );", get)

    def test_one_quality_accessor(self) -> None:
        header = src("dungeon.h")
        self.assertIn("int         dungeon_item_quality     ( const OBJ_DATA *obj );", header)
        self.assertIn("void        dungeon_item_set_quality ( OBJ_DATA *obj, int quality );", header)
        # Everything else asks the accessor; only its two bodies know how a
        # quality is kept: the "Quality: <q>" line of the item's history.
        # No other source writes or reads that line, and wave B's interim
        # "@quality" extra description (LOOK showed it) is gone everywhere.
        for path in sorted((ROOT / "src").glob("*.[ch]")):
            text = re.sub(r"/\*.*?\*/", " ", path.read_text(encoding="latin-1"), flags=re.S)
            self.assertNotIn("@quality", text, path.name)
            self.assertNotIn("DUNGEON_QUALITY_ED", text, path.name)
            if path.name != "dungeon_compare.c":
                self.assertNotRegex(text, r'"[^"\n]*Quality: ', path.name)
        compare = src("dungeon_compare.c")
        self.assertIn('#define DQ_MARK         "Quality: "', compare)
        # The loot sets it through the setter and reads it through the
        # getter (dloot_quality is a wrapper).
        loot = src("dungeon_loot.c")
        self.assertIn("dungeon_item_set_quality( obj, quality );", loot)
        self.assertIn("dungeon_item_quality( obj )", body(loot, "int dloot_quality("))

    def test_rarity_colour_is_never_stored(self) -> None:
        compare = src("dungeon_compare.c")
        # Raw escapes go out only for a player who sees colour.
        colour = body(compare, "static const char *dq_colour(")
        self.assertIn("dq_mode( ch ) != DQ_MODE_COLOUR", colour)
        self.assertNotIn("short_descr =", compare)


@unittest.skipIf(SKIP is not None, SKIP or "")
class CompareLive(unittest.TestCase):
    def test_three_modes_card_and_upgrade_line(self) -> None:
        with LiveMud() as mud:
            for name in (ME, IMM):
                with mud.connect(timeout=120) as client:
                    create_character(client, name, PW)
                    client.send("quit")
                    client.wait_closed()
            patch_player_file(mud, ME, Levl=52, Race="dwarf~", Cla=3, Room=4207)
            patch_player_file(mud, IMM, Levl=70, Room=4207)
            with mud.connect(timeout=120) as me, mud.connect(timeout=120) as imm:
                login(me, ME, PW)
                login(imm, IMM, PW)
                imm.command("set skill %s all 100" % ME, 1.0)
                imm.command("set char %s str 22" % ME, 0.3)
                for vnum, key in ((9923, "moonray"), (756, "banner"), (29049, "starlight")):
                    imm.command("load obj %d 52" % vnum, 0.4)
                    imm.command("give %s %s" % (key, ME.lower()), 0.4)
                me.command("wield moonray", 0.5)
                me.command("wear banner", 0.5)

                # Today's COMPARE for ordinary gear: unchanged.
                plain = me.command("compare starlight", 1.5)
                self.assertIn("Verdict:", plain)
                self.assertNotIn("Overall:", plain)

                # Marked rare, as dungeon loot will be.
                me.command("give starlight %s" % IMM.lower(), 0.5)
                imm.must("dungeon gear quality starlight 3", "Starlight is now Rare")
                imm.command("give starlight %s" % ME.lower(), 0.5)

                # Colour: the name in the rare colour, gains green, losses red.
                on = raw_reply(me, "compare starlight")
                self.assertIn(YELLOW + "Starlight", on, on)
                self.assertIn("-- Rare, item level 45", ANSI.sub("", on))
                self.assertIn(GREEN + "+1", line_with(on, "Hitroll"), on)
                self.assertIn(RED + "-20", line_with(on, "Mana"), on)
                self.assertIn(GREEN + "+2", line_with(on, "Saves"), on)   # lower is better
                overall = ANSI.sub("", line_with(on, "Overall:"))
                self.assertRegex(overall, r"^Overall: .*: (an upgrade|not an upgrade|"
                                          r"no real difference)\.$")
                self.assertNotIn("Verdict:", on)

                # Colour off: not one escape, the quality as a tag, words.
                me.command("color off", 0.5)
                off = raw_reply(me, "compare starlight")
                self.assertNotIn("\x1b[", off, off)
                self.assertIn("A) Starlight [Rare], item level 45", off)
                self.assertRegex(line_with(off, "Hitroll"), r"3\s+2\s+\+1 better")
                self.assertRegex(line_with(off, "Mana"), r"-20\s+0\s+-20 worse")
                self.assertRegex(line_with(off, "Saves"), r"\+2 better")

                # A screen reader: a sentence a stat, no table.
                me.command("screenreader", 0.5)
                sr = raw_reply(me, "compare starlight")
                self.assertNotIn("\x1b[", sr)
                self.assertIn("A: Starlight, Rare, item level 45.", sr)
                self.assertIn("Hitroll 3 against 2, better by 1.", sr)
                self.assertIn("Mana -20 against 0, worse by 20.", sr)
                self.assertIn("Saves -4 against -2, better by 2.", sr)
                self.assertNotRegex(sr, r"\n\s+A\s+B\s*\n")
                self.assertIn("percent", line_with(sr, "Overall:"))
                me.command("screenreader", 0.5)
                me.command("color on", 0.5)

                # LOOK: the card.
                card = me.command("look starlight", 1.0)
                self.assertIn("Rare light, item level 45", card)
                self.assertRegex(card, r"Hitroll\s+\+3")

                # GET: the one-liner, for an item you could wear.
                me.command("drop starlight", 0.5)
                got = me.command("get starlight", 1.0)
                self.assertRegex(got, r"(Upgrade|Not an upgrade): [+-]\d+% "
                                      r"(damage per round|toughness) over the blue war banner"
                                      r"|About the same as")
                # An ordinary item says nothing more.
                me.command("remove banner", 0.5)
                me.command("drop banner", 0.5)
                self.assertNotIn("pgrade", me.command("get banner", 1.0))

                # The mark is saved with the item.
                me.command("save", 0.5)
            with mud.connect(timeout=120) as me:
                login(me, ME, PW)
                me.command("color off", 0.5)
                self.assertIn("A) Starlight [Rare]", me.command("compare starlight", 1.5))


if __name__ == "__main__":
    unittest.main()
