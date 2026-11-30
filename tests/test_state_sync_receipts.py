"""The state sync says honestly how it went, and never pushes a gutted tree
(review, 2026-11-23).

toc-state-sync.service took exit 1 for success and toc-state-sync-check
judged systemd's Result and a recent exit, so a sync failing every run read
healthy; an unpushed count that could not be read was taken for zero; and an
empty or half-mounted player/ would have been mirrored with --delete and
pushed over the last good state. Now:

- every run writes last-attempt (ok / nochange / skipped / failed, why);
- last-success is written only when GitHub shows the run's commit -- a push
  ls-remote then sees, or a no-change run whose tree GitHub already holds;
- the check judges those receipts, and anything it cannot read is a fault;
- a tree that shrank past belief is refused before anything is copied,
  unless a reason in allow-drop says it is meant, which is used once.

Each case runs the real scripts against a local bare repository standing in
for GitHub, with synthetic Z characters only. Nothing touches a real host
path.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SYNC = ROOT / "deploy" / "windows-vm" / "toc-state-sync"
CHECK = ROOT / "deploy" / "windows-vm" / "toc-state-sync-check"
RESTORE_STATE = ROOT / "deploy" / "toc-restore-state"
UNITS = ROOT / "deploy" / "windows-vm"
REAL_GIT = shutil.which("git")


def git(*args: str, cwd: Path | None = None) -> str:
    return subprocess.run([REAL_GIT or "git", "-c", "user.name=t", "-c", "user.email=t@t", *args],
                          cwd=cwd, check=True, capture_output=True, text=True).stdout


def receipt(path: Path) -> dict:
    if not path.exists():
        return {}
    return dict(line.split("=", 1) for line in path.read_text().splitlines() if "=" in line)


@unittest.skipIf(REAL_GIT is None or shutil.which("flock") is None
                 or shutil.which("rsync") is None, "needs git, flock and rsync")
class StateSyncReceiptTests(unittest.TestCase):

    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        root = self.root = Path(self._tmp.name)
        self.bare, seed = root / "remote.git", root / "seed"
        git("init", "-q", "--bare", "-b", "main", str(self.bare))
        git("clone", "-q", str(self.bare), str(seed))
        (seed / "README").write_text("seed\n")
        git("add", "README", cwd=seed)
        git("commit", "-qm", "seed", cwd=seed)
        git("push", "-q", "origin", "HEAD:main", cwd=seed)
        self.live = root / "live"
        (self.live / "player").mkdir(parents=True)
        (self.live / "log").mkdir()
        for n in range(12):
            self.player(f"Zfix{chr(97 + n)}", n)
        self.state = root / "sync-state"
        self.state.mkdir()
        key = root / "key"
        key.write_text("not a key\n")
        self.stubs = root / "bin"
        self.stubs.mkdir()
        self.env = dict(os.environ, TOC_ROOT=str(self.live), STATE_REPO=str(root / "state"),
                        REMOTE=f"file://{self.bare}", BRANCH="main", GIT_SSH_KEY=str(key),
                        LOCK_FILE=str(root / "sync.lock"), TOC_DEPLOY_LOCK=str(root / "d.lock"),
                        TOC_HOST_ACTION_RESULTS=str(root / "results"),
                        TOC_SYNC_STATE_DIR=str(self.state),
                        TOC_SYNC_LOCK_WAIT="1", TOC_SYNC_DEBOUNCE="0",
                        PATH=f"{self.stubs}:{os.environ['PATH']}")

    def tearDown(self) -> None:
        self._tmp.cleanup()

    @staticmethod
    def hold(argv: list[str]) -> subprocess.Popen:
        # In a group of its own: the sleep flock starts holds the lock too.
        return subprocess.Popen(argv, start_new_session=True)

    @staticmethod
    def release(holder: subprocess.Popen) -> None:
        os.killpg(holder.pid, 9)
        holder.wait()

    def player(self, name: str, n: int = 0) -> None:
        (self.live / "player" / name).write_text(f"#PLAYER\nName {name}~\n{'#' * (n + 1)}\nEnd\n")

    def sync(self) -> subprocess.CompletedProcess:
        return subprocess.run(["sh", str(SYNC)], env=self.env, capture_output=True,
                              text=True, timeout=120)

    def check(self, **extra) -> tuple[subprocess.CompletedProcess, str, str]:
        queue = self.root / "webadmin.queue"
        queue.write_text("")
        marker = self.root / "status"
        (self.stubs / "systemctl").write_text("#!/bin/sh\necho inactive\n")
        (self.stubs / "logger").write_text("#!/bin/sh\nexit 0\n")
        for stub in self.stubs.iterdir():
            stub.chmod(0o755)
        env = dict(self.env, QUEUE=str(queue), MARKER=str(marker), DISK_PATH=str(self.root),
                   DISK_MIN_FREE_MB="1", **extra)
        done = subprocess.run(["sh", str(CHECK)], env=env, capture_output=True,
                              text=True, timeout=60)
        return done, marker.read_text() if marker.exists() else "", queue.read_text()

    def remote_main(self) -> str:
        return git("--git-dir", str(self.bare), "rev-parse", "main").strip()

    def remote_files(self) -> list[str]:
        return git("--git-dir", str(self.bare), "ls-tree", "-r", "--name-only", "main").split()

    def success(self) -> dict:
        return receipt(self.state / "last-success")

    def attempt(self) -> dict:
        return receipt(self.state / "last-attempt")

    def age_success(self, minutes: int) -> None:
        got = self.success()
        got["time"] = str(int(time.time()) - minutes * 60)
        (self.state / "last-success").write_text("".join(f"{k}={v}\n" for k, v in got.items()))

    # --- what a run records -------------------------------------------------

    # --- what a failed push leaves behind (review, 2026-11-23) ----------------

    def refuse_pushes(self, refuse: bool = True) -> None:
        hook = self.bare / "hooks" / "pre-receive"
        if refuse:
            hook.write_text("#!/bin/sh\nexit 1\n")
            hook.chmod(0o755)
        elif hook.exists():
            hook.unlink()

    def remote_versions(self, path: str) -> set[str]:
        commits = git("--git-dir", str(self.bare), "log", "--format=%H", "main", "--", path).split()
        return {git("--git-dir", str(self.bare), "show", f"{c}:{path}") for c in commits}

    def test_a_commit_a_failed_push_left_reaches_github_on_the_next_run(self) -> None:
        """A run that commits and cannot push holds the only copy, off the
        live tree, of that moment. The next run reset the clone to GitHub's
        branch and threw it away, so a player file then damaged on the host
        could not be had back from it."""
        self.assertEqual(self.sync().returncode, 0)
        self.player("Zfixa", 7)                       # the good state, never pushed
        good = (self.live / "player" / "Zfixa").read_text()
        self.refuse_pushes()
        self.assertEqual(self.sync().returncode, 1)
        self.refuse_pushes(False)
        (self.live / "player" / "Zfixa").write_text("#PLAYER\ndamaged\n")   # then lost on the host
        done = self.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn(good, self.remote_versions("player/Zfixa"),
                      "the state the failed push held never reached GitHub")
        self.assertIn("1 earlier commit", self.attempt()["reason"])

    def test_a_commit_that_cannot_be_carried_is_kept_not_reset_away(self) -> None:
        """Carried forward when it rebases cleanly; when it cannot -- the file
        changed on GitHub too -- kept as a ref and a bundle before the reset,
        and the run says it is incomplete."""
        self.assertEqual(self.sync().returncode, 0)
        self.player("Zfixa", 7)
        good = (self.live / "player" / "Zfixa").read_text()
        self.refuse_pushes()
        self.assertEqual(self.sync().returncode, 1)
        self.refuse_pushes(False)
        other = self.root / "other"                     # somebody changes it on GitHub
        git("clone", "-q", str(self.bare), str(other))
        (other / "player").mkdir(exist_ok=True)
        (other / "player" / "Zfixa").write_text("#PLAYER\nfrom elsewhere\n")
        git("add", "-f", "player/Zfixa", cwd=other)
        git("commit", "-qm", "elsewhere", cwd=other)
        git("push", "-q", "origin", "HEAD:main", cwd=other)
        done = self.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        bundles = sorted(self.state.glob("unpushed-*.bundle"))
        self.assertTrue(bundles, "no bundle kept outside the clone")
        self.assertTrue(git("bundle", "list-heads", str(bundles[-1])).strip(),
                        "the bundle carries no commit")
        refs = git("for-each-ref", "--format=%(refname)", "refs/toc/unpushed/", cwd=self.root / "state")
        self.assertTrue(refs.strip(), "no ref kept in the clone")
        kept = git("show", f"{refs.split()[0]}:player/Zfixa", cwd=self.root / "state")
        self.assertEqual(kept, good, "the kept commit does not hold the unpushed state")
        self.assertIn("not carried", self.success().get("partial", ""))

    # --- the drop guard, part by part (review, 2026-11-23) -------------------

    def lay_out(self) -> None:
        """A tree shaped like the live one: a large archive, few active
        characters, diaries and the recovery ledger."""
        for f in (self.live / "player").iterdir():
            if f.is_file():
                f.unlink()
        for d in ("archive", "diary", "recovery"):
            (self.live / "player" / d).mkdir(exist_ok=True)
        for n in range(60):
            (self.live / "player" / "archive" / f"Zold{n:03d}").write_text("#PLAYER\nEnd\n#END\n")
        for n in range(5):
            self.player(f"Zact{chr(97 + n)}", n)
        for n in range(2):
            (self.live / "player" / "diary" / f"Zacta{n}").write_text("an entry\n")
        (self.live / "player" / "recovery" / "ledger.tsv").write_text("1\tmilestone\n2\trestore\n")
        self.assertEqual(self.sync().returncode, 0)

    def assert_refused(self, why: str) -> None:
        before = set(self.remote_files())
        done = self.sync()
        self.assertEqual(done.returncode, 1, f"{why}: not refused\n{done.stderr}")
        self.assertTrue(self.attempt()["reason"].startswith("refused"), self.attempt()["reason"])
        self.assertEqual(set(self.remote_files()), before, f"{why}: GitHub's tree changed")

    def test_every_active_character_gone_is_refused(self) -> None:
        self.lay_out()
        for n in range(5):
            (self.live / "player" / f"Zact{chr(97 + n)}").unlink()   # 5 of 68: 7%
        self.assert_refused("all active characters gone")

    def test_a_missing_recovery_ledger_is_refused(self) -> None:
        self.lay_out()
        shutil.rmtree(self.live / "player" / "recovery")
        self.assert_refused("the ledger's directory missing")

    def test_a_truncated_ledger_is_refused(self) -> None:
        self.lay_out()
        (self.live / "player" / "recovery" / "ledger.tsv").write_text("1\tmilestone\n")
        self.assert_refused("the ledger shrank")

    def test_an_emptied_mount_point_is_refused(self) -> None:
        self.lay_out()
        for f in (self.live / "player" / "diary").iterdir():
            f.unlink()                                  # a diary mount not there
        self.assert_refused("the diaries emptied")

    @unittest.skipIf(os.geteuid() == 0, "root reads a directory whatever its mode")
    def test_an_unreadable_subtree_copies_nothing(self) -> None:
        self.lay_out()
        archive = self.live / "player" / "archive"
        archive.chmod(0)
        try:
            before = set(self.remote_files())
            self.assertEqual(self.sync().returncode, 1)
            self.assertIn("cannot read", self.attempt()["reason"])
            self.assertEqual(set(self.remote_files()), before)
        finally:
            archive.chmod(0o755)

    def test_archiving_a_character_is_a_move_not_a_loss(self) -> None:
        self.lay_out()
        for n in range(4):                              # 4 of 5 active: 80%, but archived
            name = f"Zact{chr(97 + n)}"
            (self.live / "player" / name).rename(self.live / "player" / "archive" / name)
        done = self.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("player/archive/Zacta", self.remote_files())

    # --- a live restore against the writers that race it (review, 2026-11-24) --

    def test_a_sync_mid_restore_never_pushes_a_half_laid_tree(self) -> None:
        """toc-state-sync.path starts a sync whenever player/ changes, and a
        restore moves player/ aside and lays a new one down. A sync landing
        part way used to copy the half-laid tree -- 11 of 12 characters is
        under the drop guard's 20% -- and push it, deleting the twelfth from
        GitHub's tree. Reproduced with a stand-in rsync that runs the real
        sync, as the path unit would, after all but one character is laid.
        Now the copy goes to a staging directory and the restore holds the
        maintenance lock throughout, so the sync skips (review, 2026-11-24)."""
        self.assertEqual(self.sync().returncode, 0)
        before = set(self.remote_files())
        checkout = self.root / "checkout"                  # what is restored
        shutil.copytree(self.live / "player", checkout / "player")
        (self.root / "d.lock").write_text("")
        real_rsync = shutil.which("rsync")
        stub = self.stubs / "rsync"
        marker = self.root / "raced"
        sync_cmd = f"sh {SYNC}"
        race_out = self.root / "race.out"
        stub.write_text(f"""#!/bin/sh
# The restore's copy of player/: lay all but the last character, then let the
# path unit's sync run -- once -- then finish.
last=""; for a in "$@"; do last="$a"; done
case "$last" in
  */player/)
    if [ ! -e {marker} ]; then
      touch {marker}
      src=""; for a in "$@"; do case "$a" in */player/) [ -z "$src" ] && src="$a";; esac; done
      mkdir -p "$last"
      for f in "$src"*; do [ "$f" = "${{src}}Zfixl" ] || cp -p "$f" "$last" 2>/dev/null; done
      env -u TOC_DEPLOY_LOCKED {sync_cmd} >{race_out} 2>&1
    fi ;;
esac
exec {real_rsync} "$@"
""")
        stub.chmod(0o755)
        env = dict(self.env, TOC_RESTORE_REPLACE="1", TOC_RESTORE_LIVE="1")
        env["PATH"] = f"{self.stubs}:{os.environ['PATH']}"
        (self.stubs / "systemctl").write_text("#!/bin/sh\nexit 3\n")    # nothing running
        (self.stubs / "systemctl").chmod(0o755)
        done = subprocess.run(["sh", str(RESTORE_STATE), str(checkout), str(self.live)],
                              env=env, capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertTrue(marker.exists(), "the race was never run")
        self.assertIn("player/Zfixl", self.remote_files(),
                      "a sync mid-restore pushed a half-laid tree: GitHub lost a character")
        self.assertEqual(set(self.remote_files()), before)
        self.assertIn("a deploy is running", race_out.read_text(),
                      "the restore held the maintenance lock and the sync deferred to it")

    # --- a save after the copy is not left for the timer (2026-11-24) -------

    def save_during_copy(self, every: bool) -> Path:
        """A stand-in rsync that, after the copy of player/, saves a new
        character into the live tree -- once, or at every copy."""
        real_rsync = shutil.which("rsync")
        count = self.root / "copies"
        (self.stubs / "rsync").write_text(f"""#!/bin/sh
{real_rsync} "$@"; rc=$?
for a in "$@"; do last="$a"; done
case "$last" in
  {self.root}/state/player/)
    echo x >> {count}
    n=$(wc -l < {count})
    if [ {1 if every else 0} = 1 ] || [ "$n" = 1 ]; then
      printf '#PLAYER\\nName Zlate$n~\\nEnd\\n' > {self.live}/player/.t
      mv {self.live}/player/.t {self.live}/player/Zlate$n
    fi ;;
esac
exit $rc
""")
        (self.stubs / "rsync").chmod(0o755)
        return count

    def test_a_save_after_the_copy_goes_round_again(self) -> None:
        """systemd drops a path change made while the sync is running
        (measured on 255), so a save just after the copy waited a minute or
        more for the timer. The run now goes round again itself."""
        copies = self.save_during_copy(every=False)
        done = self.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("going round again", done.stdout)
        self.assertIn("player/Zlate1", self.remote_files(),
                      "the save after the copy waited for the next timer tick")
        self.assertEqual(copies.read_text().count("x"), 2, "one more round, no more")
        self.assertIn(self.attempt()["result"], ("ok", "nochange"))

    def test_a_run_started_by_a_relative_path_still_goes_round_again(self) -> None:
        """Review, 2026-11-24: the second round was `exec sh "$0"` after the
        script had cd'd into its clone, so a run started as
        `sh windows-vm/toc-state-sync` could not find itself again and the
        late save was left for the timer, the run failing."""
        self.save_during_copy(every=False)
        done = subprocess.run(["sh", str(SYNC.relative_to(SYNC.parent.parent))],
                              cwd=str(SYNC.parent.parent), env=self.env,
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn("going round again", done.stdout)
        self.assertIn("player/Zlate1", self.remote_files())

    def test_a_game_saving_without_pause_is_left_to_the_timer(self) -> None:
        copies = self.save_during_copy(every=True)
        done = self.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(copies.read_text().count("x"), 3, "TOC_SYNC_MAX_ROUNDS bounds it")
        self.assertIn("player/Zlate2", self.remote_files())

    def test_a_quiet_run_goes_round_once(self) -> None:
        copies = self.save_during_copy(every=False)
        copies.write_text("x\n")            # the stub's one save is spent
        done = self.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertNotIn("going round again", done.stdout)
        self.assertEqual(copies.read_text().count("x"), 2)

    def test_a_brief_hold_of_the_deploy_lock_is_waited_for(self) -> None:
        """toc-game-recovery holds the lock for half a second every two
        minutes; a sync that met it was skipped and its save left for the
        timer."""
        (self.root / "d.lock").write_text("")
        holder = self.hold(["flock", "-x", str(self.root / "d.lock"), "sleep", "2"])
        try:
            time.sleep(0.3)
            self.player("Zwaited", 3)
            self.env["TOC_SYNC_LOCK_WAIT"] = "10"
            done = self.sync()
        finally:
            self.release(holder)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertNotIn("deploy is running", done.stdout)
        self.assertIn("player/Zwaited", self.remote_files())

    # --- an incomplete run is not a whole one (review, 2026-11-23) ----------

    @unittest.skipIf(os.geteuid() == 0, "root reads a directory whatever its mode")
    def test_hourly_copies_that_fail_mark_the_success_incomplete(self) -> None:
        versions = self.live / "player" / "versions" / "Zfixa"
        versions.mkdir(parents=True)
        hourly = versions / "Zfixa.20260101_100000"   # one dot: the hourly copy's alone
        hourly.write_text("#PLAYER\nEnd\n")
        hourly.chmod(0)
        try:
            done = self.sync()
            self.assertEqual(done.returncode, 0, f"the state itself still goes\n{done.stderr}")
            self.assertIn("hourly", self.success().get("partial", ""))
            self.assertIn("hourly", self.attempt().get("partial", ""))
        finally:
            hourly.chmod(0o644)
        self.assertEqual(self.sync().returncode, 0)
        self.assertEqual(self.success().get("partial", ""), "", "a whole run clears it")

    # --- the private mirror (owner, 2026-11-23) ------------------------------

    def mirrored(self, remote: str, key: Path | None = None) -> subprocess.CompletedProcess:
        env = dict(self.env, MIRROR_REMOTE=remote,
                   MIRROR_SSH_KEY=str(key if key is not None else self.root / "key"))
        return subprocess.run(["sh", str(SYNC)], env=env, capture_output=True,
                              text=True, timeout=120)

    def test_the_private_mirror_gets_the_same_commit(self) -> None:
        mirror = self.root / "mirror.git"
        git("clone", "-q", "--bare", str(self.bare), str(mirror))   # seeded, as live
        done = self.mirrored(f"file://{mirror}")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(git("--git-dir", str(mirror), "rev-parse", "main").strip(),
                         self.remote_main(), "the mirror holds what GitHub holds")
        got = receipt(self.state / "mirror")
        self.assertEqual((got["result"], got["commit"]), ("ok", self.remote_main()))
        # A run with nothing to push still refreshes the mirror's receipt.
        stamp = got["time"]
        time.sleep(1.1)
        self.assertEqual(self.mirrored(f"file://{mirror}").returncode, 0)
        self.assertEqual(self.attempt()["result"], "nochange")
        self.assertNotEqual(receipt(self.state / "mirror")["time"], stamp)

    def test_a_mirror_that_fails_costs_the_run_nothing(self) -> None:
        done = self.mirrored(f"file://{self.root / 'nowhere.git'}")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.attempt()["result"], "ok", "the public push still counts")
        self.assertEqual(self.success()["kind"], "pushed", "and its receipt is written")
        got = receipt(self.state / "mirror")
        self.assertEqual(got["result"], "failed")
        self.assertTrue(got["reason"])
        # No key is a failure the receipt names, not a silent skip.
        mirror = self.root / "mirror.git"
        git("clone", "-q", "--bare", str(self.bare), str(mirror))
        self.player("Zmore")
        self.assertEqual(self.mirrored(f"file://{mirror}", key=self.root / "no-key").returncode, 0)
        self.assertIn("mirror key not readable", receipt(self.state / "mirror")["reason"])

    def test_a_mirror_that_moved_is_never_pushed_over(self) -> None:
        mirror, other = self.root / "mirror.git", self.root / "other"
        git("clone", "-q", "--bare", str(self.bare), str(mirror))
        git("clone", "-q", str(mirror), str(other))
        (other / "elsewhere").write_text("not ours\n")
        git("add", "elsewhere", cwd=other)
        git("commit", "-qm", "someone else", cwd=other)
        git("push", "-q", "origin", "HEAD:main", cwd=other)
        theirs = git("--git-dir", str(mirror), "rev-parse", "main").strip()
        done = self.mirrored(f"file://{mirror}")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(receipt(self.state / "mirror")["result"], "failed")
        self.assertEqual(git("--git-dir", str(mirror), "rev-parse", "main").strip(), theirs,
                         "never forced: the mirror keeps what it had")

    # --- one verified commit for both (review, 2026-11-30) -------------------

    def stub_git(self, body: str) -> None:
        """A git that runs `body` (sh) first, then the real one."""
        stub = self.stubs / "git"
        stub.write_text(f"#!/bin/sh\n{body}\nexec {REAL_GIT} \"$@\"\n")
        stub.chmod(0o755)

    def summary_mirror(self) -> tuple[dict, list[str]]:
        """toc-ops-summary's own mirror check, on these receipts."""
        import importlib.machinery
        import importlib.util
        path = ROOT / "deploy" / "windows-vm" / "toc-ops-summary"
        saved = {k: os.environ.get(k) for k in ("TOC_SYNC_STATE_DIR", "TOC_MIRROR_GRACE_SEC")}
        os.environ.update(TOC_SYNC_STATE_DIR=str(self.state), TOC_MIRROR_GRACE_SEC="0")
        try:
            loader = importlib.machinery.SourceFileLoader("toc_ops_summary_mirror", str(path))
            spec = importlib.util.spec_from_loader(loader.name, loader)
            module = importlib.util.module_from_spec(spec)
            loader.exec_module(module)
        finally:
            for k, v in saved.items():
                if v is None:
                    os.environ.pop(k, None)
                else:
                    os.environ[k] = v
        module.mirror_configured = lambda: True
        return module.check_mirror(), module.problems

    def test_a_public_branch_that_moves_during_the_check_mirrors_what_was_checked(self) -> None:
        mirror, other = self.root / "mirror.git", self.root / "other"
        git("clone", "-q", "--bare", str(self.bare), str(mirror))
        git("clone", "-q", str(self.bare), str(other))
        once = self.root / "advanced"
        # The moment GitHub is asked, somebody else's commit lands on top.
        self.stub_git(
            f'if [ "$1" = ls-remote ] && [ ! -e "{once}" ]; then\n'
            f'  touch "{once}"\n'
            f'  {REAL_GIT} -C "{other}" pull -q origin main >/dev/null 2>&1\n'
            f'  echo x > "{other}/theirs"\n'
            f'  {REAL_GIT} -C "{other}" add theirs\n'
            f'  {REAL_GIT} -C "{other}" -c user.name=o -c user.email=o@o commit -qm theirs\n'
            f'  {REAL_GIT} -C "{other}" push -q origin HEAD:main\n'
            'fi')
        done = self.mirrored(f"file://{mirror}")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertTrue(once.exists(), "the branch moved during the check")
        verified = self.success()["remote_commit"]
        self.assertEqual(verified, self.remote_main(), "the newer commit GitHub showed")
        got = receipt(self.state / "mirror")
        self.assertEqual(got["result"], "ok", got)
        self.assertEqual(got["commit"], verified, "the mirror is given the verified commit")
        self.assertEqual(git("--git-dir", str(mirror), "rev-parse", "main").strip(), verified)
        out, problems = self.summary_mirror()
        self.assertTrue(out["ok"], problems)
        self.assertEqual(out["status"], "ok")

    def test_a_run_cut_off_before_the_mirror_is_caught_up_by_the_next(self) -> None:
        mirror = self.root / "mirror.git"
        git("clone", "-q", "--bare", str(self.bare), str(mirror))
        self.assertEqual(self.mirrored(f"file://{mirror}").returncode, 0)
        before = receipt(self.state / "mirror")["commit"]
        # The next run is killed the moment it starts the mirror push: after
        # GitHub was shown to hold the commit, before the mirror has it.
        self.player("Zlater")
        self.stub_git(
            f'case "$*" in *push*{mirror}*) '
            'kill -9 -"$(ps -o pgid= -p $$ | tr -d " ")" ;; esac')
        env = dict(self.env, MIRROR_REMOTE=f"file://{mirror}",
                   MIRROR_SSH_KEY=str(self.root / "key"))
        cut = subprocess.run(["sh", str(SYNC)], env=env, capture_output=True, text=True,
                             timeout=120, start_new_session=True)
        self.assertNotEqual(cut.returncode, 0, "the run was cut off")
        verified = self.success()["remote_commit"]
        self.assertEqual(verified, self.remote_main())
        self.assertNotEqual(verified, before)
        self.assertEqual(receipt(self.state / "mirror")["commit"], before, "never reached")
        time.sleep(1.1)                       # past the (zero) grace
        out, problems = self.summary_mirror()
        self.assertFalse(out["ok"])
        self.assertEqual(out["status"], "behind")
        self.assertTrue(any(verified[:12] in p for p in problems), problems)
        # The next run, with nothing new, pushes the verified commit.
        (self.stubs / "git").unlink()
        done = self.mirrored(f"file://{mirror}")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.attempt()["result"], "nochange")
        self.assertEqual(receipt(self.state / "mirror")["commit"], verified)
        self.assertEqual(git("--git-dir", str(mirror), "rev-parse", "main").strip(), verified)
        out, problems = self.summary_mirror()
        self.assertTrue(out["ok"], problems)

    def test_no_mirror_configured_writes_no_mirror_receipt(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        self.assertFalse((self.state / "mirror").exists())

    def test_a_push_is_a_success_only_once_github_shows_it(self) -> None:
        done = self.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.attempt()["result"], "ok")
        got = self.success()
        self.assertEqual(got["kind"], "pushed")
        self.assertEqual(got["remote_commit"], self.remote_main())
        self.assertEqual(got["characters"], "12")
        self.assertIn("player/Zfixa", self.remote_files())
        # Each receipt is whole: no temporary left behind.
        self.assertEqual(sorted(p.name for p in self.state.iterdir()),
                         ["last-attempt", "last-success"])

    def test_a_run_with_nothing_to_push_is_a_verified_success(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        first = self.success()
        time.sleep(1.1)
        done = self.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.attempt()["result"], "nochange")
        got = self.success()
        self.assertEqual(got["kind"], "nochange")
        self.assertEqual(got["remote_commit"], first["remote_commit"])
        self.assertGreater(int(got["time"]), int(first["time"]))

    def test_nothing_changed_but_github_cannot_be_read_is_a_failure(self) -> None:
        """An unreadable upstream: the fetch worked but ls-remote did not, so
        nothing proves GitHub holds the state. Not a success."""
        self.assertEqual(self.sync().returncode, 0)
        before = self.success()
        (self.stubs / "git").write_text(
            "#!/bin/sh\nfor a in \"$@\"; do [ \"$a\" = ls-remote ] && exit 128; done\n"
            f"exec {REAL_GIT} \"$@\"\n")
        (self.stubs / "git").chmod(0o755)
        done = self.sync()
        self.assertEqual(done.returncode, 1, done.stdout)
        self.assertEqual(self.attempt()["result"], "failed")
        self.assertIn("could not be shown to hold", self.attempt()["reason"])
        self.assertEqual(self.success(), before, "last-success untouched")

    def test_a_missing_key_fails_and_keeps_the_last_success(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        before = self.success()
        self.env["GIT_SSH_KEY"] = str(self.root / "gone")
        done = self.sync()
        self.assertEqual(done.returncode, 1)
        self.assertEqual(self.attempt()["result"], "failed")
        self.assertIn("no deploy key", self.attempt()["reason"])
        self.assertEqual(self.success(), before)

    def test_a_missing_player_directory_fails_before_any_commit(self) -> None:
        self.env["TOC_ROOT"] = str(self.root / "nowhere")
        done = self.sync()
        self.assertEqual(done.returncode, 1)
        self.assertIn("no player dir", self.attempt()["reason"])
        self.assertEqual(self.success(), {})
        self.assertEqual(self.remote_files(), ["README"])

    def test_a_failed_fetch_is_a_failure(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        before = self.success()
        git("remote", "set-url", "origin", str(self.root / "nowhere.git"), cwd=self.root / "state")
        self.env["REMOTE"] = str(self.root / "nowhere.git")
        done = self.sync()
        self.assertEqual(done.returncode, 1)
        self.assertIn("could not bring the clone up to date", self.attempt()["reason"])
        self.assertEqual(self.success(), before)

    def test_a_refused_push_is_a_failure_and_the_check_says_so(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        hook = self.bare / "hooks" / "pre-receive"
        hook.write_text("#!/bin/sh\nexit 1\n")
        hook.chmod(0o755)
        self.player("Znew", 40)
        started = time.time()
        done = self.sync()
        self.assertEqual(done.returncode, 1, done.stdout)
        self.assertIn("push failed after 5 attempts", self.attempt()["reason"])
        self.assertLess(time.time() - started, 100)
        self.assertNotIn("player/Znew", self.remote_files())
        # The last success is still recent: healthy by age, but the clone
        # now holds a commit GitHub does not, which the check names at once.
        said, marker, queue = self.check()
        self.assertEqual(said.returncode, 1, said.stdout)
        self.assertIn("1 commits committed but never pushed", marker)
        self.assertIn("last_attempt=failed", marker)
        self.assertIn("wizinfo|60|Player-state backup to GitHub is not working", queue)

    def test_retries_keep_failing_until_the_cause_goes_then_recover(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        good = self.env["GIT_SSH_KEY"]
        self.env["GIT_SSH_KEY"] = str(self.root / "gone")
        for _ in range(3):
            self.assertEqual(self.sync().returncode, 1)
        self.age_success(30)
        said, marker, _ = self.check()
        self.assertEqual(said.returncode, 1)
        self.assertRegex(marker, r"^FAILING .*last verified sync was 30 minutes ago")
        self.assertIn("no deploy key", marker)
        self.env["GIT_SSH_KEY"] = good
        self.player("Zback", 50)
        self.assertEqual(self.sync().returncode, 0)
        said, marker, _ = self.check()
        self.assertEqual(said.returncode, 0, said.stderr)
        self.assertRegex(marker, r"^ok .*kind=pushed .*last_attempt=ok .*unpushed=0")

    def test_a_held_lock_records_nothing_and_a_deploy_is_a_skip(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        attempt = (self.state / "last-attempt").read_text()
        success = self.success()
        holder = self.hold(["flock", str(self.root / "sync.lock"), "sleep", "30"])
        try:
            time.sleep(0.5)
            done = self.sync()
            self.assertEqual(done.returncode, 0)
            self.assertIn("another sync is running", done.stdout)
            self.assertEqual((self.state / "last-attempt").read_text(), attempt,
                             "the run holding the lock records its own attempt")
        finally:
            self.release(holder)
        (self.root / "d.lock").write_text("")
        holder = self.hold(["flock", "-x", str(self.root / "d.lock"), "sleep", "30"])
        try:
            time.sleep(0.5)
            self.player("Zdeploy", 60)
            done = self.sync()
            self.assertEqual(done.returncode, 0)
            self.assertEqual(self.attempt()["result"], "skipped")
            self.assertIn("a deploy is running", self.attempt()["reason"])
            self.assertEqual(self.success(), success, "a skip is never a success")
        finally:
            self.release(holder)

    # --- the drop guard ---------------------------------------------------

    def test_an_emptied_player_tree_is_refused_and_github_keeps_it(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        before = self.remote_main()
        for path in (self.live / "player").iterdir():
            path.unlink()
        done = self.sync()
        self.assertEqual(done.returncode, 1, done.stdout)
        reason = self.attempt()["reason"]
        self.assertIn("refused", reason)
        self.assertIn("player:12->0", reason)
        self.assertEqual(self.remote_main(), before, "nothing pushed")
        self.assertIn("player/Zfixa", self.remote_files())
        self.assertTrue((self.root / "state" / "player" / "Zfixa").exists(),
                        "nothing deleted from the clone either")
        # The check reports a refusal at once, whatever the age.
        said, marker, queue = self.check()
        self.assertEqual(said.returncode, 1)
        self.assertIn("refused", marker)
        self.assertIn("refused", queue)

    def test_a_missing_player_tree_is_refused(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        (self.live / "gods").mkdir()
        (self.live / "gods" / "Zgod").write_text("x\n")
        self.assertEqual(self.sync().returncode, 0)
        shutil.rmtree(self.live / "gods")
        done = self.sync()
        self.assertEqual(done.returncode, 1)
        self.assertIn("gods:1->0", self.attempt()["reason"])
        self.assertIn("gods/Zgod", self.remote_files())

    def test_a_partial_tree_is_refused_but_ordinary_churn_is_not(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        # One character in twelve gone (8%): an ordinary deletion.
        (self.live / "player" / "Zfixa").unlink()
        self.assertEqual(self.sync().returncode, 0, self.attempt())
        self.assertNotIn("player/Zfixa", self.remote_files())
        # Half the rest at once: refused.
        for name in ("Zfixb", "Zfixc", "Zfixd", "Zfixe", "Zfixf", "Zfixg"):
            (self.live / "player" / name).unlink()
        done = self.sync()
        self.assertEqual(done.returncode, 1)
        self.assertIn("player:11->5", self.attempt()["reason"])
        self.assertIn("player/Zfixb", self.remote_files())

    def test_an_intended_drop_passes_once_with_its_reason_recorded(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        for name in ("Zfixb", "Zfixc", "Zfixd", "Zfixe", "Zfixf", "Zfixg"):
            (self.live / "player" / name).unlink()
        stale = self.state / "allow-drop"
        stale.write_text("old permission\n")
        old = time.time() - 2 * 86400
        os.utime(stale, (old, old))
        self.assertEqual(self.sync().returncode, 1, "a stale override is ignored")
        stale.write_text("purge of test characters, ticket 12\n")
        done = self.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("drop allowed", done.stderr)
        message = git("--git-dir", str(self.bare), "log", "-1", "--format=%B", "main")
        # The parts name themselves beside the whole (review, 2026-11-23).
        self.assertIn("Drop allowed by override (player:12->6", message)
        self.assertIn("): purge of test characters, ticket 12", message)
        self.assertFalse(stale.exists(), "used once")
        self.assertEqual(len(list(self.state.glob("allow-drop.used-*"))), 1)
        self.assertNotIn("player/Zfixb", self.remote_files())

    def test_corpses_that_rot_are_not_a_drop(self) -> None:
        (self.live / "corpse" / "live").mkdir(parents=True)
        for n in range(4):
            (self.live / "corpse" / "live" / f"{n}.corpse").write_text("x\n")
        self.assertEqual(self.sync().returncode, 0)
        for path in (self.live / "corpse" / "live").iterdir():
            path.unlink()
        self.assertEqual(self.sync().returncode, 0, self.attempt())

    @unittest.skipIf(os.geteuid() == 0, "root reads a directory whatever its mode")
    def test_a_tree_that_cannot_be_read_is_refused(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        locked = self.live / "player" / "recovery"
        locked.mkdir()
        (locked / "ledger.tsv").write_text("x\n")
        locked.chmod(0)
        try:
            done = self.sync()
            self.assertEqual(done.returncode, 1)
            self.assertIn("cannot read all of", self.attempt()["reason"])
        finally:
            locked.chmod(0o755)

    def test_a_read_error_part_way_is_refused_even_as_root(self) -> None:
        """What a half-mounted or failing disk looks like to find: some files
        and an error. The count is not trusted, so nothing is copied."""
        self.assertEqual(self.sync().returncode, 0)
        before = self.remote_main()
        real = shutil.which("find")
        (self.stubs / "find").write_text(
            "#!/bin/sh\ncase \"$1\" in\n"
            f"  {self.live}/player) echo \"$1/Zfixa\"; echo 'find: I/O error' >&2; exit 1 ;;\n"
            f"esac\nexec {real} \"$@\"\n")
        (self.stubs / "find").chmod(0o755)
        (self.live / "player" / "Zfixa").write_text("changed, never pushed\n")
        done = self.sync()
        self.assertEqual(done.returncode, 1)
        self.assertIn("cannot read all of", self.attempt()["reason"])
        self.assertEqual(self.remote_main(), before)

    # --- the check, with nothing to read ----------------------------------

    def test_no_receipt_is_unhealthy(self) -> None:
        git("clone", "-q", str(self.bare), str(self.root / "state"))
        said, marker, queue = self.check()
        self.assertEqual(said.returncode, 1)
        self.assertIn("no verified sync on record", marker)
        self.assertIn("no sync attempt on record", marker)
        self.assertIn("wizinfo|60|", queue)

    def test_an_unreadable_unpushed_count_is_unhealthy(self) -> None:
        self.assertEqual(self.sync().returncode, 0)
        git("branch", "--unset-upstream", cwd=self.root / "state")
        said, marker, _ = self.check()
        self.assertEqual(said.returncode, 1)
        self.assertIn("cannot tell whether the clone holds unpushed commits", marker)
        self.assertIn("unpushed=unknown", marker)
        # git's own reason is kept, not sent to /dev/null (2026-11-23: a
        # "dubious ownership" refusal read for hours as "cannot tell").
        self.assertIn("upstream", marker.lower())
        shutil.rmtree(self.root / "state")
        said, marker, _ = self.check()
        self.assertEqual(said.returncode, 1)
        self.assertIn("no state clone", marker)


class StateSyncCheckOwnershipTests(unittest.TestCase):
    def test_the_count_names_its_clone_as_safe(self) -> None:
        """The check runs as root (no User=) against a clone toc owns, and
        under systemd git has no HOME, so root's safe.directory never loads:
        git refused with "dubious ownership" on every run of 2026-11-23
        while the sync was healthy. A real uid mismatch needs root to
        reproduce, so this holds the source to naming the directory."""
        source = CHECK.read_text()
        self.assertIn('git -c safe.directory="$STATE_REPO" -C "$STATE_REPO"', source)
        self.assertNotIn("rev-list --count '@{u}..HEAD' 2>/dev/null", source)


class StateSyncUnitTests(unittest.TestCase):
    """The units: a failure is a failure, and the schedule does not lean on
    the last run's result."""

    def test_exit_one_is_no_longer_success(self) -> None:
        unit = "\n".join(line for line in (UNITS / "toc-state-sync.service").read_text()
                         .splitlines() if not line.startswith("#"))
        self.assertNotIn("SuccessExitStatus", unit)
        self.assertIn("StateDirectory=toc-state-sync", unit)
        self.assertIn("TOC_SYNC_STATE_DIR=/var/lib/toc-state-sync", unit)

    def test_the_timers_are_on_the_wall_clock(self) -> None:
        for name, every in (("toc-state-sync.timer", "*:*:00"),
                            ("toc-state-sync-check.timer", "*:07/15:00")):
            timer = (UNITS / name).read_text()
            lines = [line for line in timer.splitlines() if not line.startswith("#")]
            self.assertIn(f"OnCalendar=*-*-* {every}", lines, name)
            self.assertIn("Persistent=true", lines, name)
            self.assertNotIn("OnUnitActiveSec", "\n".join(lines), name)


    def test_a_save_starts_a_sync_within_seconds(self) -> None:
        """Owner, 2026-11-23: every save copied off the host within seconds,
        the game playing on through an outage. toc-state-sync.path starts the
        sync when a save is renamed into a state directory (checked on the
        host: one save, one run; ten in half a second, one run; a write in a
        subdirectory, none -- the minute timer's), and the service waits a
        moment so a tick's burst of autosaves goes as one run."""
        path = (UNITS / "toc-state-sync.path").read_text()
        watched = [line.split("=", 1)[1] for line in path.splitlines()
                   if line.startswith("PathChanged=")]
        self.assertEqual(set(watched), {"/srv/toc/current/player", "/srv/toc/current/gods",
                                        "/srv/toc/current/heroes",
                                        "/srv/toc/current/corpse/live"})
        self.assertIn("Unit=toc-state-sync.service", path)
        burst = int(next(line.split("=", 1)[1] for line in path.splitlines()
                         if line.startswith("TriggerLimitBurst=")))
        self.assertGreaterEqual(burst, 100, "a limit that is hit stops the watch")
        self.assertIn("WantedBy=paths.target", path)
        service = (UNITS / "toc-state-sync.service").read_text()
        self.assertIn("ExecStartPre=/bin/sleep 3", service)
        # Installed, enabled, kept running and judged like the other units.
        root = UNITS.parent        # deploy/
        for where in ("windows-vm/toc-install-units", "windows-vm/toc-ops-summary",
                      "toc-restore", "windows-vm/toc-game-recovery",
                      "windows-vm/toc-host-action"):
            self.assertIn("toc-state-sync.path", (root / where).read_text(), where)


if __name__ == "__main__":
    unittest.main()
