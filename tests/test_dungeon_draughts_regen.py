"""Dungeon draughts and sleep (owner, Dec 6, 2026).

The owner: "have the mobs in dungeons drop healing and mana potions
commonly like diablo. make sleeping in the dungeon anywhere be as good as
sleeping in a hp/mana healing room and 3 times as fast when in the healing
room of the dungeon."

- Ordinary creatures' consumable drop: 45 in 100 (loot.trash.extra
  consumable, was 10), most of them healing draughts (45%) and mana
  draughts (40%). A healing or mana draught (value[4] DRAUGHT_HEAL or
  DRAUGHT_MANA) gives back loot.draught restore (30) percent of the most
  hit points or mana as well as its spell; the merchant's and the
  Warden's healing draughts are marked the same.
- Asleep in a dungeon room, regeneration is doubled, as in a world healing
  room; asleep in a floor's Healing Room, six times (three times the rest
  of the dungeon). Resting there stays twice.

Live tests boot a disposable world on a frozen test clock with synthetic
Z characters.
"""

from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdraught12"
HALL = 39800
YARD = 2419
POTION = 39837
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
REGEN = (1 << 19) | (1 << 20)        # ROOM_HP_REGEN | ROOM_MANA_REGEN


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def pools(staff, name: str) -> tuple[int, int]:
    m = re.search(r"Hp: (\d+)/\d+  Mana: (\d+)/\d+", staff.must(f"stat char {name}", "Hp:"))
    return int(m.group(1)), int(m.group(2))


def room_flags(staff) -> int:
    return int(re.search(r"Room flags: (\d+)\.", staff.must("stat room", "Room flags:")).group(1))


class SourceTests(unittest.TestCase):
    def test_draughts_drop_often_and_are_tunable(self) -> None:
        tuning = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        self.assertRegex(tuning, r"(?m)^loot\.trash\.extra\s+consumable 45 ")
        self.assertRegex(tuning, r"(?m)^loot\.draught\s+restore 30$")
        rules = (ROOT / "src" / "dungeon_rules.c").read_text(encoding="latin-1")
        self.assertIn('{ "loot.draught", "restore", 1, \'d\', 0, 100 }', rules)
        loot = (ROOT / "src" / "dungeon_loot.c").read_text(encoding="latin-1")
        self.assertIn('"a mana draught"', loot)
        self.assertIn("kind = DRAUGHT_MANA;", loot)
        for name in ("dungeon_events.c", "dungeon_renown.c"):
            self.assertIn("DRAUGHT_HEAL", (ROOT / "src" / name).read_text(encoding="latin-1"),
                          name)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_sleep_heals_twice_in_a_dungeon_and_six_times_in_its_healing_room(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdrstaff", Levl=70, Room=HALL)
            # Two thirds full: well over Hermie's quarter, whose haste would
            # halve the gain.
            make(mud, "Zdrmort", Levl=20, Room=YARD, Wimpy=0,
                 HMV="2000 3000 2000 3000 100 100", HMVP="3000 3000 100")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zdrstaff", PW)
                login(mort, "Zdrmort", PW)
                for c in (staff, mort):
                    c.sync("scroll 0")
                # No chance in the gain: the skills that add a random share.
                for skill in ("fast healing", "meditation"):
                    staff.sync(f"set skill zdrmort '{skill}' 0")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")

                def one_tick() -> tuple[int, int]:
                    staff.must("set char zdrmort hunger 40", "Hunger value")
                    staff.must("set char zdrmort thirst 40", "Thirst value")
                    mort.sync("sleep")
                    hp, mana = pools(staff, "zdrmort")
                    advance(staff, ticks=1)
                    hp2, mana2 = pools(staff, "zdrmort")
                    mort.sync("wake")
                    return hp2 - hp, mana2 - mana

                staff.sync(f"goto {YARD}")
                self.assertEqual(room_flags(staff) & REGEN, 0)
                hp1, mana1 = one_tick()
                self.assertGreater(hp1, 0)
                self.assertGreater(mana1, 0)

                staff.must(f"transfer zdrmort {HALL}", "")
                mort.must("dungeon enter", "Mind the stairs")      # DUNGEON ENTER is START
                stat = staff.must("dungeon stat " + re.findall(
                    r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1], "Run #")
                entry = int(re.search(r"Floor 1: level \d+, \d+ rooms \(entry (\d+)", stat)
                            .group(1))
                heal = int(re.search(r"Healing room (\d+)\.", stat).group(1))
                staff.sync(f"goto {entry}")
                self.assertEqual(room_flags(staff) & REGEN, 0)
                hp2, mana2 = one_tick()

                staff.must(f"transfer zdrmort {heal}", "")
                staff.sync(f"goto {heal}")
                self.assertEqual(room_flags(staff) & REGEN, REGEN)
                hp3, mana3 = one_tick()

                # The alignment's share rounds once more: a point either way.
                self.assertAlmostEqual(hp2, 2 * hp1, delta=2, msg=(hp1, hp2, hp3))
                self.assertAlmostEqual(mana2, 2 * mana1, delta=2, msg=(mana1, mana2, mana3))
                self.assertAlmostEqual(hp3, 6 * hp1, delta=6, msg=(hp1, hp2, hp3))
                self.assertAlmostEqual(mana3, 6 * mana1, delta=6, msg=(mana1, mana2, mana3))

    def test_a_draught_gives_back_almost_a_third(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdqstaff", Levl=70, Room=YARD)
            make(mud, "Zdqmort", Levl=20, Room=YARD, Wimpy=0,
                 HMV="100 1000 100 1000 100 100", HMVP="1000 1000 100")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zdqstaff", PW)
                login(mort, "Zdqmort", PW)
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")

                # Outside a dungeon, healing and mana draughts are refused and kept.
                for kind in (1, 2):
                    staff.must(f"load obj {POTION}", "You create")
                    staff.must("set obj draught v1 -1", "")
                    staff.must(f"set obj draught v4 {kind}", "")
                    staff.must("set obj draught level 1", "")
                    staff.must("give draught zdqmort", "You give")
                    hp, mana = pools(staff, "zdqmort")
                    mort.must("quaff draught", "only work inside a dungeon")
                    self.assertEqual(pools(staff, "zdqmort"), (hp, mana))
                    mort.must("drop draught", "You drop")
                    staff.sync("purge")

                # Ordinary potion of the same vnum (v4=0) still works outside.
                staff.must(f"load obj {POTION}", "You create")
                staff.must("set obj draught v1 -1", "")
                staff.must("set obj draught level 1", "")
                staff.must("give draught zdqmort", "You give")
                hp, mana = pools(staff, "zdqmort")
                mort.must("quaff draught", "You quaff")
                self.assertEqual(pools(staff, "zdqmort"), (hp, mana))

                # Inside a dungeon, healing and mana draughts restore ~30% each.
                staff.must(f"transfer zdqmort {HALL}", "")
                mort.must("dungeon enter", "Mind the stairs")
                stat = staff.must("dungeon stat " + re.findall(
                    r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1], "Run #")
                entry = int(re.search(r"Floor 1: level \d+, \d+ rooms \(entry (\d+)", stat)
                            .group(1))
                staff.sync(f"goto {entry}")
                for kind, label in ((1, "healing"), (2, "mana")):
                    staff.must(f"load obj {POTION}", "You create")
                    staff.must("set obj draught v1 -1", "")
                    staff.must(f"set obj draught v4 {kind}", "")
                    staff.must("set obj draught level 1", "")
                    staff.must("give draught zdqmort", "You give")
                    hp, mana = pools(staff, "zdqmort")
                    out = mort.must("quaff draught", "You quaff")
                    hp2, mana2 = pools(staff, "zdqmort")
                    if label == "healing":
                        self.assertIn("wounds close", out)
                        self.assertEqual(hp2 - hp, 300)
                    else:
                        self.assertIn("power wells back", out)
                        self.assertEqual(mana2 - mana, 300)


if __name__ == "__main__":
    unittest.main()
