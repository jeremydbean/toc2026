"""Dungeons, five more themes (the agent notes, "Dungeons: five more
themes"): fungal caverns, a dwarven forge, a jungle temple, a bandit
fortress and the void, beside phase 2a's five; a boss pool (#BOSSES) for
every theme, and named uniques (#UNIQUES) a floor holds now and then.

The arithmetic -- every theme's floors reachable and worded across 1,000
seeds (test_themes), each theme's bosses all drawn, the unique roll at its
chance and never twice in a run, the lines and the uniques row checked --
is tests/test_dungeon_rules.c's, run here. The data tests hold each new
theme to its own creatures across levels 5-59 (a Python copy of the
game's choice, test_dungeon_phase2a.theme_looks). The live tests boot
disposable worlds with synthetic Z characters on a frozen test clock.
"""
from __future__ import annotations

import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, login, room_of, skip_reason
from test_dungeon_phase2a import PW, detail_rows, last_run, make, summary_rows, theme_lists, \
    theme_looks

ROOT = Path(__file__).resolve().parents[1]
CC = os.environ.get("CC", "cc").split()[-1]
SKIP = skip_reason()
HALL = 39800
LO, HI = 40000, 59999
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
OLD = ("crypt", "cave", "frost", "ember", "drowned")
NEW = ("fungal", "forge", "jungle", "bandit", "void")
ALL = OLD + NEW
TITLES = {"fungal": "Fungal Caverns Cleared", "forge": "Dwarven Forge Cleared",
          "jungle": "Jungle Temple Cleared", "bandit": "Bandit Fortress Cleared",
          "void": "Void Cleared"}
# Words a new theme's creatures must never show.
ODD = {
    "fungal": ("polar", "scorched", "tree", "cityguard", " of "),
    "forge": ("snail", "vampire", "smurf", "nanny", "spider", " of "),
    "jungle": ("polar", "fire newt", "kitten", "smurf", " of "),
    "bandit": ("cityguard", "palace", "student", "snake", " of "),
    "void": ("forest", "swamp", "blizzard", "troll", " of "),
}
MASK64 = (1 << 64) - 1


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


# ------------------------------------------------- the rules, in Python

def _splitmix64(x: int) -> int:
    x = (x + 0x9E3779B97F4A7C15) & MASK64
    x = ((x ^ (x >> 30)) * 0xBF58476D1CE4E5B9) & MASK64
    x = ((x ^ (x >> 27)) * 0x94D049BB133111EB) & MASK64
    return x ^ (x >> 31)


class Drng:
    """dungeon_rules.c's xorshift64* streams."""

    def __init__(self, seed: int, stream: int, floor: int) -> None:
        self.s = _splitmix64(((seed << 32) ^ (stream << 16) ^ floor) & MASK64) \
            or 0x2545F4914F6CDD1D

    def next(self) -> int:
        x = self.s
        x ^= x >> 12
        x = (x ^ (x << 25)) & MASK64
        x ^= x >> 27
        self.s = x
        return ((x * 0x2545F4914F6CDD1D) & MASK64) >> 32

    def range(self, lo: int, hi: int) -> int:
        return lo if hi <= lo else lo + self.next() % (hi - lo + 1)


def unique_roll(seed: int, floor: int, chance: int, n: int, seen: int = 0) -> int:
    """dunique_roll for a run's first unique (count 0, max above it)."""
    r = Drng(seed, 21, floor)
    if r.range(0, 99) >= chance or n <= 0:
        return -1
    free = [i for i in range(n) if not seen & (1 << i)]
    if not free:
        return -1
    return free[r.range(0, len(free) - 1)]


def seed_for(floor: int, chance: int, n: int, want: int) -> int:
    """The first seed whose floor holds unique `want` (-1: none)."""
    for seed in range(1, 100000):
        if unique_roll(seed, floor, chance, n) == want:
            return seed
    raise AssertionError("no such seed")


def theme_entries(key: str, section: str) -> list[list[str]]:
    return [line.split("|") for line in theme_lists(key).get(section, [])]


def mob_levels() -> dict[int, int]:
    """vnum -> level, from the #MOBILES sections only (a room or an object
    of the same number must not stand in for a mobile)."""
    levels = {}
    for path in (ROOT / "area").glob("*.are"):
        text = path.read_text(encoding="latin-1")
        start = text.find("#MOBILES")
        if start < 0:
            continue
        section = text[start:text.find("\n#0", start)]
        for m in re.finditer(r"^#(\d+)\n[^~]*~[^~]*~[^~]*~[^~]*~[^~]*~\n[^\n]*\n(-?\d+) ",
                             section, re.M):
            levels[int(m.group(1))] = int(m.group(2))
    return levels


@unittest.skipIf(shutil.which(CC) is None, "no C compiler")
class RulesHarnessTests(unittest.TestCase):
    def test_more_themes_arithmetic(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_dungeon_rules"
            build = subprocess.run(
                [CC, "-std=c17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "src"),
                 "-o", str(binary), str(ROOT / "tests" / "test_dungeon_rules.c"),
                 str(ROOT / "src" / "dungeon_rules.c"),
                 str(ROOT / "src" / "dungeon_tiers_rules.c"), "-lm"],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(binary), str(ROOT / "area" / "dungeon" / "tuning.dat")],
                                 capture_output=True, text=True, timeout=300)
        self.assertEqual([l for l in run.stdout.splitlines() if l.startswith("FAIL")], [],
                         run.stdout)
        for name in ("every theme reachable and worded across 1000 seeds",
                     "the five new themes are weighted in the themes row",
                     "every theme has three to five bosses and two or three uniques",
                     "uniques come at the chance asked (10 in a hundred)",
                     "a unique never twice in a run, never past max",
                     "a chance of 0 brings none",
                     "a seed's unique is the same, in one of its rooms",
                     "no unique once all are met, or for a theme with none",
                     "a unique's line reads: spell, burst, drain, frenzy",
                     "a bad unique line is refused (spell, burst, ability, $ codes, shape)",
                     "a boss line reads, and a short or too long one is refused",
                     "a theme with no boss at all is refused",
                     "a theme with a bad unique is refused",
                     "the shipped uniques row reads", "bad uniques numbers are refused",
                     "uniques numbers in range are kept", "a missing uniques row is refused",
                     "a new theme's weight is checked as the others'",
                     "an overrides file of five themes still lays over",
                     "the built-in uniques numbers are the shipped file's",
                     "the built-in fallback is the shipped file"):
            self.assertIn("ok " + name, run.stdout)

    def test_the_python_roll_is_the_games(self) -> None:
        # The live tests pick seeds with unique_roll; it must be the C's.
        with tempfile.TemporaryDirectory() as tmp:
            prog = Path(tmp) / "roll.c"
            prog.write_text(
                '#include <stdio.h>\n#include "dungeon_rules.h"\n'
                "int main(void){unsigned s;int f;for(s=1;s<=300;s++)for(f=0;f<5;f++)"
                'printf("%d ",dunique_roll(s,f,37,5,0,0,3,10,NULL));return 0;}\n')
            binary = Path(tmp) / "roll"
            build = subprocess.run([CC, "-std=c17", "-I", str(ROOT / "src"), "-o", str(binary),
                                    str(prog), str(ROOT / "src" / "dungeon_rules.c"),
                 str(ROOT / "src" / "dungeon_tiers_rules.c"), "-lm"],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            got = subprocess.run([str(binary)], capture_output=True, text=True).stdout.split()
        want = [str(unique_roll(s, f, 37, 3)) for s in range(1, 301) for f in range(5)]
        self.assertEqual(got, want)


class DataTests(unittest.TestCase):
    def test_the_ten_themes_and_the_rows(self) -> None:
        files = sorted(p.stem for p in (ROOT / "area" / "dungeon" / "themes").glob("*.dat"))
        self.assertEqual(files, sorted(ALL))
        tuning = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        row = re.search(r"^themes\s+(.*)$", tuning, re.M).group(1).split()
        self.assertEqual(dict(zip(row[0::2], row[1::2])), {k: "1" for k in ALL})
        self.assertRegex(tuning, r"(?m)^uniques\s+chance 10 max 2 every 3$")
        self.assertGreaterEqual(int(re.search(r"(?m)^version (\d+)$", tuning).group(1)), 14)

    def test_each_new_theme_looks_like_itself_at_every_level(self) -> None:
        levels = mob_levels()
        for key in NEW:
            looks = theme_looks(key)
            shorts = " | ".join(s.lower() for s in looks.values())
            self.assertGreaterEqual(len(looks), 30, (key, shorts))
            for odd in ODD[key]:
                self.assertNotIn(odd, shorts, key)
            mine = sorted(levels[v] for v in looks if v in levels)
            # A look within ten levels of every floor from 5 to 59
            # (dungeon_pool_pick's window), so no floor falls back to the
            # nearest; and at least three from 5 to 45.
            for level in range(5, 60):
                near = [l for l in mine if abs(l - level) <= 10]
                self.assertTrue(near, (key, level))
                if level <= 45 and key != "fungal":
                    self.assertGreaterEqual(len(near), 3, (key, level))

    def test_every_theme_has_its_bosses_and_uniques(self) -> None:
        spells = src("const.c")
        names = set()
        for key in ALL:
            lists = theme_lists(key)
            self.assertNotIn("#BOSSNAME", lists, key)
            self.assertNotIn("#EPITHET", lists, key)
            self.assertTrue(lists.get("#POSE"), key)
            bosses = theme_entries(key, "#BOSSES")
            self.assertTrue(3 <= len(bosses) <= 5, key)
            for name, epithet, flavour in bosses:
                self.assertLess(len(name) + 1 + len(epithet), 64, name)
                self.assertRegex(flavour, r"[.!?]$")
            uniques = theme_entries(key, "#UNIQUES")
            self.assertTrue(2 <= len(uniques) <= 3, key)
            for words, short, longd, ability, line in uniques:
                self.assertNotIn(short, names)          # no two alike anywhere
                names.add(short)
                self.assertTrue(longd.lower().startswith(short.lower()), short)
                self.assertIn("$n", line)
                self.assertRegex(ability, r"^(spell:[a-z_]+|burst:(fire|frost|acid|gas|"
                                          r"lightning)|drain|frenzy)$")
                if ability.startswith("spell:"):
                    spell = ability[6:].replace("_", " ")
                    self.assertRegex(spells, r'\{\s*"%s",\s*\{' % spell, spell)
        # Every kind of signature is shipped somewhere.
        kinds = {u[3].split(":")[0] for key in ALL for u in theme_entries(key, "#UNIQUES")}
        self.assertEqual(kinds, {"spell", "burst", "drain", "frenzy"})

    def test_achievement_rows_and_the_cohort(self) -> None:
        ach = src("achievements.c")
        for key, title in TITLES.items():
            row = re.search(r'\{ "theme-%s", "%s", "[^"]+", ACH_CAT_DUNGEON, (\d+),' % (key, title),
                            ach)
            self.assertTrue(row, key)
            self.assertEqual(int(row.group(1)), 10)
        cohort = ach[ach.index("cohort_dungeon_themes[] ="):]
        cohort = cohort[:cohort.index("NULL")]
        self.assertEqual(re.findall(r'"(theme-[a-z]+)"', cohort), ["theme-" + k for k in ALL])
        self.assertIn("never revoked", ach)
        self.assertIn("bandit fortress and the void", ach)
        complete = src("dungeon.c")
        complete = complete[complete.index("static void dungeon_complete("):]
        for key in NEW:
            self.assertIn('"%s", ACHIEVEMENT_EVENT_DUNGEON_THEME_%s' % (key, key.upper()),
                          complete)

    def test_help_and_guides_name_the_themes(self) -> None:
        help_text = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        page = help_text[:help_text.index("\n~\n")]
        for key in ALL:
            self.assertRegex(page, r"\n      %s\s+\S" % key)
        self.assertIn("named unique", page)
        self.assertIn("uniques row", help_text)
        oracle = (ROOT / "wiki" / "oracle-update-dec-2026.md").read_text(encoding="utf-8")
        for word in ("fungal", "forge", "jungle", "bandit", "void", "unique"):
            self.assertIn(word, oracle.lower())

    def test_dungeon_c_changes_are_small_and_marked(self) -> None:
        dungeon = src("dungeon.c")
        self.assertIn('#include "dungeon_unique.h"', dungeon)
        block = dungeon[dungeon.index("= five more themes: bosses and uniques */"):]
        # Up to the next block (the layouts' and modifiers', Dec 2026), if any.
        block = block.split("\n/* ============ ", 1)[0]
        self.assertLess(block.count("\n"), 260)
        marked = dungeon.count("five more themes")
        self.assertGreaterEqual(marked, 12)
        self.assertIn("src/dungeon_unique.c", (ROOT / "CMakeLists.txt").read_text())


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveThemeTests(unittest.TestCase):
    def test_new_themes_fitting_looks_and_bosses(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zmtstaff", Levl=70, Room=HALL)
            boot = (mud.root / "server-output.log").read_text(encoding="latin-1")
            line = re.search(r"dungeon_boot: (\d+) themes: (.*)\.", boot)
            self.assertTrue(line, boot[-2000:])
            self.assertEqual(int(line.group(1)), 10)
            counts = dict((k, int(n)) for k, n in re.findall(r"(\w+) (\d+)", line.group(2)))
            for key in ALL:
                self.assertEqual(counts[key], len(theme_looks(key)), key)
            self.assertNotIn("which is no spell", boot)
            self.assertNotIn("theme is refused", boot)
            with mud.connect() as staff:
                login(staff, "Zmtstaff", PW)
                listing = staff.must("dungeon theme", "looks")
                for key in ALL:
                    n = len(theme_entries(key, "#BOSSES"))
                    u = len(theme_entries(key, "#UNIQUES"))
                    self.assertRegex(listing, r"%s\s+\d+ looks, weight 1, %d bosses, %d uniques"
                                     % (key, n, u))
                # One floor: its boss is made with it.
                staff.must("dungeon tune set floors normal 1", "Tuning now")
                staff.must("dungeon tune set uniques chance 0", "Tuning now")
                for key in NEW:
                    lists = theme_lists(key)
                    looks = theme_looks(key)
                    pool = {f"{b[0]} {b[1]}": b[2] for b in theme_entries(key, "#BOSSES")}
                    for level in (8, 30, 52):
                        staff.must(f"dungeon theme {key}", "next run started is a " + key)
                        mark = len(staff.transcript)
                        staff.must(f"dungeon start test {level}", "Mind the stairs")
                        said = staff.heard(mark)
                        run = last_run(staff)
                        stat = staff.must(f"dungeon stat {run}", "Run #")
                        self.assertIn(f"Theme {key}, Normal mode, 1 floors", stat)
                        name = re.search(r"Run #\d+, (.+?) \[test\]", stat).group(1)
                        self.assertIn(name, lists["#NAMES"])
                        boss = re.search(r"Boss: (.+?) \(affixes", stat).group(1)
                        self.assertIn(boss, pool, (key, boss))
                        # Its flavour, told as its floor was made.
                        self.assertIn(f"{boss}: {pool[boss]}", " ".join(said.split()))
                        entry_title = [l.split("|")[1] for l in lists["#FEATURES"]
                                       if l.startswith("entry|")][0]
                        self.assertIn(entry_title, staff.sync("look"))
                        stairs = int(re.search(r"stairs (\d+)\)", stat).group(1))
                        staff.sync(f"goto {stairs}")
                        seen = staff.sync("look boss")
                        self.assertIn(" ".join(pool[boss].split()[:4]), " ".join(seen.split()))
                        staff.sync(f"goto {HALL}")
                        staff.must(f"dungeon close {run}", "closed")
                        mobs = detail_rows(mud, run, "mob", True)
                        self.assertGreaterEqual(len(mobs), 10, key)
                        strays = [m for m in mobs if int(m["look"]) not in looks]
                        self.assertEqual(strays, [], (key, level))
                        theme = detail_rows(mud, run, "theme", True)
                        self.assertEqual(len(theme), 1)
                        self.assertEqual(theme[0]["theme"], key)
                        self.assertEqual(theme[0]["boss"], boss.replace(" ", "_"))
                        self.assertEqual(theme[0]["looks"], str(len(looks)))
                        self.assertEqual(detail_rows(mud, run, "unique", True), [])
                        start = detail_rows(mud, run, "run", True)[0]
                        self.assertEqual(start["theme"], key)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveUniqueTests(unittest.TestCase):
    def start(self, staff, mud, theme: str, seed: int, level: int = 30) -> str:
        staff.must(f"dungeon theme {theme}", "next run")
        staff.must(f"dungeon seed {seed}", f"seed {seed}")
        staff.must(f"dungeon start test {level}", "Mind the stairs")
        return last_run(staff)

    def test_uniques_at_their_rate_never_twice_and_their_signatures(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zmtustaff", Levl=70, Room=HALL)
            make(mud, "Zmtumort", Levl=45, Room=HALL, Wimpy=0)
            with mud.connect() as staff, mud.connect() as mort:
                login(staff, "Zmtustaff", PW)
                login(mort, "Zmtumort", PW)
                staff.must("dungeon tune set floors normal 1", "Tuning now")
                staff.must("dungeon tune set boss.affixes count 0 0 0", "Tuning now")
                # At the shipped 10 in a hundred, a seed whose first floor
                # rolls one has it and a seed that does not has none.
                # (A run's detail file is written out each tick and at its
                # close: rows are read after one or the other.)
                hit, miss = seed_for(0, 10, 3, 0), seed_for(0, 10, 3, -1)
                mark = len(staff.transcript)
                run = self.start(staff, mud, "fungal", hit)
                self.assertIn("Something rare walks this floor: Sporemother Ilka",
                              staff.heard(mark))
                self.assertRegex(staff.must(f"dungeon stat {run}", "Run #"),
                                 r"Unique: Sporemother Ilka \(burst:gas\) in room \d+, 0 rounds")
                staff.must(f"dungeon close {run}", "closed")
                rows = detail_rows(mud, run, "unique", True)
                self.assertEqual(len(rows), 1, rows)
                self.assertEqual(rows[0]["entry"], "0")
                self.assertEqual(rows[0]["key"], "ilka_sporemother")
                self.assertTrue(any(m["role"] == "unique" for m in
                                    detail_rows(mud, run, "mob", True)))
                run = self.start(staff, mud, "fungal", miss)
                self.assertEqual(detail_rows(mud, run, "unique", True), [])
                staff.must(f"dungeon close {run}", "closed")
                staff.must("dungeon tune set uniques chance 101", "Refused")
                staff.must("dungeon tune set uniques every 0", "Refused")

                # Every floor at 100: a different one each floor until the
                # theme's three are met; never one twice.
                staff.must("dungeon tune set floors normal 4", "Tuning now")
                staff.must("dungeon tune set uniques chance 100", "Tuning now")
                staff.must("dungeon tune set uniques max 5", "Tuning now")
                run = self.start(staff, mud, "forge", 4242)
                for floor in range(3):
                    stat = staff.must(f"dungeon stat {run}", "Run #")
                    stairs = re.findall(r"stairs (\d+)\)", stat)[-1]
                    staff.sync(f"goto {stairs}")
                    staff.must("dungeon clear all", "slain")
                    advance(staff, ticks=1)
                    staff.sync("down")
                    self.assertGreaterEqual(room_of(staff, "Zmtustaff"), LO)
                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")
                rows = detail_rows(mud, run, "unique", True)
                self.assertEqual([r["floor"] for r in rows], ["1", "2", "3"], rows)
                self.assertEqual(sorted(r["entry"] for r in rows), ["0", "1", "2"])
                self.assertEqual([r["met"] for r in rows], ["1", "2", "3"])
                staff.must("dungeon tune set floors normal 1", "Tuning now")

                # Each kind of signature, every 3 rounds of a fight, and the
                # kill: a guardian's drop for the member, the stair still shut.
                serial = None
                for theme, entry, kind in (("fungal", 0, "burst:gas"),
                                           ("fungal", 1, "spell:blindness"),
                                           ("fungal", 2, "drain"), ("forge", 0, "frenzy")):
                    run = self.start(staff, mud, theme, seed_for(0, 100, 3, entry), level=45)
                    stat = staff.must(f"dungeon stat {run}", "Run #")
                    self.assertIn(f"({kind}) in room", stat)
                    room = int(re.search(r"Unique: .* in room (\d+)", stat).group(1))
                    staff.sync(f"goto {room}")
                    staff.must("dungeon clear", "slain")          # the floor's own first
                    staff.must("set char zmtumort hp 30000", "Hit Points")
                    staff.must("restore zmtumort", "restored.")
                    staff.must("set char unique hp 200000", "Hit Points")
                    staff.must("restore unique", "restored.")
                    staff.must(f"transfer zmtumort {room}", "")
                    mark = len(mort.transcript)
                    mort.sync("kill unique")
                    advance(staff, rounds=9)
                    heard = mort.heard(mark)
                    self.assertIn("9 rounds fought", staff.must(f"dungeon stat {run}", "Run #"))
                    line = [u[4] for u in theme_entries(theme, "#UNIQUES")][entry]
                    words = line.split("$n", 1)[1].split("$N")[0].split("!")[0].strip()
                    self.assertIn(words.split(",")[0], heard, kind)
                    staff.must("set char unique hp 1", "Hit Points")
                    staff.must("restore unique", "restored.")
                    for _ in range(10):
                        if "slain or gone" in staff.must(f"dungeon stat {run}", "Run #"):
                            break
                        advance(staff, rounds=1)
                    advance(staff, ticks=1)
                    used = detail_rows(mud, run, "unique-ability", True)
                    self.assertEqual([u["round"] for u in used][:3], ["3", "6", "9"], (kind, used))
                    self.assertTrue(all(u["ability"] == kind for u in used), used)
                    if kind.startswith("burst") or kind == "drain":
                        self.assertTrue(all(int(u["amount"]) > 0 for u in used), used)
                    if kind == "frenzy":
                        self.assertTrue(all(u["amount"] == "2" for u in used[:3]), used)
                    kills = detail_rows(mud, run, "kill", True)
                    self.assertTrue(kills and kills[-1]["role"] == "unique", kills)
                    serial = kills[-1]["killer"]
                    # A guardian's drop for each member inside: the run is the
                    # staff's own test run (the mortal is only its visitor).
                    loot = [r for r in detail_rows(mud, run, "loot", True)
                            if r["source"] == "mini"]
                    self.assertEqual(len(loot), 1, loot)
                    self.assertNotEqual(loot[0]["owner"], serial)
                    stat = staff.must(f"dungeon stat {run}", "Run #")
                    self.assertIn("guardian alive", stat)
                    mort.sync("flee")
                    staff.sync(f"goto {HALL}")
                    staff.must(f"dungeon close {run}", "closed")
                    mort.sync("")
                self.assertNotEqual(serial, "0")


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveAchievementTests(unittest.TestCase):
    def test_each_new_theme_and_all_ten(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zmtcstaff", Levl=70, Room=HALL)
            make(mud, "Zmtcwin", Levl=20, Room=HALL, Wimpy=0)
            make(mud, "Zmtcvet", Levl=20, Room=HALL)
            # A veteran who earned theme-all with phase 2a's five keeps it.
            path = mud.player_dir / "Zmtcvet"
            lines = path.read_text(encoding="latin-1").split("\n")
            end = next(i for i, l in enumerate(lines) if l.strip() == "End")
            lines[end:end] = ["Achv theme-%s 1764000000" % k for k in OLD] \
                + ["Achv theme-all 1764000000"]
            path.write_text("\n".join(lines), encoding="latin-1", newline="")
            with mud.connect() as staff, mud.connect() as me, mud.connect() as vet:
                login(staff, "Zmtcstaff", PW)
                login(me, "Zmtcwin", PW)
                login(vet, "Zmtcvet", PW)
                shown = vet.must("achievements every dark place", "Every Dark Place")
                self.assertNotRegex(shown, r"Every Dark Place[^\n]*\d+/10")
                vet.sync("save")
                self.assertIn("Achv theme-all ", path.read_text(encoding="latin-1"))
                staff.must("dungeon on", "OPEN")
                for line in ("timers start_cooldown 0", "floors normal 1",
                             "boss.affixes count 0 0 0", "uniques chance 0"):
                    staff.must("dungeon tune set " + line, "Tuning now")
                staff.must("set char zmtcwin hp 30000", "Hit Points")
                staff.must("set char zmtcwin hitroll 100", "")
                staff.must("set char zmtcwin damroll 50", "")
                for i, theme in enumerate(ALL):
                    staff.must(f"dungeon theme {theme}", "next run")
                    staff.must("restore zmtcwin", "restored.")
                    me.must("dungeon start", "Mind the stairs")
                    run = last_run(staff)
                    stairs = int(re.search(r"stairs (\d+)\)",
                                           staff.must(f"dungeon stat {run}", "Run #")).group(1))
                    staff.sync(f"goto {stairs}")
                    staff.must("set char boss hp 1", "Hit Points")
                    staff.must("restore boss", "restored.")
                    staff.must("set char boss ac 2000", "armour set to 2000")
                    staff.must(f"transfer zmtcwin {stairs}", "")
                    staff.sync(f"goto {HALL}")
                    me.heard(len(me.transcript))
                    mark = len(me.transcript)
                    me.sync("kill boss")
                    want = TITLES.get(theme, "ACHIEVEMENT EARNED")
                    for _ in range(20):
                        if want in me.heard(mark) and "ACHIEVEMENT EARNED" in me.heard(mark):
                            break
                        advance(staff, rounds=1)
                    heard = me.heard(mark)
                    self.assertIn("ACHIEVEMENT EARNED", heard, theme)
                    self.assertIn(want, heard, theme)
                    if i == len(ALL) - 1:
                        self.assertIn("Every Dark Place", heard)
                    else:
                        self.assertNotIn("Every Dark Place", heard)
                    me.must("dungeon leave", "")
                    self.assertEqual(room_of(staff, "Zmtcwin"), HALL)
                    starts = [r for r in summary_rows(mud, "start") if f"\trun={run}\t" in r]
                    self.assertTrue(starts and f"theme={theme}" in starts[0], starts)
                # The veteran still has it, and a new theme counts toward
                # nothing taken away.
                self.assertIn("Every Dark Place", vet.must("achievements every dark place",
                                                           "Every Dark Place"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveJournalTests(unittest.TestCase):
    def test_runs_of_old_and_new_themes_close_after_a_crash(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zmtjmort", Levl=20, Room=HALL)
            mud._stop()
            (mud.root / "area" / "dungeon_runs.txt").write_text(
                "next 60\nopen 51 1700000000 1234 0 20 4 111\n"
                "open 52 1700000000 5678 0 30 5 222\nmode 52 hard cave\n"
                "open 53 1700000000 9012 0 30 4 333\nmode 53 normal void\n")
            mud.restart()
            ends = summary_rows(mud, "end")
            for run, text in (("51", "reason=crash seed=1234"),
                              ("52", "reason=crash mode=hard theme=cave seed=5678"),
                              ("53", "reason=crash mode=normal theme=void seed=9012")):
                mine = [r for r in ends if f"\trun={run}\t" in r]
                self.assertEqual(len(mine), 1, ends)
                self.assertIn(text, mine[0])
            self.assertIn("3 runs open at the last stop closed as a crash", mud.server_output())


if __name__ == "__main__":
    unittest.main()
