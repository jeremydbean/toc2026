"""scripts/prepush-linux.sh's arguments (review, Dec 4 2026).

The directory was dropped from the module names with one expansion of the
whole array after the loop, `extra=("${extra[@]##*/}")`. With no module
given the array is empty, and macOS's Bash 3.2 calls an empty array
unbound: under set -u the script stopped there, before Docker was even
looked for. Each argument now loses its directory inside the loop.

Only the argument loop is run here, cut from the script, under the bash on
PATH and under /bin/bash (3.2 on a Mac): never Docker or the checks.
"""

from __future__ import annotations

import shutil
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts" / "prepush-linux.sh"


def argument_loop() -> str:
    text = SCRIPT.read_text(encoding="utf-8")
    start = text.index("only=0\n")
    loop = text.index('for arg in "$@"; do', start)
    end = text.index("\ndone\n", loop) + len("\ndone\n")
    return text[start:end]


def shells() -> list[str]:
    found = []
    for shell in (shutil.which("bash"), "/bin/bash"):
        if shell and Path(shell).exists() and shell not in found:
            found.append(shell)
    return found


class ArgumentTests(unittest.TestCase):
    def run_loop(self, shell: str, *args: str) -> subprocess.CompletedProcess:
        harness = ("set -euo pipefail\n" + argument_loop() +
                   'printf "only=%s\\n" "$only"\n'
                   'for m in ${extra[@]+"${extra[@]}"}; do printf "m=%s\\n" "$m"; done\n')
        return subprocess.run([shell, "-c", harness, "prepush", *args],
                              capture_output=True, text=True, timeout=30)

    def test_the_whole_array_is_never_expanded_bare(self) -> None:
        self.assertNotIn('extra=("${extra[@]##*/}")', SCRIPT.read_text(encoding="utf-8"))

    def test_no_arguments(self) -> None:
        for shell in shells():
            done = self.run_loop(shell)
            self.assertEqual(done.returncode, 0, f"{shell}: {done.stderr}")
            self.assertEqual(done.stdout, "only=0\n", shell)

    def test_paths_and_suffixes_are_dropped(self) -> None:
        for shell in shells():
            done = self.run_loop(shell, "--only", "tests/test_stash.py", "test_ops_units",
                                 "./tests/test_dungeon_autotune")
            self.assertEqual(done.returncode, 0, f"{shell}: {done.stderr}")
            self.assertEqual(done.stdout.splitlines(),
                             ["only=1", "m=test_stash", "m=test_ops_units",
                              "m=test_dungeon_autotune"], shell)

    def test_an_unknown_option_is_refused(self) -> None:
        for shell in shells():
            done = self.run_loop(shell, "--nope")
            self.assertEqual(done.returncode, 2, shell)
            self.assertIn("unknown option: --nope", done.stderr)

    def test_it_parses(self) -> None:
        for shell in shells():
            done = subprocess.run([shell, "-n", str(SCRIPT)], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stderr)


if __name__ == "__main__":
    unittest.main()
