"""toc-auto-deploy: a push to main ships itself, but only code, only green (2026-10-05).

A cloud session can push to GitHub and do nothing else -- HTTPS only, no
SSH, no key -- so the host polls main and runs toc-deploy when code lands
and CI has passed. This plays the real script against a throwaway
repository, with a fake GitHub API (a curl on PATH that prints what the
test says the run is) and a fake toc-deploy that records how it was
called, and checks each decision the script makes.

The source checks hold the pieces that live elsewhere: toc-deploy writing
the live marker, pinning the commit, rolling back unattended and
installing the timer; toc-restore installing it; and the script ignoring
every path the state sync commits, so a sync never restarts the game.
"""
from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "deploy" / "windows-vm" / "toc-auto-deploy"
DEPLOY = ROOT / "deploy" / "windows-vm" / "toc-deploy"
RESTORE = ROOT / "deploy" / "toc-restore"
PROBE = ROOT / "deploy" / "windows-vm" / "toc-game-probe"

NEEDS = ("sh", "git", "flock", "python3")

# A stand-in for util-linux flock(1), where it is not installed (macOS),
# that really locks: flock(2) on the descriptor the shell passes it by
# number, as flock -n FD, flock -w SECS FD and flock -u FD do. The lock
# belongs to the open file the shell holds, so it outlives this process,
# as the real one's does. The barrier tests need a lock that holds.
FLOCK_STANDIN = """#!/usr/bin/env python3
import fcntl, sys, time
args, nb, wait, unlock = sys.argv[1:], False, None, False
while args and args[0].startswith("-"):
    a = args.pop(0)
    if a == "-n": nb = True
    elif a == "-w": wait = float(args.pop(0))
    elif a == "-u": unlock = True
    else: sys.exit(64)
if len(args) != 1 or not args[0].isdigit():
    sys.exit(64)
fd = int(args[0])
if unlock:
    fcntl.flock(fd, fcntl.LOCK_UN); sys.exit(0)
deadline = None if wait is None else time.time() + wait
while True:
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB); sys.exit(0)
    except BlockingIOError:
        if nb or (deadline is not None and time.time() >= deadline):
            sys.exit(1)
        time.sleep(0.02)
"""
MISSING = [tool for tool in NEEDS if shutil.which(tool) is None]
SKIP = f"needs {', '.join(MISSING)}" if MISSING else None


def git(cwd: Path, *args: str) -> str:
    return subprocess.run(["git", *args], cwd=cwd, check=True, capture_output=True,
                          text=True).stdout.strip()


class AutoDeployHarness(unittest.TestCase):
    """The throwaway repository, fake GitHub, fake probe and fake
    toc-deploy every decision test plays the real script against. No tests
    of its own."""

    def setUp(self) -> None:
        self.tmp = Path(tempfile.mkdtemp(prefix="toc-auto-deploy-"))
        self.origin = self.tmp / "origin.git"
        self.work = self.tmp / "work"
        self.build = self.tmp / "build"
        self.current = self.tmp / "current"
        self.state = self.tmp / "state"
        self.bin = self.tmp / "bin"
        for d in (self.current / "log", self.current / "area", self.state, self.bin):
            d.mkdir(parents=True)
        # A running game always has its dungeon journal (dungeon.c writes
        # it at boot); without one toc-auto-deploy defers (DungeonHoldTests).
        (self.current / "area" / "dungeon_runs.txt").write_text("next 1\n")
        subprocess.run(["git", "init", "-q", "--bare", "-b", "main", str(self.origin)], check=True)
        subprocess.run(["git", "clone", "-q", str(self.origin), str(self.work)], check=True,
                       capture_output=True)
        git(self.work, "config", "user.email", "t@example.com")
        git(self.work, "config", "user.name", "t")
        git(self.work, "checkout", "-q", "-b", "main")
        self.live = self.commit("first", {"src/game.c": "int a;\n", "README.md": "hi\n"})
        subprocess.run(["git", "clone", "-q", str(self.origin), str(self.build)], check=True,
                       capture_output=True)
        # A fake GitHub API: the runs list is whatever the test sets, and
        # a run's jobs are FAKE_JOBS -- by default a deploy-gate that
        # passed. The URLs it was asked for are kept, to check which.
        self.urls = self.tmp / "curl-urls"
        (self.bin / "curl").write_text(
            "#!/bin/sh\nfor a; do url=$a; done\necho \"$url\" >> " + str(self.urls) + "\n"
            "case \"$url\" in\n"
            "  */jobs*) [ -n \"$FAKE_JOBS\" ] || exit 7; printf '%s' \"$FAKE_JOBS\" ;;\n"
            "  *) [ -n \"$FAKE_CI\" ] || exit 7; printf '%s' \"$FAKE_CI\" ;;\n"
            "esac\n")
        (self.bin / "logger").write_text("#!/bin/sh\nexit 0\n")
        # A fake player count: what the game would answer over MSSP.
        (self.bin / "players").write_text(
            "#!/bin/sh\nprintf '%s\\n' \"${FAKE_PLAYERS-0}\"\n")
        # A fake toc-deploy: records the commit it was pinned to.
        self.calls = self.tmp / "deploy-calls"
        (self.bin / "toc-deploy").write_text(
            "#!/bin/sh\necho \"$TOC_DEPLOY_REF $TOC_DEPLOY_ROLLBACK\" >> " + str(self.calls) +
            "\n[ -z \"$FAKE_DEPLOY_FAILS\" ]\n")
        # Where flock is not installed (macOS) a stand-in that really
        # locks lets the hold and barrier tests run there too. The
        # decision tests below still skip.
        if shutil.which("flock") is None:
            (self.bin / "flock").write_text(FLOCK_STANDIN)
        for f in self.bin.iterdir():
            f.chmod(0o755)
        self.mark_live(self.live)

    def tearDown(self) -> None:
        shutil.rmtree(self.tmp, ignore_errors=True)

    def commit(self, message: str, files: dict) -> str:
        for name, text in files.items():
            path = self.work / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
            git(self.work, "add", name)
        git(self.work, "commit", "-q", "-m", message)
        git(self.work, "push", "-q", "origin", "main")
        return git(self.work, "rev-parse", "HEAD")

    def mark_live(self, sha: str) -> None:
        (self.current / "log" / "deployed-commit").write_text(f"{sha} 2026-10-05T00:00:00Z\n")

    @staticmethod
    def wf_run(sha: str, status: str, conclusion: str | None = None, *, run_id: int = 1,
            event: str = "push", branch: str = "main",
            created: str = "2026-10-05T00:00:00Z") -> dict:
        return {"id": run_id, "name": "Validate", "event": event, "head_branch": branch,
                "head_sha": sha, "status": status, "conclusion": conclusion,
                "created_at": created, "run_attempt": 1}

    def ci(self, sha: str, status: str, conclusion: str | None = None, **kw) -> str:
        return json.dumps({"workflow_runs": [self.wf_run(sha, status, conclusion, **kw)]})

    @staticmethod
    def jobs(gate: str | None = "success", gate_status: str = "completed",
             present: bool = True) -> str:
        jobs = [{"name": "build", "status": "completed", "conclusion": "success"},
                {"name": "tests (1)", "status": "completed", "conclusion": "success"}]
        if present:
            jobs.append({"name": "deploy-gate", "status": gate_status, "conclusion": gate})
        return json.dumps({"jobs": jobs})

    def script_env(self, fake_ci: str = "", deploy_fails: bool = False,
                   players: str = "0", fake_jobs: str | None = None, **extra: str) -> dict:
        return dict(os.environ, **extra,
                   PATH=f"{self.bin}{os.pathsep}{os.environ['PATH']}",
                   BUILD=str(self.build), CURRENT=str(self.current),
                   STATE_DIR=str(self.state), TOC_DEPLOY_LOCK=str(self.tmp / "lock"),
                   TOC_DEPLOY_BIN=str(self.bin / "toc-deploy"),
                   FAKE_CI=fake_ci, FAKE_DEPLOY_FAILS="1" if deploy_fails else "",
                   FAKE_JOBS=self.jobs() if fake_jobs is None else fake_jobs,
                   TOC_PLAYERS_PROBE=str(self.bin / "players"), FAKE_PLAYERS=players,
                   TOC_PLAYERS_WARN_SECONDS="0")

    def run_script(self, fake_ci: str = "", deploy_fails: bool = False,
                   players: str = "0", fake_jobs: str | None = None, **extra: str) -> str:
        env = self.script_env(fake_ci, deploy_fails, players, fake_jobs, **extra)
        self.last = subprocess.run(["sh", str(SCRIPT)], env=env, capture_output=True, text=True)
        return self.status()

    def start_script(self, fake_ci: str = "", **extra: str) -> subprocess.Popen:
        """The script in the background, for the tests that act while it runs."""
        return subprocess.Popen(["sh", str(SCRIPT)], env=self.script_env(fake_ci, **extra),
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    def status(self) -> str:
        return (self.current / "log" / "auto-deploy.status").read_text() \
            if (self.current / "log" / "auto-deploy.status").exists() else ""

    def deploys(self) -> list:
        return self.calls.read_text().split("\n")[:-1] if self.calls.exists() else []


@unittest.skipIf(SKIP is not None, SKIP or "")
class AutoDeployDecisionTests(AutoDeployHarness):
    def test_nothing_new_does_nothing(self) -> None:
        self.run_script()
        self.assertEqual([], self.deploys())

    def test_no_live_record_waits_for_a_deploy_by_hand(self) -> None:
        (self.current / "log" / "deployed-commit").unlink()
        self.commit("code", {"src/game.c": "int b;\n"})
        self.assertIn("no record of what is live", self.run_script())
        self.assertEqual([], self.deploys())

    def test_docs_tests_and_state_never_deploy(self) -> None:
        self.commit("docs", {"README.md": "more\n", "wiki/page.md": "x\n",
                             "tests/test_x.py": "pass\n"})
        self.commit("State sync [skip ci]", {"player/Zed": "Name Zed~\n",
                                             "log/toc.log": "line\n",
                                             "area/bugs.txt": "[1] Zed: bug\n"})
        self.assertIn("differs only in docs, tests or state", self.run_script())
        self.assertEqual([], self.deploys())

    def test_code_waits_for_ci_then_ships_that_commit(self) -> None:
        code = self.commit("fix the game", {"src/game.c": "int b;\n"})
        self.assertIn("waiting for CI", self.run_script(self.ci(code, "in_progress")))
        self.assertEqual([], self.deploys())
        status = self.run_script(self.ci(code, "completed", "success"))
        self.assertIn("deployed", status)
        self.assertEqual([f"{code} 1"], self.deploys(), "pinned to the commit, rollback on")

    def test_a_state_syncs_moment_on_the_lock_is_waited_out(self) -> None:
        """The state sync holds the deploy lock shared for a few seconds of
        most minutes while players are on; a tick that landed on them gave
        up (twice running after the Dec 6 deploy, holding back the
        Caddyfile it carried). It waits now; a deploy's long hold still
        sends it away."""
        import fcntl
        import threading
        code = self.commit("fix the game", {"src/game.c": "int w;\n"})
        green = self.ci(code, "completed", "success")
        lock = self.tmp / "lock"
        lock.write_text("")
        held = threading.Event()

        def sync() -> None:
            with open(lock, "a") as f:
                fcntl.flock(f.fileno(), fcntl.LOCK_SH)
                held.set()
                time.sleep(1.5)
        t = threading.Thread(target=sync)
        t.start()
        held.wait(5)
        self.assertIn("deployed", self.run_script(green, TOC_AUTO_DEPLOY_LOCK_WAIT="10"))
        t.join()
        self.assertEqual([f"{code} 1"], self.deploys())

        later = self.commit("fix more", {"src/game.c": "int x;\n"})
        with open(lock, "a") as f:
            fcntl.flock(f.fileno(), fcntl.LOCK_EX)          # a deploy by hand
            self.run_script(self.ci(later, "completed", "success"),
                            TOC_AUTO_DEPLOY_LOCK_WAIT="1")
        self.assertIn("a deploy is already running", self.last.stdout)
        self.assertEqual([f"{code} 1"], self.deploys())

    def test_a_state_sync_on_top_does_not_hide_the_code_commits_ci(self) -> None:
        code = self.commit("fix", {"src/game.c": "int c;\n"})
        sync = self.commit("State sync: 1 files [skip ci]", {"player/Zed": "x\n"})
        # CI ran for the code commit; the sync commit has no run at all.
        self.run_script(self.ci(code, "completed", "success"))
        self.assertEqual([f"{sync} 1"], self.deploys(),
                         "the tip is deployed once the code under it is green")

    def test_red_ci_does_not_deploy(self) -> None:
        code = self.commit("broken", {"src/game.c": "int ;\n"})
        self.assertIn("CI on", self.run_script(self.ci(code, "completed", "failure")))
        self.assertEqual([], self.deploys())

    def test_an_unreachable_api_waits_rather_than_deploys(self) -> None:
        self.commit("fix", {"src/game.c": "int d;\n"})
        self.assertIn("unreachable", self.run_script(fake_ci=""))
        self.assertEqual([], self.deploys())

    def test_deploy_now_skips_the_ci_wait(self) -> None:
        code = self.commit("hotfix\n\n[deploy now]", {"src/game.c": "int e;\n"})
        self.assertIn("[deploy now]", self.run_script(fake_ci=""))
        self.assertEqual([f"{code} 1"], self.deploys())

    def test_players_online_hold_the_deploy_until_the_game_is_empty(self) -> None:
        """Owner, 2026-10-20: do not reboot while players are on. The
        held commit is not marked attempted, so the first empty tick
        ships it; a game that does not answer has nobody to protect."""
        code = self.commit("fix\n\n[deploy now]", {"src/game.c": "int h;\n"})
        status = self.run_script(players="3")
        self.assertIn("holding", status)
        self.assertIn("3 player(s) online", status)
        self.assertEqual([], self.deploys())
        self.assertFalse((self.state / "attempted").exists())
        self.run_script(players="1")
        self.assertEqual([], self.deploys())
        self.assertIn("deployed", self.run_script(players="0"))
        self.assertEqual([f"{code} 1"], self.deploys())
        newer = self.commit("again\n\n[deploy now]", {"src/game.c": "int i;\n"})
        self.assertIn("deployed", self.run_script(players="down"))
        self.assertEqual([f"{code} 1", f"{newer} 1"], self.deploys(),
                         "a game that is not running has nobody to protect")

    def test_an_unknown_player_count_is_not_zero(self) -> None:
        """A game that accepts a connection and does not say who is on --
        hung, half started -- may have players in it. It holds the deploy
        like a count above zero; only [deploy with players], with its
        warning, ships past it."""
        code = self.commit("fix\n\n[deploy now]", {"src/game.c": "int u;\n"})
        for answer in ("unknown", "", "garbage", "-1"):
            status = self.run_script(players=answer)
            self.assertIn("holding", status, answer)
            self.assertIn("did not say who is online", status, answer)
        self.assertEqual([], self.deploys())
        self.assertFalse((self.state / "attempted").exists())
        self.commit("ship it\n\n[deploy with players]", {"README.md": "go\n"})
        status = self.run_script(players="unknown")
        self.assertIn("[deploy with players], the game did not say who is online", status)
        self.assertEqual(1, len(self.deploys()))
        self.assertNotEqual(code, self.deploys()[0].split()[0], "the tip ships")

    def test_deploy_with_players_ships_past_them_with_a_warning(self) -> None:
        """Owner, 2026-10-24: "ship now, just send the announcement before
        reboot", from a session that can only push. The marker may ride
        any waiting commit, warns through the queue, and never skips CI."""
        (self.current / "area").mkdir(parents=True, exist_ok=True)
        queue = self.current / "area" / "webadmin.queue"
        queue.write_text("")
        code = self.commit("fix", {"src/game.c": "int p;\n"})
        green = self.ci(code, "completed", "success")
        self.assertIn("holding", self.run_script(green, players="2"))
        self.assertEqual([], self.deploys())
        self.assertEqual("", queue.read_text())

        # Docs-only, so the code commit is still the one shipped and the
        # one CI must cover.
        tip = self.commit("ship it\n\n[deploy with players]", {"README.md": "now\n"})
        status = self.run_script(green, players="2")
        self.assertIn("deployed", status)
        self.assertIn("[deploy with players], 2 player(s) online", status)
        self.assertEqual([f"{tip} 1"], self.deploys())
        self.assertIn("announce|The game restarts for an update in one minute",
                      queue.read_text())

    def test_deploy_with_players_does_not_skip_ci(self) -> None:
        self.commit("fix\n\n[deploy with players]", {"src/game.c": "int q;\n"})
        status = self.run_script(fake_ci="", players="1")
        self.assertIn("waiting for CI", status)
        self.assertEqual([], self.deploys())

    def test_a_failed_deploy_is_not_retried_every_tick(self) -> None:
        code = self.commit("fix", {"src/game.c": "int f;\n"})
        green = self.ci(code, "completed", "success")
        self.assertIn("FAILED", self.run_script(green, deploy_fails=True))
        self.run_script(green, deploy_fails=True)
        self.run_script(green)
        self.assertEqual(1, len(self.deploys()), "one attempt per commit")
        newer = self.commit("fix the fix", {"src/game.c": "int g;\n"})
        self.run_script(self.ci(newer, "completed", "success"))
        self.assertEqual(2, len(self.deploys()), "a new commit is tried")

    def test_state_syncs_do_not_retry_a_failed_payload(self) -> None:
        """Audit 2026-10-21: the failed-attempt record was the tip, so a
        state sync on top made the same failed code new again."""
        code = self.commit("fix", {"src/game.c": "int j;\n"})
        green = self.ci(code, "completed", "success")
        self.run_script(green, deploy_fails=True)
        for n in range(3):
            self.commit("State sync: %d files [skip ci]" % n, {"log/toc.log": "x%d\n" % n})
            self.run_script(green)
        self.assertEqual(1, len(self.deploys()), "one attempt for one payload")
        fixed = self.commit("fix the fix", {"src/game.c": "int k;\n"})
        self.run_script(self.ci(fixed, "completed", "success"))
        self.assertEqual(2, len(self.deploys()))

    def test_an_old_deploy_now_does_not_pass_newer_code(self) -> None:
        """Audit 2026-10-21: [deploy now] anywhere in live..target passed
        a later, unchecked commit too."""
        self.commit("hotfix\n\n[deploy now]", {"src/game.c": "int l;\n"})
        newer = self.commit("more code", {"src/game.c": "int m;\n"})
        status = self.run_script(self.ci(newer, "completed", "failure"))
        self.assertEqual([], self.deploys(), status)
        # A state sync on top of an override still ships under it.
        override = self.commit("hotfix again\n\n[deploy now]", {"src/game.c": "int n;\n"})
        sync = self.commit("State sync [skip ci]", {"player/Zed": "y\n"})
        self.assertIn("[deploy now] on", self.run_script(fake_ci=""))
        self.assertEqual([f"{sync} 1"], self.deploys())
        self.assertNotEqual(override, sync)

    def test_ci_on_an_older_commit_does_not_cover_skipped_code(self) -> None:
        """Audit 2026-10-21: green CI on C passed D, which changed code but
        carried [skip ci]."""
        good = self.commit("good", {"src/game.c": "int good;\n"})
        self.commit("sneak [skip ci]", {"src/game.c": "int unchecked;\n"})
        status = self.run_script(self.ci(good, "completed", "success"))
        self.assertIn("no CI run after it", status)
        self.assertEqual([], self.deploys())

    def test_a_marker_counts_only_on_a_line_of_its_own(self) -> None:
        """2026-10-25: a commit body saying "[deploy now] and [deploy with
        players] keep their meanings" was read as both orders, and the
        game was restarted under a player it was holding for. A marker
        mentioned in a sentence orders nothing; on its own line (blanks
        around it allowed) it still does."""
        self.commit("fix", {"src/game.c": "int z1;\n"})
        self.commit("docs: [deploy now] and [deploy with players] keep their meanings",
                    {"src/game.c": "int z2;\n"})
        status = self.run_script(fake_ci="", players="1")
        self.assertIn("waiting for CI", status, "a mention is not [deploy now]")
        green = self.ci(git(self.work, "rev-parse", "HEAD"), "completed", "success")
        status = self.run_script(green, players="1")
        self.assertIn("holding", status, "a mention is not [deploy with players]")
        self.assertEqual([], self.deploys())
        tip = self.commit("ship it\n\n   [deploy with players]  \n", {"README.md": "x\n"})
        status = self.run_script(green, players="1")
        self.assertIn("[deploy with players], 1 player(s) online", status)
        self.assertEqual([f"{tip} 1"], self.deploys())

    def test_a_green_run_without_a_passing_gate_job_ships_nothing(self) -> None:
        """deploy-gate is the verdict. A run whose gate failed, was
        skipped or is still going -- or a run with no gate job at all, as
        an older workflow or a renamed job would leave -- ships nothing,
        and is not marked attempted: it is not a failed deploy."""
        code = self.commit("fix", {"src/game.c": "int v;\n"})
        green = self.ci(code, "completed", "success")
        for jobs, word in ((self.jobs("failure"), "failure"), (self.jobs("skipped"), "skipped"),
                           (self.jobs("cancelled"), "cancelled"),
                           (self.jobs(None, "in_progress"), "in_progress"),
                           (self.jobs(present=False), "missing")):
            status = self.run_script(green, fake_jobs=jobs)
            self.assertIn(f"deploy-gate job is {word}", status)
        status = self.run_script(green, fake_jobs="not json")
        self.assertIn("cannot read CI's deploy-gate", status)
        status = self.run_script(green, fake_jobs="")
        self.assertIn("cannot read CI's deploy-gate", status)
        self.assertEqual([], self.deploys())
        self.assertFalse((self.state / "attempted").exists())
        self.assertIn("deployed", self.run_script(green))
        urls = self.urls.read_text()
        self.assertIn("/actions/runs/1/jobs", urls, "the gate is read from the run that decided")
        self.assertIn("workflows/validate.yml/runs?branch=main&event=push", urls)

    def test_only_a_push_to_main_for_this_code_counts(self) -> None:
        """A pull request's run, a run on another branch, and a run for an
        older commit are all green and none of them tested what main is
        about to ship."""
        old = self.live
        code = self.commit("fix", {"src/game.c": "int w;\n"})
        for run in (self.wf_run(code, "completed", "success", event="pull_request"),
                    self.wf_run(code, "completed", "success", branch="feature"),
                    self.wf_run(old, "completed", "success")):
            status = self.run_script(json.dumps({"workflow_runs": [run]}))
            self.assertIn("waiting for CI", status)
            self.assertIn("(none)", status)
        self.assertEqual([], self.deploys())

    def test_the_newest_run_on_or_above_the_code_decides(self) -> None:
        """Code and a test-only commit pushed together get one run, on the
        tip: that run tested the code and decides it. And when a later
        push supersedes an earlier run, the later verdict wins -- a stale
        green under it does not."""
        code = self.commit("fix", {"src/game.c": "int x;\n"})
        tests = self.commit("its test", {"tests/test_x.py": "pass\n"})
        runs = {"workflow_runs": [
            self.wf_run(code, "completed", "success", run_id=1, created="2026-10-05T00:00:00Z"),
            self.wf_run(tests, "completed", "failure", run_id=2, created="2026-10-05T00:01:00Z")]}
        self.assertIn("CI on", self.run_script(json.dumps(runs)))
        self.assertEqual([], self.deploys(), "the newer red run covers the code")
        runs["workflow_runs"][1]["conclusion"] = "cancelled"
        self.assertIn("was cancelled", self.run_script(json.dumps(runs)))
        self.assertEqual([], self.deploys(), "a cancelled run is never a pass")
        self.assertFalse((self.state / "attempted").exists())
        runs["workflow_runs"].append(
            self.wf_run(tests, "completed", "success", run_id=3, created="2026-10-05T00:02:00Z"))
        self.assertIn("deployed", self.run_script(json.dumps(runs)))
        self.assertEqual([f"{tests} 1"], self.deploys())
        self.assertIn("/actions/runs/3/jobs", self.urls.read_text())

    def test_a_run_under_a_newer_unrun_commit_still_counts(self) -> None:
        """A docs-only push starts no run (paths-ignore); the code under
        it keeps its own verdict."""
        code = self.commit("fix", {"src/game.c": "int y;\n"})
        tip = self.commit("note", {"README.md": "docs\n"})
        self.assertIn("deployed", self.run_script(self.ci(code, "completed", "success")))
        self.assertEqual([f"{tip} 1"], self.deploys())


HOLD_SKIP = next((f"needs {t}" for t in ("sh", "git", "python3", "awk")
                  if shutil.which(t) is None), None)


@unittest.skipIf(HOLD_SKIP is not None, HOLD_SKIP or "")
class DungeonHoldTests(AutoDeployHarness):
    """Owner, 2026-12-02: a deploy restart cut a level-54 run off at floor
    4, and "Sure" to holding deploys while a run is going. The real script,
    on macOS too (a stand-in flock): open runs in the game's journal hold a
    commit that would otherwise ship -- [deploy with players] included --
    and area/deploy_pending.txt closes the dungeons to new runs meanwhile;
    the wait is capped; [deploy now] never waits; the marker goes after the
    deploy and whenever nothing is pending."""

    def setUp(self) -> None:
        super().setUp()
        (self.current / "area").mkdir(parents=True, exist_ok=True)
        self.journal = self.current / "area" / "dungeon_runs.txt"
        self.marker = self.current / "area" / "deploy_pending.txt"
        self.journal.write_text("next 2\ncrashed 1 1796248196\n")

    def open_run(self, test: int = 0) -> None:
        started = int(time.time()) - 600
        self.journal.write_text(f"next 3\nopen 2 {started} 77 {test} 54 4 17 22\n"
                                "mode 2 normal cave\ncrashed 1 1796248196\n")

    def close_runs(self) -> None:
        self.journal.write_text("next 3\ncrashed 1 1796248196\n")

    def test_an_open_run_holds_the_deploy_and_closes_the_dungeons(self) -> None:
        code = self.commit("fix", {"src/game.c": "int r1;\n"})
        green = self.ci(code, "completed", "success")
        self.open_run()
        for _ in range(2):
            status = self.run_script(green)
            self.assertIn("waiting: 1 dungeon run(s) in progress", status)
            self.assertIn("waiting: 1 dungeon run(s) in progress", self.last.stdout)
            self.assertEqual([], self.deploys())
            self.assertTrue(self.marker.exists(), "the game is told to start no new run")
            self.assertFalse((self.state / "attempted").exists(), "held, not tried")
        self.assertIn(code, (self.state / "dungeon-wait").read_text())
        self.close_runs()
        self.assertIn("deployed", self.run_script(green))
        self.assertEqual([f"{code} 1"], self.deploys())
        self.assertFalse(self.marker.exists(), "removed after the deploy")
        self.assertFalse((self.state / "dungeon-wait").exists())

    def test_a_staff_test_run_does_not_hold(self) -> None:
        code = self.commit("fix", {"src/game.c": "int r2;\n"})
        self.open_run(test=1)
        self.assertIn("deployed", self.run_script(self.ci(code, "completed", "success")))
        self.assertEqual([f"{code} 1"], self.deploys())
        self.assertFalse(self.marker.exists())

    def test_the_wait_is_capped(self) -> None:
        code = self.commit("fix", {"src/game.c": "int r3;\n"})
        green = self.ci(code, "completed", "success")
        self.open_run()
        self.assertIn("in 60 minutes at most",
                      self.run_script(green, TOC_DUNGEON_WAIT_MAX="3600"))
        # A record for another commit is not this one's wait.
        (self.state / "dungeon-wait").write_text(f"{self.live} {int(time.time()) - 7200}\n")
        self.assertIn("waiting: 1 dungeon run(s)",
                      self.run_script(green, TOC_DUNGEON_WAIT_MAX="3600"))
        self.assertEqual([], self.deploys())
        (self.state / "dungeon-wait").write_text(f"{code} {int(time.time()) - 3601}\n")
        status = self.run_script(green, TOC_DUNGEON_WAIT_MAX="3600")
        self.assertIn("deployed", status)
        self.assertIn("1 dungeon run(s) still open after 60 minutes", status)
        self.assertEqual([f"{code} 1"], self.deploys())
        self.assertFalse(self.marker.exists())
        # The default cap is three hours.
        self.assertIn('DUNGEON_WAIT_MAX="${TOC_DUNGEON_WAIT_MAX:-10800}"', SCRIPT.read_text())

    def test_deploy_now_does_not_wait(self) -> None:
        code = self.commit("hotfix\n\n[deploy now]", {"src/game.c": "int r4;\n"})
        self.open_run()
        status = self.run_script(fake_ci="")
        self.assertIn("deployed", status)
        self.assertNotIn("dungeon run", status)
        self.assertEqual([f"{code} 1"], self.deploys())
        self.assertFalse(self.marker.exists())

    def test_deploy_with_players_waits_for_runs_before_warning(self) -> None:
        queue = self.current / "area" / "webadmin.queue"
        queue.write_text("")
        code = self.commit("fix", {"src/game.c": "int r5;\n"})
        green = self.ci(code, "completed", "success")
        tip = self.commit("ship it\n\n[deploy with players]", {"README.md": "now\n"})
        self.open_run()
        self.assertIn("waiting: 1 dungeon run(s) in progress", self.run_script(green, players="2"))
        self.assertEqual([], self.deploys())
        self.assertEqual("", queue.read_text(), "no restart warning while it waits")
        self.assertTrue(self.marker.exists())
        self.close_runs()
        status = self.run_script(green, players="2")
        self.assertIn("[deploy with players], 2 player(s) online", status)
        self.assertEqual([f"{tip} 1"], self.deploys())
        self.assertIn("restarts for an update in one minute", queue.read_text())
        self.assertFalse(self.marker.exists())

    def test_the_player_hold_and_a_stopped_game_leave_the_dungeons_alone(self) -> None:
        """Held for players, nothing is about to ship: the dungeons stay
        open. A game that is not running has no run to protect."""
        code = self.commit("fix", {"src/game.c": "int r6;\n"})
        green = self.ci(code, "completed", "success")
        self.open_run()
        self.assertIn("holding", self.run_script(green, players="1"))
        self.assertFalse(self.marker.exists())
        self.assertIn("deployed", self.run_script(green, players="down"))
        self.assertEqual([f"{code} 1"], self.deploys())

    def test_a_marker_is_removed_when_nothing_is_pending(self) -> None:
        self.marker.write_text("abc 2026-12-02T00:00:00Z\n")
        self.run_script()
        self.assertFalse(self.marker.exists(), "nothing new: no marker")
        code = self.commit("fix", {"src/game.c": "int r7;\n"})
        self.marker.write_text("abc 2026-12-02T00:00:00Z\n")
        self.assertIn("waiting for CI", self.run_script(self.ci(code, "in_progress")))
        self.assertFalse(self.marker.exists(), "waiting for CI is not a deploy pending")

    def test_a_deploy_by_hand_names_the_runs_it_will_close(self) -> None:
        deploy = DEPLOY.read_text()
        start = deploy.index('runs_file="$CURRENT/area/dungeon_runs.txt"')
        block = deploy[start:deploy.index("\nfi\n", start) + 4]
        started = int(time.time()) - 1500
        self.journal.write_text(f"next 5\nopen 3 {started} 9 0 54 4 17 22\nmode 3 normal cave\n"
                                f"open 4 {started} 1 1 10 4\n")
        out = subprocess.run(["sh", "-eu", "-c", block], env=dict(os.environ, CURRENT=str(self.current)),
                             capture_output=True, text=True, check=True)
        self.assertIn("WARNING", out.stderr)
        self.assertIn("run #3: level 54, 25 minutes in, members (serials): 17 22", out.stderr)
        self.assertIn("run #4 (staff test)", out.stderr)
        self.close_runs()
        out = subprocess.run(["sh", "-eu", "-c", block], env=dict(os.environ, CURRENT=str(self.current)),
                             capture_output=True, text=True, check=True)
        self.assertEqual("", out.stderr)
        self.assertNotIn("TOC_DUNGEON", deploy, "a deploy by hand never waits")

    # -- The runs cannot be counted (review, 2026-12-02): a missing journal
    # -- read as no runs and shipped over two players. Now it defers.

    def green_commit(self, n: str, message: str = "fix") -> tuple[str, str]:
        code = self.commit(message, {"src/game.c": f"int u{n};\n"})
        return code, self.ci(code, "completed", "success")

    def wizinfo(self) -> list:
        queue = self.current / "area" / "webadmin.queue"
        return [l for l in queue.read_text().splitlines() if l.startswith("wizinfo|60|")] \
            if queue.exists() else []

    def assert_deferred(self, status: str, why: str) -> None:
        self.assertIn("deferring", status)
        self.assertIn("open dungeon runs cannot be ruled out", status)
        self.assertIn(why, status)
        self.assertIn("[deploy now] overrides", status)
        self.assertEqual([], self.deploys())
        self.assertFalse((self.state / "attempted").exists(), "deferred, not tried")
        self.assertFalse((self.state / "dungeon-wait").exists(), "the 3-hour cap is not started")

    def test_a_missing_journal_defers_while_the_game_runs(self) -> None:
        (self.current / "area" / "webadmin.queue").write_text("")
        code, green = self.green_commit("1")
        self.journal.unlink()
        status = self.run_script(green)
        self.assert_deferred(status, "dungeon journal")
        self.assertIn("is missing", status)
        self.assertIn("deferring", self.last.stdout)
        self.assertTrue(self.marker.exists(), "the dungeons stay closed to new runs")
        self.assertIn(f"{code} ", (self.state / "dungeon-unknown").read_text())
        told = self.wizinfo()
        self.assertEqual(1, len(told), told)
        self.assertIn("cannot tell whether a dungeon run is open", told[0])
        self.run_script(green)
        self.assertEqual(1, len(self.wizinfo()), "told once a reason, not every tick")
        # The game writes it (at its next boot): with no run open, it ships.
        self.close_runs()
        self.assertIn("deployed", self.run_script(green))
        self.assertEqual([f"{code} 1"], self.deploys())
        self.assertFalse(self.marker.exists())
        self.assertFalse((self.state / "dungeon-unknown").exists())

    def test_a_missing_journal_defers_deploy_with_players_too(self) -> None:
        """The verified failure: two players on, [deploy with players], no
        journal -- it used to deploy."""
        queue = self.current / "area" / "webadmin.queue"
        queue.write_text("")
        _, green = self.green_commit("2")
        self.commit("ship\n\n[deploy with players]", {"README.md": "x\n"})
        self.journal.unlink()
        self.assert_deferred(self.run_script(green, players="2"), "is missing")
        self.assertNotIn("announce|", queue.read_text(), "no restart warning")

    @unittest.skipIf(hasattr(os, "geteuid") and os.geteuid() == 0, "root reads anything")
    def test_an_unreadable_journal_defers(self) -> None:
        _, green = self.green_commit("3")
        self.journal.chmod(0)
        try:
            self.assert_deferred(self.run_script(green), "is unreadable")
        finally:
            self.journal.chmod(0o644)

    def test_a_journal_that_is_a_directory_defers(self) -> None:
        _, green = self.green_commit("4")
        self.journal.unlink()
        self.journal.mkdir()
        self.assert_deferred(self.run_script(green), "is unreadable")

    def test_a_malformed_journal_defers(self) -> None:
        _, green = self.green_commit("5")
        started = int(time.time()) - 600
        bad = {
            "garbage": "next 3\nhello world\n",
            "a word for a number": f"next 3\nopen 2 {started} 77 zero 54 4 17\n",
            "a test field of 2": f"next 3\nopen 2 {started} 77 2 54 4 17\n",
            "too few fields": f"next 3\nopen 2 {started} 77 0 54\n",
            "cut short": f"next 3\nopen 2 {started} 77 0 54 4 17",
            "CRLF": f"next 3\r\nopen 2 {started} 77 0 54 4 17\r\n",
            "double spaces": f"next 3\nopen 2  {started} 77 0 54 4 17\n",
            "no next first": f"open 2 {started} 77 0 54 4 17\nnext 3\n",
            "a stray mode": "next 3\nmode 2 normal cave\n",
            "a bad theme": f"next 3\nopen 2 {started} 77 0 54 4\nmode 2 normal Cave\n",
            "a bad crashed": "next 3\ncrashed 1\n",
            "blank line": "next 3\n\ncrashed 1 1796248196\n",
        }
        for name, text in bad.items():
            with self.subTest(name):
                self.journal.write_text(text, newline="")
                self.assert_deferred(self.run_script(green), "is malformed")
        # Everything the writer writes is read: one open (non-test) run.
        self.journal.write_text(f"next 9\nopen 7 {started} 4294967295 0 54 4 17 22\n"
                                "mode 7 hard abyss\nopen 8 {started} 1 1 10 4\n"
                                "mode 8 normal cave\nopen 5 0 0 0 1 1\ncrashed 1 1796248196\n"
                                .replace("{started}", str(started)))
        self.assertIn("waiting: 2 dungeon run(s) in progress", self.run_script(green))
        self.assertFalse((self.state / "dungeon-unknown").exists(), "cleared on a clean read")

    def test_a_nightmare_run_is_an_open_run(self) -> None:
        """Dec 3 review: dungeon_journal_save writes "tier <id> <n>" after a
        Nightmare run's mode line (dungeon_tier_journal), and the parser
        called it an unknown line -- a 24-hour unknown-journal hold, not the
        ordinary 3-hour wait for a run known to be open."""
        code, green = self.green_commit("9")
        started = int(time.time()) - 600
        self.journal.write_text(f"next 3\nopen 2 {started} 77 0 54 5 17\n"
                                "mode 2 hard crypt\ntier 2 1\ncrashed 1 1796248196\n")
        status = self.run_script(green)
        self.assertIn("waiting: 1 dungeon run(s) in progress", status)
        self.assertEqual([], self.deploys())
        self.assertTrue((self.state / "dungeon-wait").exists(), "the ordinary capped wait")
        self.assertFalse((self.state / "dungeon-unknown").exists(), "not the unknown hold")
        # Two Nightmare runs and an ordinary one, tiers 1 and 25 (DTIER_MAX_CAP).
        self.journal.write_text(f"next 5\nopen 2 {started} 77 0 54 5 17\nmode 2 hard crypt\n"
                                f"tier 2 25\nopen 3 {started} 78 0 30 4 18\nmode 3 normal cave\n"
                                f"open 4 {started} 79 0 40 4 19\nmode 4 hard void\ntier 4 1\n")
        self.assertIn("waiting: 3 dungeon run(s) in progress", self.run_script(green))
        self.close_runs()
        self.assertIn("deployed", self.run_script(green))
        self.assertEqual([f"{code} 1"], self.deploys())

    def test_a_bad_tier_line_is_malformed(self) -> None:
        _, green = self.green_commit("10")
        started = int(time.time()) - 600
        run = f"next 4\nopen 2 {started} 77 0 54 5 17\nmode 2 hard crypt\n"
        other = f"open 3 {started} 78 0 30 4 18\nmode 3 normal cave\n"
        bad = {
            "orphaned, no run": "next 3\ntier 2 1\n",
            "before its mode line": f"next 3\nopen 2 {started} 77 0 54 5 17\ntier 2 1\n"
                                    "mode 2 hard crypt\n",
            "another run's": run + other + "tier 2 1\n",
            "a mismatched id": run + "tier 3 1\n",
            "duplicated": run + "tier 2 1\ntier 2 1\n",
            "after a crashed line": run + "crashed 1 1796248196\ntier 2 1\n",
            "tier 0": run + "tier 2 0\n",
            "tier 26": run + "tier 2 26\n",
            "a negative tier": run + "tier 2 -1\n",
            "a leading zero": run + "tier 2 01\n",
            "a word for a tier": run + "tier 2 one\n",
            "too few fields": run + "tier 2\n",
            "too many fields": run + "tier 2 1 1\n",
            "a word for the id": run + "tier two 1\n",
        }
        for name, text in bad.items():
            with self.subTest(name):
                self.journal.write_text(text, newline="")
                self.assert_deferred(self.run_script(green), "is malformed")
                self.assertIn("a bad tier line", self.run_script(green))

    def test_an_empty_journal_defers_while_the_game_runs(self) -> None:
        """Post-fix audit 2 (Dec 4 2026): a zero-byte journal read as no
        runs. The game always writes "next <id>" first, so an empty one is
        one cut short -- here, under a run the last tick saw open. It
        defers with a WIZINFO, keeps the dungeons closed, and ships once
        the game writes a journal that says the run is over."""
        queue = self.current / "area" / "webadmin.queue"
        queue.write_text("")
        _, green = self.green_commit("6")
        self.open_run()
        self.assertIn("waiting: 1 dungeon run(s) in progress", self.run_script(green))
        # The capped wait that tick began is neither used nor reset by
        # the unknown one; tested here, the rest of assert_deferred below.
        waited = (self.state / "dungeon-wait").read_text()
        self.journal.write_text("")
        status = self.run_script(green)
        self.assertEqual(waited, (self.state / "dungeon-wait").read_text())
        (self.state / "dungeon-wait").unlink()
        self.assert_deferred(status, "is malformed")
        self.assertIn("it is empty", status)
        self.assertTrue(self.marker.exists(), "the dungeons stay closed to new runs")
        told = self.wizinfo()
        self.assertEqual(1, len(told), told)
        self.assertIn("it is empty", told[0])
        self.assertIn("cannot tell whether a dungeon run is open", told[0])
        # [deploy with players] does not lift it either.
        tip = self.commit("ship\n\n[deploy with players]", {"README.md": "y\n"})
        self.assert_deferred(self.run_script(green, players="2"), "it is empty")
        self.assertNotIn("announce|", queue.read_text(), "no restart warning")
        # A stopped game has no run to protect: the code ships, pinned to the tip.
        self.assertIn("deployed", self.run_script(green, players="down"))
        self.assertEqual([f"{tip} 1"], self.deploys())

    # -- The barrier (post-fix audit 2, Dec 4 2026): a START that looked
    # -- for the marker before the deployer wrote it could journal its run
    # -- after the deployer counted. The game holds area/deploy_pending.lock
    # -- (flock, never waiting) from its marker check to the journalled
    # -- run; the deployer takes it, waiting, after the marker, around the
    # -- count. Here a Python flock stands in for the game.

    def game_lock(self):
        """The game's side of the barrier, taken: an open file holding the
        flock dungeon_hold.c takes, closed (let go) by the caller."""
        import fcntl
        f = open(self.current / "area" / "deploy_pending.lock", "a")
        fcntl.flock(f.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        return f

    def wait_for(self, what, timeout: float = 20.0) -> None:
        deadline = time.time() + timeout
        while not what():
            self.assertLess(time.time(), deadline, "timed out")
            time.sleep(0.02)

    def test_a_start_between_the_marker_and_the_count_is_counted(self) -> None:
        """The race: the game has found no marker and is mid-START when the
        deployer writes the marker. The deployer waits for the START to
        let go, counts the run it journalled, and waits for it."""
        code, green = self.green_commit("b1")
        game = self.game_lock()     # mid-START: checked, not journalled yet
        try:
            proc = self.start_script(green)
            self.wait_for(self.marker.exists)
            time.sleep(0.5)
            self.assertIsNone(proc.poll(), "the deployer waits on the barrier")
            self.open_run()         # the START journals its run ...
        finally:
            game.close()            # ... and lets go
        out, err = proc.communicate(timeout=60)
        self.assertEqual(0, proc.returncode, out + err)
        self.assertIn("waiting: 1 dungeon run(s) in progress", self.status())
        self.assertEqual([], self.deploys(), "the run is not cut off")
        self.assertTrue(self.marker.exists())
        self.close_runs()
        self.assertIn("deployed", self.run_script(green))
        self.assertEqual([f"{code} 1"], self.deploys())

    def test_the_barrier_is_let_go_after_the_count(self) -> None:
        """The deployer holds the barrier only around its count: once it
        has decided, the game can take it again (and then sees the
        marker), and the game never waits for it."""
        import fcntl
        _, green = self.green_commit("b2")
        self.open_run()
        self.assertIn("waiting: 1 dungeon run(s)", self.run_script(green))
        with open(self.current / "area" / "deploy_pending.lock", "a") as f:
            fcntl.flock(f.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)   # raises if still held

    def test_a_barrier_the_game_never_lets_go_defers(self) -> None:
        """A game hung mid-START: the count cannot be trusted, so the
        commit defers like any unknown, staff told once."""
        (self.current / "area" / "webadmin.queue").write_text("")
        _, green = self.green_commit("b3")
        game = self.game_lock()
        try:
            status = self.run_script(green, TOC_DEPLOY_PENDING_LOCK_WAIT="1")
        finally:
            game.close()
        self.assert_deferred(status, "could not be made final")
        self.assertIn("was not let go by the game in 1s", status)
        self.assertTrue(self.marker.exists(), "the dungeons stay closed")
        self.assertIn("deploy_pending.lock", self.wizinfo()[0])

    def test_deploy_now_ignores_the_barrier(self) -> None:
        """[deploy now] is the emergency: it neither writes the marker nor
        waits on the barrier, even one a hung game holds."""
        code = self.commit("hotfix\n\n[deploy now]", {"src/game.c": "int b4;\n"})
        game = self.game_lock()
        try:
            started = time.time()
            status = self.run_script(fake_ci="", TOC_DEPLOY_PENDING_LOCK_WAIT="30")
        finally:
            game.close()
        self.assertIn("deployed", status)
        self.assertLess(time.time() - started, 25, "it did not wait on the barrier")
        self.assertEqual([f"{code} 1"], self.deploys())
        self.assertFalse(self.marker.exists())

    def test_the_marker_goes_before_the_deploy_lock_is_let_go(self) -> None:
        """Post-fix audit 2: the EXIT trap let the deploy lock go, handed
        over host requests, and only then removed the marker -- so a later
        invocation that took the lock in between and wrote the marker it
        waits under lost it. Here the first invocation has nothing to ship
        (it removes the marker) and is slowed after the lock (a git that
        dawdles over the host-request file); the test plays the later
        invocation, taking the lock the moment it is free and writing its
        marker. That marker must survive the first one's exit."""
        import fcntl
        real_git = shutil.which("git")
        fetching = self.tmp / "fetching"
        (self.bin / "git").write_text(
            "#!/bin/sh\n"
            f"case \"$*\" in *' fetch '*) touch {fetching}; sleep 1 ;;\n"
            "  *' show origin/main:'*) sleep 2 ;; esac\n"
            f"exec {real_git} \"$@\"\n")
        (self.bin / "git").chmod(0o755)
        results = self.tmp / "host-action-results"
        results.mkdir()
        self.marker.write_text("old 2026-12-02T00:00:00Z\n")
        lock = self.tmp / "lock"
        lock.write_text("")
        proc = self.start_script(TOC_HOST_ACTION_RESULTS=str(results),
                                 TOC_HOST_ACTION_REQUESTS=str(self.tmp / "host-action-requests"))
        # The first holds the deploy lock while it fetches; the later one
        # takes it the moment it is let go, and writes its marker.
        self.wait_for(fetching.exists)
        with open(lock, "a") as f:
            fcntl.flock(f.fileno(), fcntl.LOCK_EX)
            self.marker.write_text("later 2026-12-04T00:00:00Z\n")
            out, err = proc.communicate(timeout=60)
        self.assertEqual(0, proc.returncode, out + err)
        self.assertTrue(self.marker.exists(), "the later invocation's marker was removed")
        self.assertEqual("later 2026-12-04T00:00:00Z\n", self.marker.read_text(),
                         "the later invocation's marker is not taken away")

    def test_the_marker_is_written_whole(self) -> None:
        code, green = self.green_commit("7")
        self.open_run()
        self.run_script(green)
        sha, when = self.marker.read_text().split()
        self.assertTrue(code.startswith(sha), (code, sha))
        self.assertRegex(when, r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$")
        self.assertFalse(Path(str(self.marker) + ".tmp").exists())

    @unittest.skipIf(hasattr(os, "geteuid") and os.geteuid() == 0, "root writes anything")
    def test_an_unwritable_marker_defers(self) -> None:
        (self.current / "area" / "webadmin.queue").write_text("")
        _, green = self.green_commit("8")
        area = self.current / "area"
        area.chmod(0o555)
        try:
            status = self.run_script(green)
        finally:
            area.chmod(0o755)
        self.assert_deferred(status, "the marker that closes the dungeons")
        self.assertIn("it cannot be written", status)
        self.assertFalse(self.marker.exists())
        self.assertIn("deploy_pending.txt", self.wizinfo()[0])

    def test_a_full_disk_under_the_marker_defers(self) -> None:
        """The flush failing as it does on a full disk (ENOSPC at fsync):
        a sync on PATH that fails, which works on any platform."""
        _, green = self.green_commit("9")
        fake = self.bin / "sync"
        fake.write_text("#!/bin/sh\necho 'sync: No space left on device' >&2\nexit 1\n")
        fake.chmod(0o755)
        status = self.run_script(green)
        self.assert_deferred(status, "could not be flushed to the disk")
        self.assertFalse(self.marker.exists())
        self.assertFalse(Path(str(self.marker) + ".tmp").exists(), "no half-made marker left")

    def test_a_stopped_game_deploys_whatever_the_journal_says(self) -> None:
        code, green = self.green_commit("10")
        for name, setup in (("missing", lambda: self.journal.unlink()),
                            ("malformed", lambda: self.journal.write_text("junk\n")),
                            ("open run", self.open_run)):
            with self.subTest(name):
                if self.journal.exists():
                    self.journal.unlink()
                self.journal.write_text("next 2\n")
                setup()
                (self.state / "attempted").unlink(missing_ok=True)
                self.calls.unlink(missing_ok=True)
                self.assertIn("deployed", self.run_script(green, players="down"))
                self.assertEqual([f"{code} 1"], self.deploys())

    def test_a_run_of_link_dead_members_holds(self) -> None:
        """Link-dead players are not playing descriptors -- the probe
        counts nobody -- but their run is open in the journal until the
        game closes it, so it holds."""
        _, green = self.green_commit("11")
        self.open_run()
        status = self.run_script(green, players="0")
        self.assertIn("waiting: 1 dungeon run(s) in progress", status)
        self.assertEqual([], self.deploys())
        self.assertTrue(self.marker.exists())

    def test_a_confirmed_run_holds_three_hours_by_default(self) -> None:
        code, green = self.green_commit("12")
        self.open_run()
        (self.state / "dungeon-wait").write_text(f"{code} {int(time.time()) - 10700}\n")
        self.assertIn("in 2 minutes at most", self.run_script(green))
        self.assertEqual([], self.deploys())
        (self.state / "dungeon-wait").write_text(f"{code} {int(time.time()) - 10801}\n")
        status = self.run_script(green)
        self.assertIn("deployed", status)
        self.assertIn("1 dungeon run(s) still open after 180 minutes", status)
        self.assertEqual([f"{code} 1"], self.deploys())

    def test_an_unknown_state_ships_loudly_after_its_own_cap(self) -> None:
        (self.current / "area" / "webadmin.queue").write_text("")
        code, green = self.green_commit("13")
        self.journal.write_text("junk\n")
        # An old confirmed wait neither ends nor shortens it.
        (self.state / "dungeon-wait").write_text(f"{code} {int(time.time()) - 99999}\n")
        self.assertIn("deferring", self.run_script(green))
        self.assertIn("deploying anyway in 1440 minutes", self.run_script(green))
        self.assertEqual([], self.deploys())
        (self.state / "dungeon-unknown").write_text(f"{code} {int(time.time()) - 86401} malformed\n")
        status = self.run_script(green)
        self.assertIn("deployed", status)
        self.assertIn("WARNING: deployed over unknown dungeon runs after 1440 minutes", status)
        self.assertEqual([f"{code} 1"], self.deploys())
        self.assertIn("WARNING: auto-deploy is deploying", self.wizinfo()[-1])
        self.assertFalse((self.state / "dungeon-unknown").exists())
        # Its own knob, a day by default.
        self.assertIn('DUNGEON_UNKNOWN_MAX="${TOC_DUNGEON_UNKNOWN_MAX:-86400}"', SCRIPT.read_text())

    def test_the_unknown_cap_is_a_knob_and_a_clean_read_restarts_it(self) -> None:
        code, green = self.green_commit("14")
        self.journal.unlink()
        self.assertIn("in 10 minutes unless fixed",
                      self.run_script(green, TOC_DUNGEON_UNKNOWN_MAX="600"))
        self.open_run()
        self.assertIn("waiting: 1 dungeon run(s)", self.run_script(green, TOC_DUNGEON_UNKNOWN_MAX="600"))
        self.assertFalse((self.state / "dungeon-unknown").exists())
        self.journal.unlink()
        (self.state / "dungeon-unknown").write_text(f"{code} {int(time.time()) - 601} missing\n")
        status = self.run_script(green, TOC_DUNGEON_UNKNOWN_MAX="600")
        self.assertIn("WARNING: deployed over unknown dungeon runs", status)
        self.assertEqual([f"{code} 1"], self.deploys())

    def test_deploy_now_deploys_in_every_case(self) -> None:
        """No CI, no journal check, no marker: the emergency override (the
        player hold is not the dungeons' and is not this test's)."""
        code = self.commit("hotfix\n\n[deploy now]", {"src/game.c": "int u15;\n"})
        fake_sync = self.bin / "sync"
        cases = (("missing", lambda: self.journal.unlink()),
                 ("malformed", lambda: self.journal.write_text("junk\n")),
                 ("open run", self.open_run),
                 ("marker fails", lambda: (fake_sync.write_text("#!/bin/sh\nexit 1\n"),
                                           fake_sync.chmod(0o755))))
        for name, setup in cases:
            with self.subTest(name):
                self.journal.unlink(missing_ok=True)
                self.journal.write_text("next 2\n")
                setup()
                (self.state / "attempted").unlink(missing_ok=True)
                self.calls.unlink(missing_ok=True)
                status = self.run_script(fake_ci="")
                self.assertIn("deployed", status)
                self.assertNotIn("dungeon", status)
                self.assertEqual([f"{code} 1"], self.deploys())
                self.assertFalse(self.marker.exists())

    def test_the_marker_is_state_that_is_never_synced(self) -> None:
        sync = (ROOT / "deploy" / "windows-vm" / "toc-state-sync").read_text()
        self.assertNotIn("deploy_pending", sync, "ephemeral: never committed")
        for path in (DEPLOY, ROOT / "scripts" / "toc_sync_area.sh"):
            runtime = path.read_text().split("runtime_txt=", 1)[1].split('"')[1].split()
            self.assertIn("deploy_pending.txt", runtime, path.name)
        self.assertIn(":(exclude)area/deploy_pending.txt", SCRIPT.read_text())
        workflow = (ROOT / ".github" / "workflows" / "validate.yml").read_text()
        self.assertIn("- 'area/deploy_pending.txt'",
                      workflow[workflow.index("paths-ignore:"):workflow.index("pull_request:")])
        self.assertIn("area/deploy_pending.txt", (ROOT / ".gitignore").read_text().split())
        self.assertIn('"deploy_pending.txt"', (ROOT / "tests" / "live_mud.py").read_text())
        # The barrier's lock file beside it: host-only, never copied or committed.
        self.assertIn("area/deploy_pending.lock", (ROOT / ".gitignore").read_text().split())
        self.assertIn("--exclude 'area/deploy_pending.lock'", DEPLOY.read_text())
        self.assertIn("--exclude '/deploy_pending.lock'",
                      (ROOT / "scripts" / "toc_sync_area.sh").read_text())
        self.assertIn('"deploy_pending.lock"', (ROOT / "tests" / "live_mud.py").read_text())


try:
    from live_mud import LiveMud, skip_reason
    LIVE_SKIP = skip_reason()
except ImportError as exc:  # pragma: no cover
    LIVE_SKIP = str(exc)


@unittest.skipIf(LIVE_SKIP is not None, LIVE_SKIP or "")
class PlayersProbeLiveTests(unittest.TestCase):
    def test_the_mssp_probe_counts_who_is_playing(self) -> None:
        """The probe both deploy scripts use, against a real server: one
        player in CON_PLAYING reads as 1, a port nobody listens on as
        down, and a listener that never answers MSSP as unknown."""
        with LiveMud() as mud:
            with mud.connect(timeout=120) as client:
                from live_mud import create_character
                create_character(client, "Zcounted", "Zcount1pass")
                client.drain(1.0)
                out = subprocess.run(["python3", str(PROBE), "127.0.0.1", str(mud.port)],
                                     capture_output=True, text=True, timeout=30)
                self.assertEqual("1", out.stdout.strip(), out.stderr)
        out = subprocess.run(["python3", str(PROBE), "127.0.0.1", "1"],
                             capture_output=True, text=True, timeout=30)
        self.assertEqual("down", out.stdout.strip())


@unittest.skipIf(LIVE_SKIP is not None, LIVE_SKIP or "")
class DungeonHoldLiveTests(unittest.TestCase):
    """The game's half (src/dungeon_hold.c): while area/deploy_pending.txt
    is there, a new run neither starts nor is joined; staff START TEST
    still runs, an open run goes on and RETURN takes its member back; a
    marker an hour old is a dead deployer's and is ignored; gone, START
    works again."""

    HALL, LO, HI = 39800, 40000, 59999
    PW = "Zdunghold12"
    REFUSED = "The dungeons close briefly for an update -- try again in a few minutes."

    def make(self, mud, name: str, **fields) -> None:
        from live_mud import create_character, patch_player_file
        with mud.connect(timeout=120) as c:
            create_character(c, name, self.PW)
            c.send("quit")
            assert c.wait_closed(), name
        patch_player_file(mud, name, **fields)

    def test_the_game_writes_its_journal_at_boot(self) -> None:
        """toc-auto-deploy defers while the game runs without a journal,
        which means something only because the game writes one at every
        boot (dungeon_boot_recover), runs or none. LiveMud copies none in;
        the script's own parser reads what the game wrote as no runs."""
        script = SCRIPT.read_text()
        start = script.index("open_dungeon_runs() {")
        func = script[start:script.index("\n}\n", start) + 3]
        with LiveMud() as mud:
            journal = mud.root / "area" / "dungeon_runs.txt"
            deadline = time.time() + 30
            while not journal.exists() and time.time() < deadline:
                time.sleep(0.2)
            self.assertTrue(journal.exists(), "the game wrote no journal at boot")
            out = subprocess.run(["sh", "-c", func + '\nopen_dungeon_runs "$1"', "sh", str(journal)],
                                 capture_output=True, text=True, check=True)
            self.assertEqual("0", out.stdout.strip(), journal.read_text())

    def test_the_journal_of_a_live_nightmare_run_is_read(self) -> None:
        """The producer and the parser cannot drift: a real Nightmare run's
        journal, as the game writes it, is one open run to the script."""
        script = SCRIPT.read_text()
        start = script.index("open_dungeon_runs() {")
        func = script[start:script.index("\n}\n", start) + 3]
        from live_mud import login
        with LiveMud(extra_env={"TOC_DUNGEON_ANY_ADDRESS": "1"}) as mud:
            self.make(mud, "Zdjstaff", Levl=70, Room=self.HALL)
            # A Normal clear on record and Nightmare 1 cleared: Nightmare 2 opens.
            self.make(mud, "Zdjnight", Levl=30, Room=self.HALL, Wimpy=0,
                      Dungeon="0 0 0 0 1500", DungeonTier=1)
            journal = mud.root / "area" / "dungeon_runs.txt"
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as night:
                login(staff, "Zdjstaff", self.PW)
                login(night, "Zdjnight", self.PW)
                staff.must("dungeon on", "OPEN")
                night.must("dungeon start nightmare 2", "Nightmare 2")
                text = journal.read_text()
                self.assertRegex(text, r"(?m)^mode \d+ hard [a-z]+\ntier \d+ 2$", text)
                out = subprocess.run(["sh", "-c", func + '\nopen_dungeon_runs "$1"', "sh",
                                      str(journal)], capture_output=True, text=True, check=True)
                self.assertEqual("1", out.stdout.strip(), text)

    def test_new_runs_wait_for_the_deploy(self) -> None:
        from live_mud import login, room_of
        with LiveMud(extra_env={"TOC_DUNGEON_ANY_ADDRESS": "1"}) as mud:
            self.make(mud, "Zdhstaff", Levl=70, Room=self.HALL)
            for name in ("Zdhmort", "Zdhpal", "Zdhlate"):
                self.make(mud, name, Levl=12, Room=self.HALL, Wimpy=0)
            marker = mud.root / "area" / "deploy_pending.txt"
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort, \
                    mud.connect(timeout=120) as pal, mud.connect(timeout=120) as late:
                login(staff, "Zdhstaff", self.PW)
                login(mort, "Zdhmort", self.PW)
                login(pal, "Zdhpal", self.PW)
                login(late, "Zdhlate", self.PW)
                staff.must("dungeon on", "OPEN")
                mort.must("dungeon start", "Mind the stairs")
                inside = room_of(staff, "Zdhmort")
                self.assertTrue(self.LO <= inside <= self.HI, inside)

                marker.write_text("abc1234 2026-12-02T00:00:00Z\n")
                pal.must("dungeon start", self.REFUSED)
                pal.must("dungeon start hard", self.REFUSED)
                pal.must("dungeon join zdhmort", self.REFUSED)
                self.assertEqual(room_of(staff, "Zdhpal"), self.HALL)
                # Staff tests are never held.
                staff.must("dungeon start test 10", "Mind the stairs")
                staff.must("dungeon close", "closed")
                # The open run goes on, and RETURN takes its member back.
                self.assertRegex(mort.must("dungeon", "floor 1 of"), r"floor 1 of \d")
                staff.sync(f"goto {inside}")
                staff.sync("slay zdhmort")
                staff.sync(f"goto {self.HALL}")
                self.assertFalse(self.LO <= room_of(staff, "Zdhmort") <= self.HI)
                mort.sync("stand")
                mort.must("dungeon return", "back down")
                self.assertTrue(self.LO <= room_of(staff, "Zdhmort") <= self.HI)

                # A deployer that died an hour ago does not close them.
                old = time.time() - 3700
                os.utime(marker, (old, old))
                pal.must("dungeon start", "Mind the stairs")
                marker.write_text("abc1234 2026-12-02T00:00:00Z\n")
                late.must("dungeon start", self.REFUSED)
                marker.unlink()
                late.must("dungeon start", "Mind the stairs")

    def test_a_start_mid_count_waits_and_lets_go(self) -> None:
        """Post-fix audit 2 (Dec 4 2026), the game's half of the barrier:
        while the deployer holds area/deploy_pending.lock (between its
        marker and its count) START and JOIN are refused at once -- the
        game never waits -- though no marker is there yet; once it is let
        go they work, and a START that went ahead has let the lock go by
        the time the player sees its result."""
        import fcntl
        from live_mud import login, room_of
        with LiveMud(extra_env={"TOC_DUNGEON_ANY_ADDRESS": "1"}) as mud:
            self.make(mud, "Zdbstaff", Levl=70, Room=self.HALL)
            for name in ("Zdbmort", "Zdbpal"):
                self.make(mud, name, Levl=12, Room=self.HALL, Wimpy=0)
            lockfile = mud.root / "area" / "deploy_pending.lock"
            marker = mud.root / "area" / "deploy_pending.txt"
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort, \
                    mud.connect(timeout=120) as pal:
                login(staff, "Zdbstaff", self.PW)
                login(mort, "Zdbmort", self.PW)
                login(pal, "Zdbpal", self.PW)
                staff.must("dungeon on", "OPEN")
                self.assertFalse(marker.exists())
                pal.must("follow zdbmort", "")
                mort.must("group zdbpal", "")
                with open(lockfile, "a") as deployer:
                    fcntl.flock(deployer.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
                    mort.must("dungeon start", self.REFUSED)
                    self.assertEqual(room_of(staff, "Zdbmort"), self.HALL)
                    fcntl.flock(deployer.fileno(), fcntl.LOCK_UN)
                mort.must("dungeon start", "Mind the stairs")
                inside = room_of(staff, "Zdbmort")
                self.assertTrue(self.LO <= inside <= self.HI, inside)
                pal.must("dungeon leave", "warden's hall")
                with open(lockfile, "a") as deployer:
                    # The START let it go: the deployer's count can go ahead.
                    fcntl.flock(deployer.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
                    pal.must("dungeon join zdbmort", self.REFUSED)
                    fcntl.flock(deployer.fileno(), fcntl.LOCK_UN)
                self.assertEqual(room_of(staff, "Zdbpal"), self.HALL)
                # Past the barrier now, to JOIN's own rules (a LEAVE's wait).
                pal.must("dungeon join zdbmort", "must wait")
                with open(lockfile, "a") as deployer:
                    # And the JOIN let it go too.
                    fcntl.flock(deployer.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)


class GameProbeTests(unittest.TestCase):
    def test_the_auto_deployer_finds_the_probe_before_it_is_installed(self) -> None:
        """The deploy that brings toc-auto-deploy is made by the toc-deploy
        before it, which does not install the probe; a missing probe reads
        "unknown" and would hold every later deploy. The build tree's copy
        stands in."""
        script = SCRIPT.read_text()
        self.assertIn('elif [ -x /usr/local/sbin/toc-game-probe ]; then', script)
        self.assertIn('PLAYERS_PROBE="$BUILD/deploy/windows-vm/toc-game-probe"', script)
        self.assertLess(script.index('PLAYERS_PROBE="$BUILD/deploy'), script.index("players_online() {"))

    def test_a_silent_listener_is_unknown_not_zero(self) -> None:
        import socket
        with socket.socket() as server:
            server.bind(("127.0.0.1", 0))
            server.listen(1)
            port = server.getsockname()[1]
            out = subprocess.run(["python3", str(PROBE), "127.0.0.1", str(port)],
                                 capture_output=True, text=True, timeout=30)
        self.assertEqual("unknown", out.stdout.strip())

    def test_both_deploy_scripts_use_it(self) -> None:
        self.assertIn("/usr/local/sbin/toc-game-probe", SCRIPT.read_text())
        deploy = DEPLOY.read_text()
        self.assertIn("toc-game-probe", deploy)
        self.assertIn("toc-game-probe", deploy.split("for s in toc-deploy", 1)[1].split("do", 1)[0],
                      "toc-deploy installs the probe with the scripts that use it")
        self.assertNotIn("<<'PY'", SCRIPT.read_text(), "one probe, not a copy")


class AutoDeploySourceTests(unittest.TestCase):
    def test_every_state_sync_path_is_ignored(self) -> None:
        workflow = (ROOT / ".github" / "workflows" / "validate.yml").read_text()
        block = workflow[workflow.index("paths-ignore:"):workflow.index("pull_request:")]
        ignored = re.findall(r"- '([^']+)'", block)
        script = SCRIPT.read_text()
        excludes = re.findall(r":\(exclude(?:,glob)?\)([^']+)'", script)
        for path in ignored:
            covered = any(path == e or path.rstrip("*").rstrip("/") == e.rstrip("*").rstrip("/")
                          or (e.endswith("*") and path.startswith(e.rstrip("*")))
                          or path.startswith(e.rstrip("*") + "/") or path.split("/")[0] == e
                          for e in excludes)
            self.assertTrue(covered, f"{path} is synced by toc-state-sync but would trigger a deploy")

    def test_toc_deploy_records_pins_rolls_back_and_installs_the_timer(self) -> None:
        deploy = DEPLOY.read_text()
        self.assertIn('REF="${TOC_DEPLOY_REF:-origin/$BRANCH}"', deploy)
        self.assertIn('reset --quiet --hard "$REF"', deploy)
        self.assertIn('"$CURRENT/log/deployed-commit"', deploy)
        self.assertIn("--exclude 'log/'", deploy, "the marker must survive the rsync")
        self.assertIn('TOC_DEPLOY_ROLLBACK:-0}" = 1', deploy)
        self.assertIn("toc-auto-deploy.timer", deploy)
        self.assertIn("toc-auto-deploy", deploy.split("for s in toc-deploy", 1)[1].split("do", 1)[0])
        # The timer's own deploy must not restart the service it runs in.
        self.assertNotIn("restart toc-auto-deploy", deploy)

    def test_toc_restore_installs_and_starts_it(self) -> None:
        restore = RESTORE.read_text()
        self.assertIn("toc-auto-deploy.service toc-auto-deploy.timer", restore)
        self.assertIn("enable --now toc-auto-deploy.timer", restore)
        self.assertIn("log/deployed-commit", restore)

    def test_git_is_told_the_build_tree_is_safe(self) -> None:
        # A systemd service has no HOME, so root's ~/.gitconfig, which is
        # what makes sudo toc-deploy work, is not read; the first timer
        # run on the host died on "dubious ownership" without this.
        script = SCRIPT.read_text()
        self.assertIn("GIT_CONFIG_KEY_0=safe.directory", script)
        self.assertIn('GIT_CONFIG_VALUE_0="$BUILD"', script)
        self.assertLess(script.index("GIT_CONFIG_VALUE_0"), script.index("git -C"))

    def test_the_script_is_lf(self) -> None:
        for path in (SCRIPT, DEPLOY, RESTORE, PROBE):
            self.assertNotIn(b"\r", path.read_bytes(), path.name)


if __name__ == "__main__":
    unittest.main()
