"""A push that changes the game carries an area/changes.dat entry (owner,
2026-12-04: luck and the Dec 3 dungeon work never reached the website's
changes page because nobody wrote one).

scripts/check_changes_entry.sh runs in validate.sh quick, so in CI on
every push to main, over the push's range. Each case here builds a
throwaway git repository; nothing of the real tree is read but the script.
"""
from __future__ import annotations

import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts" / "check_changes_entry.sh"


def git(repo: Path, *args: str) -> str:
    return subprocess.run(["git", "-C", str(repo), *args], check=True,
                          capture_output=True, text=True).stdout.strip()


class ChangesEntryCheckTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.repo = Path(self.tmp.name)
        git(self.repo, "init", "-q")
        git(self.repo, "config", "user.email", "z@example.invalid")
        git(self.repo, "config", "user.name", "Z Tester")
        self.commit({"src/fight.c": "int a;\n", "area/changes.dat": "# list\n",
                     "tests/test_z.py": "x = 1\n"}, "start")
        self.base = git(self.repo, "rev-parse", "HEAD")

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def commit(self, files: dict, message: str) -> None:
        for name, text in files.items():
            path = self.repo / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        git(self.repo, "add", "-A")
        git(self.repo, "commit", "-q", "-m", message)

    def run_check(self, base: str | None = None) -> subprocess.CompletedProcess:
        return subprocess.run(["bash", str(SCRIPT), self.base if base is None else base],
                              cwd=self.repo, capture_output=True, text=True)

    def test_game_code_without_an_entry_fails(self) -> None:
        self.commit({"src/fight.c": "int b;\n"}, "Kick harder")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("src/fight.c", result.stdout)

    def test_an_area_or_dungeon_rule_counts_as_game(self) -> None:
        self.commit({"area/dungeon/tuning.dat": "version 1\n"}, "Tune")
        self.assertEqual(self.run_check().returncode, 1)

    def test_an_entry_anywhere_in_the_range_passes(self) -> None:
        self.commit({"src/fight.c": "int b;\n"}, "Kick harder")
        self.commit({"area/changes.dat": "# list\n@ 1 2026-12-04\nKicks land.\n"}, "Changes entry")
        self.assertEqual(self.run_check().returncode, 0)

    def test_the_opt_out_passes(self) -> None:
        self.commit({"src/fight.c": "int b;\n"}, "Refactor\n\n[no changes entry]")
        self.assertEqual(self.run_check().returncode, 0)

    def test_tests_and_docs_alone_need_nothing(self) -> None:
        self.commit({"tests/test_z.py": "x = 2\n", "notes/z.txt": "notes\n"}, "Docs")
        self.assertEqual(self.run_check().returncode, 0)

    def test_no_base_checks_nothing(self) -> None:
        self.commit({"src/fight.c": "int b;\n"}, "Kick harder")
        for base in ("", "0000000000000000000000000000000000000000", "feedfacefeedface"):
            with self.subTest(base=base):
                self.assertEqual(self.run_check(base).returncode, 0)

    def test_validate_quick_runs_it_on_the_push_range(self) -> None:
        validate = (ROOT / "scripts" / "validate.sh").read_text()
        self.assertIn('scripts/check_changes_entry.sh "${TOC_WHITESPACE_BASE:-}"', validate)


if __name__ == "__main__":
    unittest.main()
