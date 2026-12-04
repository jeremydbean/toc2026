"""The dungeons' nightly auto-balancer, phase 4 (wiki/dungeon-design.md,
sections 9 and 12; the agents' notes, "Dungeons phase 4: auto-balancer (off)").

tools/dungeon_report.py --autotune, on synthetic logs in a temporary tree
(never the repository's area/ or log/):
- the switch OFF (no area/dungeon_autotune.txt, or "off"): nothing written;
- thin evidence (under 30 runs under the tuning in force): no change;
- a clear trend: one bounded move (at most 5%) toward the target, inside the
  tool's fixed limits, written only to tuning.live.dat with a reason line,
  checked by the game's own rules; the next night holds (no runs under the
  new version yet);
- a proposal the game's check refuses: exit 2, nothing written;
- --dry-run prints the proposal and writes nothing;
- an unwritable file: exit 3, nothing written.
The game: DUNGEON AUTOTUNE ON/OFF/STATUS persists across a restart, RELOAD
and the tick name each change and its reason on WIZINFO. The units parse and
toc-install-units (run by toc-deploy) installs them; the switch file is on
every state and deploy-exclude list.
"""
from __future__ import annotations

import fcntl
import fnmatch
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, find_binary, login, \
    patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools" / "dungeon_report.py"
VM = ROOT / "deploy" / "windows-vm"
sys.path.insert(0, str(ROOT / "tools"))
import dungeon_report  # noqa: E402

SKIP = skip_reason()
MERC = find_binary()
PW = "Zdautotune1"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
SWITCH = "area/dungeon_autotune.txt"
LIVE = "area/dungeon/tuning.live.dat"
DVER = dungeon_report.tuning_read(ROOT / "area" / "dungeon" / "tuning.dat")[0]


def effective_hash(root: Path) -> str:
    """The effective tuning's hash for the tree at root, as the game stamps
    it on a run (tuning=VERSION/HASH) and its check prints it."""
    live = root / LIVE
    text = live.read_text(encoding="latin-1") if live.exists() else ""
    ok, said = dungeon_report.autotune_check(MERC, root / "area" / "dungeon" / "tuning.dat", text)
    assert ok, said
    return said.splitlines()[0].split()[2]


def end_row(run: int, *, mode: str = "normal", reason: str = "boss", died: bool = False,
            gain: float = 4.4, overrides: str = "0", secs: int = 3000,
            tuning_hash: str = "0000abcd") -> str:
    party = f"{100 + run}:warrior:20>24:{gain:+.2f},{200 + run}:mage:21>25:{gain:+.2f}"
    if died:
        party += ":died"
    return (f"{1764633600 + run}\tend\trun={run}\treason={reason} mode={mode} theme=crypt "
            f"affixes=- seed={run} level=20 floors=4/4 secs={secs} xp=1000 qp=100 "
            f"levels={gain:.2f} party={party} tuning={DVER}/{tuning_hash} "
            f"overrides={overrides}/00000000\n")


class World:
    """A game tree in a temporary directory: the shipped tuning.dat, the
    switch, a log/ of synthetic runs."""

    def __init__(self, root: Path, switch: str | None = "on\n") -> None:
        self.root = root
        (root / "area" / "dungeon").mkdir(parents=True)
        (root / "log" / "dungeons").mkdir(parents=True)
        shutil.copy2(ROOT / "area" / "dungeon" / "tuning.dat", root / "area" / "dungeon")
        if switch is not None:
            (root / SWITCH).write_text(switch)
        (root / "log" / "dungeons.tsv").write_text("")

    def runs(self, n: int, start: int = 1, **kw) -> None:
        """Runs played under the tuning this tree has now, unless told."""
        kw.setdefault("tuning_hash", effective_hash(self.root))
        with open(self.root / "log" / "dungeons.tsv", "a") as f:
            for i in range(start, start + n):
                f.write(end_row(i, **kw))

    def tool(self, *extra: str) -> subprocess.CompletedProcess:
        return subprocess.run([sys.executable, str(TOOL), "--autotune", "--root", str(self.root),
                               "--merc", str(MERC), *extra],
                              capture_output=True, text=True, timeout=120)

    def snapshot(self) -> dict[str, str]:
        out = {}
        for p in sorted(self.root.rglob("*")):
            if p.is_file():
                out[str(p.relative_to(self.root))] = hashlib.sha256(p.read_bytes()).hexdigest()
        return out

    def live(self) -> dict[str, list[str]]:
        return dungeon_report.tuning_read(self.root / LIVE)[1]

    def log_rows(self, kind: str = "autotune") -> list[str]:
        return [r for r in (self.root / "log" / "dungeons.tsv").read_text().splitlines()
                if r.split("\t")[1:2] == [kind]]


def field(words: list[str], name: str) -> float:
    return float(words[words.index(name) + 1])


@unittest.skipIf(MERC is None, "no built server binary (the game's check is the merc binary)")
class ToolTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.w = World(Path(self._tmp.name))

    def tearDown(self) -> None:
        for p in (self.w.root / "area" / "dungeon", self.w.root / "area"):
            os.chmod(p, 0o755)
        self._tmp.cleanup()

    def test_switch_off_writes_nothing(self) -> None:
        for switch in (None, "off\n", "onward\n"):
            with self.subTest(switch=switch):
                sw = self.w.root / SWITCH
                if switch is None:
                    sw.unlink(missing_ok=True)
                else:
                    sw.write_text(switch)
                self.w.runs(40, died=True)
                before = self.w.snapshot()
                done = self.w.tool()
                self.assertEqual(done.returncode, 0, done.stderr)
                self.assertIn("OFF", done.stdout)
                self.assertEqual(self.w.snapshot(), before, "nothing written")
                self.assertFalse((self.w.root / LIVE).exists())

    def test_thin_evidence_changes_nothing(self) -> None:
        self.w.runs(29, died=True)            # 0.5 deaths a run, but 29 runs
        done = self.w.tool()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertFalse((self.w.root / LIVE).exists())
        self.assertIn("only 29 runs", done.stdout)
        self.assertEqual(len(self.w.log_rows()), 1)
        self.assertIn("result=hold", self.w.log_rows()[0])
        # Runs under another overrides version, or a TUNE experiment, are
        # not evidence for the tuning in force.
        self.w.runs(40, start=100, died=True, overrides="7")
        with open(self.w.root / "log" / "dungeons.tsv", "a") as f:
            for i in range(200, 240):
                f.write(end_row(i, died=True, tuning_hash=effective_hash(self.w.root))
                        .replace(f"tuning={DVER}/", f"tuning={DVER}+t1/"))
        self.assertEqual(self.w.tool().returncode, 0)
        self.assertFalse((self.w.root / LIVE).exists())

    def test_runs_under_other_values_of_the_same_version_are_not_evidence(self) -> None:
        # tuning.dat's values changed and its version did not (d9a21d0f6,
        # Dec 4, 2026: role.dmg trash 1.0 -> 0.85, still version 16). The
        # runs before the change carry the old values' hash, and must not be
        # pooled with the runs after it.
        dat = self.w.root / "area" / "dungeon" / "tuning.dat"
        shipped = dat.read_text(encoding="latin-1")
        self.assertIn("role.dmg          trash 0.85 ", shipped)
        dat.write_text(shipped.replace("role.dmg          trash 0.85 ",
                                       "role.dmg          trash 1.0 "), encoding="latin-1")
        before = effective_hash(self.w.root)
        dat.write_text(shipped, encoding="latin-1")
        self.assertNotEqual(before, effective_hash(self.w.root))
        self.w.runs(40, died=True, tuning_hash=before)
        done = self.w.tool()
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertFalse((self.w.root / LIVE).exists())
        self.assertIn("result=hold runs=0", self.w.log_rows()[-1])
        # The same evidence under the values in force moves the tuning.
        self.w.runs(40, start=100, died=True)
        done = self.w.tool()
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn("role.dmg", self.w.live())
        self.assertIn("over 40 runs", done.stdout)

    def test_a_clear_trend_moves_at_most_five_percent_toward_target(self) -> None:
        tuning_dat = (self.w.root / "area" / "dungeon" / "tuning.dat").read_bytes()
        self.w.runs(40, died=True)            # 0.5 deaths a run > 0.3
        done = self.w.tool()
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        live = self.w.live()
        self.assertEqual(set(live), {"role.dmg"}, "only the key the trend names")
        self.assertEqual(live["role.dmg"], ["trash", "0.808", "mini", "1.235", "boss", "1.425"])
        text = (self.w.root / LIVE).read_text()
        self.assertRegex(text, r"(?m)^# autotune \d+ ")
        self.assertRegex(text, r"(?m)^# autotune-why role\.dmg trash 0\.85 -> 0\.808, mini 1\.3 -> "
                               r"1\.235, boss 1\.5 -> 1\.425: deaths a run .* over 40 runs$")
        self.assertRegex(text, r"(?m)^version 1$")
        self.assertEqual((self.w.root / "area" / "dungeon" / "tuning.dat").read_bytes(), tuning_dat,
                         "never the defaults")
        self.assertFalse(list((self.w.root / "area" / "dungeon").glob("*.tmp")))
        rows = self.w.log_rows()
        self.assertEqual(len(rows), 1)
        self.assertIn("result=changed", rows[0])
        self.assertIn("keys=role.dmg", rows[0])
        # The game's own check takes it.
        ok, said = dungeon_report.autotune_check(MERC, self.w.root / "area" / "dungeon" /
                                                 "tuning.dat", text)
        self.assertTrue(ok, said)
        # The next night: no runs under version 1 yet, so it holds.
        done = self.w.tool()
        self.assertEqual(done.returncode, 0)
        self.assertEqual((self.w.root / LIVE).read_text(), text)
        # Thirty more runs under version 1, still dying: another 5%, and
        # never past the fixed limit (role.dmg boss 1.0-2.0, trash 0.7-1.3).
        self.w.runs(40, start=300, died=True, overrides="1")
        self.assertEqual(self.w.tool().returncode, 0)
        self.assertEqual(self.w.live()["role.dmg"],
                         ["trash", "0.768", "mini", "1.174", "boss", "1.354"])
        self.assertIn("version 2", (self.w.root / LIVE).read_text())

    def test_limits_hold_and_staff_values_outside_them_are_left(self) -> None:
        (self.w.root / LIVE).write_text("version 3\nxp.run.levels normal 4.9 hard 4.9\n"
                                        "role.dmg trash 1.0 mini 1.3 boss 3.0\n")
        # Few levels a run (3.0 < 3.5) and deaths: levels up, capped at 4.95.
        self.w.runs(40, gain=3.0, died=True, overrides="3")
        done = self.w.tool()
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        live = self.w.live()
        self.assertEqual(field(live["xp.run.levels"], "normal"), 4.95)   # not 5.145
        self.assertEqual(field(live["xp.run.levels"], "hard"), 4.9)
        self.assertEqual(field(live["role.dmg"], "trash"), 0.95)
        self.assertEqual(field(live["role.dmg"], "boss"), 3.0, "outside its limits: staff's")
        self.assertIn("left to staff", done.stdout)
        # Floor times from the run files: too long, so trash hit points
        # come down 5% (0.55 -> 0.523).
        self.w.runs(35, start=500, overrides="4")
        for run in range(500, 535):
            (self.w.root / "log" / "dungeons" / f"20261202-{run}.tsv").write_text(
                "".join(f"{1764633600000 + f}\tfloor\tfloor={f} kills=20/20 secs=1800\n"
                        for f in range(1, 5)))
        done = self.w.tool()
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertEqual(field(self.w.live()["role.hp"], "trash"), 0.523)
        self.assertEqual(field(self.w.live()["role.hp"], "boss"), 6)

    def test_a_proposal_the_game_refuses_is_not_written(self) -> None:
        # A defaults file the game refuses (a negative jeweler fee): any
        # layering over it is refused, so nothing may be written.
        dat = self.w.root / "area" / "dungeon" / "tuning.dat"
        self.w.runs(40, died=True)
        dat.write_text(re.sub(r"(?m)^jeweler(\s+)unsocket 5", r"jeweler\1unsocket -5",
                              dat.read_text()))
        done = self.w.tool()
        self.assertEqual(done.returncode, 2, done.stdout + done.stderr)
        self.assertIn("refused", done.stderr)
        self.assertFalse((self.w.root / LIVE).exists())
        self.assertIn("result=refused", self.w.log_rows()[-1])
        # The check is the game's: a value its validator refuses.
        ok, said = dungeon_report.autotune_check(
            MERC, ROOT / "area" / "dungeon" / "tuning.dat",
            "version 2\nrole.hp trash 0.8 mini 2.5 boss 25\n")
        self.assertFalse(ok)
        self.assertIn("role.hp boss", said)
        ok, said = dungeon_report.autotune_check(
            MERC, ROOT / "area" / "dungeon" / "tuning.dat",
            "# autotune 1\nversion 2\nrole.hp trash 0.8 mini 2.5 boss 5.7\n")
        self.assertTrue(ok, said)

    def test_dry_run_prints_and_writes_nothing(self) -> None:
        self.w.runs(40, died=True)
        for switch in ("on\n", "off\n"):
            with self.subTest(switch=switch):
                (self.w.root / SWITCH).write_text(switch)
                before = self.w.snapshot()
                done = self.w.tool("--dry-run")
                self.assertEqual(done.returncode, 0, done.stderr)
                self.assertIn("Dry run", done.stdout)
                self.assertIn("role.dmg trash 0.808", done.stdout)
                self.assertEqual(self.w.snapshot(), before)

    @unittest.skipIf(hasattr(os, "geteuid") and os.geteuid() == 0, "root writes anywhere")
    def test_an_unwritable_file_exits_non_zero_and_writes_nothing(self) -> None:
        self.w.runs(40, died=True)
        before = self.w.snapshot()
        os.chmod(self.w.root / "area" / "dungeon", 0o555)
        done = self.w.tool()
        os.chmod(self.w.root / "area" / "dungeon", 0o755)
        self.assertEqual(done.returncode, 3, done.stdout + done.stderr)
        self.assertIn("cannot write", done.stderr)
        self.assertEqual(self.w.snapshot(), before)
        # The file itself read-only.
        (self.w.root / LIVE).write_text("version 5\n")
        os.chmod(self.w.root / LIVE, 0o444)
        before = self.w.snapshot()
        done = self.w.tool()
        self.assertEqual(done.returncode, 3)
        self.assertEqual(self.w.snapshot(), before)
        # No game binary to check with: exit 4, nothing written.
        os.chmod(self.w.root / LIVE, 0o644)
        before = self.w.snapshot()
        done = subprocess.run([sys.executable, str(TOOL), "--autotune", "--root",
                               str(self.w.root), "--merc", str(self.w.root / "no-merc")],
                              capture_output=True, text=True, timeout=60)
        self.assertEqual(done.returncode, 4, done.stdout + done.stderr)
        self.assertEqual(self.w.snapshot(), before)


class UnitAndListTests(unittest.TestCase):
    def parse(self, path: Path) -> dict[str, dict[str, list[str]]]:
        sections: dict[str, dict[str, list[str]]] = {}
        current = None
        for n, line in enumerate(path.read_text().splitlines(), 1):
            if not line.strip() or line.lstrip().startswith(("#", ";")):
                continue
            m = re.fullmatch(r"\[(\w+)\]", line)
            if m:
                current = sections.setdefault(m.group(1), {})
                continue
            key, eq, value = line.partition("=")
            self.assertTrue(eq and current is not None and re.fullmatch(r"[A-Za-z]+", key),
                            f"{path.name}:{n}: {line!r}")
            current.setdefault(key, []).append(value)
        return sections

    def test_the_units_parse(self) -> None:
        service = self.parse(VM / "toc-dungeon-autotune.service")
        timer = self.parse(VM / "toc-dungeon-autotune.timer")
        self.assertEqual(set(service), {"Unit", "Service"})
        self.assertEqual(set(timer), {"Unit", "Timer", "Install"})
        s = {k: v[-1] for k, v in service["Service"].items()}
        self.assertEqual(s["Type"], "oneshot")
        self.assertEqual((s["User"], s["Group"]), ("toc", "toc"))
        self.assertEqual(s["Nice"], "19")
        self.assertEqual(s["IOSchedulingClass"], "idle")
        exe = s["ExecStart"].split()
        self.assertEqual(exe[0], "/usr/bin/python3")
        self.assertEqual(exe[1], "/srv/toc/current/tools/dungeon_report.py")
        self.assertIn("--autotune", exe)
        self.assertNotIn("--dry-run", exe)
        self.assertTrue((ROOT / exe[1].replace("/srv/toc/current/", "")).is_file())
        self.assertEqual(s["ReadWritePaths"].split(),
                         ["/srv/toc/current/area/dungeon", "/srv/toc/current/log"])
        t = {k: v[-1] for k, v in timer["Timer"].items()}
        self.assertRegex(t["OnCalendar"], r"^\*-\*-\* \d\d:\d\d:\d\d$")
        self.assertEqual(timer["Install"]["WantedBy"], ["timers.target"])
        if shutil.which("systemd-analyze"):
            with tempfile.TemporaryDirectory() as tmp:
                for name in ("toc-dungeon-autotune.service", "toc-dungeon-autotune.timer"):
                    shutil.copy2(VM / name, tmp)
                done = subprocess.run(["systemd-analyze", "verify",
                                       str(Path(tmp) / "toc-dungeon-autotune.timer"),
                                       str(Path(tmp) / "toc-dungeon-autotune.service")],
                                      capture_output=True, text=True, timeout=60)
                said = [line for line in (done.stdout + done.stderr).splitlines()
                        if "/srv/toc" not in line and "toc" not in line.split(":")[-1]]
                bad = [line for line in said
                       if re.search(r"Unknown (key|section)|[Ii]nvalid|Failed to parse", line)]
                self.assertEqual(bad, [], done.stdout + done.stderr)

    def test_toc_deploy_installs_them(self) -> None:
        import test_ops_units
        with tempfile.TemporaryDirectory() as tmp:
            host = test_ops_units.FakeHost(Path(tmp))
            done = host.install()
            self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
            for unit in ("toc-dungeon-autotune.service", "toc-dungeon-autotune.timer"):
                self.assertEqual((host.units / unit).read_text(), (VM / unit).read_text())
            # Its timer as every other; the service is never started here.
            self.assertIn("systemctl enable --now toc-dungeon-autotune.timer", host.calls())
            self.assertFalse([c for c in host.calls() if "toc-dungeon-autotune.service" in c
                              and c.split()[1] in ("start", "restart", "enable")])
        deploy = (VM / "toc-deploy").read_text()
        self.assertIn('sh "$BUILD/deploy/windows-vm/toc-install-units" "$BUILD/deploy/windows-vm"',
                      deploy)
        self.assertIn("toc-dungeon-autotune.timer", (ROOT / "deploy" / "toc-restore").read_text())

    def test_a_bare_box_restore_enables_and_verifies_it(self) -> None:
        """Review, Dec 4 2026: toc-restore installed the timer but never
        enabled it, so toc-install-units' first run recorded it as one a
        person had switched off and it stayed off for good. It is enabled
        as the heartbeat is, before toc-install-units, and is among the
        units the restore verifies (wanted, after the --)."""
        restore = (ROOT / "deploy" / "toc-restore").read_text()
        services = restore.split('say "wiring up the services"', 1)[1]
        enable = ('systemctl enable --now toc-dungeon-autotune.timer || '
                  'not_enabled="$not_enabled toc-dungeon-autotune.timer"')
        self.assertIn(enable, services)
        self.assertLess(services.index(enable),
                        services.index('sh "$BUILD/deploy/windows-vm/toc-install-units"'))
        self.assertLess(services.index("systemctl enable --now toc-heartbeat.timer"),
                        services.index(enable))
        verify = services.split("verify_all toc-game.service", 1)[1].split("verified=$?", 1)[0]
        wanted = verify.split(" -- ", 1)[1].replace("\\\n", " ").split()
        self.assertIn("toc-dungeon-autotune.timer", wanted)
        self.assertIn("toc-heartbeat.timer", wanted)

    def test_the_switch_is_state_never_deployed(self) -> None:
        sys.path.insert(0, str(ROOT / "scripts" / "ci"))
        import classify  # noqa: E402
        path, name = SWITCH, SWITCH.split("/", 1)[1]
        sync = (VM / "toc-state-sync").read_text()
        self.assertIn(path, re.search(r'STATE_FILES="([^"]*)"', sync).group(1).split())
        for script in (VM / "toc-deploy", ROOT / "scripts" / "toc_sync_area.sh"):
            runtime = script.read_text().split("runtime_txt=", 1)[1].split('"')[1].split()
            self.assertIn(name, runtime, script.name)
        self.assertIn(f":(exclude){path}", (VM / "toc-auto-deploy").read_text())
        workflow = (ROOT / ".github" / "workflows" / "validate.yml").read_text()
        ignored = re.findall(r"- '([^']+)'", workflow[workflow.index("paths-ignore:"):
                                                      workflow.index("pull_request:")])
        self.assertIn(path, ignored)
        self.assertTrue(any(fnmatch.fnmatchcase(path, g) for g in classify.STATE_GLOBS))
        self.assertIn(path, classify.DEPLOY_EXCLUDES)
        self.assertIn(f'"{name}"', (ROOT / "tests" / "live_mud.py").read_text())
        self.assertIn(path, (ROOT / ".gitignore").read_text().splitlines())

    def test_the_dungeon_c_hook_is_small_and_marked(self) -> None:
        src = (ROOT / "src" / "dungeon.c").read_text(encoding="latin-1")
        self.assertEqual(src.count("dungeon_autotune_"), 2)  # the dispatch and the RELOAD note
        self.assertIn("phase 4 hook: the auto-balancer's pickup", src)


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


@unittest.skipIf(SKIP is not None, SKIP or "")
class GameTests(unittest.TestCase):
    def test_switch_persists_and_changes_are_named_on_wizinfo(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdatstaff", Levl=70, Room=HALL)
            switch = mud.root / SWITCH
            live = mud.root / LIVE
            with mud.connect(timeout=120) as staff:
                login(staff, "Zdatstaff", PW)
                said = staff.must("dungeon autotune", "auto-balancer is OFF")
                self.assertIn("at most 5%", said)
                self.assertFalse(switch.exists(), "OFF by default, no file")
                staff.must("dungeon autotune on", "auto-balancer is ON")
                self.assertEqual(switch.read_text(), "on\n")
            mud.restart()
            with mud.connect(timeout=120) as staff:
                login(staff, "Zdatstaff", PW)
                staff.must("dungeon autotune status", "auto-balancer is ON")
                # The tool on this world, as the timer runs it.
                stamp = effective_hash(mud.root)
                with open(mud.root / "log" / "dungeons.tsv", "a") as f:
                    for i in range(1, 41):
                        f.write(end_row(9000 + i, died=True, tuning_hash=stamp))
                done = subprocess.run([sys.executable, str(TOOL), "--autotune", "--root",
                                       str(mud.root), "--merc", str(MERC)],
                                      capture_output=True, text=True, timeout=120)
                self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
                self.assertIn("role.dmg", live.read_text())
                # RELOAD loads it and names the change and why.
                said = staff.must("dungeon reload", "Dungeon auto-balancer: role.dmg")
                self.assertIn("Tuning reloaded", said)
                self.assertRegex(said, r"\[WIZINFO\] Dungeon auto-balancer: role\.dmg trash "
                                       r"0\.85 -> 0\.808.*deaths a run")
                self.assertIn("role.dmg", staff.must("dungeon tune show", "Tuning"))
                self.assertIn("loaded", staff.must("dungeon autotune status", "last change"))
                stamp = re.search(r"(?m)^# autotune (\d+)", live.read_text()).group(1)
                self.assertIn(f"announced {stamp}", switch.read_text())
                # Said once: another RELOAD names nothing new.
                self.assertNotIn("auto-balancer:", staff.must("dungeon reload", "Tuning reloaded"))
                # A new change the tool wrote is loaded at the tick, ON only.
                live.write_text(live.read_text()
                                .replace(f"# autotune {stamp}", f"# autotune {int(stamp) + 1}")
                                .replace("# autotune-why role.dmg",
                                         "# autotune-why role.hp trash 0.8 -> 0.76: floor "
                                         "seconds 1800, target 405-1215, over 35 runs\n"
                                         "# autotune-why role.dmg")
                                .replace("\nversion 1\n", "\nversion 2\nrole.hp trash 0.76 "
                                                          "mini 2.5 boss 6\n"))
                said = advance(staff, ticks=1)
                self.assertIn("Dungeon auto-balancer: tuning.live.dat version 2 loaded at the "
                              "tick; changed: role.hp", said)
                self.assertIn("Dungeon auto-balancer: role.hp trash 0.8 -> 0.76", said)
                self.assertNotIn("auto-balancer", advance(staff, ticks=1), "once")
                # Never over an unsaved TUNE experiment: held, said once.
                staff.must("dungeon tune set floors normal 3", "Tuning now")
                live.write_text(live.read_text().replace(f"# autotune {int(stamp) + 1}",
                                                         f"# autotune {int(stamp) + 2}"))
                self.assertIn("waits: an unsaved TUNE experiment", advance(staff, ticks=1))
                self.assertNotIn("auto-balancer", advance(staff, ticks=1))
                staff.must("dungeon autotune off", "auto-balancer is OFF")
                self.assertTrue(switch.read_text().startswith("off\n"))
            mud.restart()
            with mud.connect(timeout=120) as staff:
                login(staff, "Zdatstaff", PW)
                staff.must("dungeon autotune", "auto-balancer is OFF")
                # OFF: the tick leaves a new file alone, and so does the tool.
                self.assertNotIn("auto-balancer", advance(staff, ticks=2))
                before = live.read_text()
                done = subprocess.run([sys.executable, str(TOOL), "--autotune", "--root",
                                       str(mud.root), "--merc", str(MERC)],
                                      capture_output=True, text=True, timeout=120)
                self.assertEqual(done.returncode, 0)
                self.assertEqual(live.read_text(), before)
            rows = [r for r in (mud.root / "log" / "dungeons.tsv").read_text().splitlines()
                    if "\tautotune\t" in r]
            self.assertTrue(any("who=staff on=1" in r for r in rows), rows)
            self.assertTrue(any("result=loaded" in r and "how=reload" in r for r in rows), rows)
            self.assertTrue(any("result=loaded" in r and "how=tick" in r for r in rows), rows)


# ------------------------------------------- post-fix audit 2 (Dec 4, 2026)

def _shipped_row(key: str) -> str:
    return next(line for line in (ROOT / "area" / "dungeon" / "tuning.dat")
                .read_text(encoding="latin-1").splitlines() if line.split()[:1] == [key])


def old_event_rows() -> tuple[str, str]:
    """event.size and event.power as a TUNE SAVE wrote them before Dec 4's
    champion_first and champion_dmg, with staff values in them."""
    size = re.sub(r" champion_first \S+ \S+", "", _shipped_row("event.size"))
    power = re.sub(r" champion_dmg \S+", "", _shipped_row("event.power"))
    size = re.sub(r"(?<=event\.size)(\s+)champion \S+ \S+", r"\1champion 4 6", size)
    power = re.sub(r"lesser \S+", "lesser 0.4", power)
    assert "champion_first" not in size and "champion_dmg" not in power
    return " ".join(size.split()), " ".join(power.split())


def old_overrides(version: int) -> str:
    size, power = old_event_rows()
    return f"version {version}\nfloors normal 3 hard 5\n{size}\n{power}\n"


def hold_tool(root: Path, hold: Path) -> subprocess.Popen:
    """The tool, paused past its check and before its commit until `hold`
    goes (TOC_AUTOTUNE_HOLD); returns once it is there."""
    hold.write_text("hold\n")
    proc = subprocess.Popen([sys.executable, str(TOOL), "--autotune", "--root", str(root),
                             "--merc", str(MERC)], stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, text=True,
                            env={**os.environ, "TOC_AUTOTUNE_HOLD": str(hold)})
    waiting = Path(str(hold) + ".waiting")
    deadline = time.monotonic() + 120
    while not waiting.exists():
        if proc.poll() is not None or time.monotonic() > deadline:
            out, err = proc.communicate()
            raise AssertionError(f"the tool never reached its commit: {out}{err}")
        time.sleep(0.05)
    waiting.unlink()
    return proc


def release(proc: subprocess.Popen, hold: Path) -> tuple[int, str]:
    hold.unlink()
    out, err = proc.communicate(timeout=120)
    return proc.returncode, out + err


class DirLock:
    """The tuning writers' lock, held by the test (as the game holds it)."""

    def __init__(self, folder: Path) -> None:
        self.folder = folder

    def __enter__(self) -> "DirLock":
        self.fd = os.open(self.folder, os.O_RDONLY)
        fcntl.flock(self.fd, fcntl.LOCK_EX)
        return self

    def __exit__(self, *exc) -> None:
        os.close(self.fd)


@unittest.skipIf(MERC is None, "no built server binary (the game's check is the merc binary)")
class CommitRaceTests(unittest.TestCase):
    """Staff acting while the tool measures and checks: its commit, under
    the lock, sees the change and writes nothing (exit 5, result=conflict)."""

    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.w = World(Path(self._tmp.name) / "world")
        self.hold = Path(self._tmp.name) / "hold"

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def test_staff_off_while_the_check_runs_is_not_overridden(self) -> None:
        self.w.runs(40, died=True)
        proc = hold_tool(self.w.root, self.hold)
        (self.w.root / SWITCH).write_text("off\nannounced 5\n")    # DUNGEON AUTOTUNE OFF
        code, said = release(proc, self.hold)
        self.assertEqual(code, 5, said)
        self.assertIn("turned OFF", said)
        self.assertFalse((self.w.root / LIVE).exists())
        self.assertFalse(list((self.w.root / "area" / "dungeon").glob("*.tmp")))
        self.assertIn("result=conflict", self.w.log_rows()[-1])
        self.assertIn("turned OFF", self.w.log_rows()[-1])

    def test_staff_tuning_saved_while_the_check_runs_is_kept(self) -> None:
        (self.w.root / LIVE).write_text("version 3\nfloors normal 3 hard 5\n")
        self.w.runs(40, died=True, overrides="3")
        proc = hold_tool(self.w.root, self.hold)
        saved = "version 4\nfloors normal 2 hard 5\n"                  # DUNGEON TUNE SAVE
        (self.w.root / LIVE).write_text(saved)
        code, said = release(proc, self.hold)
        self.assertEqual(code, 5, said)
        self.assertIn("tuning.live.dat changed", said)
        self.assertEqual((self.w.root / LIVE).read_text(), saved, "staff's save kept")
        self.assertIn("result=conflict", self.w.log_rows()[-1])
        # An announcement-only rewrite of the switch (still on), and the
        # file rewritten with the same bytes, are no conflict.
        self.w.runs(40, start=100, died=True, overrides="4")
        proc = hold_tool(self.w.root, self.hold)
        (self.w.root / SWITCH).write_text("on\nannounced 9\n")
        (self.w.root / LIVE).write_text(saved)
        code, said = release(proc, self.hold)
        self.assertEqual(code, 0, said)
        self.assertIn("role.dmg", self.w.live())

    def test_the_commit_waits_for_the_lock(self) -> None:
        self.w.runs(40, died=True)
        proc = hold_tool(self.w.root, self.hold)
        with DirLock(self.w.root / "area" / "dungeon"):
            self.hold.unlink()
            time.sleep(1.0)
            self.assertIsNone(proc.poll(), "waits while the game holds the lock")
            self.assertFalse((self.w.root / LIVE).exists())
            # What the game writes under the lock, the tool sees after it.
            (self.w.root / LIVE).write_text("version 1\nfloors normal 3 hard 5\n")
        out, err = proc.communicate(timeout=120)
        self.assertEqual(proc.returncode, 5, out + err)
        self.assertEqual((self.w.root / LIVE).read_text(), "version 1\nfloors normal 3 hard 5\n")


@unittest.skipIf(MERC is None, "no built server binary (the game's check is the merc binary)")
class OldEventRowTests(unittest.TestCase):
    """An overrides file saved before event.size champion_first and
    event.power champion_dmg: the missing fields take the default, the
    staff values stay, a bad or doubled field is still refused."""

    DAT = ROOT / "area" / "dungeon" / "tuning.dat"

    def check(self, text: str) -> tuple[bool, str]:
        return dungeon_report.autotune_check(MERC, self.DAT, text)

    def test_tune_check_takes_an_old_row_and_refuses_bad_fields(self) -> None:
        ok, said = self.check(old_overrides(7))
        self.assertTrue(ok, said)
        self.assertRegex(said, r"^ok 7 [0-9a-f]{8}$")
        size, power = old_event_rows()
        for bad, why in ((size.replace("champion 4 6", "champion 4 6 champion 4 6"),
                          "event.size: champion twice"),
                         (power + " bogus 1", "no field bogus"),
                         (power.replace("lesser 0.4", "lesser 7"), "lesser must be"),
                         (size.replace("champion 4 6", "champion 6 4"), "least is above"),
                         (power.replace("lesser 0.4", "lesser"), "lesser"),
                         ("event.size 3 5", "no field 3")):
            with self.subTest(bad=bad):
                ok, said = self.check(f"version 7\nfloors normal 3 hard 5\n{bad}\n")
                self.assertFalse(ok, bad)
                self.assertIn(why, said)

    def test_the_tools_layering_is_the_games(self) -> None:
        defaults = dungeon_report.tuning_read(self.DAT)[1]
        rows = dungeon_report.tuning_layer(defaults,
                                           dungeon_report.tuning_parse(old_overrides(7))[1])
        self.assertEqual(rows["floors"], ["normal", "3", "hard", "5"])
        size, power = rows["event.size"], rows["event.power"]
        self.assertEqual(size[:3], ["champion", "4", "6"], "staff's value")
        self.assertEqual(size[size.index("champion_first") + 1:][:2],
                         defaults["event.size"][defaults["event.size"].index("champion_first")
                                                + 1:][:2])
        self.assertEqual(power[power.index("lesser") + 1], "0.4")
        self.assertEqual(power[power.index("champion_dmg") + 1],
                         defaults["event.power"][defaults["event.power"].index("champion_dmg")
                                                 + 1])
        # A doubled field is laid whole, for the game's check to refuse.
        doubled = ["champion", "4", "6", "champion", "4", "6"]
        self.assertEqual(dungeon_report.tuning_layer(defaults, {"event.size": doubled})
                         ["event.size"], doubled)

    def test_auto_tune_over_an_old_row_keeps_it(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            w = World(Path(tmp))
            (w.root / LIVE).write_text(old_overrides(3))
            w.runs(40, died=True, overrides="3")
            done = w.tool()
            self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
            live = w.live()
            size, power = old_event_rows()
            self.assertEqual(" ".join(["event.size"] + live["event.size"]), size)
            self.assertEqual(" ".join(["event.power"] + live["event.power"]), power)
            self.assertEqual(live["floors"], ["normal", "3", "hard", "5"])
            self.assertIn("role.dmg", live)
            ok, said = self.check((w.root / LIVE).read_text())
            self.assertTrue(ok, said)


@unittest.skipIf(SKIP is not None, SKIP or "")
class RaceAndOldRowGameTests(unittest.TestCase):
    def test_staff_off_and_save_beat_a_paused_run_and_old_rows_load(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdatrace", Levl=70, Room=HALL)
            live = mud.root / LIVE
            hold = mud.root / "log" / "autotune.hold"
            stamp = effective_hash(mud.root)
            with open(mud.root / "log" / "dungeons.tsv", "a") as f:
                for i in range(1, 41):
                    f.write(end_row(9000 + i, died=True, tuning_hash=stamp))
            with mud.connect(timeout=120) as staff:
                login(staff, "Zdatrace", PW)
                staff.must("dungeon autotune on", "auto-balancer is ON")
                # Staff OFF while the tool is past its check.
                proc = hold_tool(mud.root, hold)
                staff.must("dungeon autotune off", "auto-balancer is OFF")
                code, said = release(proc, hold)
                self.assertEqual(code, 5, said)
                self.assertFalse(live.exists())
                # Staff TUNE SAVE while the tool is past its check.
                staff.must("dungeon autotune on", "auto-balancer is ON")
                proc = hold_tool(mud.root, hold)
                staff.must("dungeon tune set floors normal 3", "Tuning now")
                staff.must("dungeon tune save", "Saved to tuning.live.dat as overrides version 1")
                code, said = release(proc, hold)
                self.assertEqual(code, 5, said)
                self.assertIn("floors normal 3", live.read_text())
                self.assertNotIn("# autotune", live.read_text())
                # The game takes the same lock: while it is held, both wait
                # half a second and refuse, changing nothing.
                with DirLock(mud.root / "area" / "dungeon"):
                    self.assertIn("Try again", staff.must("dungeon autotune off", "Try again"))
                    staff.must("dungeon tune set floors normal 2", "Tuning now")
                    staff.must("dungeon tune save", "Not saved: the auto-balancer is writing")
                self.assertIn("floors normal 3", live.read_text())
                staff.must("dungeon autotune", "auto-balancer is ON")
                staff.must("dungeon tune save", "Saved to tuning.live.dat as overrides version 2")
                staff.must("dungeon autotune off", "auto-balancer is OFF")
            rows = [r for r in (mud.root / "log" / "dungeons.tsv").read_text().splitlines()
                    if "\tautotune\t" in r]
            self.assertEqual(sum("result=conflict" in r for r in rows), 2, rows)
            self.assertFalse(any("result=changed" in r for r in rows), rows)

            # Old event rows: across a boot, a RELOAD, the check and TUNE SET.
            live.write_text(old_overrides(7))
            ok, said = dungeon_report.autotune_check(MERC, mud.root / "area" / "dungeon" /
                                                     "tuning.dat", old_overrides(7))
            self.assertTrue(ok, said)
            want_hash = said.split()[2]
            mud.restart()
            with mud.connect(timeout=120) as staff:
                login(staff, "Zdatrace", PW)
                shown = staff.must("dungeon tune show", "Tuning")
                self.assertIn(f"({want_hash}); overrides version 7", shown,
                              "staff's tuning kept at boot, as the check laid it")
                self.assertIn("floors normal 3 hard 5", shown)
                # TUNE SET writes the whole row back, the default filled in.
                said = staff.must("dungeon tune set event.power lesser 0.45", "Tuning now")
                self.assertRegex(said, r"event\.power lesser 0\.45 .*champion_dmg 0\.85")
                staff.must("dungeon tune reset event.power", "cleared")
                # RELOAD of another old file; a doubled field is refused and
                # the table in force kept.
                live.write_text(old_overrides(8))
                said = staff.must("dungeon reload", "Tuning reloaded", "Refused")
                self.assertIn("Tuning reloaded", said)
                self.assertIn("overrides version 8", staff.must("dungeon tune show", "Tuning"))
                size, _ = old_event_rows()
                live.write_text("version 9\n" + size.replace("champion 4 6",
                                                             "champion 4 6 champion 4 6") + "\n")
                said = staff.must("dungeon reload", "Tuning reloaded", "Refused")
                self.assertIn("champion twice", said)
                self.assertIn("overrides version 8", staff.must("dungeon tune show", "Tuning"))


FAKE_SYSTEMD = r"""#!/bin/sh
# Unit state in $SD (<unit>.enabled, <unit>.active); unit files in $UD.
echo "systemctl $*" >> "${SD:?}/calls"
cmd=$1; shift
quiet=0
[ "${1:-}" = --quiet ] && { quiet=1; shift; }
case "$cmd" in
daemon-reload) exit 0 ;;
enable) now=0; [ "$1" = --now ] && { now=1; shift; }
        rc=0
        for u in "$@"; do
            [ -f "$UD/$u" ] || { rc=1; continue; }
            touch "${SD:?}/$u.enabled"; [ "$now" = 1 ] && touch "${SD:?}/$u.active"
        done
        exit $rc ;;
disable) for u in "$@"; do rm -f "${SD:?}/${u:?}.enabled"; done ;;
start|restart) for u in "$@"; do touch "${SD:?}/$u.active"; done ;;
stop) for u in "$@"; do rm -f "${SD:?}/${u:?}.active"; done ;;
is-active) if [ -f "${SD:?}/$1.active" ]; then [ "$quiet" = 1 ] || echo active; exit 0; fi
           [ "$quiet" = 1 ] || echo inactive; exit 3 ;;
is-enabled) if [ -f "${SD:?}/$1.enabled" ]; then [ "$quiet" = 1 ] || echo enabled; exit 0; fi
            [ "$quiet" = 1 ] || echo disabled; exit 1 ;;
show) u=$1
      if [ -f "$UD/$u" ]; then echo LoadState=loaded; echo "FragmentPath=$UD/$u"
      else echo LoadState=not-found; echo FragmentPath=; fi
      echo NeedDaemonReload=no
      if [ -f "${SD:?}/$u.active" ]; then echo ActiveState=active; else echo ActiveState=inactive; fi ;;
esac
exit 0
"""


@unittest.skipIf(any(shutil.which(t) is None for t in ("git", "make", "rsync", "openssl")),
                 "needs git, make, rsync and openssl")
class RestoreRebootTests(unittest.TestCase):
    """Post-fix audit 2 (Dec 4 2026): the source fix that has toc-restore
    enable toc-dungeon-autotune.timer, verified end to end rather than by
    reading the script. A disposable bare-box restore -- deploy/toc-restore
    with its services part, every host path under TOC_RESTORE_SYSROOT and a
    stand-in systemd -- of a synthetic repository whose state has the
    switch ON; then a simulated reboot, and toc-install-units as the next
    toc-deploy runs it (with a changed timer, the case that used to leave it
    off). The timer is enabled and running throughout; with the switch ON
    the service acts, and with it OFF the timer stays enabled and the
    service changes nothing."""

    TIMER = "toc-dungeon-autotune.timer"

    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        root = self.root = Path(self._tmp.name)
        repo = self.repo = root / "repo"
        for d in ("player", "gods", "heroes", "log/dungeons", "corpse", "area/dungeon"):
            (repo / d).mkdir(parents=True)
        (repo / "player" / "Zrestored").write_text("#PLAYER\nName Zrestored~\n")
        (repo / "gods" / "Zgod").write_text("god\n")
        (repo / "heroes" / "Zrestored").write_text("hero\n")
        (repo / "corpse" / ".keep").write_text("")
        (repo / "log" / "dungeons.tsv").write_text("")
        (repo / "log" / "dungeons" / ".keep").write_text("")
        (repo / "area" / "limbo.are").write_text("#AREA\n")
        shutil.copy2(ROOT / "area" / "dungeon" / "tuning.dat", repo / "area" / "dungeon")
        (repo / SWITCH).write_text("on\n")      # the state sync carried it ON
        shutil.copytree(VM, repo / "deploy" / "windows-vm")
        (repo / "Makefile").write_text(
            "merc:\n\tprintf '#!/bin/sh\\necho world ok\\n' > merc && chmod +x merc\n"
            "clean:\n\trm -f merc\n")

        def git(*a: str) -> None:
            subprocess.run(["git", "-C", str(repo), *a], check=True, capture_output=True)
        git("init", "-q", "-b", "main")
        git("add", "-A")
        git("-c", "user.name=t", "-c", "user.email=t@t", "commit", "-qm", "synthetic")

        self.prefix = root / "srv"
        self.current = self.prefix / "current"
        self.sysroot = root / "sys"
        self.units = self.sysroot / "etc" / "systemd" / "system"
        self.sd = root / "systemd-state"
        self.sd.mkdir()
        # A fresh box's dashboard venv, made here so nothing is installed.
        venv = self.prefix / "venv" / "bin"
        venv.mkdir(parents=True)
        (venv / "python").write_text("#!/bin/sh\nexit 0\n")
        (venv / "python").chmod(0o755)
        self.bin = root / "bin"
        self.bin.mkdir()
        (self.bin / "systemctl").write_text(FAKE_SYSTEMD)
        for name in ("useradd", "chown"):
            (self.bin / name).write_text("#!/bin/sh\nexit 0\n")
        if shutil.which("flock") is None:
            from test_auto_deploy import FLOCK_STANDIN
            (self.bin / "flock").write_text(FLOCK_STANDIN)
        for f in self.bin.iterdir():
            f.chmod(0o755)
        self.env = dict(os.environ, PATH=f"{self.bin}{os.pathsep}{os.environ['PATH']}",
                        SD=str(self.sd), UD=str(self.units),
                        TOC_UNIT_DIR=str(self.units),
                        TOC_UNITS_INTRODUCED=str(self.sysroot / "var/lib/toc/units-introduced"))

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def restore(self) -> subprocess.CompletedProcess:
        env = dict(self.env, REPO=str(self.repo), TOC_PREFIX=str(self.prefix),
                   TOC_RESTORE_DRILL="0", TOC_RESTORE_SYSROOT=str(self.sysroot),
                   TOC_DEPLOY_LOCK=str(self.root / "deploy.lock"),
                   TOC_RESTORE_BACKUP_CHECK="0", TOC_RESTORE_SPACE_CHECK="0",
                   TOC_RESTORE_VERIFY_WAIT="0", TOC_PROC=str(self.root / "no-proc"))
        return subprocess.run(["sh", str(ROOT / "deploy" / "toc-restore")], env=env,
                              capture_output=True, text=True, timeout=300)

    def state(self, unit: str) -> tuple[bool, bool]:
        return ((self.sd / f"{unit}.enabled").exists(), (self.sd / f"{unit}.active").exists())

    def reboot(self) -> None:
        """Nothing runs after a power cycle but what is enabled."""
        for f in self.sd.glob("*.active"):
            f.unlink()
        for f in self.sd.glob("*.enabled"):
            (self.sd / (f.name[:-len(".enabled")] + ".active")).touch()

    def next_deploy(self, src: Path) -> subprocess.CompletedProcess:
        return subprocess.run(["sh", str(src / "toc-install-units"), str(src)], env=self.env,
                              capture_output=True, text=True, timeout=60)

    def service(self) -> subprocess.CompletedProcess:
        """The unit's own ExecStart, its paths pointed at the restored tree."""
        exe = [w for line in (VM / "toc-dungeon-autotune.service").read_text().splitlines()
               if line.startswith("ExecStart=") for w in line.split("=", 1)[1].split()]
        exe = [w.replace("/srv/toc/current", str(self.current)) for w in exe]
        self.assertEqual(Path(exe[1]).name, "dungeon_report.py")
        # The tool as this checkout has it: the synthetic tree has no tools/.
        exe[0:2] = [sys.executable, str(TOOL)]
        return subprocess.run(exe, capture_output=True, text=True, timeout=120)

    def snapshot(self) -> dict[str, str]:
        return {str(p.relative_to(self.current)): hashlib.sha256(p.read_bytes()).hexdigest()
                for p in sorted(self.current.rglob("*")) if p.is_file()}

    def test_a_fresh_restore_and_a_reboot_keep_the_timer_on(self) -> None:
        done = self.restore()
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertEqual((self.current / SWITCH).read_text(), "on\n", "the switch is restored ON")
        self.assertEqual((self.units / self.TIMER).read_text(), (VM / self.TIMER).read_text())
        self.assertEqual(self.state(self.TIMER), (True, True), "enabled and running")
        self.assertIn(f"running {self.TIMER}", done.stdout, "verified by the restore")
        self.assertNotIn(self.TIMER, done.stderr)
        self.assertIn(self.TIMER, (self.sysroot / "var/lib/toc/units-introduced").read_text()
                      .split(), "toc-install-units now owns it as one it set up")

        self.reboot()
        self.assertEqual(self.state(self.TIMER), (True, True), "back after the reboot")
        # The next deploy ships a changed timer: an enabled one is
        # restarted, not taken for one a person switched off.
        src = self.root / "next-units"
        shutil.copytree(self.prefix / "build" / "deploy" / "windows-vm", src)
        timer = src / self.TIMER
        timer.write_text(timer.read_text().replace("04:20:00", "04:25:00"))
        again = self.next_deploy(src)
        self.assertEqual(again.returncode, 0, again.stdout + again.stderr)
        self.assertIn(f"restarted {self.TIMER}", again.stdout)
        self.assertNotIn("left disabled", again.stdout)
        self.assertEqual(self.state(self.TIMER), (True, True))

        # Switch ON: the night's run acts (holds, on no evidence, and says so).
        ran = self.service()
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
        self.assertIn("Dungeon auto-balancer: ON", ran.stdout)
        rows = [r for r in (self.current / "log" / "dungeons.tsv").read_text().splitlines()
                if "\tautotune\t" in r]
        self.assertEqual(len(rows), 1, rows)
        self.assertIn("result=hold", rows[0])

        # Switch OFF (DUNGEON AUTOTUNE OFF): the timer stays enabled through
        # another reboot and deploy, and its service changes nothing.
        (self.current / SWITCH).write_text("off\n")
        self.reboot()
        again = self.next_deploy(self.prefix / "build" / "deploy" / "windows-vm")
        self.assertEqual(again.returncode, 0, again.stdout + again.stderr)
        self.assertEqual(self.state(self.TIMER), (True, True), "still enabled with the switch OFF")
        before = self.snapshot()
        ran = self.service()
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
        self.assertIn("OFF", ran.stdout)
        self.assertEqual(self.snapshot(), before, "nothing written")
        self.assertFalse((self.current / LIVE).exists())
        calls = (self.sd / "calls").read_text().splitlines()
        self.assertFalse([c for c in calls if c.startswith("systemctl disable")], calls)
        self.assertFalse([c for c in calls if "toc-dungeon-autotune.service" in c
                          and c.split()[1] in ("start", "restart", "enable")], calls)


if __name__ == "__main__":
    unittest.main()
