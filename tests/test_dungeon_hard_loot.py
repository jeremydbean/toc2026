"""Hard and Nightmare loot: more of it, and better (Dec 11, 2026).

Owner: "when you get into hard and nightmare dungeons the gear scales more
and is far more likely to drop". tuning.dat's loot.hard row, read only in a
Hard run or a Nightmare tier (src/dungeon_loot.c dl_hard_*): an ordinary
creature's chance of gear x1.8 (+0.1 a tier), rare, epic and legendary
weights up, a piece's power in the top of its quality's band, and a second
piece from a guardian, vault or boss. Normal draws no new numbers and is unchanged. DUNGEON LOOT
ODDS rolls the odds as each mode would; synthetic Z characters only.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
ODDS = re.compile(r"gear on ([\d.]+)% \(junk (\d+) common (\d+) magic (\d+) rare (\d+) "
                  r"epic (\d+) legendary (\d+)\); a rare piece's power ([\d.]+)% of its ceiling; "
                  r"a second piece from a guardian, vault or boss (\d+)%")


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="latin-1")


class SourceTests(unittest.TestCase):
    def test_the_row_ships_and_is_checked(self) -> None:
        tuning = read("area/dungeon/tuning.dat")
        self.assertRegex(tuning, r"(?m)^loot\.hard\s+drop 1\.8 rare 2 epic 3 legendary 3 "
                                 r"top 0\.4 extra 30 tier_drop 0\.15 tier_top 0\.05 tier_extra 7 tier_ceil 1\.5$")
        rules = read("src/dungeon_rules.c")
        for field in ("drop", "rare", "epic", "legendary", "top", "extra", "tier_drop",
                      "tier_top", "tier_extra", "tier_ceil"):
            self.assertIn('{ "loot.hard", "%s",' % field, rules)

    def test_it_is_used_where_loot_is_rolled(self) -> None:
        loot = read("src/dungeon_loot.c")
        self.assertIn("* dl_hard_drop()", loot)
        self.assertIn("base_lo += ( base_hi - base_lo ) * dl_hard_top();", loot)
        self.assertIn("number_percent() <= dl_hard_extra() ? 2 : 1", loot)
        # Normal is untouched: outside Hard and a tier every helper is a no-op.
        self.assertIn('dl_hard_value( "drop", 1.8, 0.15, 1.0 )', loot)
        self.assertIn('dl_hard_value( "top", 0.4, 0.05, 0.0 )', loot)
        self.assertIn('dl_hard_value( "extra", 30.0, 7.0, 0.0 )', loot)
        self.assertIn("dl_hard_ceil()", loot)

    def test_the_auto_balancer_and_report_count_normal_only(self) -> None:
        report = read("tools/dungeon_report.py")
        self.assertIn('if r.get("mode") == "normal"', report)
        self.assertIn('Normal runs only: Hard and Nightmare multiply rare and up', report)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveOddsTests(unittest.TestCase):
    def odds(self, staff, mode: str) -> tuple:
        said = staff.must(f"dungeon loot odds {mode} 8000", "Loot odds", timeout=120)
        m = ODDS.search(said.replace("\n", " ").replace("\r", ""))
        self.assertIsNotNone(m, said)
        drop = float(m.group(1))
        q = [int(m.group(i)) for i in range(2, 8)]
        return drop, q, float(m.group(8)), int(m.group(9))

    def test_hard_and_nightmare_drop_more_and_better(self) -> None:
        with LiveMud(extra_env=ENV) as mud:
            with mud.connect(timeout=120) as c:
                create_character(c, "Zhlstaff", PW)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            patch_player_file(mud, "Zhlstaff", Levl=70, Room=HALL)
            with mud.connect(timeout=120) as staff:
                login(staff, "Zhlstaff", PW)
                staff.must("dungeon loot odds sideways", "DUNGEON LOOT ODDS <normal|hard")
                n_drop, n_q, n_power, n_extra = self.odds(staff, "normal")
                h_drop, h_q, h_power, h_extra = self.odds(staff, "hard")
                t_drop, t_q, t_power, t_extra = self.odds(staff, "nightmare 10")
                info = str([(n_drop, n_q, n_power), (h_drop, h_q, h_power), (t_drop, t_q, t_power)])
                # 25% of kills Normal, 45% Hard, 82.5% Nightmare 10 (8000 rolls).
                self.assertTrue(21 <= n_drop <= 29, n_drop)
                self.assertTrue(40 <= h_drop <= 50, h_drop)
                self.assertTrue(77 <= t_drop <= 88, t_drop)
                # Rare and up: about 3.4% of Normal's drops, 7% of Hard's --
                # with the drop rate, about 3.7x as many a kill (2x floor: a
                # Normal count of ~70 swings by a quarter between runs).
                n_rare = sum(n_q[3:]) / max(1, sum(n_q))
                h_rare = sum(h_q[3:]) / max(1, sum(h_q))
                self.assertGreater(h_rare, n_rare, info)
                self.assertGreater(sum(h_q[3:]), 2 * sum(n_q[3:]), info)
                # Power: a rare rolls higher in Hard, higher still at tier 10 (+15% ceiling).
                self.assertGreater(h_power, n_power + 1.0, info)
                self.assertGreater(t_power, n_power + 15.0, info)
                self.assertEqual((n_extra, h_extra, t_extra), (0, 30, 100))


if __name__ == "__main__":
    unittest.main()
