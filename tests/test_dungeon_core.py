"""Random dungeons, wave A (wiki/dungeon-design.md; the agent notes, "Dungeons:
wave A").

The arithmetic -- layouts across 1,000 seeds, a seed reproducing its
layout, the experience cap and its taper, quest points below 50 and the
daily cap above it, the tuning file's checks and layering -- is checked by
tests/test_dungeon_rules.c against src/dungeon_rules.c alone. The live
tests boot disposable worlds with synthetic Z characters and play it: the
switch, a run start to finish, floors made at the party's level, the
stairs, collapse with a corpse inside, a reboot inside, a link-dead member,
no player killing, and live tuning with its overrides file. Every
round-dependent step moves the test clock (LiveMud(clock="freeze")).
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

from live_mud import LiveMud, advance, create_character, find_binary, login, patch_player_file, \
    room_of, skip_reason, dungeon_bounties_paid

ROOT = Path(__file__).resolve().parents[1]
CC = os.environ.get("CC", "cc").split()[-1]
SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
LO, HI = 40000, 59999
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    """A function from its signature to its closing brace in column one
    (colour codes put braces in strings, so they are not counted)."""
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 2]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def stat(staff, run: str = "") -> str:
    return staff.must(("dungeon stat " + run).strip(), "Run #")


def floor_of(text: str, n: int) -> dict:
    m = re.search(r"Floor %d: level (\d+), (\d+) rooms \(entry (\d+), stairs (\d+)\), "
                  r"layout ([0-9a-f]{8}), trash (\d+)/(\d+), guardian (\w+)" % n, text)
    assert m, text
    return {"level": int(m.group(1)), "rooms": int(m.group(2)), "entry": int(m.group(3)),
            "stairs": int(m.group(4)), "layout": m.group(5), "dead": int(m.group(6)),
            "trash": int(m.group(7)), "guardian": m.group(8)}


def run_id(text: str) -> str:
    m = re.search(r"Run #(\d+)", text)
    assert m, text
    return m.group(1)


def log_rows(mud, kind: str) -> list[str]:
    path = mud.root / "log" / "dungeons.tsv"
    if not path.exists():
        return []
    return [line for line in path.read_text(encoding="latin-1").splitlines()
            if line.split("\t")[1:2] == [kind]]


@unittest.skipIf(shutil.which(CC) is None, "no C compiler")
class RulesHarnessTests(unittest.TestCase):
    def test_the_harness_passes(self) -> None:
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
        failed = [line for line in run.stdout.splitlines() if line.startswith("FAIL")]
        self.assertEqual(failed, [], run.stdout)
        self.assertEqual(run.returncode, 0, run.stdout)
        for name in ("every room reachable across 1000 seeds", "a seed reproduces its layout",
                     "the run approaches the cap and never passes it",
                     "the taper shrinks a kill as the run nears the cap",
                     "105 a level below 50", "the daily cap: 1000 whole, 600 at half, then nothing",
                     "loot.level_offset ships at zero",
                     "the override wins, the rest are the defaults'",
                     "an override out of range is refused", "a missing row is refused",
                     "wave B's malformed, negative, oversized and inf/nan numbers are refused",
                     "wave B's numbers in range are kept", "a missing wave B row is refused"):
            self.assertIn("ok " + name, run.stdout)


class DataTests(unittest.TestCase):
    def test_runtime_vnums_are_free_and_templates_in_their_range(self) -> None:
        used = []
        files = list((ROOT / "area").glob("*.are")) + list((ROOT / "area" / "built").glob("*.are")) \
            + list((ROOT / "tests" / "fixtures" / "area").glob("*.are"))
        for path in files:
            text = path.read_text(encoding="latin-1")
            for m in re.finditer(r"^#(\d+)\s*$", text, re.M):
                v = int(m.group(1))
                if v >= 39800:
                    used.append((v, path.name))
        self.assertTrue(used)
        for v, name in used:
            self.assertEqual(name, "dungeon.are", (v, name))
            self.assertLessEqual(v, 39999, (v, name))
        merc = src("dungeon.h")
        self.assertIn("#define DUNGEON_ROOM_LO         40000", merc)
        self.assertIn("#define DUNGEON_ROOM_HI         59999", merc)
        # 125 runs of 160 vnums fit the range, and a run's floors its slot.
        self.assertLessEqual(40000 + 125 * 160 - 1, 59999)
        self.assertLessEqual(5 * 30, 160)
        self.assertIn("dungeon.are", (ROOT / "area" / "area.lst").read_text().split())

    def test_the_hall_is_down_and_east_of_the_square(self) -> None:
        for name in ("dresden.are", "dresden_halloween.are", "dresden_xmas.are"):
            text = (ROOT / "area" / name).read_text(encoding="latin-1")
            room = text[text.index("#4649\nEntrance to the Hall of Hero's."):]
            room = room[:room.index("\nS\n")]
            self.assertIn("D1\nThe Dungeon Warden's hall.\n~\n~\n0 -1 39800", room, name)
        hall = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        self.assertIn("D3\nThe entrance to the Hall of Heroes.\n~\n~\n0 -1 4649", hall)
        self.assertIn("M 0 39800 1 39800", hall)
        self.assertIn("M 0 39801 1 39800", hall)

    def test_tuning_ships_the_designs_block(self) -> None:
        design = (ROOT / "wiki" / "dungeon-design.md").read_text(encoding="utf-8")
        block = design[design.index("```\nversion 17\n") + 4:]
        block = block[:block.index("```")]
        shipped = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        rows = [line for line in shipped.splitlines() if line and not line.startswith("#")]
        self.assertEqual(rows, block.strip().splitlines())
        self.assertIn("loot.level_offset junk 0 common 0 magic 0 rare 0", shipped)

    def test_weights_rows_mirror_the_gear_finder(self) -> None:
        sys.path.insert(0, str(ROOT / "webadmin"))
        server = (ROOT / "webadmin" / "server.py").read_text(encoding="utf-8")
        start = server.index("CLASS_WEIGHTS = {")
        end = server.index("\n}\n", start) + 2
        ns: dict = {}
        exec(server[start:end], ns)  # a literal dict, no imports
        weights = ns["CLASS_WEIGHTS"]
        names = {"str": "strength", "dex": "dexterity", "wis": "wisdom", "int": "intelligence",
                 "con": "constitution", "hp": "hit points", "saves": "save vs spell",
                 "mana": "mana", "hitroll": "hitroll", "damroll": "damroll"}
        shipped = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        for cls in ("warrior", "thief", "monk", "cleric", "mage", "necromancer"):
            row = re.search(r"^weights\.%s\s+(.*)$" % cls, shipped, re.M).group(1).split()
            mine = {names[row[i]]: float(row[i + 1]) for i in range(0, len(row), 2)}
            theirs = {k: float(v) for k, v in weights[cls].items() if k in names.values()}
            self.assertEqual(mine, theirs, cls)

    def test_theme_and_name_pools(self) -> None:
        theme = (ROOT / "area" / "dungeon" / "themes" / "crypt.dat").read_text(encoding="latin-1")
        for section in ("#NAMES", "#OPEN", "#DETAIL", "#RACES", "#BOSSES", "#UNIQUES",
                        "#FEATURES"):
            self.assertIn("\n" + section + "\n", theme)
        names = ROOT / "area" / "dungeon" / "names"
        for f in ("quality.dat", "affixes.dat", "rare.dat", "epic.dat", "legendary.dat"):
            self.assertTrue((names / f).exists(), f)
        for line in (names / "legendary.dat").read_text(encoding="latin-1").splitlines():
            if line and not line.startswith("#"):
                self.assertLessEqual(len(line.split("|")[0]), 36, line)
        affixes = [line.split() for line in (names / "affixes.dat").read_text().splitlines()
                   if line and not line.startswith("#")]
        for row in affixes:
            self.assertIn(row[0], ("prefix", "suffix"))
            self.assertEqual(len(row), 12, row)
        self.assertTrue((ROOT / "area" / "dungeon" / "gems.dat").exists())

    def test_text_is_latin1_and_help_fits(self) -> None:
        for path in [ROOT / "area" / "dungeon.are", *(ROOT / "area" / "dungeon").rglob("*.dat")]:
            path.read_bytes().decode("latin-1")
            self.assertTrue(all(b < 128 for b in path.read_bytes()), path)
        helps = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        helps = helps[:helps.index("#MOBILES")]
        for line in helps.splitlines():
            self.assertLessEqual(len(line), 79, line)


class DeployTests(unittest.TestCase):
    def test_overrides_are_synced_and_never_deployed_over(self) -> None:
        sync = (ROOT / "deploy" / "windows-vm" / "toc-state-sync").read_text()
        files = re.search(r'STATE_FILES="([^"]*)"', sync).group(1).split()
        self.assertIn("area/dungeon/tuning.live.dat", files)
        deploy = (ROOT / "deploy" / "windows-vm" / "toc-deploy").read_text()
        fn = deploy[deploy.index("sync_code() {"):]
        fn = fn[:fn.index("\n}\n")]
        self.assertIn("--exclude 'area/dungeon/tuning.live.dat'", fn)
        self.assertIn("'area/dungeon/tuning.live.dat'",
                      (ROOT / ".github" / "workflows" / "validate.yml").read_text())
        self.assertIn(":(exclude)area/dungeon/tuning.live.dat",
                      (ROOT / "deploy" / "windows-vm" / "toc-auto-deploy").read_text())
        self.assertIn('"tuning.live.dat"', (ROOT / "tests" / "live_mud.py").read_text())

    @unittest.skipUnless(shutil.which("rsync"), "rsync is required")
    def test_a_deploy_keeps_the_live_overrides(self) -> None:
        deploy = (ROOT / "deploy" / "windows-vm" / "toc-deploy").read_text()
        fn = deploy[deploy.index("sync_code() {"):]
        fn = fn[:fn.index("\n}\n") + 3]
        with tempfile.TemporaryDirectory() as tmp:
            code, live = Path(tmp) / "code", Path(tmp) / "live"
            (code / "area" / "dungeon").mkdir(parents=True)
            (live / "area" / "dungeon").mkdir(parents=True)
            (code / "area" / "dungeon" / "tuning.dat").write_text("version 12, from git\n")
            (code / "area" / "dungeon" / "tuning.live.dat").write_text("version 1\nsynced\n")
            (live / "area" / "dungeon" / "tuning.dat").write_text("version 11\n")
            (live / "area" / "dungeon" / "tuning.live.dat").write_text("version 4\nlive\n")
            subprocess.run(["sh", "-eu", "-c", fn + f'\nsync_code "{code}" "{live}"\n'],
                           check=True)
            self.assertEqual((live / "area" / "dungeon" / "tuning.dat").read_text(),
                             "version 12, from git\n")
            self.assertEqual((live / "area" / "dungeon" / "tuning.live.dat").read_text(),
                             "version 4\nlive\n")
            # And a host that never saved one is not given git's.
            (live / "area" / "dungeon" / "tuning.live.dat").unlink()
            subprocess.run(["sh", "-eu", "-c", fn + f'\nsync_code "{code}" "{live}"\n'],
                           check=True)
            self.assertFalse((live / "area" / "dungeon" / "tuning.live.dat").exists())


class SourceTests(unittest.TestCase):
    def test_hooks(self) -> None:
        fight = src("fight.c")
        self.assertIn("dungeon_pk_refused( ch, victim )", body(fight, "bool is_safe(CHAR_DATA *ch"))
        self.assertIn("dungeon_pk_refused( ch, victim )", body(fight, "bool is_safe_spell("))
        gain = body(fight, "void group_gain(")
        self.assertLess(gain.index("dungeon_award_kill( gch, victim, members )"),
                        gain.index("xp = xp_compute("))
        kill = body(fight, "static void raw_kill_internal(")
        self.assertIn("dungeon_death( victim, ch );", kill)
        save = src("save.c")
        self.assertIn('fprintf( fp, "Room %d\\n", dungeon_saved_room( ch,', save)
        self.assertIn("get_room_index( dungeon_loaded_room( fread_number( fp ) ) )", save)
        self.assertIn("dungeon_corpse_room( vnum )", body(src("corpses.c"), "static ROOM_INDEX_DATA *corpse_room( int vnum, char *note, size_t size )\n{"))
        self.assertIn("dungeon_update ( );", body(src("update.c"), "void update_tick( void )"))
        self.assertIn("dungeon_move_refused( ch, door )", body(src("act_move.c"), "void move_char("))
        self.assertIn("dungeon_travel_refuses( ch, to )",
                      body(src("act_move.c"), "bool travel_spell_refuses("))
        self.assertIn("dungeon_login( ch );", src("comm.c"))
        self.assertIn("dungeon_boot_recover( );", src("comm.c"))
        self.assertIn("dungeon_boot( );", src("db.c"))
        quest = src("quest.c")
        unwanted = quest[quest.index("quest_unwanted_areas[] ="):]
        self.assertIn("DUNGEON_AREA_FILE,", unwanted[:unwanted.index("};")])
        self.assertIn("!str_cmp(file, DUNGEON_AREA_FILE)",
                      body(src("achievements.c"), "bool achievement_room_counts("))
        where = body(src("act_info.c"), "void do_where(")
        self.assertEqual(where.count("dungeon_where_hidden( ch, victim )"), 2)
        self.assertEqual(where.count("dungeon_where_text( ch, victim )"), 2)
        # The command is last, so DU is still DUMMY.
        interp = src("interp.c")
        table = interp[re.search(r"cmd_table\s*\[\]\s*=", interp).start():]
        self.assertIn('{ "dungeon",        do_dungeon,', table)
        self.assertLess(table.index('"dummy"'), table.index('"dungeon"'))
        self.assertGreater(table.index('"dungeon"'), table.index('"heroism"'))

    def test_rooms_stay_out_of_random_travel(self) -> None:
        dungeon = src("dungeon.c")
        made = body(dungeon, "static ROOM_INDEX_DATA *dungeon_room_new(")
        self.assertIn("room_index_hash[iHash] = room;", made)
        self.assertNotIn("room_index_link(", made)
        self.assertIn("ROOM_NO_RECALL", made)
        self.assertIn("ROOM2_NO_TPORT", made)

    def test_enemies_come_from_templates_never_their_source(self) -> None:
        dungeon = src("dungeon.c")
        mob = body(dungeon, "static CHAR_DATA *dungeon_mob_new(")
        self.assertIn("create_mobile( tmpl )", mob)
        self.assertNotIn("create_mobile( look", mob)
        pool = body(dungeon, "static void dungeon_pool_build(")
        self.assertIn('str_prefix( "hyrule", file )', pool)
        self.assertIn("IS_HYRULE_ROOM_VNUM( vnum )", pool)
        self.assertIn('!strcmp( kind, "holiday" )', pool)

    def test_wave_b_stubs(self) -> None:
        header = src("dungeon.h")
        for proto in ("OBJ_DATA *dungeon_roll_loot  ( CHAR_DATA *receiver, int level, int source, int quality );",
                      "OBJ_DATA *dungeon_roll_gem   ( CHAR_DATA *receiver, int level, int source );",
                      "double    dungeon_gear_factor ( CHAR_DATA *ch );",
                      "void      dungeon_log_event  ( int run_id, const char *kind, const char *fields );"):
            self.assertIn(proto, header)

    def test_quest_points_never_touch_the_streak(self) -> None:
        pay = body(src("dungeon.c"), "static void dungeon_pay_qp(")
        self.assertIn("diary_quest_points( ch, granted );", pay)
        self.assertIn("watch_log( ch,", pay)
        self.assertNotIn("achievement_record_quest", pay)
        self.assertNotIn("queststreak", pay)

    def test_achievement_rows(self) -> None:
        ach = src("achievements.c")
        for key in ("dungeon-first", "dungeon-250", "floors-500", "boss-100", "theme-crypt",
                    "deathless", "solo", "no-shrine", "full-clear", "party-four",
                    "fast-normal", "last-light", "grew-down"):
            self.assertIn('{ "%s", ' % key, ach)
        self.assertIn('"Dungeons"', ach)


def run_of(staff) -> str:
    listing = staff.must("dungeon list", "Dungeons are")
    found = re.findall(r"^#(\d+)", listing, re.M)
    assert found, listing
    return found[-1]


def member_levels(text: str, name: str) -> float:
    m = re.search(r"%s\s+serial \d+, level \d+ at start, \+([\d.]+) levels" % name, text)
    assert m, text
    return float(m.group(1))


@unittest.skipIf(SKIP is not None, SKIP or "")
class SwitchAndRebootTests(unittest.TestCase):
    """Off at the first boot; players refused while off; the switch kept
    across a reboot; a reboot inside closes the run as a crash, wakes its
    member in the hall and refunds the cooldown."""

    def test_switch_and_reboot(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdgsstaff", Levl=70, Room=HALL)
            make(mud, "Zdgsmort", Levl=12, Room=HALL)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zdgsstaff", PW)
                login(mort, "Zdgsmort", PW)
                mort.must("dungeon start", "The dungeons are not open yet.")
                mort.must("dungeon", "The dungeons are not open yet.")
                self.assertEqual(room_of(staff, "Zdgsmort"), HALL)
                # Staff may always run one.
                staff.must("dungeon start test 10", "Mind the stairs")
                self.assertGreaterEqual(room_of(staff, "Zdgsstaff"), LO)
                staff.must("dungeon close", "closed")
                staff.must("dungeon on", "OPEN to players")
                self.assertEqual((mud.root / "area" / "dungeon_switch.txt").read_text(), "open\n")
                mort.must("dungeon start", "Mind the stairs")
                inside = room_of(staff, "Zdgsmort")
                self.assertTrue(LO <= inside <= HI, inside)
                mort.must("dungeon start", "already in a dungeon")
                mort.sync("recall")
                self.assertEqual(room_of(staff, "Zdgsmort"), inside, "no recall inside")
                self.assertTrue(log_rows(mud, "start"))
                # WHERE from the hall names the dungeon, not the room.
                staff.sync(f"goto {HALL}")
                self.assertRegex(staff.sync("where"), r"Zdgsmort\s+in a dungeon \(.+, floor 1\)")
            # The world stops with the run open.
            mud.restart()
            ends = log_rows(mud, "end")
            self.assertTrue(any("reason=crash" in row for row in ends), ends)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                login(staff, "Zdgsstaff", PW)
                login(mort, "Zdgsmort", PW)
                self.assertIn("lost when the world stopped", mort.transcript)
                self.assertEqual(room_of(staff, "Zdgsmort"), HALL)
                # Still open after the reboot, and the wait refunded.
                mort.must("dungeon start", "Mind the stairs")
                staff.must("dungeon off", "CLOSED to players")
                mort.must("dungeon leave", "warden's hall")
                self.assertEqual(room_of(staff, "Zdgsmort"), HALL)
                mort.must("dungeon start", "not open yet")


@unittest.skipIf(SKIP is not None, SKIP or "")
class WaiveTests(unittest.TestCase):
    """DUNGEON WAIVE <player> (trust 65; the owner, Dec 6, 2026) ends a
    player's wait after a run, tells them, and refuses where there is none."""

    def test_waive(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdgwstaff", Levl=70, Room=HALL)
            make(mud, "Zdgwhelp", Levl=61, Room=HALL)
            make(mud, "Zdgwmort", Levl=12, Room=HALL)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as low, \
                    mud.connect(timeout=120) as mort:
                login(staff, "Zdgwstaff", PW)
                login(low, "Zdgwhelp", PW)
                login(mort, "Zdgwmort", PW)
                staff.must("dungeon on", "OPEN")
                mort.must("dungeon start", "Mind the stairs")
                mort.must("dungeon leave", "warden's hall")
                mort.must("dungeon start", "must wait 20 more minutes")
                low.must("dungeon waive zdgwmort", "wants trust 65")
                staff.must("dungeon waive", "DUNGEON WAIVE <player>")
                staff.must("dungeon waive nobodyhere", "No player by that name")
                staff.must("dungeon waive zdgwstaff", "Zdgwstaff has no wait.")
                staff.must("dungeon waive zdgwmort", "Zdgwmort's wait of 20 minutes is waived.")
                mort.sync("look")
                self.assertIn("waives your wait", mort.transcript)
                mort.must("dungeon start", "Mind the stairs")


@unittest.skipIf(SKIP is not None, SKIP or "")
class RunTests(unittest.TestCase):
    """A run with a mortal earning its experience and quest points; floors
    made at the party's level as they reach them; one-way stairs; a seed
    reproducing its layout; no player killing inside; a death and DUNGEON
    RETURN; the floor above freed with the corpse carried down; collapse
    with a corpse and a link-dead member inside."""

    def test_a_run(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdgrstaff", Levl=70, Room=HALL)
            make(mud, "Zdgrmort", Levl=12, Room=HALL, Wimpy=0)
            make(mud, "Zdgrpal", Levl=12, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort, mud.connect(timeout=120) as pal:
                login(staff, "Zdgrstaff", PW)
                login(mort, "Zdgrmort", PW)
                login(pal, "Zdgrpal", PW)
                staff.must("dungeon on", "OPEN")

                # A seed reproduces its layout.
                staff.must("dungeon seed 4242", "seed 4242")
                staff.must("dungeon start test 12", "Mind the stairs")
                first = floor_of(stat(staff), 1)
                staff.must("dungeon close", "closed")
                staff.must("dungeon seed 4242", "seed 4242")
                staff.must("dungeon start test 12", "Mind the stairs")
                again = floor_of(stat(staff), 1)
                self.assertEqual((first["layout"], first["rooms"]), (again["layout"], again["rooms"]))
                staff.must("dungeon close", "closed")

                # The pair start together, in the hall.
                pal.must("follow zdgrmort", "")
                mort.must("group zdgrpal", "")
                mort.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                f1 = floor_of(stat(staff, run), 1)
                self.assertEqual(f1["level"], 12)
                self.assertEqual(room_of(staff, "Zdgrmort"), f1["entry"])
                self.assertEqual(room_of(staff, "Zdgrpal"), f1["entry"])
                pal.must("follow self", "")

                # No player killing inside.
                pal.must("murder zdgrmort", "Not down here")

                # Staff clear the creatures (no experience); the mortal
                # kills the guardian, weakened so the fight is short.
                staff.sync(f"goto {f1['entry']}")
                staff.must("dungeon clear", "slain")
                staff.sync(f"goto {f1['stairs']}")
                weaken_guardian(self, staff)
                # The fight is not what is tested: a fresh level-12 file
                # has a level-1 character's hit points and no hand-to-hand,
                # and in CI (run 46911673942) the mortal missed the guardian
                # until it died. Staff make the mortal sure to live and hit
                # (none of it changes the experience or quest points).
                staff.must("set char zdgrmort hp 30000", "Hit Points on")
                staff.must("restore zdgrmort", "restored.")
                staff.must("set char zdgrmort hitroll 100", "hitroll set to 100")
                staff.must("set char zdgrmort damroll 50", "damroll set to 50")
                staff.must("set skill zdgrmort 'hand to hand' 100", "100")
                staff.must(f"transfer zdgrmort {f1['stairs']}", "")
                staff.sync(f"goto {HALL}")
                # Caught up first: the transfer's room is still on its way.
                mark = len(mort.transcript)
                mort.heard(mark)
                mark = len(mort.transcript)
                mort.sync("kill guardian")
                said = advance_until_said(staff, mort, "the stair down lies open", mark,
                                          fail_on=DEATH)
                xp = [int(x) for x in re.findall(r"You receive (\d+) experience points", said)]
                self.assertTrue(xp, said[-1500:])
                # The guardian: about an eighth of a level of the killer's
                # own (xp.weight mini 3 since Dec 3, 2026; half a level at 6
                # of the old 0.2/6/10).
                self.assertTrue(150 <= xp[0] <= 600, xp)
                qp = re.search(r"You earn (\d+) quest points? \(floor 1 cleared\)", said)
                self.assertTrue(qp, said[-1500:])
                levels = member_levels(stat(staff, run), "Zdgrmort")
                self.assertGreater(levels, 0.06)
                self.assertAlmostEqual(int(qp.group(1)), 105 * levels, delta=2)

                # Floor 2 is made at the highest member's level then.
                staff.sync(f"goto {room_of(staff, 'Zdgrpal')}")
                staff.must("advance zdgrpal 14", "is now level 14")
                staff.sync(f"goto {HALL}")
                staff.must(f"transfer zdgrpal {f1['stairs']}", "")
                pal.sync("down")
                f2 = floor_of(stat(staff, run), 2)
                self.assertEqual(f2["level"], 14)
                self.assertEqual(room_of(staff, "Zdgrpal"), f2["entry"])
                exits = re.findall(r"\[Exits:([^\]]*)\]", pal.sync("look"))[-1]
                self.assertNotIn("up", exits, "the stairs go one way")

                # The mortal dies upstairs and comes back by DUNGEON RETURN.
                staff.sync(f"goto {f1['stairs']}")
                staff.sync("slay zdgrmort")
                self.assertFalse(LO <= room_of(staff, "Zdgrmort") <= HI)
                # The death says where the corpse is and how to get back,
                # and WHERE CORPSE finds it (owner, Dec 6, 2026).
                mort.expect("WHERE CORPSE tells you where it lies")
                self.assertIn("DUNGEON RETURN takes", mort.transcript)
                self.assertRegex(mort.sync("where corpse"),
                                 r"Your corpse lies in .*, in a dungeon \(.*floor 1\)\.")
                staff.sync(f"goto {HALL}")
                # Nobody is on floor 1 now: a tick clears it away, and the
                # corpse is carried down to floor 2's start.
                advance(staff, ticks=1)
                self.assertIn("freed", stat(staff, run))
                staff.sync(f"goto {f2['entry']}")
                self.assertIn("corpse of Zdgrmort", staff.sync("look"))
                self.assertRegex(mort.sync("where corpses"), r"in a dungeon \(.*floor 2\)")
                staff.sync(f"goto {HALL}")
                mort.sync("stand")
                mort.must("dungeon return", "back down")
                self.assertEqual(room_of(staff, "Zdgrmort"), f2["entry"])

                # The pal's link drops inside; staff close the run.
                pal.close()
                staff.must(f"dungeon close {run}", "closed")
                self.assertEqual(room_of(staff, "Zdgrmort"), HALL)
                self.assertEqual(room_of(staff, "Zdgrpal"), HALL)
                self.assertIn("corpse of Zdgrmort", staff.sync("look"))
                self.assertIn("Your corpse lies in The Dungeon Warden's Hall.",
                              mort.sync("where corpse"))
                self.assertIn("You have no corpse lying anywhere.", staff.sync("where corpse"))
                ends = [row for row in log_rows(mud, "end") if "\trun=%s\t" % run in row]
                self.assertEqual(len(ends), 1, log_rows(mud, "end"))
                self.assertIn("reason=close", ends[0])
                self.assertIn("tuning=17/", ends[0])
                # The hash on the row is the one the auto-balancer matches
                # runs by: the game's check gives the same for these files.
                live = mud.root / "area" / "dungeon" / "tuning.live.dat"
                said = subprocess.run(
                    [str(find_binary()), "--dungeon-tune-check",
                     str(mud.root / "area" / "dungeon" / "tuning.dat"),
                     str(live) if live.exists() else "/dev/null"],
                    capture_output=True, text=True, timeout=60).stdout.split()
                self.assertEqual(said[0], "ok")
                self.assertRegex(ends[0], r"tuning=17/%s " % re.escape(said[2]))
                # Players are logged by serial, never by name.
                self.assertNotIn("Zdgr", (mud.root / "log" / "dungeons.tsv").read_text())


@unittest.skipIf(SKIP is not None, SKIP or "")
class HeroAndTuningTests(unittest.TestCase):
    """At 50 and above each guardian pays through the daily cap; live
    tuning: an experiment, saved to the overrides file, kept across a
    reboot, a bad file refused with the old table kept, and reset."""

    def test_hero_guardian_before_floor_clear(self) -> None:
        for mode, points in (("normal", 16), ("hard", 27)):
            with self.subTest(mode=mode), LiveMud(clock="freeze", extra_env=ENV) as mud:
                make(mud, "Zqpstaff", Levl=70, Room=HALL)
                make(mud, "Zqphero", Levl=55, Room=HALL, Dungeon="0 0 0 0 1500",
                     DRenown=dungeon_bounties_paid(), Wimpy=0)
                with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as hero:
                    login(staff, "Zqpstaff", PW)
                    login(hero, "Zqphero", PW)
                    staff.must("dungeon on", "OPEN")
                    hero.must("dungeon start hard" if mode == "hard" else "dungeon start", "Mind the stairs")
                    run = run_of(staff)
                    floor = floor_of(stat(staff, run), 1)
                    staff.sync(f"goto {floor['stairs']}")
                    weaken_guardian(self, staff)
                    staff.must("set char zqphero hp 30000", "Hit Points on")
                    staff.must("restore zqphero", "restored.")
                    staff.must("set char zqphero hitroll 100", "hitroll set to 100")
                    staff.must("set char zqphero damroll 50", "damroll set to 50")
                    staff.must("set skill zqphero 'hand to hand' 100", "100")
                    staff.sync(f"transfer zqphero {floor['stairs']}")
                    mark = len(hero.transcript)
                    hero.sync("kill guardian")
                    said = advance_until_said(staff, hero, "the stair down lies open", mark,
                                              fail_on=DEATH)
                    self.assertIn(f"You earn {points} quest points (floor 1's guardian slain)", said)
                    self.assertNotIn("The floor is cleared.", said)
                    staff.must("dungeon clear", "slain")
                    said = hero.heard(mark)
                    self.assertIn("The floor is cleared.", said)
                    self.assertEqual(len(re.findall(r"You earn \d+ quest points?", said)), 1, said[-1200:])

    def test_hero_pay_and_tuning(self) -> None:
        import time
        today = int(time.time()) // 86400
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdghstaff", Levl=70, Room=HALL)
            # Bounties paid: a "slay 30" draw completed by CLEAR ALL paid
            # its 10 quest points first, and the guardian would then pay
            # entirely at half rate.
            make(mud, "Zdghero", Levl=55, Room=HALL, Dungeon="0 0 %d 990 0" % today,
                 DRenown=dungeon_bounties_paid())
            overrides = mud.root / "area" / "dungeon" / "tuning.live.dat"
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as hero:
                login(staff, "Zdghstaff", PW)
                login(hero, "Zdghero", PW)
                staff.must("dungeon on", "OPEN")
                hero.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                f1 = floor_of(stat(staff, run), 1)
                self.assertEqual(f1["level"], 55)
                staff.sync(f"goto {f1['entry']}")
                mark = len(hero.transcript)
                staff.must("dungeon clear all", "slain")
                said = hero.heard(mark)
                # 990 counted today: 10 at full rate and 6 at half.
                self.assertIn("You earn 13 quest points (floor 1's guardian slain)", said)

                # Tuning: an experiment first.
                staff.must("dungeon tune set timers collapse_empty 0", "Tuning now 17+t1")
                shown = staff.must("dungeon tune show", "default:")
                self.assertIn("default: timers start_cooldown 20 limit_normal 120 limit_hard 140 "
                              "collapse_boss 10 collapse_empty 5", shown)
                self.assertIn("live: timers start_cooldown 20 limit_normal 120 limit_hard 140 "
                              "collapse_boss 10 collapse_empty 0", shown)
                self.assertFalse(overrides.exists())
                staff.must("dungeon tune set features vaults 1", "Refused")
                staff.must("dungeon tune set timers limit_normal 0", "Refused")
                staff.must("dungeon tune save", "Saved to tuning.live.dat")
                saved = overrides.read_text()
                self.assertIn("version 1\n", saved)
                self.assertIn("timers start_cooldown 20 limit_normal 120 limit_hard 140 "
                              "collapse_boss 10 collapse_empty 0\n", saved)
                self.assertTrue(any("action=save" in row for row in log_rows(mud, "tune")))
                # A run keeps the table it started with: the hero's run,
                # emptied, waits its five minutes; a run started now
                # collapses at the next tick but one.
                staff.sync(f"goto {HALL}")
                hero.must("dungeon leave", "warden's hall")
                advance(staff, ticks=2)
                self.assertIn("#%s " % run, staff.must("dungeon list", "Dungeons are"))
                staff.must("dungeon start test 20", "Mind the stairs")
                test_run = run_of(staff)
                staff.sync(f"goto {HALL}")
                advance(staff, ticks=2)
                listing = staff.must("dungeon list", "Dungeons are")
                self.assertNotIn("#%s " % test_run, listing)
                self.assertIn("#%s " % run, listing)
            mud.restart()
            with mud.connect(timeout=120) as staff:
                login(staff, "Zdghstaff", PW)
                shown = staff.must("dungeon tune show", "overrides version 1")
                self.assertIn("collapse_empty 0", shown)
                # A bad overrides file is refused whole; the table stays.
                good = overrides.read_text()
                overrides.write_text(good.replace("limit_normal 120", "limit_normal 9999"))
                staff.must("dungeon reload", "Refused, and the old table kept")
                self.assertIn("collapse_empty 0", staff.must("dungeon tune show", "overrides"))
                # A key the defaults lack is dropped, the rest kept.
                overrides.write_text(good + "no.such.key 3\n")
                staff.must("dungeon reload", "Tuning reloaded")
                # A broken defaults file is refused too.
                defaults = mud.root / "area" / "dungeon" / "tuning.dat"
                shipped = defaults.read_text()
                defaults.write_text(shipped + "rooms 20 30\n")
                staff.must("dungeon reload", "Refused, and the old table kept")
                defaults.write_text(shipped)
                staff.must("dungeon tune reset timers", "Overrides timers cleared")
                self.assertNotIn("timers", overrides.read_text())
                self.assertIn("No overrides", staff.must("dungeon tune show", "Tuning"))
            # The hero's run, still open at the reboot, closed as a crash.
            ends = [row for row in log_rows(mud, "end") if "\trun=%s\t" % run in row]
            self.assertEqual(len(ends), 1)
            self.assertIn("reason=crash", ends[0])


def weaken_guardian(test, staff) -> None:
    """The guardian in staff's room at 1 hit point and wide open to blows.
    SET HP sets the maximum (pool_set_base) and RESTORE fills to it, so
    the order is set then restore; STAT proves 1/1. Armour 2000 leaves
    only the natural miss (a roll of 0), so a fight with it is a round
    or two, never a run of misses."""
    staff.must("set char guardian hp 1", "Hit Points")
    staff.must("restore guardian", "restored.")
    staff.must("set char guardian ac 2000", "armour set to 2000")
    test.assertRegex(staff.must("stat mob guardian", "Hp:"), r"Hp: 1/1\b")


# What a fighter is sent when it falls: a test that waits on a fight
# fails on it at once, not 40 rounds later on what never came.
DEATH = ("You have been KILLED", "You are mortally wounded", "You are incapacitated")


def advance_until_said(staff, client, wanted: str, mark: int, limit: int = 40,
                       fail_on: tuple[str, ...] = ()) -> str:
    said = client.heard(mark)
    for _ in range(limit):
        fell = [text for text in fail_on if text in said]
        if fell:
            raise AssertionError(f"{fell[0]!r} before {wanted!r}: {said[-1500:]!r}")
        if wanted in said:
            return said
        advance(staff, rounds=1)
        said = client.heard(mark)
    raise AssertionError(f"{wanted!r} never came in {limit} rounds: {said[-1500:]!r}")


if __name__ == "__main__":
    unittest.main()
