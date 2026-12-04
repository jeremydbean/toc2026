#!/usr/bin/env python3
"""Re-run a failed Validate run's failed test shards, once, when what failed
was the machine and not the tests.

    python3 scripts/ci/rerun_flakes.py --repo OWNER/NAME --run-id ID

Called by .github/workflows/rerun-flakes.yml when a Validate run finishes
failed. A live test that loses a race with a loaded GitHub runner fails its
shard, and a whole new round of CI cost 30-40 minutes; "re-run failed jobs"
runs that one shard again (and deploy-gate, which needs it) in the same
run. It does so only when all of this holds, and otherwise does nothing:

* it is the run's first attempt: one re-run at most;
* the run is for a push to main, or a pull request from this repository;
* no newer Validate run exists for the branch: a newer push supersedes
  it, and a re-run of the old run would join the workflow's concurrency
  group and cancel the newer commit's run. ("Newest Validate run", not the
  branch tip: the host's state sync pushes [skip ci] commits to main every
  few minutes, and they start no run -- comparing with the tip refused
  every re-run, 2026-12-02.)
* every failed job is a test shard -- tests (N), tests-serial or
  sanitize-tests (N) -- apart from deploy-gate, which fails whenever one
  does. A failed plan, quick, build or build-sanitize job is never re-run:
  that is broken code, not a flake.
* every failed shard failed in a setup step -- checkout, installing,
  fetching the plan or the binary, keeping the results: a network or
  runner fault. A shard whose test step failed is never re-run (Dec 4,
  2026). Its modules already had their retry inside the job
  (scripts/ci/run_tests.py --retries 1), so a module that failed twice
  there failed for a reason: Validate 47388068088 re-ran FastAPI's
  telemetry TypeError, a dependency break, through three attempts and kept
  the fix's run queued behind it. A test step that timed out or was
  cancelled is not re-run either: a hang is a bug. A job whose steps
  cannot be read is not re-run.

What it re-ran, or why it did not, goes to the step summary, so a flake
that a re-run hid is still on the record.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys

WORKFLOW = "Validate"
# Job names as GitHub shows them: a matrix leg carries its value.
SHARD = re.compile(r"^(?:tests \(\d+\)|tests-serial|sanitize-tests \(\d+\))$")
# Fails whenever anything above it did; re-run with them by GitHub itself.
FOLLOWER = "deploy-gate"
# Attempts after which a failed run may still be re-run (so 2 in all).
MAX_RERUNS = 1
# The step that runs a shard's modules (validate.yml). Its failure is the
# tests', already retried once per module inside the job.
TEST_STEP = re.compile(r"^(?:Run shard |Run the timing-sensitive modules|Play real sessions)")
# A step whose failure is the code's, not the machine's.
DETERMINISTIC_STEP = re.compile(r"^Require the binary$")
FAILED_STEP = {"failure", "cancelled", "timed_out"}
PASSED = {"success", "skipped", "neutral"}


def decide(run: dict, jobs: list[dict], tip: str | None,
           repo: str) -> tuple[bool, str, list[str]]:
    """(re-run?, why, the shards that failed)."""
    if run.get("name") != WORKFLOW:
        return False, f"not a {WORKFLOW} run", []
    if run.get("status") != "completed" or run.get("conclusion") != "failure":
        return False, f"the run is {run.get('status')}/{run.get('conclusion')}, not failed", []
    # One re-run at most (Dec 4, 2026; two before): flaky modules are
    # retried inside their job now, so a second job-level re-run only
    # replays a real failure and holds up the next push's run.
    if not 1 <= int(run.get("run_attempt") or 0) <= MAX_RERUNS:
        return False, f"attempt {run.get('run_attempt')}: a shard is re-run once at most", []
    event = run.get("event")
    if event == "push":
        if run.get("head_branch") != "main":
            return False, f"a push to {run.get('head_branch')}, not main", []
    elif event == "pull_request":
        if (run.get("head_repository") or {}).get("full_name") != repo:
            return False, "a pull request from another repository", []
    else:
        return False, f"a {event} run is never re-run", []
    if not tip:
        return False, f"could not read the tip of {run.get('head_branch')}", []
    if tip != run.get("head_sha"):
        return False, (f"superseded: {run.get('head_branch')} is at {tip[:8]} now, "
                       f"not {str(run.get('head_sha'))[:8]}"), []

    failed = [j for j in jobs if j.get("conclusion") not in PASSED]
    shards = sorted(j["name"] for j in failed if SHARD.match(j.get("name", "")))
    others = sorted(j.get("name", "?") for j in failed
                    if not SHARD.match(j.get("name", "")) and j.get("name") != FOLLOWER)
    if others:
        return False, "not only test shards failed: " + ", ".join(others), shards
    if not shards:
        return False, "no test shard failed", []
    for job in failed:
        if not SHARD.match(job.get("name", "")):
            continue
        step = failed_step(job)
        if step is None:
            return False, f"`{job['name']}`: could not tell which step failed", shards
        if TEST_STEP.match(step) or DETERMINISTIC_STEP.match(step):
            return False, (f"`{job['name']}` failed in \"{step}\": its tests failed (each "
                           f"failed module was already retried once in the job), not the "
                           f"machine"), shards
    return True, "only test shards failed, each in a setup step", shards


def failed_step(job: dict) -> str | None:
    """The name of the first step of a job that failed, was cancelled or
    timed out; None when the job's steps are not there to read."""
    steps = job.get("steps")
    if not steps:
        return None
    return next((st.get("name", "?") for st in steps
                 if st.get("conclusion") in FAILED_STEP), None)


def gh_json(path: str) -> object:
    out = subprocess.run(["gh", "api", path], capture_output=True, text=True, check=True)
    return json.loads(out.stdout)


def jobs_path(repo: str, run_id: str, attempt: int) -> str:
    """The jobs of the run's CURRENT attempt. Attempt 1's were read always
    (review, 2026-12-02): after a re-run the decision and the summary used
    the first attempt's failures, so a shard that passed on attempt 2 could
    still approve a third attempt when only deploy-gate failed."""
    return f"repos/{repo}/actions/runs/{run_id}/attempts/{max(1, attempt)}/jobs?per_page=100"


def gh_jobs(repo: str, run_id: str, attempt: int = 1) -> list[dict]:
    out = subprocess.run(
        ["gh", "api", "--paginate",
         jobs_path(repo, run_id, attempt),
         "--jq", ".jobs[] | {name, status, conclusion, steps: [(.steps // [])[] | {name, conclusion}]}"],
        capture_output=True, text=True, check=True)
    return [json.loads(line) for line in out.stdout.splitlines() if line.strip()]


def newest_validate(runs: list[dict], branch: str | None, event: str | None,
                    this_run: dict) -> str | None:
    """The head commit of the newest Validate run for the branch and event,
    judged by run_number, never below this run's own: a listing that does
    not yet hold this run (GitHub's filtered run lists lag -- at 18:09 on
    2026-12-02 one still named 1ab2b6d24 an hour after 53555fb40's run
    began, and the re-run was skipped as "superseded") cannot make an
    older run look newer. Commits that start no run (the state sync's
    [skip ci]) supersede nothing."""
    if not branch:
        return None
    best_n = int(this_run.get("run_number") or 0)
    best = this_run.get("head_sha")
    for r in runs:
        if (r.get("name") == WORKFLOW and r.get("head_branch") == branch
                and r.get("event") == (event or "push")
                and int(r.get("run_number") or 0) > best_n):
            best_n, best = int(r["run_number"]), r.get("head_sha")
    return best


def branch_tip(repo: str, branch: str | None, event: str | None = "push",
               this_run: dict | None = None) -> str | None:
    """newest_validate over the repository's recent runs. The unfiltered
    list is read, not workflows/validate.yml/runs?branch=..., which lagged."""
    if not branch:
        return None
    try:
        runs = gh_json(f"repos/{repo}/actions/runs?event={event or 'push'}&per_page=50")
        return newest_validate(runs.get("workflow_runs", []), branch, event,
                               this_run or {})
    except (subprocess.CalledProcessError, KeyError, IndexError, TypeError, ValueError):
        return None


def summary(lines: list[str]) -> None:
    text = "\n".join(lines) + "\n"
    print(text, end="")
    path = os.environ.get("GITHUB_STEP_SUMMARY")
    if path:
        with open(path, "a") as fh:
            fh.write(text)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo", required=True)
    parser.add_argument("--run-id", required=True)
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    run = gh_json(f"repos/{args.repo}/actions/runs/{args.run_id}")
    jobs = gh_jobs(args.repo, args.run_id, int(run.get("run_attempt") or 1))
    rerun, why, shards = decide(run, jobs, branch_tip(args.repo, run.get("head_branch"), run.get("event"), run),
                                args.repo)
    head = f"{WORKFLOW} run {args.run_id} ({str(run.get('head_sha'))[:8]}, {run.get('event')})"
    if not rerun:
        summary([f"### Not re-run: {head}", "", why]
                + ([""] + [f"- failed shard: `{s}`" for s in shards] if shards else []))
        return 0
    # The tip once more, as close to the re-run as it can be read.
    if branch_tip(args.repo, run.get("head_branch"), run.get("event"), run) != run.get("head_sha"):
        summary([f"### Not re-run: {head}", "", "superseded while deciding"])
        return 0
    summary([f"### Re-running {len(shards)} failed test shard(s) of {head}", "",
             "Each failed in a setup step (a runner or network fault, not a test) and is "
             "run once more:", ""] + [f"- `{s}`" for s in shards])
    if args.dry_run:
        return 0
    subprocess.run(["gh", "run", "rerun", str(args.run_id), "--failed", "--repo", args.repo],
                   check=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
