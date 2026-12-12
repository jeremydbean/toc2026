"""The dungeons' logs (wiki/dungeon-design.md, section 9; the agent notes,
"Dungeons: wave B compare, scaling, logging").

log/dungeons.tsv is public (a row a run, the gear snapshot every 30
minutes); log/dungeons/<yyyymmdd>-<run>.tsv is a run's whole record, on
the host only -- toc-state-sync's log/ mirror leaves the folder out. Every
character is a serial, never a name. tools/dungeon_report.py reads both.
Time-dependent steps use the test clock. Synthetic characters only.
"""
from __future__ import annotations

import io
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, \
    skip_reason

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import dungeon_report  # noqa: E402

import test_state_sync_receipts as receipts  # noqa: E402
from test_dungeon_core import DEATH, advance_until_said, weaken_guardian  # noqa: E402

SKIP = skip_reason()
PW = "Zdglog12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
NAMES = ("Zdlstaff", "Zdlmort")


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


def report(*argv: str) -> str:
    out = io.StringIO()
    with redirect_stdout(out):
        dungeon_report.main(list(argv))
    return out.getvalue()


class SourceTests(unittest.TestCase):
    def test_the_detail_log_is_written_and_kept_off_the_public_sync(self) -> None:
        log = src("dungeonlog.c")
        self.assertIn('#define DLOG_DIR            "../log/dungeons"', log)
        self.assertIn('#define DLOG_TEST_DIR       "../log/dungeons/test"', log)
        self.assertIn("void dungeon_log_event( int run_id, const char *kind, const char *fields )",
                      log)
        # Players by serial: no row is built from a name.
        self.assertNotIn("->name", log)
        sync = (ROOT / "deploy" / "windows-vm" / "toc-state-sync").read_text()
        self.assertIn("--exclude '/dungeons/'", sync)
        # The stub is gone: dungeonlog.c defines it.
        self.assertNotIn("void dungeon_log_event( int run_id", src("dungeon.c"))

    def test_rows_the_design_lists(self) -> None:
        dungeon = src("dungeon.c")
        for kind in ('"run"', '"floor-gen"', '"kill"', '"death"', '"xp"', '"qp"', '"floor"',
                     '"end"'):
            self.assertIn(f"dungeon_log_event( ", dungeon)
            self.assertRegex(dungeon, r"dungeon_log_event\( [^;]*%s" % re.escape(kind), kind)
        # Loot and gem rows come from the loot itself (dungeon_loot.c),
        # through the same formatter, the roll's own fields before name=.
        loot = src("dungeon_loot.c")
        self.assertIn('dungeon_log_item_with( dl_ctx_run, "loot", receiver, obj, source, fields );',
                      loot)
        self.assertIn('dungeon_log_item_with( dl_ctx_run, "gem", receiver, gem, source, fields );',
                      loot)
        self.assertNotIn('dungeon_log_event( dl_ctx_run, "loot"', loot)
        self.assertIn("dungeon_log_tick();", body(dungeon, "void dungeon_update( void )"))
        # Begun with the run (test runs into test/), finished with it.
        self.assertIn("dungeon_log_begin( run->id, test );",
                      body(dungeon, "static DUNGEON_RUN *dungeon_new_run("))
        self.assertIn("dungeon_log_finish( run->id );",
                      body(dungeon, "static void dungeon_collapse("))
        gear = body(src("dungeonlog.c"), "static void dlog_gear_snapshot( void )")
        self.assertIn("is_staff( ch ) || IS_SET( ch->act, PLR_WIZINVIS )", gear)


@unittest.skipIf(receipts.REAL_GIT is None or shutil.which("flock") is None
                 or shutil.which("rsync") is None, "needs git, flock and rsync")
class StateSyncTests(unittest.TestCase):
    """The real toc-state-sync on a tree with both logs: the summary goes
    to the repository, the run files never."""
    setUp = receipts.StateSyncReceiptTests.setUp
    tearDown = receipts.StateSyncReceiptTests.tearDown
    player = receipts.StateSyncReceiptTests.player
    sync = receipts.StateSyncReceiptTests.sync
    remote_files = receipts.StateSyncReceiptTests.remote_files

    def test_run_files_stay_on_the_host(self) -> None:
        (self.live / "log" / "dungeons.tsv").write_text("1\tstart\trun=1\tseed=1\n")
        (self.live / "log" / "dungeons" / "test").mkdir(parents=True)
        (self.live / "log" / "dungeons" / "20261202-1.tsv").write_text("1\trun\tseed=1\n")
        (self.live / "log" / "dungeons" / "test" / "20261202-2.tsv").write_text("x\n")
        done = self.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        files = self.remote_files()
        self.assertIn("log/dungeons.tsv", files)
        self.assertFalse([f for f in files if f.startswith("log/dungeons/")], files)


SYNTHETIC_SUMMARY = """\
{t0}\tstart\trun=1\tmode=normal theme=crypt seed=11 level=20 party=1 tuning=11/aa overrides=0/bb
{t0}\tend\trun=1\treason=boss mode=normal theme=crypt seed=11 level=20 floors=4/4 secs=3000 xp=90000 qp=480 levels=4.60 party=70001:Thi:20>24:+4.60 tuning=11/aa overrides=0/bb
{t0}\tend\trun=2\treason=wipe mode=normal theme=crypt seed=12 level=30 floors=2/4 secs=1200 xp=10 qp=0 levels=0.50 party=70002:War:30>30:+0.50:died tuning=11/aa overrides=0/bb
"""


def synthetic(folder: Path) -> None:
    """A week of gear rows: the dungeon-equipped warrior 20% ahead of the
    others at 31-35; two runs; one run file."""
    t0 = 1_800_000_000
    rows = [SYNTHETIC_SUMMARY.format(t0=t0)]
    for day in range(8):
        t = t0 + day * 86400
        rows.append(f"{t}\tgear\trun=0\tmember=70002:32:warrior:0:50.0:900:240.0:200.0:400.0:0.200"
                    f" share=400\n")
        rows.append(f"{t}\tgear\trun=0\tmember=70003:33:warrior:0:45.0:880:200.0:200.0:400.0:0.000"
                    f" share=0\n")
        rows.append(f"{t}\tgear\trun=0\tmember=70004:21:thief:0:30.0:500:150.0:140.0:300.0:0.062"
                    f" share=100\n")
        rows.append(f"{t}\tgear\trun=0\tmember=70005:22:thief:0:30.0:500:148.0:140.0:300.0:0.050"
                    f" share=0\n")
    (folder / "dungeons.tsv").write_text("".join(rows), encoding="latin-1")
    runs = folder / "dungeons"
    runs.mkdir()
    (runs / "20270115-1.tsv").write_text(
        "1800000000000\trun\tmode=normal seed=11 level=20 g=0.250 hp_scale=1.100 dmg_scale=1.062 "
        "members=70001:20:thief:0:30.0:500:160.0:140.0:300.0:0.125\n"
        "1800000001000\tfloor-gen\tfloor=1 level=20 rooms=24 gear=0.25 g=0.250 hp_scale=1.100 "
        "dmg_scale=1.062 members=70001:20:thief:0:30.0:500:160.0:140.0:300.0:0.125\n"
        "1800000002000\tkill\tfloor=1 role=trash level=18 hp=300 killer=70001\n"
        "1800000003000\txp\tmember=70001 floor=1 xp=1200 levels=0.0100\n"
        "1800000004000\tloot\tvnum=39820 source=trash owner=70001 class=thief quality=3 level=20 "
        "type=5 score10=120 name=a runed dagger\n"
        "1800000005000\tdeath\tmember=70001 floor=1\n"
        "1800000006000\tqp\tmember=70001 qp=105 why=floor 1 cleared\n"
        "1800000007000\tfloor\tfloor=1 kills=20/22 secs=700\n"
        "1800000008000\tend\treason=boss secs=3000\n", encoding="latin-1")


class ReportToolTests(unittest.TestCase):
    def test_hero_xp_flag_skips_characters_at_the_level_cap(self) -> None:
        def run_rows(level: int, remorts: int) -> dict[str, list[dict]]:
            member = f"1:{level}:warrior:{remorts}:1:1:1:1:1:1"
            return {"1": [{"_kind": "run", "members": member},
                          {"_kind": "end", "reason": "boss"}]}

        self.assertEqual(dungeon_report.flags([], run_rows(57, 3)), [])
        self.assertEqual(dungeon_report.flags([], run_rows(50, 0)), [])
        self.assertTrue(any("earned 0 XP" in flag
                            for flag in dungeon_report.flags([], run_rows(55, 2))))

    def test_reports_on_a_synthetic_log(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            synthetic(folder)
            summary = report("--dir", tmp, "summary")
            self.assertRegex(summary, r"\n\s+1 boss\s+20 4/4")
            self.assertRegex(summary, r"\n\s+2 wipe\s+30 2/4")
            self.assertIn("band", summary)
            drift = report("--dir", tmp, "drift")
            # The warrior band: 240 against 200, +20%, every day: flagged.
            self.assertRegex(drift, r"31-35\s+warrior\s+240\.0\s+200\.0\s+20\.0%.*FLAG")
            # The thieves: 150 against 148, under 10%.
            self.assertRegex(drift, r"21-25\s+thief\s+150\.0\s+148\.0\s+1\.4%")
            self.assertNotRegex(drift.split("thief")[1].split("\n")[0], "FLAG")
            flags = report("--dir", tmp, "flags")
            self.assertIn("wipes 50% of runs", flags)
            self.assertIn("deaths a run", flags)
            scaling = report("--dir", tmp, "scaling")
            self.assertRegex(scaling, r"0\.2\s+1\s+1\s+1\.00\s+11\.7")
            one = report("--dir", tmp, "run", "1")
            self.assertIn("experience 1200, quest points 105", one)
            self.assertIn("loot 1", one)
            # The command line runs as a program too.
            done = subprocess.run([sys.executable, str(ROOT / "tools" / "dungeon_report.py"),
                                   "--dir", tmp, "drift"], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertIn("FLAG", done.stdout)

    def test_name_field_takes_the_rest(self) -> None:
        got = dungeon_report.parse_fields("vnum=1 quality=3 name=a runed dagger of Mota")
        self.assertEqual(got["name"], "a runed dagger of Mota")
        self.assertEqual(got["quality"], "3")


@unittest.skipIf(SKIP is not None, SKIP or "")
class LogLive(unittest.TestCase):
    def test_a_run_logged_by_serial(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdlstaff", Levl=70, Room=HALL)
            make(mud, "Zdlmort", Levl=20, Room=HALL, Wimpy=0)
            with mud.connect() as staff, mud.connect() as mort:
                login(staff, "Zdlstaff", PW)
                login(mort, "Zdlmort", PW)
                staff.must("dungeon on", "OPEN")

                # SIMULATE lays a seed's floor out exactly as a run does.
                sim = staff.must("dungeon simulate 4242 20", "floor 1:")
                staff.must("dungeon seed 4242", "seed 4242")
                staff.must("dungeon start test 20", "Mind the stairs")
                test_run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"),
                                      re.M)[-1]
                stat = staff.must(f"dungeon stat {test_run}", "Run #")
                layout = re.search(r"Floor 1: level 20, (\d+) rooms .*layout ([0-9a-f]{8})",
                                   stat)
                self.assertRegex(sim, r"floor 1: %s rooms .*layout %s"
                                 % (layout.group(1), layout.group(2)))
                staff.must(f"dungeon close {test_run}", "closed")
                # A test run's file is under test/, never beside the others.
                tests = list((mud.root / "log" / "dungeons" / "test").glob(f"*-{test_run}.tsv"))
                self.assertEqual(len(tests), 1)
                self.assertFalse(list((mud.root / "log" / "dungeons").glob(f"*-{test_run}.tsv")))

                # A mortal's run: the guardian, a death, then staff close it.
                mort.must("dungeon start", "Mind the stairs")
                run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
                stat = staff.must(f"dungeon stat {run}", "Run #")
                stairs = int(re.search(r"Floor 1: level \d+, \d+ rooms \(entry \d+, stairs (\d+)\)",
                                       stat).group(1))
                staff.sync(f"goto {stairs}")
                staff.must("dungeon clear", "slain")
                weaken_guardian(self, staff)
                staff.must("set char zdlmort hp 5000", "Hit Points")
                staff.must("restore zdlmort", "restored.")      # never stunned
                staff.must(f"transfer zdlmort {stairs}", "")
                staff.sync(f"goto {HALL}")
                mark = len(mort.transcript)
                mort.heard(mark)        # the transfer's room, read first
                mark = len(mort.transcript)
                mort.sync("kill guardian")
                advance_until_said(staff, mort, "stair down lies open", mark, fail_on=DEATH)
                staff.sync(f"goto {stairs}")
                staff.sync("slay zdlmort")
                staff.sync(f"goto {HALL}")
                # A tick writes the buffer out; the report reads it.
                advance(staff, ticks=1)
                files = list((mud.root / "log" / "dungeons").glob(f"*-{run}.tsv"))
                self.assertEqual(len(files), 1)
                text = files[0].read_text(encoding="latin-1")
                kinds = [line.split("\t")[1] for line in text.splitlines()]
                for kind in ("floor-gen", "run", "kill", "xp", "qp", "floor", "death"):
                    self.assertIn(kind, kinds)
                self.assertRegex(text, r"\trun\t.*members=\d+:20:\w+:0:")
                self.assertRegex(text, r"\tfloor-gen\t.*g=0\.000 hp_scale=1\.000")
                self.assertTrue(all(re.match(r"^\d{13}\t[a-z-]+\t", line)
                                    for line in text.splitlines()), text[:500])
                said = staff.must(f"dungeon report {run}", "rows:")
                self.assertRegex(said, r"experience [1-9]\d*, quest points [1-9]")
                staff.must(f"dungeon close {run}", "closed")
                text = files[0].read_text(encoding="latin-1")
                self.assertEqual(text.splitlines()[-1].split("\t")[1], "end")

                # The gear snapshot every 30 minutes: the mortal, not staff.
                mort.sync("stand")
                before = (mud.root / "log" / "dungeons.tsv").read_text(encoding="latin-1")
                for _ in range(3):
                    advance(staff, ticks=10)
                    mort.sync("look")       # not idle into the void
                summary = (mud.root / "log" / "dungeons.tsv").read_text(encoding="latin-1")
                gear = [r for r in summary[len(before):].splitlines() if "\tgear\t" in r]
                self.assertEqual(len(gear), 1, gear)
                self.assertRegex(gear[0], r"\tmember=\d+:20:\w+:0:[\d.]+:\d+:[\d.]+:[\d.]+:"
                                          r"[\d.]+:[\d.]+ share=0$")

                # Nobody's name in either log.
                for path in [mud.root / "log" / "dungeons.tsv",
                             *(mud.root / "log" / "dungeons").rglob("*.tsv")]:
                    content = path.read_text(encoding="latin-1")
                    for name in NAMES:
                        self.assertNotIn(name, content, path)
                        self.assertNotIn(name.lower(), content, path)

                # The report tool reads the game's own log/.
                out = report("--dir", str(mud.root / "log"), "summary")
                self.assertRegex(out, r"\n\s+%s close" % run)
                report("--dir", str(mud.root / "log"), "drift")
                report("--dir", str(mud.root / "log"), "scaling")


if __name__ == "__main__":
    unittest.main()
