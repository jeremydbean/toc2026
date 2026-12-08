"""Random dungeons, wave B part 1: gems, sockets and the jeweler
(wiki/dungeon-design.md, section 5; the agent notes, "Dungeons: wave B loot and
gems").

gems.dat holds the seven stones and ten grades; every class's signature
stone is its best in its key places at every grade by CLASS_WEIGHTS, and
the diamond nobody's best. The 70 prototypes in dungeon.are are written
from gems.dat (scripts/build_dungeon_gems.py). Live: Mirabel sets a stone
free, takes one out whole for five kills' worth at the piece's level,
swaps for the same fee, refuses a stone too fine for the piece or one that
would carry it past its quality's share; sockets and gems save, survive a
reboot, the tick's expiry pass and the enchant spells (which refuse a
dungeon piece). A shop's refusal of a piece with stones in it is checked in
the source (tests/test_dungeon_loot.py).
"""
from __future__ import annotations

import re
import subprocess
import sys
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, carried_copper, create_character, login, patch_player_file, \
    skip_reason

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.build_dungeon_gems import bonuses, kill_value, parse  # noqa: E402

SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
GEMS = ROOT / "area" / "dungeon" / "gems.dat"
NAMES = {"str": "strength", "dex": "dexterity", "wis": "wisdom", "int": "intelligence",
         "con": "constitution", "hp": "hit points", "saves": "save vs spell", "mana": "mana",
         "hitroll": "hitroll", "damroll": "damroll"}
# Each class's own stone in its key places (section 5): the casters split
# theirs, the gloomstone their weapon stone, the sapphire the rest.
SIGNATURE = {
    "warrior": {"weapon": "ruby", "armour": "ruby", "jewel": "ruby"},
    "thief": {"weapon": "emerald", "armour": "emerald", "jewel": "emerald"},
    "monk": {"fist": "amethyst", "armour": "amethyst", "jewel": "amethyst"},
    "cleric": {"weapon": "topaz", "armour": "topaz", "jewel": "topaz"},
    "mage": {"weapon": "gloomstone", "armour": "sapphire", "jewel": "sapphire"},
    "necromancer": {"weapon": "gloomstone", "armour": "sapphire", "jewel": "sapphire"},
}


def class_weights() -> dict:
    text = (ROOT / "webadmin" / "server.py").read_text(encoding="utf-8")
    start = text.index("CLASS_WEIGHTS = {")
    ns: dict = {}
    exec(text[start:text.index("\n}\n", start) + 2], ns)
    return ns["CLASS_WEIGHTS"]


def stone_score(pairs, weights: dict) -> float:
    """gear_item_score's count of a stone's bonuses."""
    total = 0.0
    for apply_, n in pairs:
        if apply_ == "armour":
            total -= n
        elif apply_ == "saves":
            total -= n * weights.get("save vs spell", 0)
        else:
            total += n * weights.get(NAMES[apply_], 0)
    return total


def row_of(gem: dict, place: str) -> list:
    if place == "fist":
        return gem["places"]["fist"] if gem["places"]["fist"] is not None else gem["places"]["weapon"]
    return gem["places"][place]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def socket_lines(text: str) -> list[tuple[int, int, int, int]]:
    """Every socket in a player file: level, duration, modifier, location.
    A hidden affix (Dec 7, 2026) rides the same 'socket' affect at level
    300 and up (DLOOT_HIDDEN_LEVEL_BASE) and is not a socket."""
    return [tuple(map(int, m.groups())) for m in
            re.finditer(r"^AffD 'socket' (-?\d+) (-?\d+) (-?\d+) (-?\d+) -?\d+ -?\d+$", text, re.M)
            if int(m.group(1)) < 300]


def listing(text: str) -> list[str]:
    return re.findall(r"^\s+\d\) (.+?)\s*$", text, re.M)


class DataTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.grades, cls.types = parse(GEMS.read_text(encoding="latin-1"))

    def test_grades_and_types(self) -> None:
        self.assertEqual([g["name"] for g in self.grades],
                         ["chipped", "flawed", "cut", "clear", "flawless", "perfect", "radiant",
                          "brilliant", "exalted", "Devotan"])
        self.assertEqual([g["min"] for g in self.grades], [1, 6, 12, 18, 24, 30, 36, 42, 48, 54])
        self.assertEqual([g["k"] for g in self.grades], [1, 1, 1, 1, 1, 1, 2, 2, 2, 3])
        self.assertEqual([g["h"] for g in self.grades], [1, 1, 2, 2, 3, 3, 4, 5, 6, 7])
        self.assertEqual([t["name"] for t in self.types],
                         ["ruby", "emerald", "amethyst", "topaz", "sapphire", "gloomstone",
                          "diamond"])

    def test_every_stone_is_someones_best(self) -> None:
        weights = class_weights()
        for cls, places in SIGNATURE.items():
            for place, want in places.items():
                for grade in self.grades:
                    with self.subTest(cls=cls, place=place, grade=grade["name"]):
                        scores = {t["name"]: stone_score(bonuses(row_of(t, place), grade["k"],
                                                                 grade["h"]), weights[cls])
                                  for t in self.types}
                        ranked = sorted(scores.values(), reverse=True)
                        self.assertEqual(max(scores, key=scores.get), want, scores)
                        self.assertGreater(ranked[0], ranked[1], scores)
                        self.assertLess(scores["diamond"], ranked[0])

    def test_prototypes_are_written_from_gems_dat(self) -> None:
        run = subprocess.run([sys.executable, str(ROOT / "scripts" / "build_dungeon_gems.py"),
                              "--check"], capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        area = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        for t, gem in enumerate(self.types):
            for g, grade in enumerate(self.grades):
                vnum = 39900 + 10 * t + g
                block = area[area.index("#%d\n" % vnum):]
                block = block[:block.index("\n#", 1)]
                self.assertIn("%s %s~" % (grade["name"], gem["name"]), block)
                self.assertIn("\n8 0 A\n", block)
                self.assertIn("\n%d 1 %d P\n" % (grade["min"], (g + 1) * kill_value(grade["min"])),
                              block)

    def test_sockets_never_expire(self) -> None:
        # The tick's expiry pass leaves an object affect of duration -1
        # alone, and every socket affect is written with -1.
        update = (ROOT / "src" / "update.c").read_text(encoding="latin-1")
        expiry = update[update.index("affect_remove_obj( obj, paf );") - 1500:]
        self.assertIn("else if ( paf->duration < 0 )", expiry)
        loot = (ROOT / "src" / "dungeon_loot.c").read_text(encoding="latin-1")
        made = loot[loot.index("static AFFECT_DATA *dl_affect_new("):]
        self.assertIn("paf->duration = -1;", made[:made.index("\n}\n")])


@unittest.skipIf(SKIP is not None, SKIP or "")
class JewelerTests(unittest.TestCase):
    def test_socket_unsocket_save_and_survive(self) -> None:
        with LiveMud(clock="freeze") as mud:
            make(mud, "Zdgjstaff", Levl=70, Room=HALL, HMV="1000 1000 5000 5000 1000 1000")
            make(mud, "Zdgjmort", Levl=30, Room=HALL, Cla=2, NewPlat=500)
            with mud.connect() as staff, mud.connect() as mort:
                login(staff, "Zdgjstaff", PW)
                login(mort, "Zdgjmort", PW)
                # Staff keep SOCK for SOCKETS (the connections list); SOCKET
                # typed whole is the jeweler for them too.
                self.assertRegex(staff.must("sock", "@"), r"\[\s*\d+\s+\d+\]")
                staff.must("socket", "SOCKET <item> shows its sockets")
                # A legendary dagger for a thief, with sockets, and stones.
                for _ in range(20):
                    made = staff.must("dungeon loot 30 legendary weapon thief", "You make")
                    if re.search(r"\(legendary, level 30, for a thief, [23] sockets\)", made):
                        break
                    staff.sync("drop legendary")
                    staff.sync("purge")
                n = int(re.search(r"for a thief, (\d) sockets", made).group(1))
                self.assertGreaterEqual(n, 2)
                staff.must("dungeon gem emerald perfect", "You make a perfect emerald")
                staff.must("dungeon gem emerald perfect", "You make a perfect emerald")
                staff.must("dungeon gem ruby flawed", "You make a flawed ruby")
                staff.must("dungeon gem diamond Devotan", "You make a Devotan diamond")
                for what in ("legendary", "perfect", "perfect", "flawed", "devotan"):
                    staff.must(f"give {what} zdgjmort", "You give")
                piece = re.search(r"You make (.+?) \(legendary", made).group(1)

                # What the sockets hold; a stone too fine; setting is free.
                self.assertEqual(listing(mort.must("socket legendary", "socket")), ["empty"] * n)
                mort.must("socket devotan legendary", "too fine a stone")
                before = carried_copper(mort)
                mort.must("socket perfect legendary", "sets a perfect emerald")
                mort.must("socket perfect legendary", "sets a perfect emerald")
                self.assertEqual(carried_copper(mort), before)
                held = listing(mort.must("socket legendary", "socket"))
                self.assertEqual(held[:2], ["a perfect emerald"] * 2)

                # Saved: two filled sockets, each the emerald's hitroll k=1.
                mort.must("save", "Saving")
                lines = socket_lines((mud.player_dir / "Zdgjmort").read_text(encoding="latin-1"))
                filled = [x for x in lines if 0 < x[0] < 100]
                self.assertEqual(len(lines), n)
                self.assertEqual(sorted(filled), [(25, -1, 1, 18), (25, -1, 1, 18)])

                # The tick's expiry pass leaves them, and enchanting is refused.
                advance(staff, ticks=3)
                staff.sync(f"transfer zdgjmort {HALL}")
                mort.must("give legendary zdgjstaff", "You give")
                said = staff.must("cast 'enchant weapon' legendary", "takes no enchantment")
                self.assertNotIn("glows", said)
                staff.must("give legendary zdgjmort", "You give")
                self.assertEqual(listing(mort.must("socket legendary", "socket"))[:2],
                                 ["a perfect emerald"] * 2)

            # A reboot: the piece, its sockets and its history come back.
            mud.restart()
            with mud.connect() as staff, mud.connect() as mort:
                login(staff, "Zdgjstaff", PW)
                login(mort, "Zdgjmort", PW)
                held = listing(mort.must("socket legendary", "socket"))
                self.assertEqual(held, ["a perfect emerald"] * 2 + ["empty"] * (n - 2))
                look = mort.must("look legendary", "Quality: legendary; made for a thief.")
                self.assertIn(piece, look)
                # The card (dungeon_tooltip with dungeon_loot.c's lines): the
                # sockets and what each stone gives there, the power, binding.
                self.assertRegex(look, r"Socket 1\s+a perfect emerald: hit roll \+1")
                if n > 2:
                    self.assertRegex(look, r"Socket %d\s+empty" % n)
                self.assertRegex(look, r"\n\s+Legendary\s{2,}\S")
                self.assertRegex(look, r"Binds\s+to whoever takes it")

                # UNSOCKET: five kills' worth at the piece's level, and the
                # stone back whole.
                fee = 5 * kill_value(30)
                had = carried_copper(mort)
                said = mort.must("unsocket legendary 1", "prises a perfect emerald out of")
                self.assertEqual(had - carried_copper(mort), fee, said)
                self.assertIn("perfect emerald", mort.must("inventory", "carrying"))
                # A gem's card: what it is, where it sets, what it gives.
                card = mort.must("look perfect", "Gem")
                self.assertRegex(card, r"Gem\s+a perfect emerald, set by the jeweler")
                self.assertRegex(card, r"In a weapon\s+hit roll \+1")
                held = listing(mort.must("socket legendary", "socket"))
                self.assertEqual(held, ["a perfect emerald"] + ["empty"] * (n - 1))
                # The same stone goes back in (it came back whole).
                mort.must("socket perfect legendary", "sets a perfect emerald")
                # A swap: the old stone back, for the same fee.
                had = carried_copper(mort)
                said = mort.must("socket flawed legendary 1", "hands it back")
                self.assertEqual(had - carried_copper(mort), fee, said)
                self.assertIn("perfect emerald", mort.must("inventory", "carrying"))
                held = listing(mort.must("socket legendary", "socket"))
                self.assertIn("a flawed ruby", held)

                # A stone that would carry the piece past its share is
                # refused: with the legendary share cut to 50%, any is.
                # Socket 1 named: a 2-socket roll (the loop above takes 2 or
                # 3) is full by now, and "every socket is filled" would
                # answer before the share is measured (CI, 2026-12-02).
                staff.must("dungeon tune set ceiling legendary 40 50", "Tuning now")
                mort.must("socket perfect legendary 1", "would overwhelm")
                staff.must("dungeon tune reset ceiling", "")


if __name__ == "__main__":
    unittest.main()
