"""The bestiary back-credit's reading of the state-sync history
(tools/bestiary_backfill.py), on throwaway git repositories of synthetic
log/progress.tsv versions -- never a real log.

What has to stay true:

- A version of the log is passed over only when the next version begins
  with every byte of it. A rotation whose new log has grown larger than
  the old one by the next snapshot still has the old one read, with no
  rotated copy left on the host.
- Plain appends are read once: the same row in several versions and in
  the live log counts once, while two kills of one kind (two lines, two
  epochs) stay two rows.
- A trim's dropped head is still credited, once.
- A version git lists but cannot hand over (missing or corrupt), or a
  history git cannot list, writes nothing -- no credit file, no new
  generation -- and exits non-zero.
- A shallow state clone (the sync's is --depth 1) has its whole history
  read from a temporary partial clone of its remote (commits, trees and
  the log's versions only -- measured here against other files' blobs);
  the sync's clone is left shallow and untouched. When that fails, or
  there is too little room, nothing is written, and a failure is not
  tried again for a day unless --force. A generation-1 file (read from
  the shallow clone alone) is gathered again once, as generation 2.
"""
from __future__ import annotations

import contextlib
import importlib.util
import io
import os
import pathlib
import shutil
import subprocess
import tempfile
import time
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


def load(name: str):
    spec = importlib.util.spec_from_file_location(name, ROOT / "tools" / ("%s.py" % name))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


BACKFILL = load("bestiary_backfill")
ENV = dict(os.environ, GIT_AUTHOR_NAME="t", GIT_AUTHOR_EMAIL="t@t",
           GIT_COMMITTER_NAME="t", GIT_COMMITTER_EMAIL="t@t",
           GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")


def row(epoch: int, kind: str, vnum: int, ident: int = 70001) -> str:
    return "%d\t%s\t%d\t20\t0\t0\t100\t100\t%d\t4\tplains.are\t-\n" % (
        epoch, kind, ident, vnum)


@unittest.skipUnless(shutil.which("git"), "git is required")
class SyntheticTree(unittest.TestCase):
    """A game root, a Zalpha and a throwaway repository; no tests here.
"""

    def setUp(self) -> None:
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)
        (self.tmp / "area").mkdir()
        shutil.copy2(ROOT / "area" / "bestiary.dat", self.tmp / "area" / "bestiary.dat")
        (self.tmp / "player").mkdir()
        (self.tmp / "log").mkdir()
        (self.tmp / "player" / "Zalpha").write_text(
            "#PLAYER\nName Zalpha~\nId   101\nSerial 70001\nEnd\n\n#END\n", encoding="latin-1")
        self.repo = self.tmp / "state"
        (self.repo / "log").mkdir(parents=True)
        subprocess.run(["git", "init", "-q"], cwd=self.repo, env=ENV, check=True)
        self.out = self.tmp / "backups" / "bestiary-credit.tsv"

    def commit(self, text: str) -> str:
        (self.repo / "log" / "progress.tsv").write_text(text, encoding="latin-1")
        subprocess.run(["git", "add", "-A"], cwd=self.repo, env=ENV, check=True)
        subprocess.run(["git", "commit", "-qm", "State sync"], cwd=self.repo, env=ENV, check=True)
        return subprocess.run(["git", "rev-parse", "HEAD:log/progress.tsv"], cwd=self.repo,
                              env=ENV, check=True, capture_output=True,
                              text=True).stdout.strip()

    def live(self, text: str) -> None:
        (self.tmp / "log" / "progress.tsv").write_text(text, encoding="latin-1")

    def gather(self):
        return BACKFILL.gather(self.tmp, self.repo, self.tmp / "area" / "bestiary.dat",
                               [self.tmp / "player"])

    def credit_line(self) -> list:
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(0, BACKFILL.main(["--root", str(self.tmp),
                                               "--state-repo", str(self.repo)]))
        lines = [line for line in self.out.read_text(encoding="latin-1").splitlines()
                 if line.startswith("Zalpha\t")]
        self.assertEqual(1, len(lines))
        return lines[0].split("\t")[1:]



@unittest.skipUnless(shutil.which("git"), "git is required")
class HistoryContinuityTests(SyntheticTree):

    def test_a_rotation_that_grew_larger_is_still_read(self) -> None:
        old = self.commit(row(1000, "slain", 300) + row(1001, "consider", 305))
        # Rotated, and by the next snapshot the new log is already larger.
        new_text = "".join(row(2000 + i, "slain", 309) for i in range(6))
        new = self.commit(new_text)
        self.assertGreater(len(new_text), len(row(1000, "slain", 300) * 2))
        self.assertEqual([old, new], BACKFILL.history_blobs(self.repo))
        self.live(new_text)            # no rotated copy on the host
        self.assertEqual([], [p.name for p in (self.tmp / "log").glob("progress.tsv.*")])
        self.assertEqual(["300,309", "300,305,309", "-"], self.credit_line())
        _, _, _, stats = self.gather()
        self.assertEqual(8, stats["rows"])

    def test_appends_count_each_row_once(self) -> None:
        rows = [row(3000, "slain", 300), row(3001, "slain", 300),   # two kills, one kind
                row(3002, "engage", 305), row(3003, "slain", 305)]
        self.commit(rows[0])
        self.commit("".join(rows[:2]))
        newest = self.commit("".join(rows[:3]))
        self.assertEqual([newest], BACKFILL.history_blobs(self.repo))
        self.live("".join(rows))       # the game's log, one row further on
        _, _, _, stats = self.gather()
        self.assertEqual(4, stats["rows"])
        self.assertEqual(["300,305", "300,305", "-"], self.credit_line())

    def test_a_trims_dropped_head_is_credited_once(self) -> None:
        rows = [row(4000 + i, "slain", vnum) for i, vnum in enumerate((300, 301, 305, 309, 305))]
        first = self.commit("".join(rows[:4]))
        self.commit("".join(rows[2:4]))                  # trimmed: the head dropped
        newest = self.commit("".join(rows[2:5]))         # appended again
        self.assertEqual([first, newest], BACKFILL.history_blobs(self.repo))
        self.live("".join(rows[2:5]))
        _, _, _, stats = self.gather()
        self.assertEqual(5, stats["rows"])
        self.assertEqual(["300-301,305,309", "300-301,305,309", "-"], self.credit_line())

    def assert_nothing_written(self, previous: str = None) -> None:
        # Each cause on its own: the day's back-off (tested below) set aside.
        (self.out.parent / BACKFILL.BACKOFF_FILE).unlink(missing_ok=True)
        args = ["--root", str(self.tmp), "--state-repo", str(self.repo)]
        if previous is not None:
            args.append("--force")
        err = io.StringIO()
        with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
            status = BACKFILL.main(args)
        self.assertEqual(BACKFILL.INCOMPLETE, status, err.getvalue())
        self.assertIn("nothing written", err.getvalue())
        if previous is None:
            self.assertFalse(self.out.exists())
        else:
            self.assertEqual(previous, self.out.read_text(encoding="latin-1"))
        if self.out.parent.exists():
            self.assertEqual([], [p.name for p in self.out.parent.glob(".bestiary-credit.*")])

    def blob_path(self, blob: str) -> pathlib.Path:
        return self.repo / ".git" / "objects" / blob[:2] / blob[2:]

    def test_a_missing_or_broken_version_writes_no_generation(self) -> None:
        old = self.commit(row(5000, "slain", 300) + row(5001, "slain", 301))
        self.commit(row(5002, "slain", 305))             # trimmed: old is read
        self.live(row(5002, "slain", 305))
        # Generation 1 from a whole history, to be kept as it is.
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(0, BACKFILL.main(["--root", str(self.tmp),
                                               "--state-repo", str(self.repo)]))
        whole = self.out.read_text(encoding="latin-1")
        self.assertTrue(whole.startswith("# generation 2\n"))
        saved = self.blob_path(old).read_bytes()
        # Missing: git still lists the version, but cannot hand it over.
        self.blob_path(old).unlink()
        with self.assertRaises(BACKFILL.Incomplete):
            BACKFILL.history_blobs(self.repo)
        self.assert_nothing_written(previous=whole)
        self.out.unlink()
        self.assert_nothing_written()
        # Corrupt: the object is there but unreadable.
        path = self.blob_path(old)
        path.write_bytes(saved[:len(saved) // 2])
        self.assert_nothing_written()
        path.unlink()
        path.write_bytes(saved)
        # A history git cannot list.
        head = self.repo / ".git" / "HEAD"
        head.write_text("ref: refs/heads/no-such-branch\n")
        self.assert_nothing_written()

    def test_a_version_cut_short_in_the_read_stops_the_run(self) -> None:
        """read_blobs on a blob that vanished after the listing."""
        old = self.commit(row(6000, "slain", 300))
        self.commit(row(6001, "slain", 301))
        self.blob_path(old).unlink()
        with self.assertRaises(BACKFILL.Incomplete):
            list(BACKFILL.read_blobs(self.repo, [old]))


@unittest.skipUnless(shutil.which("git"), "git is required")
class ShallowCloneTests(SyntheticTree):
    """The state clone made --depth 1 from a synthetic 'GitHub'."""

    def setUp(self) -> None:
        super().setUp()
        # self.repo plays GitHub (which serves partial clones and objects
        # asked for by id); the shallow clone plays the sync's.
        self.origin = self.repo
        for key in ("uploadpack.allowFilter", "uploadpack.allowAnySHA1InWant"):
            subprocess.run(["git", "config", key, "true"], cwd=self.origin, env=ENV, check=True)
        # What makes the real history 24 GB: other files' blobs (a player
        # file, saved with every sync), incompressible here.
        self.big = self.origin / "player" / "Zbig"
        self.big.parent.mkdir()
        self.big_bytes = 0
        self.old_rows = row(7000, "slain", 300) + row(7001, "consider", 305)
        for i in range(4):
            self.save_big()
            self.commit(self.old_rows if i == 0 else self.old_rows + row(7010 + i, "engage", 301))
        self.save_big()
        self.new_rows = "".join(row(7100 + i, "slain", 309) for i in range(6))
        self.commit(self.new_rows)               # rotated, and larger
        self.shallow = self.tmp / "state-shallow"
        subprocess.run(["git", "clone", "-q", "--depth", "1", "file://%s" % self.origin,
                        str(self.shallow)], env=ENV, check=True)
        self.assertTrue(BACKFILL.is_shallow(self.shallow))
        self.histories = self.tmp / "histories"
        self.histories.mkdir()
        self.live(self.new_rows)

    def save_big(self) -> None:
        data = os.urandom(512 * 1024)
        self.big.write_bytes(data)
        self.big_bytes += len(data)

    def run_tool(self, *extra: str, backoff: bool = False) -> tuple:
        if not backoff:
            (self.out.parent / BACKFILL.BACKOFF_FILE).unlink(missing_ok=True)
        err = io.StringIO()
        with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
            status = BACKFILL.main(["--root", str(self.tmp), "--state-repo", str(self.shallow),
                                    "--history-dir", str(self.histories),
                                    "--history-min-free-mb", "0", *extra])
        return status, err.getvalue()

    def zalpha(self) -> list:
        lines = [line for line in self.out.read_text(encoding="latin-1").splitlines()
                 if line.startswith("Zalpha\t")]
        return lines[0].split("\t")[1:]

    def test_a_shallow_clone_is_read_in_full_and_left_shallow(self) -> None:
        # A commit the sync has not pushed yet: read from the clone itself.
        (self.shallow / "log" / "progress.tsv").write_text(
            self.new_rows + row(7200, "slain", 301), encoding="latin-1")
        subprocess.run(["git", "commit", "-qam", "State sync"], cwd=self.shallow,
                       env=ENV, check=True)
        status, err = self.run_tool()
        self.assertEqual(0, status, err)
        self.assertEqual("# generation 2",
                         self.out.read_text(encoding="latin-1").splitlines()[0])
        self.assertEqual(["300-301,309", "300-301,305,309", "-"], self.zalpha())
        self.assertTrue(BACKFILL.is_shallow(self.shallow), "the sync's clone is left as it was")
        self.assertEqual([], list(self.histories.iterdir()), "the temporary clone is removed")
        _, _, _, stats = BACKFILL.gather(
            self.tmp, self.shallow, self.tmp / "area" / "bestiary.dat", [self.tmp / "player"],
            self.histories, 60, 0)
        self.assertEqual(12, stats["rows"])      # 5 old, 6 new, 1 unpushed: each once

    def test_a_generation_one_file_is_gathered_again_once(self) -> None:
        self.out.parent.mkdir(parents=True)
        self.out.write_text("# generation 1\nZalpha\t309\t309\t-\n", encoding="latin-1")
        status, err = self.run_tool()
        self.assertEqual(0, status, err)
        self.assertEqual("# generation 2",
                         self.out.read_text(encoding="latin-1").splitlines()[0])
        self.assertEqual(["300,309", "300-301,305,309", "-"], self.zalpha())
        written = self.out.read_text(encoding="latin-1")
        status, err = self.run_tool()
        self.assertEqual(0, status, err)
        self.assertEqual(written, self.out.read_text(encoding="latin-1"))

    def test_a_shallow_clone_whose_history_cannot_be_had_writes_nothing(self) -> None:
        stale = self.histories / (BACKFILL.HISTORY_PREFIX + "killed")
        stale.mkdir()
        os.utime(stale, (1, 1))                  # left by a run that was killed
        self.out.parent.mkdir(parents=True)
        first = "# generation 1\nZalpha\t309\t309\t-\n"
        self.out.write_text(first, encoding="latin-1")
        subprocess.run(["git", "remote", "set-url", "origin",
                        "file://%s" % (self.tmp / "no-such-remote")],
                       cwd=self.shallow, env=ENV, check=True)
        status, err = self.run_tool()
        self.assertEqual(BACKFILL.INCOMPLETE, status, err)
        self.assertIn("nothing written", err)
        self.assertNotIn("no-such-remote", err, "never the remote's URL")
        self.assertEqual(first, self.out.read_text(encoding="latin-1"))
        self.assertEqual([], list(self.histories.iterdir()))
        self.assertTrue(BACKFILL.is_shallow(self.shallow))
        # Too little room for the whole history: not even tried.
        subprocess.run(["git", "remote", "set-url", "origin", "file://%s" % self.origin],
                       cwd=self.shallow, env=ENV, check=True)
        status, err = self.run_tool("--history-min-free-mb", str(1 << 40))
        self.assertEqual(BACKFILL.INCOMPLETE, status, err)
        self.assertIn("MB is free", err)
        self.assertEqual(first, self.out.read_text(encoding="latin-1"))
        # The remote shallow too: still incomplete. (git spins a minute or
        # more on a partial clone of a shallow repository: the timeout ends
        # it, as it ends any clone or fetch that hangs.)
        self.out.unlink()
        subprocess.run(["git", "remote", "set-url", "origin", "file://%s" % self.shallow],
                       cwd=self.shallow, env=ENV, check=True)
        status, err = self.run_tool("--history-timeout", "3")
        self.assertEqual(BACKFILL.INCOMPLETE, status, err)
        self.assertFalse(self.out.exists())
        self.assertEqual([], list(self.histories.iterdir()))

    def test_the_partial_clone_holds_the_logs_versions_and_little_else(self) -> None:
        """Measured: commits, trees and the log's versions, not the other
        files' blobs; a version still missing reads as missing, with no
        fetch an object behind it."""
        with BACKFILL.FullHistory(self.shallow, self.histories, 60, 0) as full:
            size = sum(f.stat().st_size for f in full.rglob("*") if f.is_file())
            self.assertLess(size, self.big_bytes // 8, "the other files' blobs were fetched")
            listed = BACKFILL.listed_blobs(full)
            self.assertEqual(5, len(listed))
            checked = BACKFILL.git(full, "cat-file", "--batch-check",
                                   data=("\n".join(listed) + "\n").encode()).decode()
            self.assertNotIn("missing", checked)
            big = BACKFILL.git(full, "rev-parse", "HEAD:player/Zbig").decode().strip()
            missing = BACKFILL.git(full, "cat-file", "--batch-check",
                                   data=(big + "\n").encode()).decode()
            self.assertIn("missing", missing, "lazy fetching is off")
        self.assertEqual([], list(self.histories.iterdir()))

    def test_a_failure_is_not_tried_again_for_a_day(self) -> None:
        subprocess.run(["git", "remote", "set-url", "origin",
                        "file://%s" % (self.tmp / "no-such-remote")],
                       cwd=self.shallow, env=ENV, check=True)
        status, err = self.run_tool()
        self.assertEqual(BACKFILL.INCOMPLETE, status, err)
        stamp = self.out.parent / BACKFILL.BACKOFF_FILE
        self.assertTrue(stamp.exists())
        # Fixed, but within the day: not tried (the deploy starts it each time).
        subprocess.run(["git", "remote", "set-url", "origin", "file://%s" % self.origin],
                       cwd=self.shallow, env=ENV, check=True)
        status, err = self.run_tool(backoff=True)
        self.assertEqual(BACKFILL.INCOMPLETE, status, err)
        self.assertIn("not again", err)
        self.assertEqual([], list(self.histories.iterdir()))
        self.assertFalse(self.out.exists())
        # A day on, it runs, succeeds and clears the stamp.
        old = time.time() - BACKFILL.BACKOFF_SECONDS - 60
        os.utime(stamp, (old, old))
        status, err = self.run_tool(backoff=True)
        self.assertEqual(0, status, err)
        self.assertFalse(stamp.exists())
        self.assertEqual(["300,309", "300-301,305,309", "-"], self.zalpha())
        # --force tries at once, whatever the stamp.
        stamp.write_text("0\n")
        status, err = self.run_tool("--force", backoff=True)
        self.assertEqual(0, status, err)



@unittest.skipUnless(shutil.which("git"), "git is required")
class DeployKeyTests(unittest.TestCase):
    """2026-12-02: the history fetch ran as toc without the state sync's
    deploy key (toc-state-sync sets GIT_SSH_COMMAND from GIT_SSH_KEY in its
    own environment, not in the clone's config), and GitHub refused it.
    toc-deploy now passes GIT_SSH_KEY; the fetch builds its ssh from it."""

    def setUp(self) -> None:
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.repo = self.tmp / "clone"
        subprocess.run(["git", "init", "-q", str(self.repo)], check=True, env=ENV)
        self.key = self.tmp / "deploy_key"
        self.key.write_text("not a real key\n")
        self.saved = {k: os.environ.get(k) for k in ("GIT_SSH_KEY", "GIT_SSH_COMMAND")}

    def tearDown(self) -> None:
        for k, v in self.saved.items():
            if v is None:
                os.environ.pop(k, None)
            else:
                os.environ[k] = v
        shutil.rmtree(self.tmp, ignore_errors=True)

    def env(self) -> dict:
        return BACKFILL.FullHistory(self.repo)._env()

    def test_the_sync_deploy_key_is_used(self) -> None:
        os.environ.pop("GIT_SSH_COMMAND", None)
        os.environ["GIT_SSH_KEY"] = str(self.key)
        ssh = self.env()["GIT_SSH_COMMAND"]
        self.assertIn("-i %s" % self.key, ssh)
        self.assertIn("BatchMode=yes", ssh)
        self.assertIn("IdentitiesOnly=yes", ssh)

    def test_no_key_no_key_and_a_clone_setting_wins(self) -> None:
        os.environ.pop("GIT_SSH_COMMAND", None)
        os.environ.pop("GIT_SSH_KEY", None)
        self.assertEqual(self.env()["GIT_SSH_COMMAND"], "ssh -o BatchMode=yes")
        os.environ["GIT_SSH_KEY"] = str(self.tmp / "missing")
        self.assertEqual(self.env()["GIT_SSH_COMMAND"], "ssh -o BatchMode=yes")
        os.environ["GIT_SSH_KEY"] = str(self.key)
        subprocess.run(["git", "-C", str(self.repo), "config", "core.sshCommand", "ssh -x"],
                       check=True, env=ENV)
        self.assertEqual(self.env()["GIT_SSH_COMMAND"], "ssh -x")

    def test_toc_deploy_passes_the_key(self) -> None:
        deploy = (ROOT / "deploy" / "windows-vm" / "toc-deploy").read_text()
        start = deploy[deploy.index("start_bestiary_backfill() {"):]
        start = start[:start.index("\n}\n")]
        self.assertIn("/usr/local/sbin/toc-state-sync", start)
        self.assertIn("-p Environment=GIT_SSH_KEY=", start)

if __name__ == "__main__":
    unittest.main()
