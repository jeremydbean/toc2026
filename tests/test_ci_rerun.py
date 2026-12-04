"""A failed test shard is re-run once, and nothing else is.

.github/workflows/rerun-flakes.yml and scripts/ci/rerun_flakes.py re-run a
Validate run's failed test shards in the same run; the gate then counts
each shard's newest attempt (scripts/ci/gate.py, latest_attempts). Read as
text: CI installs no YAML parser, and a skipped test fails the gate.
"""
from __future__ import annotations

import contextlib
import importlib.util
import io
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


def steps(failed_at: str | None) -> list:
    """A shard job's steps, failing at failed_at (None: all passed)."""
    names = ["Check out repository", "Fetch the plan", "Install Python dependencies",
             "Fetch the tested binary", "Run shard 1 of 8", "Keep the results"]
    if failed_at and failed_at not in names:
        names.insert(4, failed_at)
    out, failing = [], False
    for name in names:
        if name == failed_at:
            out.append({"name": name, "conclusion": "failure"})
            failing = True
        else:
            out.append({"name": name, "conclusion": "skipped" if failing and name != "Keep the results"
                        else "success"})
    return out


# A shard that failed at setup: the machine's fault, the one kind re-run.
SETUP = "Fetch the tested binary"


def jobs(*failed: str, passed=("plan", "quick", "build", "build-sanitize", "tests (1)",
                               "tests (2)", "tests-serial", "sanitize-tests (1)"),
         at: str | None = SETUP) -> list:
    out = [{"name": n, "conclusion": "success"} for n in passed if n not in failed]
    return out + [{"name": n, "conclusion": "failure",
                   **({"steps": steps(at)} if RERUN.SHARD.match(n) else {})} for n in failed]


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
        # A shard cancelled while setting up counts as failed at setup.
        js = jobs() + [{"name": "tests (9)", "conclusion": "cancelled",
                        "steps": [{"name": "Install Python dependencies", "conclusion": "cancelled"}]},
                       {"name": "deploy-gate", "conclusion": "failure"}]
        self.assertTrue(self.decide(run(), js)[0])

    def test_a_failed_test_step_is_never_re_run(self) -> None:
        # Validate 47388068088: FastAPI's telemetry raised in every web test,
        # a dependency break, and job-level re-runs replayed it to attempt 3.
        # A module that fails is retried once inside its job; what fails the
        # test step after that is real.
        for step in ("Run shard 3 of 8", "Run the timing-sensitive modules alone",
                     "Play real sessions under sanitizers (shard 1 of 2)", "Require the binary"):
            name = {"Run the": "tests-serial", "Play rea": "sanitize-tests (1)"}.get(step[:8], "tests (2)")
            ok, why, shards = self.decide(run(), jobs(name, "deploy-gate", at=step))
            self.assertFalse(ok, step)
            self.assertIn(step, why)
            self.assertEqual(shards, [name])
        # One shard's tests failing holds back a re-run of another's setup fault.
        js = jobs("tests (1)", "deploy-gate") + [
            {"name": "tests (2)", "conclusion": "failure", "steps": steps("Run shard 2 of 8")}]
        js = [j for j in js if j.get("conclusion") != "success" or j["name"] != "tests (2)"]
        self.assertFalse(self.decide(run(), js)[0])

    def test_a_hung_test_step_is_not_re_run(self) -> None:
        js = jobs() + [{"name": "tests (4)", "conclusion": "failure",
                        "steps": [{"name": "Fetch the tested binary", "conclusion": "success"},
                                  {"name": "Run shard 4 of 8", "conclusion": "cancelled"}]}]
        ok, why, _ = self.decide(run(), js)
        self.assertFalse(ok)
        self.assertIn("Run shard 4 of 8", why)

    def test_unreadable_steps_are_not_re_run(self) -> None:
        js = jobs() + [{"name": "tests (4)", "conclusion": "failure"}]
        ok, why, _ = self.decide(run(), js)
        self.assertFalse(ok)
        self.assertIn("could not tell", why)

    def test_the_step_names_are_validates(self) -> None:
        text = VALIDATE_YML.read_text()
        steps_ = re.findall(r"^      - name: (.+)$", text, re.M)
        tests_steps = [n for n in steps_ if RERUN.TEST_STEP.match(n)]
        self.assertEqual(len(tests_steps), 3, tests_steps)
        self.assertIn("Require the binary", steps_)
        for name in ("Install Python dependencies", "Fetch the tested binary", "Check out repository"):
            self.assertIn(name, steps_)
            self.assertIsNone(RERUN.TEST_STEP.match(name))

    def test_never_a_build_quick_or_plan_failure(self) -> None:
        for job in ("build", "build-cmake", "quick", "plan", "build-sanitize"):
            ok, why, _ = self.decide(run(), jobs("tests (1)", job, "deploy-gate"))
            self.assertFalse(ok, job)
            self.assertIn(job, why)

    def test_once_only_and_only_a_failed_run(self) -> None:
        self.assertTrue(self.decide(run(run_attempt=1), jobs("tests (1)"))[0])
        self.assertFalse(self.decide(run(run_attempt=2), jobs("tests (1)"))[0])
        self.assertFalse(self.decide(run(run_attempt=3), jobs("tests (1)"))[0])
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
        self.assertIn("github.event.workflow_run.run_attempt <= 1", guard)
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



def workflow_jobs(text: str) -> dict[str, str]:
    """validate.yml's jobs by id, each the text of its block (no YAML parser in CI)."""
    body = text.split("\njobs:\n", 1)[1]
    parts = re.split(r"(?m)^  ([a-z][a-z0-9-]*):\n", body)
    return {parts[i]: parts[i + 1] for i in range(1, len(parts) - 1, 2)}


def job_needs(block: str) -> list[str]:
    m = re.search(r"(?m)^    needs: *(\[[^\]]*\]|\S+)", block)
    if not m:
        return []
    return [n.strip() for n in m.group(1).strip("[]").split(",") if n.strip()]


def upload_names(block: str) -> list[str]:
    names = []
    for step in re.split(r"(?m)^      - ", block)[1:]:
        if "uses: actions/upload-artifact@" in step:
            m = re.search(r"(?m)^          name: *(.+?)\s*$", step)
            names.append(m.group(1) if m else "")
    return names


class RerunArtifactTests(unittest.TestCase):
    """A re-run attempt uploads beside the first one, never onto its name:
    upload-artifact refuses a name the run already holds (409), and the
    gate's durations upload failing on a green re-run failed deploy-gate
    (finding 8, 2026-12-02)."""

    def rerunnable_jobs(self, jobs_: dict[str, str]) -> set[str]:
        # The shards rerun-flakes re-runs, and every job that needs one of
        # them, since "re-run failed jobs" re-runs the dependents too.
        rerun = {j for j in jobs_ if RERUN.SHARD.match(j) or j in ("tests", "sanitize-tests")}
        grew = True
        while grew:
            grew = False
            for job, block in jobs_.items():
                if job not in rerun and set(job_needs(block)) & rerun:
                    rerun.add(job)
                    grew = True
        return rerun

    def test_every_upload_in_a_rerunnable_job_names_its_attempt(self) -> None:
        jobs_ = workflow_jobs(VALIDATE_YML.read_text())
        rerun = self.rerunnable_jobs(jobs_)
        self.assertTrue({"tests", "tests-serial", "sanitize-tests", "deploy-gate"} <= rerun, rerun)
        seen = 0
        for job in sorted(rerun):
            for name in upload_names(jobs_[job]):
                seen += 1
                self.assertIn("${{ github.run_attempt }}", name, f"{job}: artifact {name!r}")
        self.assertGreaterEqual(seen, 7)
        durations = upload_names(jobs_["deploy-gate"])
        self.assertEqual(durations, ["ci-durations-a${{ github.run_attempt }}"])
        # The gate collects results only; a durations artifact never reaches it.
        self.assertIn("pattern: results-*", jobs_["deploy-gate"])

    def test_the_parser_sees_the_jobs(self) -> None:
        jobs_ = workflow_jobs(VALIDATE_YML.read_text())
        for job in ("plan", "quick", "build", "build-cmake", "build-sanitize", "tests",
                    "tests-serial", "sanitize-tests", "deploy-gate"):
            self.assertIn(job, jobs_)
        self.assertEqual(job_needs(jobs_["build"]), ["plan"])
        self.assertEqual(job_needs(jobs_["build-cmake"]), ["plan"])
        # The shards wait for merc alone, never the CMake build; the gate
        # waits for both.
        for job in ("tests", "tests-serial"):
            self.assertNotIn("build-cmake", job_needs(jobs_[job]))
        self.assertIn("build-cmake", job_needs(jobs_["deploy-gate"]))
        self.assertNotIn("cmake", jobs_["build"])
        self.assertEqual(upload_names(jobs_["plan"]), ["ci-plan"])

    def test_the_refresh_reads_the_newest_attempts_durations(self) -> None:
        import json
        import tempfile
        refresh = load("refresh_durations")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            # gh run download RUN -p 'ci-durations-*' -D root: one folder per attempt.
            (root / "ci-durations-a1").mkdir()
            (root / "ci-durations-a1" / "ci-durations.json").write_text(json.dumps(
                {"source": "gate", "attempt": 1, "modules": {"test_a": 5.0}}))
            (root / "ci-durations-a2").mkdir()
            (root / "ci-durations-a2" / "ci-durations.json").write_text(json.dumps(
                {"source": "gate", "attempt": 2, "modules": {"test_a": 6.0, "test_b": 9.0}}))
            # The name before attempts were in it counts as attempt 1.
            (root / "ci-durations").mkdir()
            (root / "ci-durations" / "ci-durations.json").write_text(json.dumps(
                {"source": "gate", "modules": {"test_old": 1.0}}))
            attempt, path = refresh.newest(root)
            self.assertEqual(attempt, 2)
            self.assertEqual(path.parent.name, "ci-durations-a2")
            out = root / "out.json"
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(refresh.main([str(root), "--out", str(out)]), 0)
            self.assertEqual(json.loads(out.read_text())["modules"], {"test_a": 6.0, "test_b": 9.0})
            # A folder name alone still orders attempts (a10 after a9).
            for n in (9, 10):
                (root / f"ci-durations-a{n}").mkdir()
                (root / f"ci-durations-a{n}" / "ci-durations.json").write_text(json.dumps(
                    {"modules": {"test_n": float(n)}}))
            self.assertEqual(refresh.newest(root)[0], 10)
        with tempfile.TemporaryDirectory() as tmp:
            with contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(refresh.main([tmp, "--out", str(Path(tmp) / "o.json")]), 1)

    def test_the_gate_records_its_attempt(self) -> None:
        gate = (ROOT / "scripts" / "ci" / "gate.py").read_text()
        self.assertTrue('"attempt": int(os.environ.get("GITHUB_RUN_ATTEMPT") or 1)' in gate,
                        "gate.py writes the attempt into ci-durations.json")

class NewestRunTests(unittest.TestCase):
    """The state sync's [skip ci] commits move main's tip every few minutes
    and start no run; superseded means a newer Validate run (2026-12-02)."""

    def vrun(self, sha, n, name="Validate", branch="main", event="push"):
        return {"name": name, "head_sha": sha, "run_number": n,
                "head_branch": branch, "event": event}

    def test_the_newest_validate_run_not_the_branch_tip(self) -> None:
        asked = []
        this = self.vrun(SHA, 895)

        def fake(path):
            asked.append(path)
            return {"workflow_runs": [self.vrun(SHA, 895)]}

        saved = RERUN.gh_json
        RERUN.gh_json = fake
        try:
            self.assertEqual(RERUN.branch_tip(REPO, "main", "push", this), SHA)
        finally:
            RERUN.gh_json = saved
        # The unfiltered list: the filtered workflows/validate.yml/runs lagged.
        self.assertIn("actions/runs?event=push", asked[0])
        self.assertNotIn("validate.yml", asked[0])
        self.assertNotIn("/branches/", asked[0])

    def test_a_stale_listing_does_not_supersede_a_docs_kick(self) -> None:
        """2026-12-02: a docs commit pushed to start CI (run 895, 53555fb4),
        then state-sync [skip ci] commits; at re-run time the listing still
        led with the older run 894 (1ab2b6d2), and the failed run was skipped
        as superseded. Older or missing runs in the listing never win."""
        this = self.vrun(SHA, 895)
        older = "b" * 40
        stale = [self.vrun(older, 894), self.vrun("c" * 40, 893)]
        self.assertEqual(RERUN.newest_validate(stale, "main", "push", this), SHA)
        self.assertEqual(RERUN.newest_validate([], "main", "push", this), SHA)
        ok, _, _ = RERUN.decide(run(), jobs("tests (7)", "deploy-gate"),
                                RERUN.newest_validate(stale, "main", "push", this), REPO)
        self.assertTrue(ok)

    def test_a_newer_push_run_still_supersedes(self) -> None:
        this = self.vrun(SHA, 895)
        newer = "d" * 40
        runs = [self.vrun(newer, 896), self.vrun(SHA, 895),
                # Not Validate, another branch, a pull request: none count.
                self.vrun("e" * 40, 999, name="Rerun flaky shards"),
                self.vrun("f" * 40, 998, branch="feature"),
                self.vrun("0" * 40, 997, event="pull_request")]
        self.assertEqual(RERUN.newest_validate(runs, "main", "push", this), newer)
        ok, why, _ = RERUN.decide(run(), jobs("tests (7)"), newer, REPO)
        self.assertFalse(ok)
        self.assertIn("superseded", why)


class AttemptJobsTests(unittest.TestCase):
    """Review, 2026-12-02: the decision must read the jobs of the attempt
    that just failed, not attempt 1's."""

    def test_the_current_attempts_jobs_are_read(self) -> None:
        self.assertIn("/attempts/2/jobs", RERUN.jobs_path(REPO, "77", 2))
        self.assertIn("/attempts/1/jobs", RERUN.jobs_path(REPO, "77", 0))
        calls = []
        saved_run, saved_json = RERUN.subprocess.run, RERUN.gh_json

        class Done:
            stdout = ""

        def fake_run(args, **kw):
            calls.append(args)
            return Done()

        RERUN.subprocess.run = fake_run
        try:
            RERUN.gh_jobs(REPO, "77", 2)
        finally:
            RERUN.subprocess.run = saved_run
        self.assertTrue(any("/attempts/2/jobs" in a for a in calls[0]), calls)

    def test_failures_that_change_between_attempts(self) -> None:
        """Attempt 1: tests (3) and tests (5) failed at setup and were re-run.
        Attempt 2: tests (5) failed again. There is no third attempt (one
        re-run at most since Dec 4, 2026); the failure stands and names it."""
        attempt2 = jobs("tests (5)", "deploy-gate")
        ok, why, shards = RERUN.decide(run(run_attempt=2), attempt2, SHA, REPO)
        self.assertFalse(ok, why)
        self.assertIn("attempt 2", why)

    def test_only_deploy_gate_failing_on_attempt_2_is_not_retried(self) -> None:
        """Both shards passed on attempt 2 and deploy-gate alone failed: no
        shard failed, so nothing is re-run and the failure stays visible."""
        ok, why, shards = RERUN.decide(run(run_attempt=2), jobs("deploy-gate"), SHA, REPO)
        self.assertFalse(ok)
        self.assertEqual(shards, [])

    def test_a_build_failure_is_never_retried(self) -> None:
        ok, why, _ = RERUN.decide(run(run_attempt=1), jobs("tests (2)", "build", "deploy-gate"),
                                  SHA, REPO)
        self.assertFalse(ok)
        self.assertIn("build", why)

if __name__ == "__main__":
    unittest.main()
