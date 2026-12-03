"""Dungeon item rarity wherever a list names an item (owner, 2026-12-02:
"can you also see the color/rarity of the items when they are in a chest
or on the ground or in a corpse, etc?").

format_obj_to_char (act_info.c) -- inventory, the floor, LOOK IN a
container or corpse, EQUIPMENT, a stash -- and a shop's LIST hand the name
to dungeon_item_list_name (dungeon_compare.c), which decorates it for how
the player reads: colour (the quality's colour around the name, grey junk
to orange legendary), colour off ("[Rare] " before it; common untagged)
and SCREENREADER (" (rare)" after it, no escapes). An ordinary item's line
is exactly what it was. Synthetic characters only.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
PW = "testpw12"
ME = "Zdrarme"
IMM = "Zdrarimm"
SHOP = 2494                 # Dresden's weapons shop
MASS = 3701                 # the shapeless mass (school)
GREY, LIGHT, CYAN = "\x1b[90m", "\x1b[37m", "\x1b[36m"
GOLD, VIOLET, ORANGE = "\x1b[38;5;178m", "\x1b[38;5;135m", "\x1b[38;5;208m"
BANNER = "the blue war banner of Persante of Inde"
SKIP = skip_reason()


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 2]


def raw_sync(client, line: str) -> str:
    """The raw bytes (escapes kept) of line's reply: sync() brackets it
    with TIME barriers; cut after the first's system-time line and before
    the second's opening line."""
    start = len(client.raw)
    client.sync(line)
    text = client.raw[start:].decode("latin-1").replace("\r", "")
    begin = text.index("\n", text.index("The system time is")) + 1
    end = text.rindex("It is ", begin, text.rindex("The system time is"))
    return text[begin:end]


def line_with(text: str, needle: str) -> str:
    found = [line for line in text.split("\n") if needle in line]
    assert found, "%r not in %r" % (needle, text)
    return found[0]


def made(said: str) -> str:
    m = re.search(r"You make (.+?) \((\w+), level", said)
    assert m, said
    return m.group(1)


class SourceTests(unittest.TestCase):
    def test_hooks(self) -> None:
        fmt = body(src("act_info.c"), "char *format_obj_to_char( OBJ_DATA *obj, CHAR_DATA *ch, bool fShort )")
        self.assertIn("dungeon_item_list_name( ch, obj, text, named, sizeof(named) )", fmt)
        listing = body(src("act_obj.c"), "void do_list( CHAR_DATA *ch, char *argument )")
        self.assertIn("dungeon_item_list_name( ch, obj, obj->short_descr", listing)
        helper = body(src("dungeon_compare.c"), "const char *dungeon_item_list_name(")
        # The accessor decides; ordinary items come back untouched.
        self.assertIn("dungeon_item_quality( obj ) ) < 0 )\n        return plain;", helper)
        self.assertNotIn("short_descr =", helper)


@unittest.skipIf(SKIP is not None, SKIP or "")
class RarityListsLive(unittest.TestCase):
    def test_lists_in_three_modes(self) -> None:
        with LiveMud() as mud:
            for name in (ME, IMM):
                with mud.connect(timeout=120) as client:
                    create_character(client, name, PW)
                    client.send("quit")
                    client.wait_closed()
            patch_player_file(mud, ME, Levl=52, Race="dwarf~", Cla=3, Room=SHOP)
            patch_player_file(mud, IMM, Levl=70, Room=SHOP)
            with mud.connect(timeout=120) as me, mud.connect(timeout=120) as imm:
                login(me, ME, PW)
                login(imm, IMM, PW)
                give = "give %%s %s" % ME.lower()

                # Marked: the moonray sword legendary, a starlight rare, a
                # dagger epic. Real pieces: junk, common, magic, rare.
                imm.must("load obj 9923 52", "You create")
                imm.must("dungeon gear quality moonray 5", "is now Legendary")
                imm.must(give % "moonray", "You give")
                imm.must("load obj 29049 52", "You create")
                imm.must("dungeon gear quality starlight 3", "is now Rare")
                imm.must(give % "starlight", "You give")
                imm.must("load obj 3020 10", "You create")
                imm.must("dungeon gear quality dagger 4", "is now Epic")
                imm.must(give % "dagger", "You give")
                pieces = {}
                for quality in ("junk", "common", "magic", "rare"):
                    pieces[quality] = made(imm.must("dungeon loot 50 %s" % quality, "You make"))
                for quality in ("junk", "common", "magic"):
                    imm.must(give % quality, "You give")
                for _ in range(2):
                    imm.must("load obj 756 52", "You create")
                    imm.must(give % "banner", "You give")
                imm.must("load obj 3032 1", "You create")
                imm.must(give % "bag", "You give")

                # The rare piece goes into a mob's corpse.
                imm.must("load mob %d" % MASS, "You create")
                imm.must("give rare mass", "You give")
                imm.must("slay mass", "")

                me.must("wield moonray", "wield")
                me.must("wear banner", "banner")
                me.must("drop junk", "You drop")
                me.must("put starlight bag", "You put")
                me.must("sell dagger", "You sell")
                me.must("color on", "")

                def views() -> dict:
                    return {"inv": raw_sync(me, "inventory"), "eq": raw_sync(me, "equipment"),
                            "floor": raw_sync(me, "look"), "bag": raw_sync(me, "look in bag"),
                            "corpse": raw_sync(me, "look in corpse"), "shop": raw_sync(me, "list")}

                # Colour: the name wrapped in its quality's colour.
                on = views()
                self.assertIn(LIGHT + pieces["common"] + "\x1b[0m", on["inv"], on["inv"])
                self.assertIn(CYAN + pieces["magic"] + "\x1b[0m", on["inv"])
                self.assertIn(ORANGE + "the moonray sword", on["eq"], on["eq"])
                junk_long = pieces["junk"][0].upper() + pieces["junk"][1:]
                self.assertIn(GREY + junk_long, on["floor"], on["floor"])
                self.assertIn(GOLD + "Starlight", on["bag"], on["bag"])
                self.assertIn(GOLD + pieces["rare"], on["corpse"], on["corpse"])
                self.assertIn(VIOLET + "a dagger", on["shop"], on["shop"])
                # Ordinary items: their lines as they always were.
                banner = line_with(on["inv"], BANNER)
                self.assertNotIn("\x1b", banner)
                self.assertNotIn("\x1b", line_with(on["eq"], BANNER))

                # Colour off: a tag before the name, not one escape.
                me.must("color off", "")
                off = views()
                for view, text in off.items():
                    self.assertNotIn("\x1b[", text, view)
                self.assertIn("[Magic] " + pieces["magic"], off["inv"])
                self.assertIn(pieces["common"], off["inv"])
                self.assertNotIn("] " + pieces["common"], off["inv"])        # common: untagged
                self.assertIn("[Legendary] the moonray sword", off["eq"])
                self.assertIn("[Junk] " + junk_long, off["floor"])
                self.assertIn("[Rare] Starlight", off["bag"])
                self.assertIn("[Rare] " + pieces["rare"], off["corpse"])
                self.assertIn("[Epic] a dagger.", off["shop"])
                self.assertEqual(line_with(off["inv"], BANNER), banner)
                self.assertEqual(banner, "     (Glowing) " + BANNER)
                # The shop's own daggers: no tag.
                self.assertRegex(off["shop"], r"\] a dagger\.")

                # A screen reader: the word after the name, plain text.
                me.must("screenreader", "")
                sr = views()
                for view, text in sr.items():
                    self.assertNotIn("\x1b[", text, view)
                    self.assertNotRegex(text, r"[─-╿]", view)
                    self.assertNotIn("[Rare]", text, view)
                self.assertIn(pieces["magic"] + " (magic)", sr["inv"])
                self.assertNotIn(pieces["common"] + " (", sr["inv"])
                self.assertIn("the moonray sword (legendary)", sr["eq"])
                self.assertRegex(sr["floor"], re.escape(junk_long) + r" lie(s)? here \(junk\)\.")
                self.assertIn("Starlight (rare)", sr["bag"])
                self.assertIn(pieces["rare"] + " (rare)", sr["corpse"])
                self.assertIn("a dagger (epic).", sr["shop"])
                self.assertEqual(line_with(sr["inv"], BANNER).strip(), "(Glowing) " + BANNER)
                me.must("screenreader", "")


if __name__ == "__main__":
    unittest.main()
