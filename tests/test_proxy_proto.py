"""Standalone C harness test for src/proxy_proto.c (strict PROXY v1 parser)."""
from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CC = os.environ.get("CC", "cc").split()[-1]


@unittest.skipIf(shutil.which(CC) is None, "no C compiler")
class ProxyProtoHarnessTests(unittest.TestCase):
    def test_the_harness_passes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_proxy_proto"
            build = subprocess.run(
                [CC, "-std=c17", "-Wall", "-Wextra", "-Werror",
                 "-Wshadow", "-Wsign-compare", "-Wconversion", "-Wsign-conversion",
                 "-I", str(ROOT / "src"),
                 "-o", str(binary),
                 str(ROOT / "tests" / "test_proxy_proto.c"),
                 str(ROOT / "src" / "proxy_proto.c"),
                 str(ROOT / "src" / "netaddr.c")],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
        failed = [line for line in run.stdout.splitlines() if line.startswith("FAIL")]
        self.assertEqual(failed, [], run.stdout)
        self.assertEqual(run.returncode, 0, run.stdout)
        self.assertEqual(run.stdout.strip(), "ok")

    def test_the_module_stays_free_of_game_state(self) -> None:
        for name in ("proxy_proto.c", "proxy_proto.h"):
            self.assertNotIn('#include "merc.h"',
                             (ROOT / "src" / name).read_text(encoding="latin-1"), name)
        cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("src/proxy_proto.c", cmake)


if __name__ == "__main__":
    unittest.main()
