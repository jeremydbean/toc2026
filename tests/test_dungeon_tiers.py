"""Dungeons: Nightmare tiers and leaderboards (the agent notes, "Dungeons:
Nightmare tiers and leaderboards").

The arithmetic -- tier scaling bounded by its caps, the timer, quality odds
shifting upward within their cap (rare/epic/legendary only), the unlock
chain and the tuning rows' checks -- is tests/test_dungeon_tiers_rules.c's,
compiled and run here. The live tests boot disposable worlds with synthetic
Z characters on a frozen test clock: a Hard clear opens Nightmare 1, each
tier the next, a timer run out opens nothing, the party rule at START and
JOIN, scaling and the logs, the leaderboards recording, sorting, persisting
across a restart and staff REMOVE/CLEAR, the achievements, and an old pfile
loading at tier 0. The web tests read the boards on the staff page and the
public view (no names there).
"""
from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from live_mud import LiveMud, advance, create_character, login, patch_player_file, \
    room_of, skip_reason

ROOT = Path(__file__).resolve().parents[1]
CC = os.environ.get("CC", "cc").split()[-1]
SKIP = skip_reason()
PW = "Ztiers12"
HALL = 39800
LO = 40000
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
STATE_FILE = "area/dungeon_top.txt"


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    if fields:
        patch_player_file(mud, name, **fields)


def last_run(staff) -> str:
    return re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]


def detail_rows(mud, run: str, kind: str) -> list[dict[str, str]]:
    rows = []
    for path in (mud.root / "log" / "dungeons").glob(f"*-{run}.tsv"):
        for line in path.read_text(encoding="latin-1").splitlines():
            f = line.split("\t")
            if len(f) >= 3 and f[1] == kind:
                rows.append(dict(kv.split("=", 1) for kv in f[2].split(" ") if "=" in kv))
    return rows


def summary_rows(mud, kind: str, run: str) -> list[str]:
    path = mud.root / "log" / "dungeons.tsv"
    if not path.exists():
        return []
    return [line for line in path.read_text(encoding="latin-1").splitlines()
            if line.split("\t")[1:3] == [kind, f"run={run}"]]


def clear_boss(test, staff, me, name: str, wanted: str) -> str:
    """Take `name` to its run's boss at 1 hit point and kill it; return what
    they were told, once `wanted` is among it."""
    run = last_run(staff)
    stairs = int(re.search(r"stairs (\d+)\)", staff.must(f"dungeon stat {run}", "Run #")).group(1))
    staff.sync(f"goto {stairs}")
    staff.must("set char boss hp 1", "Hit Points")
    staff.must("restore boss", "restored.")
    staff.must("set char boss ac 2000", "armour set to 2000")
    staff.must(f"restore {name}", "restored.")
    staff.must(f"transfer {name} {stairs}", "")
    staff.sync(f"goto {HALL}")
    me.heard(len(me.transcript))
    mark = len(me.transcript)
    me.sync("kill boss")
    heard = ""
    for i in range(20):
        # Alternate the barriers: one line typed 25 times running is spam.
        heard = me.heard(mark, barrier="worth" if i % 2 else "time")
        if wanted in heard or "You have been KILLED" in heard:
            break
        advance(staff, rounds=1)
    test.assertIn(wanted, heard, heard[-3000:])
    return heard


# ------------------------------------------------------------- offline

@unittest.skipIf(shutil.which(CC) is None, "no C compiler")
class RulesHarnessTests(unittest.TestCase):
    def test_the_tier_arithmetic(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_dungeon_tiers_rules"
            build = subprocess.run(
                [CC, "-std=c17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "src"),
                 "-o", str(binary), str(ROOT / "tests" / "test_dungeon_tiers_rules.c"),
                 str(ROOT / "src" / "dungeon_tiers_rules.c"),
                 str(ROOT / "src" / "dungeon_rules.c"), "-lm"],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(binary), str(ROOT / "area" / "dungeon" / "tuning.dat")],
                                 capture_output=True, text=True, timeout=120)
        self.assertEqual([l for l in run.stdout.splitlines() if l.startswith("FAIL")], [],
                         run.stdout)
        self.assertEqual(run.returncode, 0, run.stdout)
        for name in ("the shipped rows equal dtier_builtin",
                     "tier scaling grows and stays under its caps",
                     "the timer shortens a tier and stops at its least",
                     "quality odds shift upward a tier, rare/epic/legendary only, capped",
                     "the unlock chain: a Hard clear opens 1, each tier the next, never past max",
                     "dtune_validate refuses bad nightmare rows",
                     "a table without the rows runs on the defaults; a good row is kept"):
            self.assertIn("ok " + name, run.stdout)


class SourceTests(unittest.TestCase):
    def test_hooks_are_small_and_marked(self) -> None:
        dungeon = src("dungeon.c")
        marked = [l for l in dungeon.splitlines() if "nightmare tiers" in l.lower()]
        self.assertGreaterEqual(len(marked), 15, marked)
        self.assertLessEqual(len(marked), 30, marked)
        for call in ("dungeon_tier_scale( run->id, &hp_mult, &dmg_mult )",
                     "dungeon_tier_levels( run->id )", "dungeon_tier_cleared( ch, run->id",
                     "dungeon_tier_failed( run->id", "dungeon_tier_end( run->id )",
                     "dungeon_tier_begin( run->id, tier", "dungeon_tier_journal( fp, run->id )",
                     "dungeon_tier_journal_mode( copy, id", "dungeon_top_command( ch, argument )",
                     "dungeon_tier_oracle( ch", "dungeon_tier_refuses( ch, ch, dungeon_run_tier"):
            self.assertIn(call, dungeon)
        loot = src("dungeon_loot.c")
        roll = loot[loot.index("static int dl_roll_quality"):]
        roll = roll[:roll.index("\n}\n")]
        self.assertIn("dungeon_tier_quality( dl_ctx_run, w )", roll)
        rules = src("dungeon_rules.c")
        self.assertIn("dtier_validate( t, err, errsz )", rules)
        cmake = (ROOT / "CMakeLists.txt").read_text()
        for name in ("dungeon_tiers.c", "dungeon_tiers_rules.c", "dungeon_top.c"):
            self.assertIn("src/" + name, cmake)
        # Experience grows only by
        # dungeon_xp_factor (owner, Dec 6, 2026: more experience in Hard and
        # Nightmare; xp.nightmare per/cap, at most 1.3x): the kill's gap
        # still takes the tier's levels off again, so a tier's creatures
        # pay no more through their level (review, Dec 4, 2026: that paid
        # up to half again, uncapped).
        award = dungeon[dungeon.index("bool dungeon_award_kill"):]
        award = award[:award.index("\n}\n")]
        self.assertIn("offered *= dungeon_xp_factor( run );", award)
        self.assertIn("dungeon_xp_cap( run )", award)
        for fn in ("bool dungeon_award_kill", "static void dungeon_pay_qp",
                   "static void dungeon_floor_clear"):
            body = dungeon[dungeon.index(fn):]
            body = body[:body.index("\n}\n")]
            body = body.replace("- dungeon_tier_levels( run->id )", "")
            body = re.sub(r"A Nightmare\s+tier's levels", "", body)
            self.assertNotIn("tier", body.replace("tier.", ""), fn)
        hero = dungeon[dungeon.index("static int dungeon_hero_amount"):]
        hero = hero[:hero.index("\n}\n")]
        self.assertIn("dungeon_run_tier( run->id )", hero)
        # Marks: the tier is told to dungeon_renown.c at the start, so every
        # floor and the run pay its percent more; no weak stand-in is left.
        tiers = src("dungeon_tiers.c")
        begin = tiers[tiers.index("void dungeon_tier_begin"):]
        self.assertIn("dungeon_renown_run_tier( run_id, r->tier );", begin[:begin.index("\n}\n")])
        self.assertNotIn("weak", tiers)

    def test_pfile_key_and_achievement_rows(self) -> None:
        save = src("save.c")
        self.assertIn('"DungeonTier %d\\n"', save)
        self.assertIn('!str_cmp( word, "DungeonTier" )', save)
        self.assertIn("int                 dungeon_tier_best;", src("merc.h"))
        ach = src("achievements.c")
        for key, title, points in (("nightmare-1", "Waking Nightmare", 25),
                                   ("nightmare-5", "Night Terrors", 50),
                                   ("nightmare-10", "Dreamer of the Deep", 75),
                                   ("top-of-the-board", "Top of the Board", 30)):
            self.assertRegex(ach, r'\{ "%s", "%s", "[^"]+", ACH_CAT_DUNGEON, %d, false, ACH_REQ_EVENT'
                             % (re.escape(key), re.escape(title), points))

    def test_help_and_guide(self) -> None:
        dungeon_are = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        self.assertIn("0 'NIGHTMARE TIERS' 'DUNGEON NIGHTMARE' 'DUNGEON TOP' 'DUNGEON LEADERBOARD'~",
                      dungeon_are)
        self.assertIn("dungeon start nightmare <tier>", dungeon_are)
        self.assertIn("dungeon top [board]", dungeon_are)
        # HELP NIGHTMARE is the psionic power's, and it points here.
        self.assertIn("HELP NIGHTMARE TIERS", (ROOT / "area" / "skills.are").read_text(encoding="latin-1"))
        guide = (ROOT / "wiki" / "oracle-update-dec-2026.md").read_text(encoding="utf-8")
        for title in ("## Nightmare tiers: how to unlock them, how hard they are, and the timer",
                      "## Nightmare loot: dungeon equipment, odds, and whether Nightmare gear surpasses world gear",
                      "## Dungeon leaderboards: DUNGEON TOP"):
            self.assertIn(title, guide)
            section = guide[guide.index(title):]
            section = section[:section.index("\n## ", 3)]
            self.assertLess(len(section), 2400, title)


class StateFileTests(unittest.TestCase):
    """area/dungeon_top.txt is host state: backed up, never deployed over."""

    def test_on_every_list(self) -> None:
        sync = (ROOT / "deploy" / "windows-vm" / "toc-state-sync").read_text()
        files = re.search(r'STATE_FILES="([^"]*)"', sync).group(1).split()
        self.assertIn(STATE_FILE, files)
        for script in ("deploy/windows-vm/toc-deploy", "scripts/toc_sync_area.sh"):
            text = (ROOT / script).read_text()
            self.assertIn("dungeon_top.txt", re.search(r'runtime_txt="([^"]*)"', text).group(1).split(),
                          script)
        self.assertIn("':(exclude)area/dungeon_top.txt'",
                      (ROOT / "deploy" / "windows-vm" / "toc-auto-deploy").read_text())
        self.assertIn("      - 'area/dungeon_top.txt'",
                      (ROOT / ".github" / "workflows" / "validate.yml").read_text())
        self.assertIn("area/dungeon_top.txt", (ROOT / ".gitignore").read_text().splitlines())
        sys.path.insert(0, str(ROOT / "scripts" / "ci"))
        try:
            import classify
        finally:
            sys.path.pop(0)
        self.assertIn(STATE_FILE, classify.STATE_GLOBS)
        self.assertIn(STATE_FILE, classify.DEPLOY_EXCLUDES)
        self.assertIn('"dungeon_top.txt", "dungeon_top.txt.tmp"',
                      (ROOT / "tests" / "live_mud.py").read_text())
        self.assertIn(STATE_FILE, src("dungeon_top.h").replace("../", ""))


class AutotuneTests(unittest.TestCase):
    def test_nightmare_runs_never_move_the_base_tuning(self) -> None:
        sys.path.insert(0, str(ROOT / "tools"))
        try:
            import dungeon_report as report
        finally:
            sys.path.pop(0)
        rows = []
        for i, mode in enumerate(["normal", "hard", "nightmare tier=3", "nightmare tier=4"]):
            rows.append(report.parse_fields(
                f"reason=wipe mode={mode} theme=crypt seed=1 level=30 floors=1/4 secs=600 "
                f"xp=1 qp=0 levels=0.1 party=1:mage:30>30:+0.10:died tuning=12/1 overrides=0/2"))
            rows[-1].update(_kind="end", _run=str(i + 1), _time=0)
        measures = report.autotune_measures(rows, {}, "12", "0", {"defaults": {}})
        self.assertEqual(measures[0]["n"], 2, measures[0])


# ------------------------------------------------------------- the web

class WebBoardTests(unittest.TestCase):
    BOARD = ("# dungeon_top 1\n"
             "nightmare Zalpha 3 40 3600 2 1796247000\n"
             "nightmare Zbeta 0 50 4000 5 1796247100\n"
             "nightmare Zgamma 1 45 3000 5 1796247200\n"
             "hard Zalpha 3 40 2400 0 1796247000\n"
             "crypt Zdelta 2 20 1500 0 1796247300\n"
             "crypt bad line\n"
             "crypt Z1digit 2 20 1500 0 1796247300\n"
             "Crypt Zcase 2 20 1500 0 1796247300\n")

    def client(self):
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        try:
            import test_webadmin_api as wa
        finally:
            sys.path.pop(0)
        return wa.WebAdminApiTests.webadmin_client(self)

    def test_staff_page_and_public_view(self) -> None:
        with self.client() as (server, client, temp_root):
            area = temp_root / "area"
            (area / "dungeon").mkdir(parents=True)
            (area / "dungeon_top.txt").write_text(self.BOARD, encoding="latin-1")
            headers = {"X-Admin-Token": "secret"}
            with patch.object(server, "AREA_PATH", area):
                staff = client.get("/api/dungeons", headers=headers).json()["leaderboards"]
                public = client.get("/api/dungeons/top")
                self.assertEqual(public.status_code, 200)
                public = public.json()
                as_staff = client.get("/api/dungeons/top", headers=headers).json()
                self.assertEqual(client.post("/api/dungeons/top").status_code, 405)
            self.assertEqual([b["key"] for b in staff], ["nightmare", "hard", "crypt"])
            night = staff[0]["entries"]
            # The deeper tier first, then the faster: Zgamma (5, 50:00),
            # Zbeta (5, 66:40), Zalpha (2).
            self.assertEqual([(e["place"], e["name"], e["tier"]) for e in night],
                             [(1, "Zgamma", 5), (2, "Zbeta", 5), (3, "Zalpha", 2)])
            self.assertEqual((night[0]["class"], night[0]["level"], night[0]["secs"]),
                             ("cleric", 45, 3000))
            self.assertRegex(night[0]["date"], r"^\d{4}-\d\d-\d\d$")
            self.assertEqual([e["name"] for e in staff[2]["entries"]], ["Zdelta"])
            # Public: the same boards, no names; staff through the same view
            # get them.
            self.assertFalse(public["names"])
            self.assertEqual([b["key"] for b in public["boards"]], ["nightmare", "hard", "crypt"])
            for word in ("Zalpha", "Zbeta", "Zgamma", "Zdelta"):
                self.assertNotIn(word, str(public))
            self.assertTrue(as_staff["names"])
            self.assertEqual(as_staff["boards"][0]["entries"][0]["name"], "Zgamma")

        static = ROOT / "webadmin" / "static"
        markup = (static / "index.html").read_text(encoding="utf-8")
        script = (static / "app.js").read_text(encoding="utf-8")
        self.assertIn('<button class="nav-item" type="button" data-view="records">', markup)
        self.assertIn('<section class="view" id="records-view"', markup)
        self.assertIn('<table id="dungeons-top">', markup)
        self.assertIn('"records"', script[:script.index("const SVG_NS")])
        self.assertNotRegex(script, r'const ADMIN_VIEWS = new Set\(\[[^\]]*"records"')
        self.assertIn('api("/api/dungeons/top"', script)


# ------------------------------------------------------------- live

@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTierTests(unittest.TestCase):
    def test_the_unlock_chain_timer_party_and_boards(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Ztstaff", Levl=70, Room=HALL)
            # A Normal clear on record (Hard open), no Hard clear yet.
            make(mud, "Ztvet", Levl=30, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
            make(mud, "Ztnew", Levl=30, Room=HALL, Dungeon="0 0 0 0 1500")
            make(mud, "Ztdeep", Levl=30, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500",
                 DungeonTier=9)
            with mud.connect() as staff, mud.connect() as vet, mud.connect() as new, \
                    mud.connect() as deep:
                login(staff, "Ztstaff", PW)
                login(vet, "Ztvet", PW)
                login(new, "Ztnew", PW)
                login(deep, "Ztdeep", PW)
                staff.must("dungeon on", "OPEN")
                for line in ("timers start_cooldown 0", "floors hard 1",
                             "boss.affixes count 0 0 0"):
                    staff.must("dungeon tune set " + line, "Tuning now")
                for who in ("ztvet", "ztdeep"):
                    staff.must(f"set char {who} hp 30000", "Hit Points")
                    staff.must(f"set char {who} hitroll 100", "")
                    staff.must(f"set char {who} damroll 50", "")
                # Tuning: a bad nightmare row is refused, the table kept.
                staff.must("dungeon tune set nightmare hp 5", "Refused")
                staff.must("dungeon tune set nightmare limit_min 200", "Refused")
                staff.must("dungeon tune set nightmare.loot cap 9", "Refused")

                # No Hard clear: no tier.
                vet.must("dungeon start nightmare 1", "Ztvet has not cleared a Hard dungeon yet")
                vet.must("dungeon start nightmare", "Nightmare 1 opens to you after your first Hard")
                self.assertIn("Nightmare tiers open to you after your first Hard clear",
                              vet.must("dungeon", "Best Normal"))
                self.assertEqual(room_of(staff, "Ztvet"), HALL)

                # A Hard clear: on the hard board, and Nightmare 1 opens.
                staff.must("dungeon theme crypt", "next run")
                vet.must("dungeon start hard", "a hard one")
                heard = clear_boss(self, staff, vet, "ztvet", "on the hard board")
                self.assertIn("Dungeon leaderboard: you are #1 on the hard board", heard)
                self.assertIn("Harder Still", heard)
                self.assertIn("Top of the Board", heard)
                vet.must("dungeon leave", "")
                self.assertIn("Nightmare 1 to 1 is open to you", vet.must("dungeon", "Best Normal"))
                vet.must("dungeon start nightmare 2", "Ztvet may go down to Nightmare 1 at most")

                # The party rule: every member must have the tier open.
                new.must("follow ztvet", "")
                vet.must("group ztnew", "")
                vet.must("dungeon start nightmare 1", "Ztnew has not cleared a Hard dungeon yet")
                self.assertEqual(room_of(staff, "Ztvet"), HALL)
                new.sync("west")       # out of the hall: the run is the vet's alone
                vet.must("dungeon start nightmare 1", "Nightmare 1: its creatures have 15% more "
                         "hit points, deal 8% more damage and stand 1 level higher")
                run = last_run(staff)
                new.sync("east")
                new.must(f"dungeon join ztvet", "That run is Nightmare 1")
                self.assertEqual(room_of(staff, "Ztnew"), HALL)
                new.must("follow self", "")
                status = vet.must("dungeon", "floor 1 of 1")
                self.assertIn("(Nightmare 1)", status)
                self.assertIn("Nightmare 1: creatures +15% hit points, +8% damage, +1 level", status)
                stat = staff.must(f"dungeon stat {run}", "Run #")
                left = int(re.search(r"(\d+) s left", stat).group(1))
                self.assertTrue(125 * 60 < left <= 130 * 60, left)   # tier 1: 130 minutes
                journal = (mud.root / "area" / "dungeon_runs.txt").read_text()
                self.assertIn(f"tier {run} 1\n", journal)
                self.assertIn(f"mode {run} hard ", journal)
                # Scaling: Hard's hit points (1.1 alone, Dec 7, 2026) x 1.15, damage x 1.08, three
                # levels for Hard and one for the tier.
                advance(staff, ticks=1)
                gen = detail_rows(mud, run, "floor-gen")[0]
                self.assertEqual((gen["mode"], gen["tier"], gen["level"], gen["foe_level"]),
                                 ("nightmare", "1", "30", "34"))
                self.assertEqual((gen["boss_hp_mult"], gen["boss_dmg_mult"]), ("1.265", "1.080"))
                for m in detail_rows(mud, run, "mob"):
                    if m["role"] == "trash":
                        self.assertEqual((m["hp_mult"], m["dmg_mult"]), ("1.265", "1.080"), m)
                    else:
                        self.assertEqual(m["level"], "34", m)
                begin = [r for r in detail_rows(mud, run, "tier") if r["result"] == "begin"]
                self.assertEqual(begin[0]["limit"], "130")
                start = summary_rows(mud, "start", run)
                self.assertTrue(start and "mode=nightmare tier=1 " in start[0], start)

                heard = clear_boss(self, staff, vet, "ztvet", "Nightmare 1 beaten")
                self.assertIn("Nightmare 2 is open to you (DUNGEON START NIGHTMARE 2)", heard)
                self.assertIn("Waking Nightmare", heard)
                self.assertNotIn("Night Terrors", heard)
                self.assertIn("Dungeon leaderboard: you are #1 on the nightmare board", heard)
                vet.must("dungeon leave", "")
                staff.must(f"dungeon close {run}", "closed")     # a won run: no "unbeaten"
                self.assertIn("reason=close mode=nightmare tier=1 ", summary_rows(mud, "end", run)[0])
                self.assertFalse(any(r["result"] == "failed" for r in detail_rows(mud, run, "tier")))
                # Marks (the detail file is flushed at the end row): tier 1 paid renown.marks tier (25%) more.
                cleared = [r for r in detail_rows(mud, run, "tier") if r["result"] == "cleared"]
                self.assertEqual(cleared[0]["renown_bonus"], "25", cleared)
                self.assertIn("Best Nightmare tier: 1.  Nightmare 1 to 2 are open",
                              vet.must("dungeon", "Best Normal"))
                # The Oracle's live context carries the best tier and the open ones.
                vet.must("pray", "The Oracle's Sanctum")
                vet.must("ask how deep a nightmare may i go ztvetq", "considering your question")
                state = [l for l in (mud.root / "area" / "oracle.ask").read_text(
                    encoding="latin-1").splitlines() if "ztvetq" in l]
                self.assertEqual(len(state), 1, state)
                fields = dict(p.split(":", 1) for p in re.search(
                    r"dungeon=([^;]*);", state[0]).group(1).split("|"))
                self.assertEqual((fields["tier_best"], fields["tier_open"], fields["hard_open"]),
                                 ("1", "2", "1"))
                self.assertNotIn("tier", fields)
                staff.sync(f"transfer ztvet {HALL}")

                # Run out of time at tier 2: it ends, and opens nothing.
                vet.must("dungeon start nightmare 2", "You have 127 minutes")
                run = last_run(staff)
                staff.must(f"dungeon timer {run} 0", f"Run #{run} now ends in 0 seconds")
                vet.heard(len(vet.transcript))
                mark = len(vet.transcript)
                advance(staff, ticks=1)
                heard = vet.heard(mark)
                self.assertIn("The nightmare ends unbeaten (time ran out): Nightmare 2 opens "
                              "nothing new", heard)
                self.assertEqual(room_of(staff, "Ztvet"), HALL)
                end = summary_rows(mud, "end", run)
                self.assertTrue(end and "reason=limit mode=nightmare tier=2 " in end[0], end)
                self.assertTrue(any(r["result"] == "failed" and r["reason"] == "limit"
                                    for r in detail_rows(mud, run, "tier")))
                self.assertIn("Best Nightmare tier: 1.  Nightmare 1 to 2 are open",
                              vet.must("dungeon", "Best Normal"))

                # Tier 10 (best 9 on file): all three tier achievements, the
                # deepest of all, and first on the nightmare board.
                self.assertIn("Nightmare 1 to 10 are open", deep.must("dungeon", "Best Normal"))
                deep.must("dungeon start nightmare 11", "The nightmares go down to tier 10")
                deep.must("dungeon start nightmare 10", "to beat the deepest nightmare of all")
                heard = clear_boss(self, staff, deep, "ztdeep", "Nightmare 10 beaten")
                for title in ("Waking Nightmare", "Night Terrors", "Dreamer of the Deep",
                              "Top of the Board", "the deepest nightmare of all",
                              "you are #1 on the nightmare board"):
                    self.assertIn(title, heard)
                deep.must("dungeon leave", "")

                # A Normal crypt clear posts to the crypt board.
                staff.must("set char ztnew hp 30000", "Hit Points")
                staff.must("set char ztnew hitroll 100", "")
                staff.must("set char ztnew damroll 50", "")
                staff.must("dungeon tune set floors normal 1", "Tuning now")
                staff.must("dungeon theme crypt", "next run")
                new.must("dungeon start", "Mind the stairs")
                clear_boss(self, staff, new, "ztnew", "on the crypt board")
                new.must("dungeon leave", "")

                top = vet.must("dungeon top", "The dungeon leaderboards")
                self.assertRegex(top, r"nightmare\s+Ztdeep\s+\w+\s+level 30\s+tier 10")
                self.assertRegex(top, r"hard\s+Ztvet")
                self.assertRegex(top, r"crypt\s+Ztnew")
                self.assertRegex(top, r"cave\s+nobody yet")
                board = vet.must("dungeon top nightmare", "Nightmare: the deepest tier cleared")
                self.assertRegex(board, r"1\. Ztdeep .*tier 10")
                self.assertRegex(board, r"2\. Ztvet .*tier  1")
                vet.must("dungeon top sideways", "DUNGEON TOP [nightmare|hard|normal|<theme>]")
                self.assertIn("Normal crypt", vet.must("dungeon top normal", "Normal cave"))
                vet.must("dungeon top clear all confirm", "Only staff change the leaderboards")
                saved = (mud.root / "area" / "dungeon_top.txt").read_text(encoding="latin-1")
                self.assertRegex(saved, r"(?m)^nightmare Ztdeep \d \d+ \d+ 10 \d+$")
                self.assertRegex(saved, r"(?m)^crypt Ztnew ")
                self.assertNotIn("Ztstaff", saved)
                vet.sync("save")
                self.assertIn("DungeonTier 1\n", (mud.player_dir / "Ztvet").read_text(encoding="latin-1"))
                self.assertNotIn("DungeonTier", (mud.player_dir / "Ztnew").read_text(encoding="latin-1"))
                # Staff runs never post.
                staff.must("dungeon start test nightmare 3 20", "Nightmare 3:")
                trun = last_run(staff)
                staff.must(f"dungeon close {trun}", "closed")
                self.assertTrue(any(r["result"] == "begin" and r["tier"] == "3"
                                    for r in detail_rows_test(mud, trun)))
                self.assertNotIn("Ztstaff", (mud.root / "area" / "dungeon_top.txt").read_text(
                    encoding="latin-1"))

            # The boards and best tiers survive a restart; staff REMOVE/CLEAR.
            mud.restart()
            with mud.connect() as staff, mud.connect() as vet:
                login(staff, "Ztstaff", PW)
                login(vet, "Ztvet", PW)
                self.assertRegex(vet.must("dungeon top nightmare", "Nightmare:"), r"2\. Ztvet")
                self.assertIn("Best Nightmare tier: 1.", vet.must("dungeon", "Best Normal"))
                staff.must("dungeon top remove nightmare ztdeep", "Done.")
                self.assertRegex(vet.must("dungeon top nightmare", "Nightmare:"), r"1\. Ztvet")
                staff.must("dungeon top clear crypt", "That takes 1 entry off")
                staff.must("dungeon top clear crypt confirm", "Cleared.")
                self.assertIn("Nobody has posted one yet", vet.must("dungeon top crypt", "Normal crypt"))
                staff.must("dungeon top clear all confirm", "Cleared.")
                saved = (mud.root / "area" / "dungeon_top.txt").read_text(encoding="latin-1")
                self.assertEqual([l for l in saved.splitlines() if not l.startswith("#")], [])


def detail_rows_test(mud, run: str) -> list[dict[str, str]]:
    rows = []
    for path in (mud.root / "log" / "dungeons" / "test").glob(f"*-{run}.tsv"):
        for line in path.read_text(encoding="latin-1").splitlines():
            f = line.split("\t")
            if len(f) >= 3 and f[1] == "tier":
                rows.append(dict(kv.split("=", 1) for kv in f[2].split(" ") if "=" in kv))
    return rows


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveBoardFileAndPfileTests(unittest.TestCase):
    def test_a_written_board_sorts_and_old_pfiles_load(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Ztlook", Levl=30, Room=HALL)
            make(mud, "Ztodd", Levl=30, Room=HALL, Dungeon="0 0 0 0 1500", DungeonTier=99)
            mud._stop()
            (mud.root / "area" / "dungeon_top.txt").write_text(
                "# dungeon_top 1\n"
                "nightmare Zalpha 3 40 3600 2 1796247000\n"
                "nightmare Zbeta 0 50 4000 5 1796247100\n"
                "nightmare Zgamma 1 45 3000 5 1796247200\n"
                "nightmare Zbeta 0 50 9000 1 1796247000\n"
                "nightmare Zdigit9 0 50 10 9 1796247000\n"
                "nightmare Zneg 0 50 -5 9 1796247000\n"
                "hard Zslow 2 20 2000 0 1796247300\n"
                "hard Zfast 2 20 1000 0 1796247300\n"
                "nonsense!! Zbad 0 1 1 0 1\n", encoding="latin-1")
            mud.restart()
            with mud.connect() as look, mud.connect() as odd:
                login(look, "Ztlook", PW)
                login(odd, "Ztodd", PW)
                board = look.must("dungeon top nightmare", "Nightmare:")
                self.assertRegex(board, r"1\. Zgamma .*tier  5")
                self.assertRegex(board, r"2\. Zbeta .*tier  5")
                self.assertRegex(board, r"3\. Zalpha .*tier  2")
                self.assertNotIn("Zdigit", board)
                self.assertNotIn("Zneg", board)
                hard = look.must("dungeon top hard", "Hard:")
                self.assertLess(hard.index("Zfast"), hard.index("Zslow"))
                # A fresh (old-style) pfile: tier 0, no line written.
                status = look.must("dungeon", "dungeon")
                self.assertNotIn("Nightmare", status)
                look.sync("save")
                self.assertNotIn("DungeonTier", (mud.player_dir / "Ztlook").read_text(encoding="latin-1"))
                # A hand-edited tier is held to the cap, and the open tiers to max.
                self.assertIn("Best Nightmare tier: 25.  Nightmare 1 to 10 are open",
                              odd.must("dungeon", "Best Normal"))


if __name__ == "__main__":
    unittest.main()
