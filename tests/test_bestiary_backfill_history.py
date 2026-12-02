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
class HistoryContinuityTests(unittest.TestCase):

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
        self.assertTrue(whole.startswith("# generation 1\n"))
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


if __name__ == "__main__":
    unittest.main()
