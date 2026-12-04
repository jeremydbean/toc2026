#!/usr/bin/env python3
"""The test modules a change can break, for the pre-push hook.

    python3 scripts/ci/affected.py BASE HEAD            # one module a line
    python3 scripts/ci/affected.py --linux BASE HEAD    # just the Linux-only ones
    python3 scripts/ci/affected.py --no-linux BASE HEAD # all but those

CI's plan (classify.py) runs everything for a change to the game's code,
which is right for CI and an hour on a laptop. Before a push the cheap,
likely breakages are narrower: a test module that reads the file you
changed -- a source check on src/fight.c, a deploy test that runs
deploy/windows-vm/toc-auto-deploy -- and any test module you changed. This
lists those: every module whose source names a changed file in quotes
("fight.c", 'toc-auto-deploy'), the modules classify.py picks for docs and
the dashboard, and changed test modules themselves. The hook runs them with
TOC_SKIP_LIVE=1 (no game servers: seconds, not minutes), and the Linux-only
ones (flock, rsync, unshare) in scripts/prepush-linux.sh when Docker is
here. Live behaviour stays CI's job. (CI phase 2 follow-up, Dec 4, 2026:
three of the day's red runs were a source check or a Linux-only test no
one ran before pushing.)
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import classify  # noqa: E402

TESTS = classify.TESTS
LINUX_ONLY_RE = re.compile(r"[\"'](flock|rsync|unshare)[\"']")


def named(name: str, tests: Path = TESTS) -> list[str]:
    """Modules whose source names `name` as a whole quoted string."""
    quoted = (f'"{name}"', f"'{name}'")
    return [m for m in classify.test_modules(tests)
            if m not in classify.MENTION_SCAN_EXCLUDE
            and any(q in classify.module_text(m, tests) for q in quoted)]


def affected(paths: list[str], tests: Path = TESTS) -> list[str]:
    found: set[str] = set()
    for path in paths:
        kind, modules, _ = classify.classify_path(path, tests)
        if kind == "state":
            continue
        found.update(modules)
        found.update(named(Path(path).name, tests))
    return sorted(m for m in found if (tests / f"{m}.py").exists())


def linux_only(modules: list[str], tests: Path = TESTS) -> list[str]:
    # The classifier's own tests name these tools in fixtures, not to run them.
    return [m for m in modules if m not in classify.MENTION_SCAN_EXCLUDE
            and LINUX_ONLY_RE.search(classify.module_text(m, tests))]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("base")
    parser.add_argument("head")
    parser.add_argument("--linux", action="store_true", help="only the Linux-only modules")
    parser.add_argument("--no-linux", action="store_true", help="all but the Linux-only modules")
    args = parser.parse_args()
    paths = classify.changed_paths(args.base, args.head)
    if paths is None:
        print(f"affected: cannot diff {args.base}..{args.head}", file=sys.stderr)
        return 2
    modules = affected(paths)
    if args.linux:
        modules = linux_only(modules)
    elif args.no_linux:
        linux = set(linux_only(modules))
        modules = [m for m in modules if m not in linux]
    for module in modules:
        print(module)
    return 0


if __name__ == "__main__":
    sys.exit(main())
