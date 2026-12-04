"""Luck as the sixth stat, LCK (owner, 2026-12-03).

- MAX_STATS is six and every race carries a luck column; hobbits train
  it furthest.
- A new character's luck is rolled low and at random (3 to 10) and saved
  as the sixth number on Attr.
- A player file from before luck (five numbers on Attr and AMod) loads,
  with luck at the neutral 10, and is saved with six.
- The old timed 'luck' affect (no location, 1 to 3 points) becomes
  +3 LCK a point on load, so the player holds the luck they held.
- Gear lends luck through APPLY_LCK: the Valhalla clover held is +1.
- SET CHAR <player> LCK sets it, and SCORE and ATTRIBUTES show it.

Synthetic Z characters in a throwaway world.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
ROOT = Path(__file__).resolve().parents[1]
PW = "Zluckpass1"
TEMPLE = 3001
TINY_CLOVER = 9943


def make(mud, name, **fields) -> None:
    with mud.connect(timeout=120) as client:
        create_character(client, name, PW)
        client.send("quit")
        assert client.wait_closed(), name
    if fields:
        patch_player_file(mud, name, **fields)


def attr_line(mud, name, key="Attr") -> list[int]:
    text = (mud.player_dir / name).read_text(encoding="latin-1")
    match = re.search(r"(?m)^%s ((?:-?\d+ ?)+)$" % key, text)
    assert match, text[:800]
    return [int(n) for n in match.group(1).split()]


def set_line(mud, name, key, value) -> None:
    """Replace (or drop, with value None) a key's line in a saved file."""
    path = mud.player_dir / name
    lines = path.read_text(encoding="latin-1").split("\n")
    out = []
    for line in lines:
        if line.split(" ")[0] == key:
            if value is not None:
                out.append("%s %s" % (key, value))
            continue
        out.append(line)
    path.write_text("\n".join(out), encoding="latin-1", newline="")


class LuckStatSourceTest(unittest.TestCase):
    def test_six_stats_and_a_luck_column_for_every_race(self) -> None:
        merc = (ROOT / "src" / "merc.h").read_text(encoding="latin-1")
        self.assertRegex(merc, r"#define MAX_STATS\s+6\b")
        self.assertRegex(merc, r"#define STAT_LCK\s+5\b")
        self.assertRegex(merc, r"#define APPLY_LCK\s+26\b")
        const = (ROOT / "src" / "const.c").read_text(encoding="latin-1")
        table = const[const.index("pc_race_table   []"):]
        table = table[:table.index("\n};")]
        rows = re.findall(r"\{ ([\d, ]+) \}, \{ ([\d, ]+) \}", table)
        self.assertEqual(len(rows), 6, rows)         # null race and five
        for base, top in rows:
            self.assertEqual(len(base.split(",")), 6, base)
            self.assertEqual(len(top.split(",")), 6, top)
        hobbit = table[table.index('"hobbit"'):]
        self.assertIn("{ 16, 18, 18, 19, 17, 20 }", hobbit[:300])

    def test_old_luck_becomes_stat_luck(self) -> None:
        luck = (ROOT / "src" / "luck.c").read_text(encoding="latin-1")
        self.assertIn("paf->modifier * LUCK_PER_POINT", luck)
        save = (ROOT / "src" / "save.c").read_text(encoding="latin-1")
        self.assertIn("luck_affect_upgrade( paf );", save)
        self.assertIn("ch->perm_stat[STAT_LCK]\t\t= LUCK_NEUTRAL;", save)
        # The remort keeps luck: it is the character's, not the life's.
        act_info = (ROOT / "src" / "act_info.c").read_text(encoding="latin-1")
        self.assertIn("if ( i != STAT_LCK )", act_info)


@unittest.skipIf(SKIP, SKIP or "")
class LuckStatLiveTest(unittest.TestCase):
    def test_creation_roll_old_files_old_luck_gear_and_mset(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zluckgod", Levl=70, Room=TEMPLE)
            make(mud, "Zluckold", Levl=10, Room=TEMPLE)
            make(mud, "Zlucknew", Room=TEMPLE)

            # Rolled at creation: six numbers, the last 3 to 10.
            rolled = attr_line(mud, "Zlucknew")
            self.assertEqual(len(rolled), 6, rolled)
            self.assertTrue(3 <= rolled[5] <= 10, rolled)

            # A file from before luck: five on Attr and AMod, and two
            # points of the old 'luck' affect (no location).
            old = attr_line(mud, "Zluckold")[:5]
            set_line(mud, "Zluckold", "Attr", " ".join(map(str, old)))
            set_line(mud, "Zluckold", "AMod", "0 0 0 0 0")
            patch_player_file(mud, "Zluckold",
                              AffD="'luck'  30  20   2   0          0          0")

            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as hero:
                login(god, "Zluckgod", PW)
                login(hero, "Zluckold", PW)
                attrs = hero.sync("attribute")
                self.assertIn("Lck: 10(16)", attrs, attrs)
                self.assertIn("Con: %d(" % old[4], attrs, attrs)
                self.assertRegex(hero.sync("affects"),
                                 r"Spell: 'luck' -- \+6 luck \(at most \+9\), for (19|20) more hours")
                self.assertRegex(hero.sync("score"), r"Lck:\s+10 \(16\)")

                # Gear: the tiny Valhalla clover, held, is +1 luck.
                god.must("load obj %d" % TINY_CLOVER, "")
                god.must("give clover zluckold", "")
                hero.sync("hold clover")
                self.assertIn("Lck: 10(17)", hero.sync("attribute"))
                hero.sync("remove clover")
                self.assertIn("Lck: 10(16)", hero.sync("attribute"))

                # SET CHAR sets it, within what training reaches.
                self.assertIn("Luck range is 3 to 18", god.sync("set char zluckold lck 25"))
                god.must("set char zluckold lck 14", "Luck value on Zluckold now set to 14")
                self.assertIn("Lck: 14(20)", hero.sync("attribute"))
                self.assertIn("Lck: 14(20)", god.sync("stat zluckold"))

                hero.send("quit")
                self.assertTrue(hero.wait_closed())

            # Saved with six, and the affect with its stat location.
            saved = attr_line(mud, "Zluckold")
            self.assertEqual(saved, old + [14], saved)
            text = (mud.player_dir / "Zluckold").read_text(encoding="latin-1")
            self.assertRegex(text, r"(?m)^AffD 'luck'\s+\d+\s+\d+\s+6\s+26\s")


if __name__ == "__main__":
    unittest.main()
