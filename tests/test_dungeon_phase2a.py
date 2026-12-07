"""Dungeons phase 2a (wiki/dungeon-design.md, sections 1-2 and 12; the agent
notes, "Dungeons phase 2a"): Hard mode, four more themes, boss affixes and
party scaling.

The arithmetic -- every theme's floors reachable and worded across 1,000
seeds in Normal and Hard, the theme draw, the affix roll, party scaling at
1, 2 and 4 with its caps, gear and Hard on top, and the new tuning keys'
checks -- is tests/test_dungeon_rules.c's, run here as well. The data
tests hold each theme to its own creatures (a Python copy of the game's
choice, as test_dungeon_review's crypt_looks). The live tests boot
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

from live_mud import LiveMud, advance, create_character, login, patch_player_file, \
    room_of, skip_reason

ROOT = Path(__file__).resolve().parents[1]
CC = os.environ.get("CC", "cc").split()[-1]
SKIP = skip_reason()
PW = "Zphase2a12"
HALL = 39800
LO, HI = 40000, 59999
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
# Five more themes (tests/test_dungeon_themes_more.py) joined phase 2a's five.
THEMES = ("bandit", "cave", "crypt", "drowned", "ember", "forge", "frost", "fungal", "jungle",
          "void")
AFFIXES = ("strong", "stoneskin", "fire", "vampiric", "summoner", "frenzied")
# Words a theme's creatures must never show (looks that once slipped in, or
# would: "the giant snail" for a cave giant, a star for a fire creature).
ODD = {
    "cave": ("snail", "hornet", "wasp", "harmless", "polar", "scorched", " of "),
    "crypt": ("tree", "car alarm", "beetle", "crab", "witch", "tentacle", " of "),
    "drowned": ("tree", "dragon", " of "),
    "ember": ("supergiant", "polar", "ice", " of "),
    "frost": ("snail", "hornet", "scorched", "zombie", "manticore", "fire", " of "),
    "fungal": ("polar", "scorched", "ice ", "tree", " of "),
    "forge": ("snail", "vampire", "smurf", "nanny", " of "),
    "jungle": ("polar", "fire newt", "ice ", "kitten", " of "),
    "bandit": ("cityguard", "palace", "student", " of "),
    "void": ("forest", "swamp", "blizzard", " of "),
}


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 2]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def theme_lists(key: str) -> dict[str, list[str]]:
    text = (ROOT / "area" / "dungeon" / "themes" / f"{key}.dat").read_text(encoding="latin-1")
    lists: dict[str, list[str]] = {}
    into = None
    for line in text.splitlines():
        line = line.rstrip()
        if not line or line.startswith("# "):
            continue
        if line.startswith("#"):
            into = line
            lists.setdefault(into, [])
            continue
        if into in ("#RACES", "#KINDS", "#NOT"):
            lists[into].extend(line.lower().split())
        elif into is not None:
            lists[into].append(line)
    return lists


def world_mobs() -> dict[int, tuple[str, str, str]]:
    """vnum -> (file, short description, race), from every area file."""
    mobs: dict[int, tuple[str, str, str]] = {}
    for path in (ROOT / "area").glob("*.are"):
        # A seasonal or archived copy shares its town's numbers; the game's
        # creature is the town's ("a dwarven guard" in limbo.are, never
        # limbo_halloween.are's vampire; five more themes).
        if "_halloween" in path.name or "_xmas" in path.name or "old.are" in path.name \
                or path.name == "savedTrinidad.are":
            continue
        text = path.read_text(encoding="latin-1")
        start = text.find("#MOBILES")
        if start < 0:
            continue
        section = text[start + 8:text.find("\n#0", start)]
        for block in re.split(r"\n#(?=\d)", section)[1:]:
            m = re.match(r"(\d+)\n", block)
            if not m:
                continue
            parts = block[m.end():].split("~")
            if len(parts) >= 5:
                mobs[int(m.group(1))] = (path.name, parts[1].strip(), parts[4].strip().lower())
    return mobs


_MOBS: dict[int, tuple[str, str, str]] | None = None


def theme_looks(key: str) -> dict[int, str]:
    """dungeon_pool_build's choice for one theme, in Python: bestiary
    creatures of its races and kinds, none of its #NOT words, no one in
    particular, no Hyrule, holidays, seasonal or archived copies."""
    global _MOBS
    if _MOBS is None:
        _MOBS = world_mobs()
    lists = theme_lists(key)
    races = {r.replace("_", " ") for r in lists["#RACES"]}
    kinds, nots = set(lists.get("#KINDS", [])), set(lists.get("#NOT", []))
    looks, skip = {}, True
    for line in (ROOT / "area" / "bestiary.dat").read_text(encoding="latin-1").splitlines():
        f = line.split("\t")
        if f[0] == "area":
            name = f[1]
            skip = (name.startswith("hyrule") or "_halloween" in name or "_xmas" in name
                    or "old.are" in name or name == "savedTrinidad.are")
            continue
        if f[0] == "holiday":
            skip = True
            continue
        if skip or f[0] != "mob" or int(f[1]) not in _MOBS:
            continue
        _, short, race = _MOBS[int(f[1])]
        if not re.match(r"(a|an|the|some) ", short, re.I) or race not in races or " of " in short:
            continue
        words = {w.lower() for w in re.findall(r"[A-Za-z]+", short)}
        if words & nots:
            continue
        if not kinds or words & kinds:
            looks[int(f[1])] = short
    return looks


def detail_rows(mud, run: str, kind: str, test: bool) -> list[dict[str, str]]:
    folder = mud.root / "log" / "dungeons" / ("test" if test else "")
    rows = []
    for path in folder.glob(f"*-{run}.tsv"):
        for line in path.read_text(encoding="latin-1").splitlines():
            f = line.split("\t")
            if len(f) >= 3 and f[1] == kind:
                rows.append(dict(kv.split("=", 1) for kv in f[2].split(" ") if "=" in kv))
    return rows


def last_run(staff) -> str:
    return re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]


def summary_rows(mud, kind: str) -> list[str]:
    path = mud.root / "log" / "dungeons.tsv"
    if not path.exists():
        return []
    return [line for line in path.read_text(encoding="latin-1").splitlines()
            if line.split("\t")[1:2] == [kind]]


@unittest.skipIf(shutil.which(CC) is None, "no C compiler")
class RulesHarnessTests(unittest.TestCase):
    def test_phase2a_arithmetic(self) -> None:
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
                     "each theme drawn about a fifth of the time, the same for a seed",
                     "a weight of 0 never comes up",
                     "a look fits by #KINDS, never by #NOT or a name",
                     "a theme missing a section or a feature is refused",
                     "one affix below 20, two from 20, three from 40",
                     "boss affixes roll distinct, as many as the level gives, all six about evenly",
                     "a seed rolls the same affixes",
                     "a weight of 0 never rolls: fewer when fewer are weighted",
                     "party scaling at 1, 2 and 4", "party scaling held under party.cap",
                     "party scaling composed with gear scaling and Hard mode",
                     "phase 2a's bad keys are refused", "phase 2a's keys in range are kept",
                     "themes with every weight 0 are refused", "a missing themes row is refused",
                     "an older overrides file still lays over",
                     "the built-in fallback is the shipped file"):
            self.assertIn("ok " + name, run.stdout)


class DataTests(unittest.TestCase):
    def test_every_theme_file_and_the_themes_row(self) -> None:
        files = sorted(p.stem for p in (ROOT / "area" / "dungeon" / "themes").glob("*.dat"))
        self.assertEqual(tuple(files), THEMES)
        tuning = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        row = re.search(r"^themes\s+(.*)$", tuning, re.M).group(1).split()
        self.assertEqual(sorted(row[0::2]), list(THEMES))
        self.assertTrue(all(float(w) > 0 for w in row[1::2]))
        table = src("const.c").split("race_table	[]		=", 1)[1].split("pc_race_table", 1)[0]
        known = set(re.findall(r'^\s*"([a-z ]+)",\s*(?:true|false)', table, re.M))
        for key in THEMES:
            lists = theme_lists(key)
            # Five more themes: #BOSSES took #BOSSNAME and #EPITHET's place.
            for section in ("#NAMES", "#OPEN", "#DETAIL", "#RACES", "#KINDS", "#BOSSES",
                            "#POSE", "#FEATURES"):
                self.assertTrue(lists.get(section), (key, section))
            kinds = {line.split("|")[0] for line in lists["#FEATURES"]}
            self.assertEqual(kinds, {"entry", "stairs", "guard", "boss", "vault", "shrine",
                                     "trap"}, key)
            self.assertIn("(DUNGEON SHRINE)", [l for l in lists["#FEATURES"]
                                               if l.startswith("shrine|")][0])
            # Each race is one race_table has ("unique" would take every
            # creature whose race the table lacks).
            races = {r.replace("_", " ") for r in lists["#RACES"]}
            self.assertEqual(races - known, set(), key)
            self.assertNotIn("unique", races)
            for name in lists["#NAMES"]:
                self.assertLess(len(name), 40, name)

    def test_each_theme_looks_like_itself(self) -> None:
        for key in THEMES:
            looks = theme_looks(key)
            shorts = " | ".join(s.lower() for s in looks.values())
            self.assertGreaterEqual(len(looks), 20, (key, shorts))
            for odd in ODD[key]:
                self.assertNotIn(odd, shorts, key)
        # The looks reach from the lowest floors to heroes' in every theme.
        levels = {}
        for path in (ROOT / "area").glob("*.are"):
            text = path.read_text(encoding="latin-1")
            # Mobiles only: a room or object of the same number is no level
            # (five more themes: the fungal Dwarven Miner, 50, read as 40).
            if "#MOBILES" not in text:
                continue
            text = text[text.index("#MOBILES"):text.find("\n#0", text.index("#MOBILES"))]
            for m in re.finditer(r"^#(\d+)\n[^~]*~[^~]*~[^~]*~[^~]*~[^~]*~\n[^\n]*\n(-?\d+) ",
                                 text, re.M):
                levels[int(m.group(1))] = int(m.group(2))
        for key in THEMES:
            mine = [levels[v] for v in theme_looks(key) if v in levels]
            self.assertLessEqual(min(mine), 10, key)
            self.assertGreaterEqual(max(mine), 45, key)


class SourceTests(unittest.TestCase):
    def test_hooks(self) -> None:
        fight = src("fight.c")
        self.assertIn("dungeon_boss_round( ch );", body(fight, "void violence_update( void )"))
        raw = body(fight, "static void raw_kill_internal(")
        self.assertIn("!bypass_hyrule_ganon && dungeon_boss_cheats_death( ch, victim )", raw)
        self.assertLess(raw.index("dungeon_boss_cheats_death"), raw.index("dungeon_death( victim"))
        loot = body(src("dungeon_loot.c"), "static int dl_roll_quality(")
        self.assertIn("dungeon_run_hard( dl_ctx_run )", loot)
        self.assertIn('"hard_legendary"', loot)
        dungeon = src("dungeon.c")
        # A summoner's add pays nothing and drops nothing.
        self.assertIn("role == DROLE_ADD", body(dungeon, "bool dungeon_award_kill("))
        self.assertIn("role == DROLE_TRASH && receiver", body(dungeon, "void dungeon_death("))
        # The best Normal clear is a Normal one; the crypt's event the crypt's.
        complete = body(dungeon, "static void dungeon_complete(")
        self.assertIn("!run->test && !run->hard", complete)
        self.assertIn('"crypt"', complete)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveThemeTests(unittest.TestCase):
    def test_each_theme_live(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpbtstaff", Levl=70, Room=HALL)
            boot = (mud.root / "server-output.log").read_text(encoding="latin-1")
            line = re.search(r"dungeon_boot: (\d+) themes: (.*)\.", boot)
            self.assertTrue(line, boot[-2000:])
            self.assertEqual(int(line.group(1)), len(THEMES))
            counts = dict((k, int(n)) for k, n in re.findall(r"(\w+) (\d+)", line.group(2)))
            for key in THEMES:
                self.assertEqual(counts[key], len(theme_looks(key)), key)
            total = re.search(r"dungeon_boot: tuning \S+ \([0-9a-f]+\), (\d+) looks", boot)
            self.assertEqual(int(total.group(1)), sum(counts.values()))
            with mud.connect() as staff:
                login(staff, "Zpbtstaff", PW)
                listing = staff.must("dungeon theme", "looks")
                for key in THEMES:
                    self.assertRegex(listing, r"%s\s+\d+ looks, weight 1" % key)
                staff.must("dungeon theme nowhere", "No such theme")
                for key in THEMES:
                    lists = theme_lists(key)
                    looks = theme_looks(key)
                    staff.must(f"dungeon theme {key}", "next run started is a " + key)
                    staff.must("dungeon start test 35", "Mind the stairs")
                    run = last_run(staff)
                    stat = staff.must(f"dungeon stat {run}", "Run #")
                    self.assertIn(f"Theme {key}, Normal mode, 4 floors", stat)
                    name = re.search(r"Run #\d+, (.+?) \[test\]", stat).group(1)
                    self.assertIn(name, lists["#NAMES"])
                    # The entry room is the theme's.
                    entry_title = [l.split("|")[1] for l in lists["#FEATURES"]
                                   if l.startswith("entry|")][0]
                    self.assertIn(entry_title, staff.sync("look"))
                    staff.must(f"dungeon close {run}", "closed")
                    mobs = detail_rows(mud, run, "mob", True)
                    self.assertGreaterEqual(len(mobs), 15, key)
                    strays = [m for m in mobs if int(m["look"]) not in looks]
                    self.assertEqual(strays, [], key)
                    start = detail_rows(mud, run, "run", True)[0]
                    self.assertEqual(start["theme"], key)
                    self.assertEqual(start["mode"], "normal")
                # Without DUNGEON THEME, the seed draws one, and the same seed
                # the same one.
                seen = []
                for _ in range(2):
                    staff.must("dungeon seed 777", "seed 777")
                    staff.must("dungeon start test 20", "Mind the stairs")
                    run = last_run(staff)
                    seen.append(re.search(r"Theme (\w+),", staff.must(f"dungeon stat {run}",
                                                                       "Run #")).group(1))
                    staff.must(f"dungeon close {run}", "closed")
                self.assertEqual(seen[0], seen[1])
                self.assertIn(seen[0], THEMES)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveHardModeTests(unittest.TestCase):
    def test_hard_mode(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpbhstaff", Levl=70, Room=HALL)
            make(mud, "Zpbhnew", Levl=30, Room=HALL)
            # A Normal clear on record (pcdata: run cooldown qp-day qp-today best).
            make(mud, "Zpbhvet", Levl=30, Room=HALL, Dungeon="0 0 0 0 1500")
            with mud.connect() as staff, mud.connect() as new, mud.connect() as vet:
                login(staff, "Zpbhstaff", PW)
                login(new, "Zpbhnew", PW)
                login(vet, "Zpbhvet", PW)
                vet.must("dungeon start hard", "The dungeons are not open yet.")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                self.assertIn("after your first Normal clear", new.must("dungeon", "dungeon"))
                self.assertIn("Hard mode is open to you", vet.must("dungeon", "Best Normal"))
                new.must("dungeon start hard", "Zpbhnew has not cleared a Normal dungeon yet")
                self.assertEqual(room_of(staff, "Zpbhnew"), HALL)
                new.must("dungeon start sideways", "DUNGEON START, DUNGEON START HARD, or DUNGEON START NIGHTMARE")

                new.must("follow zpbhvet", "")
                vet.must("group zpbhnew", "")
                new.sync("west")
                self.assertNotEqual(room_of(staff, "Zpbhnew"), HALL)
                vet.must("dungeon start hard", "a hard one: five floors")
                new.sync("east")
                new.must("dungeon join zpbhvet", "Hard mode opens to you after your first")
                self.assertGreaterEqual(room_of(staff, "Zpbhvet"), LO)
                run = last_run(staff)
                stat = staff.must(f"dungeon stat {run}", "Run #")
                self.assertRegex(stat, r"Theme \w+, Hard mode, 5 floors")
                left = int(re.search(r"(\d+) s left", stat).group(1))
                self.assertGreater(left, 130 * 60)        # 140 minutes, not 120
                self.assertIn("[hard]", staff.must("dungeon list", "Dungeons are"))
                self.assertIn("(Hard)", vet.must("dungeon", "floor 1 of 5"))
                staff.sync(f"goto {HALL}")
                self.assertRegex(staff.sync("where"), r"Zpbhvet\s+in a dungeon \(.+, Hard, floor 1\)")
                # A Hard run is only for those it is open to: grouped with
                # the starter but out of the hall when it began, Zpbhnew may
                # not JOIN it.
                # Its creatures stand three levels up; the floor's level, and
                # so every reward, is the party's.
                advance(staff, ticks=1)
                gen = detail_rows(mud, run, "floor-gen", False)[0]
                self.assertEqual(gen["level"], "30")
                self.assertEqual(gen["foe_level"], "33")
                self.assertEqual(gen["mode"], "hard")
                # Hard alone: 1.1 hit points, not 1.4 (DSCALE_HARD_SOLO_HP, Dec 7, 2026).
                self.assertEqual(gen["boss_hp_mult"], "1.100")
                mobs = detail_rows(mud, run, "mob", False)
                for m in mobs:
                    level = int(m["level"])
                    if m["role"] == "trash":
                        self.assertTrue(29 <= level <= 33, m)
                        self.assertEqual(m["hp_mult"], "1.100")
                    else:
                        self.assertEqual(level, 33, m)
                start = [r for r in summary_rows(mud, "start") if f"run={run}\t" in r + "\t"]
                self.assertTrue(start and "mode=hard" in start[0], start)
                journal = (mud.root / "area" / "dungeon_runs.txt").read_text()
                self.assertRegex(journal, r"mode %s hard \w+" % run)
                staff.must(f"dungeon close {run}", "closed")
                end = [r for r in summary_rows(mud, "end") if f"run={run}\t" in r + "\t"]
                self.assertTrue(end and "mode=hard" in end[0], end)
                # A Hard clear is never the best Normal clear (source test);
                # staff may run a Hard test run at any level.
                staff.must("dungeon start test hard 12", "a hard one")
                run = last_run(staff)
                self.assertIn("Hard mode, 5 floors", staff.must(f"dungeon stat {run}", "Run #"))
                staff.must(f"dungeon close {run}", "closed")


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveBossAffixTests(unittest.TestCase):
    def boss_run(self, staff, mud, level: int, theme: str = "crypt") -> tuple[str, dict]:
        staff.must(f"dungeon theme {theme}", "next run")
        staff.must("dungeon seed 4242", "seed 4242")
        staff.must(f"dungeon start test {level}", "Mind the stairs")
        run = last_run(staff)
        staff.must(f"dungeon close {run}", "closed")
        boss = [m for m in detail_rows(mud, run, "mob", True) if m["role"] == "boss"]
        self.assertEqual(len(boss), 1)
        return run, boss[0]

    def test_affixes_roll_within_tuning_and_apply(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpbastaff", Levl=70, Room=HALL)
            make(mud, "Zpbamort", Levl=45, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
            with mud.connect() as staff, mud.connect() as mort:
                login(staff, "Zpbastaff", PW)
                login(mort, "Zpbamort", PW)
                # One floor: the boss is made with the first.
                staff.must("dungeon tune set floors normal 1", "Tuning now")
                for level, count in ((10, 1), (25, 2), (45, 3)):
                    run, boss = self.boss_run(staff, mud, level)
                    rolled = boss["affixes"].split(",")
                    self.assertEqual(len(rolled), count, boss)
                    self.assertEqual(len(set(rolled)), count)
                    self.assertTrue(set(rolled) <= set(AFFIXES), rolled)
                    row = detail_rows(mud, run, "boss-affixes", True)[0]
                    self.assertEqual(row["affixes"], boss["affixes"])

                # Extra Strong: the same boss, a third harder hitting.
                for a in AFFIXES:
                    staff.must(f"dungeon tune set boss.affix.weight {a} 0", "Tuning now")
                staff.must("dungeon tune set boss.affix.weight strong 1", "Tuning now")
                _, strong = self.boss_run(staff, mud, 15)
                self.assertEqual(strong["affixes"], "strong")
                staff.must("dungeon tune set boss.affixes count 0 0 0", "Tuning now")
                _, plain = self.boss_run(staff, mud, 15)
                self.assertEqual(plain["affixes"], "-")
                self.assertAlmostEqual(int(strong["dmg"]) / int(plain["dmg"]), 1.3, delta=0.05)
                self.assertEqual(strong["hp"], plain["hp"])

                # Stoneskin: weapons a third less, armour up.
                staff.must("dungeon tune set boss.affixes count 1 2 3", "Tuning now")
                staff.must("dungeon tune set boss.affix.weight strong 0", "Tuning now")
                staff.must("dungeon tune set boss.affix.weight stoneskin 1", "Tuning now")
                staff.must("dungeon start test 15", "Mind the stairs")
                run = last_run(staff)
                stairs = int(re.search(r"stairs (\d+)\)", staff.must(f"dungeon stat {run}",
                                                                      "Run #")).group(1))
                self.assertIn("Below waits", staff.must("dungeon", "Below waits"))
                self.assertIn("Stoneskin", staff.must("dungeon", "Below waits"))
                staff.sync(f"goto {stairs}")
                self.assertIn("Resist: weapon", staff.must("stat mob boss", "Resist"))
                staff.must(f"dungeon close {run}", "closed")

                # The four that act in the fight: a mortal's run, its boss
                # fought for a dozen rounds. Hard: a Normal boss has one
                # affix at most (Dec 6, 2026).
                for a in ("stoneskin", "fire", "vampiric", "summoner", "frenzied"):
                    staff.must(f"dungeon tune set boss.affix.weight {a} "
                               f"{0 if a == 'stoneskin' else 1}", "Tuning now")
                staff.must("dungeon tune set boss.affixes count 1 2 4", "Tuning now")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set floors hard 1", "Tuning now")
                staff.must("dungeon theme ember", "next run")
                said = mort.must("dungeon start hard", "Mind the stairs")
                self.assertRegex(said, r"waits on this floor: .*Fire Enchanted")
                run = last_run(staff)
                staff.must(f"dungeon goto {run}", "")
                staff.must("dungeon clear", "slain")      # the floor's own, first
                stat = staff.must(f"dungeon stat {run}", "Run #")
                self.assertRegex(stat, r"affixes: (Fire Enchanted|Vampiric|Summoner|Frenzied)"
                                       r"(, (Fire Enchanted|Vampiric|Summoner|Frenzied)){3}\)")
                stairs = int(re.search(r"stairs (\d+)\)", stat).group(1))
                staff.must("set char zpbamort hp 30000", "Hit Points")
                staff.must("restore zpbamort", "restored.")
                staff.must(f"transfer zpbamort {stairs}", "")
                staff.sync(f"goto {stairs}")
                staff.must("set char boss hp 200000", "Hit Points")      # it outlasts the test
                staff.must("restore boss", "restored.")
                mort.heard(len(mort.transcript))
                mark = len(mort.transcript)
                mort.sync("kill boss")
                advance(staff, rounds=12)
                heard = mort.heard(mark)
                self.assertIn("flame rolls out across the chamber", heard)
                self.assertIn("answers from the dark", heard)
                advance(staff, ticks=1)
                rows = detail_rows(mud, run, "affix", False)
                used = {r["affix"] for r in rows}
                self.assertEqual(used, {"fire", "vampiric", "summoner", "frenzied"}, rows)
                fire = [r for r in rows if r["affix"] == "fire"]
                self.assertTrue(all(int(r["n"]) >= 1 for r in fire), fire)
                self.assertEqual(len(fire), 4)                # every 3 rounds of 12
                summons = [r for r in rows if r["affix"] == "summoner"]
                self.assertEqual([int(r["n"]) for r in summons], [1, 2, 3])
                adds = [m for m in detail_rows(mud, run, "mob", False) if m["role"] == "add"]
                self.assertEqual(len(adds), 3)
                drains = [r for r in rows if r["affix"] == "vampiric"]
                self.assertTrue(any(int(r["n"]) > 0 for r in drains), drains)
                # An add drops nothing: slain, no loot row comes of it.
                loot_before = len(detail_rows(mud, run, "loot", False))
                mort.sync("flee")
                staff.must("dungeon clear", "3 slain")
                advance(staff, ticks=1)
                kills = [k for k in detail_rows(mud, run, "kill", False) if k["role"] == "add"]
                self.assertEqual(len(kills), 3)
                self.assertEqual(len(detail_rows(mud, run, "loot", False)), loot_before)
                staff.must(f"dungeon close {run}", "closed")


@unittest.skipIf(SKIP is not None, SKIP or "")
class LivePartyScalingTests(unittest.TestCase):
    def test_party_of_one_two_and_four(self) -> None:
        names = ["Zpbpone", "Zpbptwo", "Zpbpthree", "Zpbpfour"]
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpbpstaff", Levl=70, Room=HALL)
            for name in names:
                make(mud, name, Levl=20, Room=HALL, Dungeon="0 0 0 0 1500")
            with mud.connect() as staff:
                login(staff, "Zpbpstaff", PW)
                clients = [mud.connect() for _ in names]
                try:
                    for c, name in zip(clients, names):
                        login(c, name, PW)
                    staff.must("dungeon on", "OPEN")
                    staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                    staff.must("dungeon tune set floors normal 1", "Tuning now")
                    leader = clients[0]

                    def run_with(n: int, hard: bool = False) -> tuple[dict, list[dict]]:
                        for c, name in zip(clients[1:n], names[1:n]):
                            c.must("follow zpbpone", "")
                            leader.must(f"group {name.lower()}", "")
                        staff.must("dungeon theme cave", "next run")
                        leader.must("dungeon start" + (" hard" if hard else ""), "Mind the stairs")
                        run = last_run(staff)
                        stat = staff.must(f"dungeon stat {run}", "Run #")
                        for name in names[:n]:
                            self.assertIn(name.capitalize(), stat)
                        staff.must(f"dungeon close {run}", "closed")
                        for c in clients:
                            c.sync("follow self")
                        return (detail_rows(mud, run, "floor-gen", False)[0],
                                detail_rows(mud, run, "mob", False))

                    gen1, mobs1 = run_with(1)
                    gen2, mobs2 = run_with(2)
                    gen4, mobs4 = run_with(4)
                    self.assertEqual([g["party"] for g in (gen1, gen2, gen4)], ["1", "2", "4"])
                    self.assertEqual((gen1["boss_hp_mult"], gen1["boss_dmg_mult"]),
                                     ("1.000", "1.000"))
                    self.assertEqual((gen2["boss_hp_mult"], gen2["boss_dmg_mult"]),
                                     ("1.600", "1.100"))
                    self.assertEqual((gen4["boss_hp_mult"], gen4["boss_dmg_mult"]),
                                     ("2.800", "1.300"))
                    # The creatures carry it: trash at +40% a member, more of
                    # them for four (one more a room for every two extra).
                    for mobs, hp in ((mobs1, "1.000"), (mobs2, "1.400"), (mobs4, "2.200")):
                        trash = [m for m in mobs if m["role"] == "trash"]
                        self.assertTrue(trash and all(m["hp_mult"] == hp for m in trash), hp)
                    self.assertGreater(len([m for m in mobs4 if m["role"] == "trash"]),
                                       len([m for m in mobs1 if m["role"] == "trash"]))
                    # Composed with gear scaling (naked: g 0, no more) ...
                    self.assertEqual(gen4["g"], "0.000")
                    self.assertEqual(gen4["hp_scale"], "1.000")
                    # ... held under party.cap ...
                    staff.must("dungeon tune set party.cap hp 2.5", "Tuning now")
                    staff.must("dungeon tune set party.cap dmg 1.2", "Tuning now")
                    gen4c, _ = run_with(4)
                    self.assertEqual((gen4c["boss_hp_mult"], gen4c["boss_dmg_mult"]),
                                     ("2.500", "1.200"))
                    # ... and with Hard mode's hit points on top.
                    gen2h, _ = run_with(2, hard=True)
                    self.assertEqual(gen2h["boss_hp_mult"], "2.240")   # 1.6 x 1.4
                    # The tuning refuses what it cannot hold.
                    staff.must("dungeon tune set party.cap hp 0.5", "Refused")
                    staff.must("dungeon tune set party.dmg boss inf", "Refused")
                    staff.must("dungeon tune set themes cave 0", "Tuning now")
                    staff.must("dungeon tune set affix.fire every 0", "Refused")
                finally:
                    for c in clients:
                        c.close()


class AchievementRowTests(unittest.TestCase):
    def test_the_designs_rows(self) -> None:
        # Section 8: theme-<name> x5 at 10, theme-all 30, hard-first 20,
        # hard-10 40, solo-hard 50, fast-hard 35.
        ach = src("achievements.c")
        for key, title, points in (("theme-crypt", "Crypt Cleared", 10),
                                   ("theme-cave", "Cave Cleared", 10),
                                   ("theme-frost", "Frozen Deep Cleared", 10),
                                   ("theme-ember", "Ember Deep Cleared", 10),
                                   ("theme-drowned", "Drowned Temple Cleared", 10),
                                   ("theme-all", "Every Dark Place", 30),
                                   ("hard-first", "Harder Still", 20),
                                   ("hard-10", "Glutton for Punishment", 40),
                                   ("solo-hard", "Nobody Needed", 50),
                                   ("fast-hard", "Through Like Fire", 35)):
            row = re.search(r'\{ "%s", "%s", "[^"]+", ACH_CAT_DUNGEON, (\d+),' % (key, title), ach)
            self.assertTrue(row, key)
            self.assertEqual(int(row.group(1)), points, key)
        self.assertRegex(ach, r'cohort_dungeon_themes\[\] =\s*\{\s*"theme-crypt", "theme-cave", '
                              r'"theme-frost", "theme-ember", "theme-drowned",\s*"theme-fungal"')
        complete = body(src("dungeon.c"), "static void dungeon_complete(")
        self.assertIn("secs < 30 * 60 && !run->hard", complete)
        self.assertIn("secs < 40 * 60", complete)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveAchievementTests(unittest.TestCase):
    def test_every_theme_and_hard_mode_fire(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpbcstaff", Levl=70, Room=HALL)
            make(mud, "Zpbcwin", Levl=20, Room=HALL, Wimpy=0)
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zpbcstaff", PW)
                login(me, "Zpbcwin", PW)
                staff.must("dungeon on", "OPEN")
                for line in ("timers start_cooldown 0", "floors normal 1", "floors hard 1",
                             "boss.affixes count 0 0 0"):
                    staff.must("dungeon tune set " + line, "Tuning now")
                staff.must("set char zpbcwin hp 30000", "Hit Points")
                staff.must("set char zpbcwin hitroll 100", "")
                staff.must("set char zpbcwin damroll 50", "")
                me.must("dungeon start hard", "has not cleared a Normal dungeon yet")
                plan = [("crypt", False, "Crypt Cleared"), ("cave", False, "Cave Cleared"),
                        ("frost", False, "Frozen Deep Cleared"),
                        ("ember", False, "Ember Deep Cleared"),
                        ("drowned", True, "Drowned Temple Cleared")]
                for theme, hard, title in plan:
                    staff.must(f"dungeon theme {theme}", "next run")
                    staff.must("restore zpbcwin", "restored.")
                    me.must("dungeon start" + (" hard" if hard else ""), "Mind the stairs")
                    run = last_run(staff)
                    stairs = int(re.search(r"stairs (\d+)\)",
                                           staff.must(f"dungeon stat {run}", "Run #")).group(1))
                    staff.sync(f"goto {stairs}")
                    staff.must("set char boss hp 1", "Hit Points")
                    staff.must("restore boss", "restored.")
                    staff.must("set char boss ac 2000", "armour set to 2000")
                    staff.must(f"transfer zpbcwin {stairs}", "")
                    staff.sync(f"goto {HALL}")
                    me.heard(len(me.transcript))
                    mark = len(me.transcript)
                    me.sync("kill boss")
                    for _ in range(20):
                        if title in me.heard(mark):
                            break
                        advance(staff, rounds=1)
                    heard = me.heard(mark)
                    self.assertIn("ACHIEVEMENT EARNED", heard, theme)
                    self.assertIn(title, heard, theme)
                    if hard:
                        for earned in ("Harder Still", "Nobody Needed", "Through Like Fire"):
                            self.assertIn(earned, heard)
                        # Every Dark Place wants all ten themes now (five more
                        # themes); test_dungeon_themes_more earns it.
                        self.assertNotIn("Every Dark Place", heard)
                        # "A Normal dungeon in under 30 minutes" is a Normal one.
                        self.assertNotIn("Swift Descent", heard)
                    else:
                        self.assertNotIn("Harder Still", heard)
                        self.assertNotIn("Every Dark Place", heard)
                    me.must("dungeon leave", "")
                    self.assertEqual(room_of(staff, "Zpbcwin"), HALL)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveJournalTests(unittest.TestCase):
    def test_a_run_from_before_the_deploy_still_closes(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpbjmort", Levl=20, Room=HALL)
            mud._stop()
            # Run 41 journalled by the binary before phase 2a (no mode line);
            # run 42 by this one.
            (mud.root / "area" / "dungeon_runs.txt").write_text(
                "next 50\nopen 41 1700000000 1234 0 20 4 111\n"
                "open 42 1700000000 5678 0 30 5 222 333\nmode 42 hard cave\n")
            mud.restart()
            ends = summary_rows(mud, "end")
            old = [r for r in ends if "\trun=41\t" in r]
            new = [r for r in ends if "\trun=42\t" in r]
            self.assertEqual(len(old), 1, ends)
            self.assertEqual(len(new), 1, ends)
            self.assertIn("reason=crash seed=1234 level=20 floors=4", old[0])
            self.assertNotIn("mode=", old[0])
            self.assertIn("reason=crash mode=hard theme=cave seed=5678", new[0])
            self.assertIn("members=222 333", new[0])
            self.assertIn("2 runs open at the last stop closed as a crash",
                          mud.server_output())
            journal = (mud.root / "area" / "dungeon_runs.txt").read_text()
            self.assertIn("crashed 41 ", journal)
            self.assertIn("crashed 42 ", journal)
            self.assertNotIn("open ", journal)
            self.assertTrue(journal.startswith("next 50"))


if __name__ == "__main__":
    unittest.main()
