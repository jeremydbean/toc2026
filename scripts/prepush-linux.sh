#!/usr/bin/env bash
# CI's Linux checks, run locally in Docker before a push.
#
#   scripts/prepush-linux.sh                    # strict gcc build + the Linux-only modules
#   scripts/prepush-linux.sh test_stash ...     # ... plus these modules
#   scripts/prepush-linux.sh --only test_stash  # the build + only these modules
#
# Why: agents work on a Mac (clang, BSD tools) and CI runs Ubuntu 24.04
# (gcc 13, util-linux, GNU rsync). Two kinds of failure kept reaching CI:
# gcc-only warnings (-Warith-conversion, -Wformat-truncation=2,
# -Warray-bounds at -O2) that clang never prints, and modules that skip on
# a Mac for want of flock, rsync or unshare -- test_deploy_rollback_identity
# broke on Dec 2 and only CI saw it, three times. Run this before pushing
# anything that touches C, deploy/, scripts/ or .github/.
#
# What it does, in an Ubuntu 24.04 container (cached as toc-prepush:<hash>):
#   1. bash scripts/validate.sh build, with CC="ccache gcc" and
#      TOC_STRICT_CONVERSION=1 -- CI's build job: strict Make build as
#      errors, --check-area, recovery script, list iterator under ASan.
#   2. CI's strict C17 CMake build (-DTOC_STRICT_CONVERSION=ON) and its
#      --check-area.
#   3. scripts/ci/run_tests.py over test_strict_warnings, every module that
#      names flock, rsync or unshare as a program (the ones a Mac skips or
#      runs against openrsync), and any modules given as arguments.
# Then a short summary: each failing step or module with its first
# assertion line, and any skipped test -- CI's gate fails on a skip that
# tests/ci_allowed_skips.json does not allow, so a skip here is a gap.
# The exception is a tool CI's runner has and this image deliberately
# does not (pwsh, caddy, clang's libFuzzer): those skips are listed as
# "n/a" and do not fail the run.
# Exit status: 0 all green, 1 something failed or skipped, 2 Docker or
# setup trouble (the checks did not run).
#
# Nothing in the checkout is modified: the files git tracks plus untracked,
# unignored ones (so uncommitted edits are tested) are streamed into the
# container with tar; nothing is mounted from the checkout. Logs, the JSON
# results and failure artifacts land in $PREPUSH_OUT (default
# ${TMPDIR:-/tmp}/toc-prepush), replaced on every run.
#
# Time on an 8-core Apple-silicon Mac (Dec 3, 2026): the first run builds
# the image (~1.5 min) and the cold builds take ~45 s (ccache, kept in the
# volume toc-prepush-ccache). The default 15 modules take ~7 min, almost
# all of it waiting on test_audit_leads (~7 min) and test_audit_saves
# (~5.5 min); ~7-8 min in all. With a warm cache the builds take ~5 s,
# so --only with a few short modules takes seconds.
#
# Knobs: PREPUSH_JOBS (default: the container's CPUs), PREPUSH_OUT,
# PREPUSH_PLATFORM=linux/amd64 to match CI's x86 runners exactly (emulated
# on Apple silicon: much slower; the default is the host's native arch,
# which runs the same gcc 13 and libraries).
#
# Not covered: the ASan/UBSan CMake build and sanitize-tests, and the
# tests that need pwsh, caddy or clang's libFuzzer (shown as "n/a").
set -euo pipefail

repo_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
cd "$repo_root"

only=0
extra=()
for arg in "$@"; do
  case "$arg" in
    --only) only=1 ;;
    -h|--help) sed -n '2,50p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    -*) printf 'unknown option: %s\n' "$arg" >&2; exit 2 ;;
    # The directory is dropped here, one argument at a time: an expansion
    # of the whole array after the loop aborted under set -u on macOS's
    # Bash 3.2 when no module was given (an empty array is "unbound").
    *) arg="${arg##*/}"; extra+=("${arg%.py}") ;;
  esac
done

if ! command -v docker >/dev/null 2>&1; then
  echo "prepush: docker is not installed" >&2; exit 2
fi
if ! docker info >/dev/null 2>&1; then
  echo "prepush: the Docker daemon is not reachable -- start Docker Desktop (open -a Docker) and retry" >&2
  exit 2
fi

# ---- the modules ----------------------------------------------------------
modules=()
if [ "$only" = 0 ]; then
  modules+=(test_strict_warnings)
  while IFS= read -r f; do
    modules+=("$(basename "$f" .py)")
  done < <(grep -lE "[\"'](flock|rsync|unshare)[\"']" tests/test_*.py)
fi
for m in ${extra[@]+"${extra[@]}"}; do
  [ -f "tests/$m.py" ] || { echo "prepush: no such module tests/$m.py" >&2; exit 2; }
  modules+=("$m")
done
if [ "${#modules[@]}" -eq 0 ]; then
  echo "prepush: --only needs at least one module" >&2; exit 2
fi
modules=($(printf '%s\n' "${modules[@]}" | sort -u))

# ---- the image: CI's runner, ubuntu-24.04 with what validate.yml installs --
# build: build-essential cmake libcrypt-dev zlib1g-dev ccache; tests: gcc
# gdb lua5.4; the runner image's own git, rsync, util-linux (flock,
# unshare), sudo, node and Python 3.12 with the two requirements files,
# pinned by ci-constraints.txt as CI pins them.
# CI runs as an unprivileged user with passwordless sudo, and so does this:
# some tests behave differently as root.
build_dir=$(mktemp -d "${TMPDIR:-/tmp}/toc-prepush-image.XXXXXX")
trap 'rm -rf "$build_dir"' EXIT
cat webadmin/requirements.txt scripts/requirements.txt > "$build_dir/requirements.txt"
cp ci-constraints.txt "$build_dir/constraints.txt"
cat > "$build_dir/Dockerfile" <<'DOCKERFILE'
FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
    build-essential cmake ccache libcrypt-dev zlib1g-dev gdb lua5.4 \
    git rsync util-linux sudo procps psmisc lsof ca-certificates \
    python3 python3-venv nodejs \
 && ln -s /usr/bin/lua5.4 /usr/local/bin/lua \
 && rm -rf /var/lib/apt/lists/*
COPY requirements.txt constraints.txt /tmp/
RUN python3 -m venv /opt/venv \
 && /opt/venv/bin/pip install --no-cache-dir -c /tmp/constraints.txt -r /tmp/requirements.txt
RUN useradd --create-home --uid 1001 --shell /bin/bash runner \
 && echo 'runner ALL=(ALL) NOPASSWD:ALL' > /etc/sudoers.d/runner \
 && mkdir -p /ccache /work /out && chown runner:runner /ccache /work /out
ENV PATH=/opt/venv/bin:$PATH CCACHE_DIR=/ccache PYTHONUNBUFFERED=1
USER runner
DOCKERFILE
sha256() { if command -v sha256sum >/dev/null; then sha256sum; else shasum -a 256; fi; }
tag="toc-prepush:$({ cat "$build_dir/Dockerfile" "$build_dir/requirements.txt" "$build_dir/constraints.txt"
                    echo "${PREPUSH_PLATFORM:-native}"; } | sha256 | cut -c1-12)"
platform_args=()
[ -n "${PREPUSH_PLATFORM:-}" ] && platform_args=(--platform "$PREPUSH_PLATFORM")
if ! docker image inspect "$tag" >/dev/null 2>&1; then
  echo "prepush: building $tag (once; later runs reuse it)"
  docker build -q ${platform_args[@]+"${platform_args[@]}"} -t "$tag" "$build_dir" >/dev/null \
    || { echo "prepush: image build failed" >&2; exit 2; }
fi

tmp="${TMPDIR:-/tmp}"
out="${PREPUSH_OUT:-${tmp%/}/toc-prepush}"
out="${out%/}"
rm -rf "$out"
mkdir -p "$out"

# ---- inside the container -------------------------------------------------
read -r -d '' inner <<'INNER' || true
set -uo pipefail
cd /work
tar --warning=no-unknown-keyword -xf - || { echo "prepush: copying the checkout failed"; exit 2; }
# Some tests ask git about the checkout (check-ignore, ls-files).
git init -q && git add -A && git -c user.name=prepush -c user.email=prepush@localhost \
  commit -q --no-verify -m snapshot || { echo "prepush: git snapshot failed"; exit 2; }

failed=()
start=$(date +%s)
echo "==> strict gcc Make build (validate.sh build, TOC_STRICT_CONVERSION=1)"
if CC="ccache gcc" TOC_STRICT_CONVERSION=1 bash scripts/validate.sh build > /out/build.log 2>&1; then
  echo "    ok ($(( $(date +%s) - start ))s)"
else
  failed+=("validate.sh build")
  echo "    FAILED -- $OUT_SHOWN/build.log; first diagnostics:"
  grep -E 'error:|warning:|!! FAILED' /out/build.log | head -8 | sed 's/^/      /'
fi

start=$(date +%s)
echo "==> strict C17 CMake build and --check-area"
if { cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER_LAUNCHER=ccache \
       -DTOC_STRICT_CONVERSION=ON && cmake --build build --parallel \
     && (cd area && ../bin/rom --check-area); } > /out/cmake.log 2>&1; then
  echo "    ok ($(( $(date +%s) - start ))s)"
else
  failed+=("CMake build")
  echo "    FAILED -- $OUT_SHOWN/cmake.log; first diagnostics:"
  { grep -E 'error:|warning:' /out/cmake.log || tail -5 /out/cmake.log; } | head -8 | sed 's/^/      /'
fi

# The modules run even when a build failed: test_strict_warnings and the
# script tests need no binary (the live ones then skip, and say so).
[ -x merc ] || echo "==> no ./merc: live modules will skip"
{
  echo "==> $# module(s), ${PREPUSH_JOBS:-$(nproc)} at a time: $*"
  python3 scripts/ci/run_tests.py --jobs "${PREPUSH_JOBS:-$(nproc)}" --kind local \
    --label prepush --results /out/results.json --artifacts /out/artifacts "$@" \
    > /out/tests.log 2>&1
  python3 - "$@" <<'PY' || failed+=("tests")
import json, os, re, sys
sys.path.insert(0, "scripts/ci")
from gate import allowed
rules = json.load(open("tests/ci_allowed_skips.json"))["allowed"]
# Tools CI's runner has and this image leaves out on purpose (size): their
# skips are noted, not failed. Anything else skipped is a real gap.
NOT_HERE = ("PowerShell (pwsh)", "caddy is not installed", "no clang", "libFuzzer")
try:
    summary = json.load(open("/out/results.json"))
except (OSError, ValueError):
    print("    no results.json -- the runner died; see tests.log in the logs folder")
    sys.exit(1)
bad = 0
for module in sys.argv[1:]:
    rec = summary["modules"].get(module)
    if rec is None:
        print(f"    MISSING {module}: never ran"); bad += 1; continue
    counts = rec.get("counts", {})
    tests = rec.get("tests", [])
    skips = [t for t in tests if t["outcome"] == "skip"
             and not allowed(rules, module, t["id"], t.get("reason", ""))]
    na = [t for t in skips if any(n in t.get("reason", "") for n in NOT_HERE)]
    skips = [t for t in skips if t not in na]
    # The pre-push hook's quick pass asked for no game servers
    # (TOC_SKIP_LIVE=1): those skips are the point, not a gap.
    live = [t for t in skips if os.environ.get("TOC_SKIP_LIVE") == "1"
            and t.get("reason", "").startswith("TOC_SKIP_LIVE=1")]
    skips = [t for t in skips if t not in live]
    def notes():
        for t in na:
            print(f"    n/a   {t['id']}: {t.get('reason', '')}  (CI has it; this image does not)")
    if rec["status"] == "pass" and not skips:
        quick = f", {len(live)} live skipped" if live else ""
        print(f"    ok    {module} ({rec.get('wall', 0):.0f}s, {len(tests)} tests{quick})")
        notes()
        continue
    bad += 1
    if rec["status"] != "pass":
        first = next((f for t in tests for f in t.get("failures", [])), None)
        print(f"    FAIL  {module} ({rec['status']})")
        if first:
            tid = next(t["id"] for t in tests if first in t.get("failures", []))
            print(f"          {tid.split('.', 1)[-1]}")
            # The exception's own line ("AssertionError: 2 != 3"), not the
            # source line that raised it.
            lines = first["traceback"].splitlines()
            line = next((l for l in lines if re.match(r"[A-Za-z_][\w.]*(Error|Exception|Exit|Failure)\b", l)),
                        first["message"])
            print(f"          {line.strip()[:300]}")
        else:
            print(f"          {(rec.get('error') or rec.get('log_tail', '').strip().splitlines()[-1:] or ['?'])[0][:300]}")
    notes()
    for t in skips:
        print(f"    SKIP  {t['id']}: {t.get('reason', '')}  (CI's gate fails on this)")
sys.exit(1 if bad else 0)
PY
}

if [ "${#failed[@]}" -eq 0 ]; then
  echo "prepush: ALL PASS"
  exit 0
fi
echo "prepush: FAILED: ${failed[*]}"
exit 1
INNER

dirty=$(git status --porcelain | awk 'NR==1{print}')
echo "prepush: testing $(git rev-parse --short HEAD)${dirty:+ plus uncommitted changes}"
echo "prepush: logs in $out"
begin=$(date +%s)
set +e
git ls-files -z -co --exclude-standard \
  | while IFS= read -r -d '' f; do
      if [ -e "$f" ] || [ -L "$f" ]; then printf '%s\0' "$f"; fi
    done \
  | COPYFILE_DISABLE=1 tar --null -T - -cf - \
  | docker run --rm -i ${platform_args[@]+"${platform_args[@]}"} \
      --cap-add SYS_ADMIN --cap-add SYS_PTRACE \
      --security-opt seccomp=unconfined --security-opt apparmor=unconfined \
      -e PREPUSH_JOBS="${PREPUSH_JOBS:-}" -e OUT_SHOWN="$out" \
      -e TOC_SKIP_LIVE="${TOC_SKIP_LIVE:-}" \
      -v toc-prepush-ccache:/ccache -v "$out":/out \
      "$tag" bash -c "$inner" prepush "${modules[@]}"
status=${PIPESTATUS[3]}
set -e
echo "prepush: $(( ($(date +%s) - begin) / 60 ))m $(( ($(date +%s) - begin) % 60 ))s"
exit "$status"
