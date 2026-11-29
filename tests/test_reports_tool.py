"""tools/reports.py: read, investigate and answer players' reports.

Owner, 2026-11-29: "dramatically improve the notes/bugs/etc reports for
you so you can both read them and fix them and reply to them right from
this". Run against a throwaway git repository with a synthetic journal,
board and player -- never the real ones.
"""
from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOL = Path(__file__).resolve().parents[1] / "tools" / "reports.py"
TS = 1795922906        # 2026-11-29 03:28:26 UTC
RID = "20261129-032826-zmonk-bug"


class ReportsToolTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        (self.root / "log").mkdir()
        (self.root / "area").mkdir()
        (self.root / "player").mkdir()
        journal = [
            f"{TS - 30}\tcmd\tZmonk\t10\t4806\tdresden.are\tstanding\t100\t0\t-\tgain\tparry"
            "\tThe Silent Master tells you 'You are not yet ready for that skill.'\t-\t-",
            f"{TS}\treport\tZmonk\t10\t4208\tdresden.are\tbug\tcannot gain parry\t142/142 hp"
            "\tgain parry | bug cannot gain parry",
            f"{TS + 60}\treport\tZold\t5\t3001\tdresden.are\ttypo\tteh\t9/9 hp\ttypo teh",
        ]
        (self.root / "log" / "play.tsv").write_text("\n".join(journal) + "\n")
        (self.root / "area" / "notes.txt").write_text(
            f"Sender  Immortals~\nDate    x~\nStamp   {TS + 600}\nTo      Zold~\n"
            "Subject Re: your report [handmade-id]~\nText\nFixed.\n~\n")
        (self.root / "area" / "dresden.are").write_text("#4208\nAltar of the Temple~\n")
        (self.root / "player" / "Zmonk").write_text("Name Zmonk~\nCla  4\nGui  4\nLevl 10\n"
                                                    "Race human~\nPrac 11\n")
        (self.root / "area" / "bug_replies.dat").write_text("# replies\n")
        for cmd in (["init", "-q"], ["add", "-A"],
                    ["-c", "user.email=t@t", "-c", "user.name=t", "commit", "-qm", "x"]):
            subprocess.run(["git", "-C", str(self.root)] + cmd, check=True)

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def run_tool(self, *args: str) -> subprocess.CompletedProcess:
        env = dict(os.environ, TOC_REPORTS_ROOT=str(self.root))
        return subprocess.run([sys.executable, str(TOOL), "--ref", "HEAD", *args],
                              capture_output=True, text=True, env=env)

    def test_list_show_and_reply(self) -> None:
        listed = self.run_tool("list", "--days", "100000").stdout
        self.assertIn(RID, listed)
        self.assertIn("UNANSWERED", listed)
        self.assertNotIn("zold", listed, "answered (a reply note since) is left out")
        self.assertIn("answered? a reply to them since: handmade-id",
                      self.run_tool("list", "--all", "--days", "100000").stdout)
        shown = self.run_tool("show", RID).stdout
        self.assertIn("level 10 human monk (guild 4), 0 trains, 11 practices", shown)
        self.assertIn("Altar of the Temple", shown)
        self.assertIn("gain parry  ->  The Silent Master tells you", shown)
        long = self.run_tool("reply", RID, "x" * 500)
        self.assertNotEqual(long.returncode, 0)
        self.assertIn("keep it short", long.stderr)
        done = self.run_tool("reply", RID, "Thanks! It costs 3 trains; the message is clearer now.")
        self.assertEqual(done.returncode, 0, done.stderr)
        replies = (self.root / "area" / "bug_replies.dat").read_text()
        self.assertRegex(replies, rf"\n@ {RID} \d{{4}}-\d{{2}}-\d{{2}} Zmonk\nThanks!")
        self.assertIn("pending", self.run_tool("list", "--all", "--days", "100000").stdout)
        again = self.run_tool("reply", RID, "Twice.")
        self.assertIn("already has a reply", again.stderr)
        self.assertIn("no report", self.run_tool("show", "nope").stderr)


    def test_reply_now_survives_ssh_joining_its_words_for_a_remote_shell(self) -> None:
        """Review, 2026-11-29: ssh joins its command words with spaces and
        hands them to the remote shell unquoted, so the multi-line script
        passed as separate arguments was a shell syntax error. A stand-in
        ssh does exactly that join; a stand-in sudo drops "-u toc"."""
        bin_dir = self.root / "bin"
        bin_dir.mkdir()
        (bin_dir / "ssh").write_text('#!/bin/sh\nshift\nexec /bin/sh -c "$*"\n')
        (bin_dir / "sudo").write_text('#!/bin/sh\n[ "$1" = -u ] && shift 2\nexec "$@"\n')
        for tool in ("ssh", "sudo"):
            (bin_dir / tool).chmod(0o755)
        queue = self.root / "webadmin.queue"
        queue.write_text("")
        log = self.root / "toc.log"
        log.write_text(f"Sun Nov 29 18:00:00 2026 :: Bug replies: staff answered Zmonk ('{RID}').\n")
        text = "It's fixed; $(touch pwned) `id` \"quoted\" | piped & done."
        env = dict(os.environ, TOC_REPORTS_ROOT=str(self.root), TOC_REPORTS_SSH=str(bin_dir / "ssh"),
                   TOC_REPORTS_QUEUE=str(queue), TOC_REPORTS_LIVE_LOG=str(log),
                   TOC_REPORTS_POLLS="1", PATH=f"{bin_dir}:{os.environ['PATH']}")
        done = subprocess.run([sys.executable, str(TOOL), "--ref", "HEAD", "reply", RID, text, "--now"],
                              capture_output=True, text=True, env=env, cwd=str(self.root), timeout=60)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(queue.read_text(), f"reply|{RID}|Zmonk|{text}\n", "the text arrives whole")
        self.assertFalse((self.root / "pwned").exists(), "nothing in the reply ran")
        self.assertIn(f"live game: Bug replies: staff answered Zmonk ('{RID}').", done.stdout)
        self.assertRegex((self.root / "area" / "bug_replies.dat").read_text(), rf"@ {RID} ")
        # The ordinary path is unchanged: a second report gets a file-only reply.
        log.write_text("")
        quiet = subprocess.run([sys.executable, str(TOOL), "--ref", "HEAD", "reply", RID, "again"],
                               capture_output=True, text=True, env=env, timeout=60)
        self.assertIn("already has a reply", quiet.stderr)


if __name__ == "__main__":
    unittest.main()
