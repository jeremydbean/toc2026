#!/usr/bin/env python3
"""A few real requests through the dashboard's whole ASGI stack, in seconds,
before CI spends half an hour of shards on it.

    python3 scripts/ci/web_smoke.py

Validate 47388068088 (Dec 4, 2026): a new opentelemetry-api release made
FastAPI's own telemetry raise on every request. Nothing of ours changed;
every web test in every shard failed, and only after the whole matrix had
run. This imports webadmin/server.py with the packages CI just installed
(ci-constraints.txt) and sends requests through FastAPI, Starlette and
every middleware -- the same path a browser takes -- so a broken
dependency set fails the quick job instead. Reads nothing of the live
game's; a route that needs one answers with its empty-state reply.
"""
from __future__ import annotations

import asyncio
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

# (path, the statuses that mean the stack worked)
REQUESTS = [
    ("/api/health", {200}),
    ("/", {200}),
    ("/api/changes", {200}),
    ("/no-such-page-web-smoke", {404}),
]


async def main_async() -> list[str]:
    try:
        import httpx2 as httpx
    except ImportError:
        import httpx
    from webadmin import server

    problems = []
    transport = httpx.ASGITransport(app=server.app)
    async with httpx.AsyncClient(transport=transport, base_url="http://smoke") as client:
        for path, ok in REQUESTS:
            started = time.perf_counter()
            try:
                response = await asyncio.wait_for(client.get(path), timeout=30)
            except Exception as exc:  # the whole point: any exception is the finding
                problems.append(f"GET {path}: {type(exc).__name__}: {exc}")
                continue
            took = time.perf_counter() - started
            print(f"GET {path} -> {response.status_code} ({took * 1000:.0f} ms)")
            if response.status_code not in ok:
                problems.append(f"GET {path}: {response.status_code}, wanted {sorted(ok)}: "
                                f"{response.text[:300]}")
    return problems


def main() -> int:
    import importlib.metadata as md
    for name in ("fastapi", "starlette", "pydantic", "uvicorn", "opentelemetry-api"):
        try:
            print(f"{name} {md.version(name)}")
        except md.PackageNotFoundError:
            print(f"{name} (not installed)")
    try:
        problems = asyncio.run(main_async())
    except Exception as exc:
        import traceback
        traceback.print_exc()
        problems = [f"the dashboard did not load: {type(exc).__name__}: {exc}"]
    for problem in problems:
        print(f"::error title=Dashboard request smoke::{problem}")
    print("web smoke: " + ("FAILED" if problems else "ok"))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
