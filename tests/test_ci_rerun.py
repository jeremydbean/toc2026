"""A failed test shard is re-run once, and nothing else is.

.github/workflows/rerun-flakes.yml and scripts/ci/rerun_flakes.py re-run a
Validate run's failed test shards in the same run; the gate then counts
each shard's newest attempt (scripts/ci/gate.py, latest_attempts). Read as
text: CI installs no YAML parser, and a skipped test fails the gate.
"""
from __future__ import annotations

import importlib.util
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RERUN_YML = ROOT / ".github" / "workflows" / "rerun-flakes.yml"
VALIDATE_YML = ROOT / ".github" / "workflows" / "validate.yml"
REPO = "owner/toc"
SHA = "a" * 40


def load(name: str):
    spec = importlib.util.spec_from_file_location(f"toc_{name}_test", ROOT / "scripts" / "ci" / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


RERUN = load("rerun_flakes")
GATE = load("gate")


def run(**over) -> dict:
    base = {"name": "Validate", "status": "completed", "conclusion": "failure",
            "run_attempt": 1, "event": "push", "head_branch": "main", "head_sha": SHA,
            "head_repository": {"full_name": REPO}}
    base.update(over)
    return base


def jobs(*failed: str, passed=("plan", "quick", "build", "build-sanitize", "tests (1)",
                               "tests (2)", "tests-serial", "sanitize-tests (1)")) -> list:
    out = [{"name": n, "conclusion": "success"} for n in passed if n not in failed]
    return out + [{"name": n, "conclusion": "failure"} for n in failed]


class DecideTests(unittest.TestCase):
    def decide(self, run_, jobs_, tip=SHA):
        return RERUN.decide(run_, jobs_, tip, REPO)

    def test_only_test_shards_failed_on_mains_tip(self) -> None:
        ok, why, shards = self.decide(run(), jobs("tests (2)", "sanitize-tests (1)", "deploy-gate"))
        self.assertTrue(ok, why)
        self.assertEqual(shards, ["sanitize-tests (1)", "tests (2)"])
        ok, _, shards = self.decide(run(), jobs("tests-serial", "deploy-gate"))
        self.assertTrue(ok)
        self.assertEqual(shards, ["tests-serial"])
        # A timed-out or cancelled shard in a failed run counts as failed.
        js = jobs() + [{"name": "tests (9)", "conclusion": "cancelled"},
                       {"name": "deploy-gate", "conclusion": "failure"}]
        self.assertTrue(self.decide(run(), js)[0])

    def test_never_a_build_quick_or_plan_failure(self) -> None:
        for job in ("build", "quick", "plan", "build-sanitize"):
            ok, why, _ = self.decide(run(), jobs("tests (1)", job, "deploy-gate"))
            self.assertFalse(ok, job)
            self.assertIn(job, why)

    def test_once_only_and_only_a_failed_run(self) -> None:
        self.assertFalse(self.decide(run(run_attempt=2), jobs("tests (1)"))[0])
        self.assertFalse(self.decide(run(conclusion="cancelled"), jobs("tests (1)"))[0])
        self.assertFalse(self.decide(run(conclusion="success"), jobs())[0])
        self.assertFalse(self.decide(run(status="in_progress"), jobs("tests (1)"))[0])
        self.assertFalse(self.decide(run(), jobs("deploy-gate"))[0], "no shard failed")

    def test_never_a_superseded_commit(self) -> None:
        ok, why, _ = self.decide(run(), jobs("tests (1)"), tip="b" * 40)
        self.assertFalse(ok)
        self.assertIn("superseded", why)
        self.assertFalse(self.decide(run(), jobs("tests (1)"), tip=None)[0])

    def test_which_runs(self) -> None:
        self.assertFalse(self.decide(run(head_branch="feature"), jobs("tests (1)"))[0])
        self.assertFalse(self.decide(run(event="schedule"), jobs("tests (1)"))[0])
        self.assertFalse(self.decide(run(event="workflow_dispatch"), jobs("tests (1)"))[0])
        self.assertFalse(self.decide(run(name="Docker image"), jobs("tests (1)"))[0])
        pr = run(event="pull_request", head_branch="fix-thing")
        self.assertTrue(self.decide(pr, jobs("tests (1)"))[0])
        fork = run(event="pull_request", head_branch="fix-thing",
                   head_repository={"full_name": "someone/toc"})
        self.assertFalse(self.decide(fork, jobs("tests (1)"))[0])

    def test_the_shard_names_are_validates_jobs(self) -> None:
        text = VALIDATE_YML.read_text()
        for job in ("tests", "tests-serial", "sanitize-tests", "deploy-gate"):
            self.assertIn(f"\n  {job}:\n", text, job)
        self.assertNotIn("\n    name:", text.split("\n  tests:\n", 1)[1].split("\n  tests-serial:\n")[0],
                         "a display name would change the job names the re-run matches")
        for name in ("build", "build-sanitize", "quick", "plan"):
            self.assertIsNone(RERUN.SHARD.match(name), name)


class WorkflowTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.text = RERUN_YML.read_text()

    def test_trigger_and_guards(self) -> None:
        on = self.text[self.text.index("\non:\n"):self.text.index("\npermissions:")]
        self.assertIn("workflow_run:", on)
        self.assertIn("workflows: [Validate]", on)
        self.assertIn("types: [completed]", on)
        self.assertNotIn("pull_request", on, "no trigger runs a pull request's code here")
        guard = self.text[self.text.index("    if: >-"):self.text.index("    runs-on:")]
        self.assertIn("github.event.workflow_run.conclusion == 'failure'", guard)
        self.assertIn("github.event.workflow_run.run_attempt == 1", guard)
        self.assertIn("github.event.workflow_run.event == 'push'", guard)
        # Validate's name, which the trigger and the script both rely on.
        self.assertRegex(VALIDATE_YML.read_text(), r"\Aname: Validate\n")

    def test_least_permissions_and_mains_code(self) -> None:
        perms = self.text[self.text.index("\npermissions:\n"):self.text.index("\nconcurrency:")]
        lines = [l.split("#")[0].strip() for l in perms.splitlines()[2:] if l.strip()]
        self.assertEqual(sorted(lines), ["actions: write", "contents: read"])
        self.assertIn("ref: ${{ github.event.repository.default_branch }}", self.text)
        self.assertNotIn("head_sha", self.text.split("steps:", 1)[1],
                         "never checks out the run's own commit")
        self.assertIn("GH_TOKEN: ${{ github.token }}", self.text)
        self.assertIn("scripts/ci/rerun_flakes.py", self.text)

    def test_the_script_reruns_failed_jobs_only(self) -> None:
        script = (ROOT / "scripts" / "ci" / "rerun_flakes.py").read_text()
        self.assertEqual(re.findall(r'"gh", "run", "rerun"[^\]]*\]', script),
                         ['"gh", "run", "rerun", str(args.run_id), "--failed", "--repo", args.repo]'])
        self.assertIn("GITHUB_STEP_SUMMARY", script)

    def test_parses_where_a_yaml_parser_is_installed(self) -> None:
        try:
            import yaml  # noqa: PLC0415
        except ImportError:
            return          # CI has none; the text checks above stand
        for path in (RERUN_YML, VALIDATE_YML):
            doc = yaml.safe_load(path.read_text())
            self.assertIn("jobs", doc, path.name)
        doc = yaml.safe_load(RERUN_YML.read_text())
        trigger = doc.get("on", doc.get(True))
        self.assertEqual(trigger["workflow_run"]["workflows"], ["Validate"])
        self.assertEqual(doc["permissions"], {"actions": "write", "contents": "read"})


class AttemptTests(unittest.TestCase):
    """A re-run's artifacts and results stand beside the first attempt's."""

    def test_artifact_names_carry_the_attempt_and_downloads_name_the_run(self) -> None:
        text = VALIDATE_YML.read_text()
        for name in re.findall(r"name: ((?:results|failures)-[^\n]+)", text):
            self.assertTrue(name.endswith("-a${{ github.run_attempt }}"), name)
        downloads = text.count("uses: actions/download-artifact@")
        self.assertGreater(downloads, 0)
        self.assertEqual(text.count("run-id: ${{ github.run_id }}"), downloads)
        self.assertIn("pattern: results-*", text)
        runner = (ROOT / "scripts" / "ci" / "run_tests.py").read_text()
        self.assertIn('"attempt": int(os.environ.get("GITHUB_RUN_ATTEMPT") or 1)', runner)

    def test_the_gate_counts_each_shards_newest_attempt(self) -> None:
        def result(label, attempt, status, kind="normal"):
            return {"label": label, "kind": kind, "attempt": attempt, "sha": SHA,
                    "_file": f"{label}-{attempt}.json",
                    "modules": {f"test_{label.split()[-1].replace('/', '_')}": {"status": status}}}
        runs = [result("tests 1/2", 1, "pass"), result("tests 2/2", 1, "fail"),
                result("tests 2/2", 2, "pass"), result("sanitizer 1/1", 1, "pass", "sanitize")]
        kept = GATE.latest_attempts(runs)
        self.assertEqual([(r["label"], r["attempt"]) for r in kept],
                         [("tests 1/2", 1), ("tests 2/2", 2), ("sanitizer 1/1", 1)])
        # Results from before the attempt was recorded count as attempt 1.
        old = {"label": "tests 1/1", "kind": "normal", "modules": {}}
        self.assertEqual(GATE.latest_attempts([old]), [old])
        # Unlabelled results are never merged away.
        bare = [{"kind": "normal", "modules": {"a": {}}}, {"kind": "normal", "modules": {"b": {}}}]
        self.assertEqual(GATE.latest_attempts(bare), bare)
        gate = (ROOT / "scripts" / "ci" / "gate.py").read_text()
        self.assertIn("runs = latest_attempts(load_runs(args.results))", gate)

    def test_the_deployer_reads_the_latest_attempt(self) -> None:
        deploy = (ROOT / "deploy" / "windows-vm" / "toc-auto-deploy").read_text()
        # The newest attempt of a commit's run decides, and its jobs are
        # read from that attempt (filter=latest): a green re-run ships.
        self.assertIn('r.get("run_attempt", 1)', deploy)
        self.assertIn("/jobs?filter=latest", deploy)



class NewestRunTests(unittest.TestCase):
    """The state sync's [skip ci] commits move main's tip every few minutes
    and start no run; superseded means a newer Validate run (2026-12-02)."""

    def test_the_newest_validate_run_not_the_branch_tip(self) -> None:
        asked = []

        def fake(path):
            asked.append(path)
            return {"workflow_runs": [{"head_sha": SHA}]}

        saved = RERUN.gh_json
        RERUN.gh_json = fake
        try:
            self.assertEqual(RERUN.branch_tip(REPO, "main", "push"), SHA)
        finally:
            RERUN.gh_json = saved
        self.assertIn("actions/workflows/validate.yml/runs", asked[0])
        self.assertIn("branch=main", asked[0])
        self.assertIn("event=push", asked[0])
        self.assertNotIn("/branches/", asked[0])

if __name__ == "__main__":
    unittest.main()
