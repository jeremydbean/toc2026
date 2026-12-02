#!/usr/bin/env python3
"""The dungeons' logs, read after a session (wiki/dungeon-design.md,
section 9; AGENTS.md, "Dungeons: wave B compare, scaling, logging").

Two inputs, both in --dir (default ./dungeon-logs, or the game's log/):
  dungeons.tsv          the public summary: start/end rows a run, tuning
                        rows, and a `gear` row of everyone online every 30
                        minutes (serial, level, class, gear score, the
                        dungeon items' share in thousandths)
  dungeons/*.tsv        the host-only run files: `epoch_ms kind key=value`
                        rows (run, floor-gen, kill, death, loot, gem, xp,
                        qp, xp-cut, floor, shrine, end, ...)

Commands:
  fetch     copy both from the host over ssh (toc-oracle) into --dir
  summary   a line a run, then totals by level band, theme, mode, party
            size and tuning version
  flags     what is outside its target (levels a run, hero XP, deaths and
            wipes, loot quality rates, floor times)
  drift     dungeon-equipped characters' gear score against characters of
            the same level band and class who never ran one; over 10% for
            a band, held for a week, is flagged (section 4)
  scaling   deaths and floor times by the party's gear factor g, to show
            whether +40% HP / +25% damage is right
  run N     one run's file summed up

Players appear by serial only; nothing here names anyone.
"""
from __future__ import annotations

import argparse
import math
import statistics
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

HOST = "toc-oracle"
HOST_LOG = "/srv/toc/current/log"

# Targets (section 9's list).
LEVELS_A_RUN = (3.5, 5.0)
HERO_XP = 7250
HERO_XP_SLACK = 0.15
DEATHS_A_RUN = 0.3
WIPE_SHARE = 0.15
DRIFT_LIMIT = 0.10
DRIFT_DAYS = 7
HERO_LEVEL = 51
# The trash drop table's quality weights (tuning.dat loot.trash).
TRASH_QUALITY = {0: 40, 1: 35, 2: 21.5, 3: 3, 4: 0.5, 5: 0}
QUALITY_NAMES = ["junk", "common", "magic", "rare", "epic", "legendary"]


# ------------------------------------------------------------------ reading

def parse_fields(text: str) -> dict:
    """key=value words; `name=` takes the rest of the row."""
    out = {}
    if "name=" in text:
        head, _, name = text.partition("name=")
        if head == "" or head.endswith(" "):
            out["name"] = name
            text = head
    for word in text.split():
        key, eq, value = word.partition("=")
        if eq:
            out[key] = value
    return out


def read_summary(path: Path) -> list[dict]:
    rows = []
    if not path.exists():
        return rows
    for line in path.read_text(encoding="latin-1").splitlines():
        parts = line.split("\t")
        if len(parts) < 4:
            continue
        row = parse_fields(parts[3])
        row["_time"] = int(parts[0]) if parts[0].isdigit() else 0
        row["_kind"] = parts[1]
        row["_run"] = parts[2].partition("=")[2]
        rows.append(row)
    return rows


def read_runs(folder: Path) -> dict[str, list[dict]]:
    """Run number -> its rows, from <yyyymmdd>-<run>.tsv (test/ left out)."""
    runs: dict[str, list[dict]] = {}
    if not folder.is_dir():
        return runs
    for path in sorted(folder.glob("*.tsv")):
        run = path.stem.partition("-")[2]
        rows = []
        for line in path.read_text(encoding="latin-1").splitlines():
            parts = line.split("\t", 2)
            if len(parts) < 3:
                continue
            row = parse_fields(parts[2])
            row["_ms"] = int(parts[0]) if parts[0].lstrip("-").isdigit() else 0
            row["_kind"] = parts[1]
            rows.append(row)
        runs[run] = rows
    return runs


def members(text: str) -> list[dict]:
    """serial:level:class:remorts:dpr:toughness:score:median:best:g, comma
    separated (dungeon_gear_fields)."""
    out = []
    for one in (text or "").split(","):
        bits = one.split(":")
        if len(bits) < 10:
            continue
        try:
            out.append({"serial": bits[0], "level": int(bits[1]), "class": bits[2],
                        "remorts": int(bits[3]), "dpr": float(bits[4]),
                        "tough": float(bits[5]), "score": float(bits[6]),
                        "median": float(bits[7]), "best": float(bits[8]),
                        "g": float(bits[9])})
        except ValueError:
            continue
    return out


def end_party(text: str) -> list[dict]:
    """The end row's party: serial:class:start>now:+levels[:died]."""
    out = []
    for one in (text or "").split(","):
        bits = one.split(":")
        if len(bits) < 4:
            continue
        start, _, now = bits[2].partition(">")
        try:
            out.append({"serial": bits[0], "class": bits[1], "start": int(start),
                        "now": int(now or start), "levels": float(bits[3]),
                        "died": "died" in bits[4:]})
        except ValueError:
            continue
    return out


def band(level: int) -> str:
    low = (max(1, level) - 1) // 5 * 5 + 1
    return f"{low}-{low + 4}"


# --------------------------------------------------------------- reports

def ended(summary: list[dict]) -> list[dict]:
    return [r for r in summary if r["_kind"] == "end"]


def cmd_summary(args, summary, runs) -> int:
    ends = ended(summary)
    if not ends:
        print("No finished runs.")
        return 0
    print(f"{'run':>6} {'reason':7} {'lvl':>3} {'floors':6} {'min':>5} {'party':>5} "
          f"{'levels':>6} {'xp':>8} {'qp':>5} deaths")
    groups: dict[tuple, list] = defaultdict(list)
    for r in ends:
        party = end_party(r.get("party", ""))
        deaths = sum(1 for m in party if m["died"])
        level = int(r.get("level", "0") or 0)
        mean_levels = statistics.mean([m["levels"] for m in party]) if party else 0.0
        mins = int(r.get("secs", "0") or 0) / 60
        print(f"{r['_run']:>6} {r.get('reason', '?'):7} {level:>3} {r.get('floors', '?'):6} "
              f"{mins:5.1f} {len(party):>5} {mean_levels:6.2f} {r.get('xp', '0'):>8} "
              f"{r.get('qp', '0'):>5} {deaths}")
        for key in (("band", band(level)), ("theme", r.get("theme", "?")),
                    ("mode", r.get("mode", "?")), ("party", str(len(party))),
                    ("tuning", r.get("tuning", "?").partition("/")[0])):
            groups[key].append((mean_levels, deaths, mins, r.get("reason")))
    print()
    print(f"{'by':8} {'value':10} {'runs':>5} {'levels':>6} {'deaths':>6} {'min':>6} wipes")
    for (what, value), rows in sorted(groups.items()):
        print(f"{what:8} {value:10} {len(rows):>5} "
              f"{statistics.mean(r[0] for r in rows):6.2f} "
              f"{statistics.mean(r[1] for r in rows):6.2f} "
              f"{statistics.mean(r[2] for r in rows):6.1f} "
              f"{sum(1 for r in rows if r[3] == 'wipe')}")
    return 0


def flags(summary, runs) -> list[str]:
    out = []
    ends = ended(summary)
    done = [r for r in ends if r.get("reason") == "boss"]
    for r in done:
        for m in end_party(r.get("party", "")):
            if m["start"] >= HERO_LEVEL or m["start"] == 50:
                continue
            lo, hi = LEVELS_A_RUN
            if not lo <= m["levels"] <= hi:
                out.append(f"run {r['_run']}: member {m['serial']} gained {m['levels']:.2f} "
                           f"levels (target {lo}-{hi})")
    # Hero XP a run: the xp rows of members at hero levels, per run.
    for run, rows in runs.items():
        heroes = {m["serial"] for row in rows if row["_kind"] == "run"
                  for m in members(row.get("members", "")) if m["level"] >= HERO_LEVEL}
        if not heroes or not any(r["_kind"] == "end" and r.get("reason") == "boss"
                                 for r in rows):
            continue
        for serial in heroes:
            xp = sum(int(r.get("xp", "0")) for r in rows
                     if r["_kind"] == "xp" and r.get("member") == serial)
            if abs(xp - HERO_XP) > HERO_XP * HERO_XP_SLACK:
                out.append(f"run {run}: hero {serial} earned {xp} XP (target {HERO_XP} "
                           f"+/-{int(HERO_XP_SLACK * 100)}%)")
    if ends:
        deaths = sum(sum(1 for m in end_party(r.get("party", "")) if m["died"]) for r in ends)
        if deaths / len(ends) > DEATHS_A_RUN:
            out.append(f"{deaths / len(ends):.2f} deaths a run (target at most {DEATHS_A_RUN})")
        wipes = sum(1 for r in ends if r.get("reason") == "wipe")
        if wipes / len(ends) > WIPE_SHARE:
            out.append(f"wipes {100 * wipes / len(ends):.0f}% of runs (target at most "
                       f"{int(WIPE_SHARE * 100)}%)")
    # Trash loot quality against loot.trash, three standard deviations.
    counts = defaultdict(int)
    for rows in runs.values():
        for r in rows:
            if r["_kind"] == "loot" and r.get("source") == "trash":
                counts[int(r.get("quality", "-1"))] += 1
    total = sum(counts.values())
    weight = sum(TRASH_QUALITY.values())
    if total >= 30:
        for q, w in TRASH_QUALITY.items():
            p = w / weight
            sd = math.sqrt(total * p * (1 - p)) or 1.0
            if abs(counts[q] - total * p) > 3 * sd:
                out.append(f"trash {QUALITY_NAMES[q]} drops {counts[q]}/{total} "
                           f"(expected {total * p:.1f})")
    # Floor time against its share of the limit (0.5-1.5x).
    for run, rows in runs.items():
        floors = [r for r in rows if r["_kind"] == "floor"]
        start = next((r for r in rows if r["_kind"] == "run"), None)
        if start is None or not floors:
            continue
        target = 90 * 60 / 4 * 0.6     # a floor's share of a run's usual hour
        for f in floors:
            secs = int(f.get("secs", "0") or 0)
            if secs and not 0.5 * target <= secs <= 1.5 * target:
                out.append(f"run {run}: floor {f.get('floor')} took {secs // 60} min "
                           f"(target {int(0.5 * target) // 60}-{int(1.5 * target) // 60})")
    return out


def cmd_flags(args, summary, runs) -> int:
    found = flags(summary, runs)
    for line in found:
        print("FLAG", line)
    if not found:
        print("Nothing outside its target.")
    return 1 if found and args.strict else 0


def drift(summary) -> dict:
    """(band, class) -> {"dungeon": mean, "world": mean, "drift": x, "days": [..]}."""
    runners = set()
    for r in summary:
        if r["_kind"] in ("start", "end"):
            for m in end_party(r.get("party", "")):
                runners.add(m["serial"])
    by_day: dict[tuple, dict[int, dict[str, list]]] = defaultdict(
        lambda: defaultdict(lambda: {"dungeon": [], "world": []}))
    for r in summary:
        if r["_kind"] != "gear":
            continue
        ms = members(r.get("member", ""))
        if not ms:
            continue
        m = ms[0]
        share = int(r.get("share", "0") or 0)
        side = "dungeon" if share > 0 else "world" if m["serial"] not in runners else None
        if side is None:
            continue
        by_day[(band(m["level"]), m["class"])][r["_time"] // 86400][side].append(m["score"])
    out = {}
    for key, days in by_day.items():
        d = [s for day in days.values() for s in day["dungeon"]]
        w = [s for day in days.values() for s in day["world"]]
        if not d or not w:
            continue
        daily = []
        for day in sorted(days):
            dd, ww = days[day]["dungeon"], days[day]["world"]
            if dd and ww and statistics.mean(ww) > 0:
                daily.append(statistics.mean(dd) / statistics.mean(ww) - 1)
        mean_w = statistics.mean(w)
        out[key] = {"dungeon": statistics.mean(d), "world": mean_w,
                    "drift": statistics.mean(d) / mean_w - 1 if mean_w > 0 else 0.0,
                    "days": daily, "n": (len(d), len(w))}
    return out


def cmd_drift(args, summary, runs) -> int:
    table = drift(summary)
    if not table:
        print("No gear rows with both dungeon-equipped and other characters yet.")
        return 0
    print(f"{'band':7} {'class':12} {'dungeon':>8} {'world':>8} {'drift':>7} {'n':>9} held")
    flagged = 0
    for (b, cls), v in sorted(table.items()):
        held = len(v["days"]) >= DRIFT_DAYS and all(x > DRIFT_LIMIT for x in v["days"][-DRIFT_DAYS:])
        flagged += held
        print(f"{b:7} {cls:12} {v['dungeon']:8.1f} {v['world']:8.1f} {100 * v['drift']:6.1f}% "
              f"{v['n'][0]:>4}/{v['n'][1]:<4} {'FLAG' if held else ('over' if v['drift'] > DRIFT_LIMIT else '')}")
    if flagged:
        print(f"{flagged} band(s) over {int(DRIFT_LIMIT * 100)}% for {DRIFT_DAYS} days: first "
              "lower the rare and epic shares (ceiling), then loot.level_offset.")
    return 0


def cmd_scaling(args, summary, runs) -> int:
    buckets: dict[str, dict] = defaultdict(lambda: {"floors": 0, "deaths": 0, "secs": []})
    for run, rows in runs.items():
        g_of_floor = {}
        for r in rows:
            if r["_kind"] == "floor-gen":
                g_of_floor[r.get("floor")] = float(r.get("g", r.get("gear", "0")) or 0)
        for r in rows:
            if r["_kind"] == "floor" and r.get("floor") in g_of_floor:
                b = buckets[f"{min(int(g_of_floor[r['floor']] * 5), 4) * 0.2:.1f}"]
                b["floors"] += 1
                b["secs"].append(int(r.get("secs", "0") or 0))
            elif r["_kind"] == "death" and r.get("floor") in g_of_floor:
                buckets[f"{min(int(g_of_floor[r['floor']] * 5), 4) * 0.2:.1f}"]["deaths"] += 1
    if not buckets:
        print("No floors with a gear factor yet.")
        return 0
    print(f"{'g from':>6} {'floors':>6} {'deaths':>6} {'a floor':>7} {'median min':>10}")
    for key in sorted(buckets):
        b = buckets[key]
        med = statistics.median(b["secs"]) / 60 if b["secs"] else 0.0
        print(f"{key:>6} {b['floors']:>6} {b['deaths']:>6} "
              f"{b['deaths'] / b['floors'] if b['floors'] else 0:7.2f} {med:10.1f}")
    return 0


def cmd_run(args, summary, runs) -> int:
    rows = runs.get(str(args.number))
    if rows is None:
        print(f"No file for run {args.number}.")
        return 1
    kinds = defaultdict(int)
    for r in rows:
        kinds[r["_kind"]] += 1
    print(f"Run {args.number}: " + ", ".join(f"{k} {n}" for k, n in sorted(kinds.items())))
    for r in rows:
        if r["_kind"] in ("run", "end"):
            shown = {k: v for k, v in r.items() if not k.startswith("_")}
            print(f"  {r['_kind']}: " + " ".join(f"{k}={v}" for k, v in shown.items()))
    xp = sum(int(r.get("xp", "0")) for r in rows if r["_kind"] == "xp")
    qp = sum(int(r.get("qp", "0")) for r in rows if r["_kind"] == "qp")
    print(f"  experience {xp}, quest points {qp}")
    return 0


def cmd_fetch(args, summary, runs) -> int:
    dest = Path(args.dir)
    dest.mkdir(parents=True, exist_ok=True)
    for src, to in ((f"{HOST}:{HOST_LOG}/dungeons.tsv", str(dest / "dungeons.tsv")),
                    (f"{HOST}:{HOST_LOG}/dungeons/", str(dest / "dungeons") + "/")):
        code = subprocess.call(["rsync", "-az", "--exclude", "test/", src, to])
        if code != 0:
            print(f"rsync {src} failed ({code})", file=sys.stderr)
            return code
    print(f"Fetched into {dest}.")
    return 0


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--dir", default="dungeon-logs",
                        help="holds dungeons.tsv and dungeons/ (the game's log/ works)")
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("fetch")
    sub.add_parser("summary")
    fl = sub.add_parser("flags")
    fl.add_argument("--strict", action="store_true", help="exit 1 when anything is flagged")
    sub.add_parser("drift")
    sub.add_parser("scaling")
    one = sub.add_parser("run")
    one.add_argument("number", type=int)
    args = parser.parse_args(argv)
    folder = Path(args.dir)
    if args.command == "fetch":
        return cmd_fetch(args, [], {})
    summary = read_summary(folder / "dungeons.tsv")
    runs = read_runs(folder / "dungeons")
    return {"summary": cmd_summary, "flags": cmd_flags, "drift": cmd_drift,
            "scaling": cmd_scaling, "run": cmd_run}[args.command](args, summary, runs)


if __name__ == "__main__":
    sys.exit(main())
