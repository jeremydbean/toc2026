"""The pre-push hook's quick pass (Dec 4, 2026).

scripts/ci/affected.py picks the test modules that read what a push
changes; the hook runs them with TOC_SKIP_LIVE=1 (no game servers), and the
Linux-only ones in scripts/prepush-linux.sh. Three of Dec 4's red Validate
runs were a source check on a changed C file, or a Linux-only test of a
changed deploy script, that nobody ran before pushing. Synthetic test
directories; no game server.
"""
from __future__ import annotations

import importlib.util
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))


def load(name: str):
    spec = importlib.util.spec_from_file_location(name, ROOT / "scripts" / "ci" / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


affected = load("affected")
gate = load("gate")


class AffectedTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.tests = Path(self.tmp.name)
        files = {
            # A source check on the file: named in quotes.
            "test_flee_source": 'fight = src("fight.c")\n',
            # Another file whose name ends the same way: not this one.
            "test_act_comm": 'comm = src("act_comm.c")\n',
            # A comment is no read.
            "test_prose": "# fight.c is where flee lives\n",
            # A deploy test of a script, Linux-only.
            "test_deploy": 'AUTO = ROOT / "deploy" / "toc-auto-deploy"\nrun(["flock", "x"])\n',
            "test_untouched": "pass\n",
        }
        for name, text in files.items():
            (self.tests / f"{name}.py").write_text(text, encoding="utf-8")

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def test_a_module_that_names_the_file_in_quotes_is_picked(self) -> None:
        self.assertEqual(affected.affected(["src/fight.c"], self.tests), ["test_flee_source"])
        self.assertEqual(affected.named("comm.c", self.tests), [],
                         "act_comm.c is not comm.c")

    def test_a_changed_test_module_is_picked_and_state_never(self) -> None:
        self.assertEqual(affected.affected(["tests/test_untouched.py"], self.tests),
                         ["test_untouched"])
        self.assertEqual(affected.affected(["tests/test_gone.py"], self.tests), [],
                         "a deleted module runs nowhere")
        self.assertEqual(affected.affected(["log/online.txt"], self.tests), [])

    def test_the_linux_only_ones_are_told_apart(self) -> None:
        picked = affected.affected(["deploy/windows-vm/toc-auto-deploy"], self.tests)
        self.assertEqual(picked, ["test_deploy"])
        self.assertEqual(affected.linux_only(picked, self.tests), ["test_deploy"])
        self.assertEqual(affected.linux_only(["test_flee_source"], self.tests), [])
        # The classifier's own tests name the tools in fixtures only.
        (self.tests / "test_ci_affected.py").write_text('run(["flock"])\n', encoding="utf-8")
        self.assertEqual(affected.linux_only(["test_ci_affected"], self.tests), [])


class SkipLiveTests(unittest.TestCase):
    def test_no_server_boots_and_ci_would_refuse_the_skip(self) -> None:
        sys.path.insert(0, str(ROOT / "tests"))
        import live_mud
        with mock.patch.dict(os.environ, {"TOC_SKIP_LIVE": "1"}):
            self.assertEqual(live_mud.skip_reason(), live_mud.LIVE_SKIPPED)
            with self.assertRaises(unittest.SkipTest):
                with live_mud.LiveMud():
                    self.fail("a server booted")
        rules = json.loads((ROOT / "tests" / "ci_allowed_skips.json").read_text())["allowed"]
        self.assertFalse(gate.allowed(rules, "test_x", "test_x.T.test_y", live_mud.LIVE_SKIPPED),
                         "the gate fails a run that skipped its live tests")

    def test_the_hook_runs_the_quick_pass_and_the_linux_ones(self) -> None:
        hook = (ROOT / ".githooks" / "pre-push").read_text(encoding="utf-8")
        self.assertIn("python3 scripts/ci/affected.py", hook)
        self.assertIn("TOC_SKIP_LIVE=1", hook)
        self.assertIn("TOC_SKIP_LIVE=1 scripts/prepush-linux.sh --only $linux", hook)
        # ... and the container sees the switch, and counts its skips only
        # when the switch is set.
        self.assertIn('-e TOC_SKIP_LIVE="${TOC_SKIP_LIVE:-}"',
                      (ROOT / "scripts" / "prepush-linux.sh").read_text(encoding="utf-8"))
        self.assertIn('os.environ.get("TOC_SKIP_LIVE") == "1"',
                      (ROOT / "scripts" / "prepush-linux.sh").read_text(encoding="utf-8"))
        # CI never sets it: no workflow names it.
        for workflow in (ROOT / ".github" / "workflows").glob("*.yml"):
            self.assertNotIn("TOC_SKIP_LIVE", workflow.read_text(encoding="utf-8"), workflow.name)


if __name__ == "__main__":
    unittest.main()
