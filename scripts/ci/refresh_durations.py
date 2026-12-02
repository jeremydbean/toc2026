#!/usr/bin/env python3
"""Refresh tests/ci_durations.json from a Validate run's measured times.

    gh run download RUN_ID -p 'ci-durations*' -D /tmp/durations
    python3 scripts/ci/refresh_durations.py /tmp/durations

The gate uploads its ci-durations.json once per run attempt, as
ci-durations-a<attempt> (the name before attempts were in it,
ci-durations, counts as attempt 1). A re-run's gate sees every shard's
newest results, so the newest attempt's file is the one to keep; an older
attempt's lacks the modules its failed shard never passed.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_OUT = ROOT / "tests" / "ci_durations.json"
FOLDER = re.compile(r"^ci-durations(?:-a(\d+))?$")


def candidates(directory: Path) -> list[tuple[int, Path]]:
    """(attempt, path) for every ci-durations.json under directory. The
    attempt the gate wrote into the file wins; else the artifact folder's."""
    found = []
    for path in sorted(directory.rglob("ci-durations.json")):
        try:
            data = json.loads(path.read_text())
        except (OSError, ValueError):
            continue
        if not isinstance(data, dict) or not isinstance(data.get("modules"), dict):
            continue
        attempt = data.get("attempt")
        if not isinstance(attempt, int):
            m = FOLDER.match(path.parent.name)
            attempt = int(m.group(1)) if m and m.group(1) else 1
        found.append((attempt, path))
    return found


def newest(directory: Path) -> tuple[int, Path] | None:
    found = candidates(directory)
    return max(found, key=lambda item: item[0]) if found else None


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("directory", type=Path, help="where the run's ci-durations* artifacts were downloaded")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args(argv)
    best = newest(args.directory)
    if best is None:
        print(f"no ci-durations.json under {args.directory}", file=sys.stderr)
        return 1
    attempt, path = best
    modules = {k: float(v) for k, v in json.loads(path.read_text())["modules"].items()}
    args.out.write_text(json.dumps({"modules": dict(sorted(modules.items())),
                                    "source": "measured by the Validate workflow's gate job"},
                                   indent=1) + "\n")
    print(f"{len(modules)} modules from attempt {attempt} ({path}) -> {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
