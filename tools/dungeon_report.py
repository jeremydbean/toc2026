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

--autotune [--dry-run] [--root DIR] [--merc PATH]
          the nightly auto-balancer (phase 4; toc-dungeon-autotune.timer).
          Does nothing at all while area/dungeon_autotune.txt is not "on"
          (DUNGEON AUTOTUNE ON|OFF in the game; OFF by default). Otherwise
          it measures the runs played under the tuning in force (the
          version and the effective values' hash the game stamps on each
          run, so an edit that kept the version is not pooled) and moves
          only the keys in AUTOTUNE_LIMITS toward their targets: at most 5%
          a night, never outside those limits, and only for a measure with
          30 runs or more behind it that is outside its band. The result
          is checked by the game's own rules (merc --dungeon-tune-check)
          and written, atomically, to area/dungeon/tuning.live.dat only --
          never tuning.dat -- with a "# autotune-why" line a change, then
          an `autotune` row goes to log/dungeons.tsv. The game reloads it
          at its next tick and names each change on WIZINFO. --dry-run
          prints the proposal and writes nothing, switch or not. The
          commit is under the tuning writers' lock (an flock on
          area/dungeon, which the game takes for TUNE SAVE/RESET and
          AUTOTUNE ON/OFF): there the switch and tuning.live.dat are read
          again, and if the switch is no longer on or the file is not the
          one measured, nothing is written. Exit 0 (done, or nothing to
          do), 2 (refused by the game's check, the proposal or the tuning
          in force), 3 (cannot write), 4 (no
          game binary to check with), 5 (staff changed the switch or the
          tuning during the run: refused, logged result=conflict).

Players appear by serial only; nothing here names anyone.
"""
from __future__ import annotations

import argparse
import errno
import fcntl
import math
import os
import re
import statistics
import subprocess
import sys
import time
from collections import defaultdict
from pathlib import Path

HOST = "toc-oracle"
HOST_LOG = "/srv/toc/current/log"

# Targets (section 9's list).
LEVELS_A_RUN = (3.5, 5.0)
LEVELS_A_RUN_HARD = (4.4, 6.25)    # Hard's own cap, xp.cap.hard (Dec 6, 2026)


def levels_band(mode: str) -> tuple:
    """The levels a run a member should gain: Normal's band, Hard's, or
    Hard's with a Nightmare tier's most (xp.nightmare cap 1.3) on top."""
    if mode not in ("hard", "nightmare"):
        return LEVELS_A_RUN
    lo, hi = LEVELS_A_RUN_HARD
    return (lo, round(hi * 1.3, 2)) if mode == "nightmare" else (lo, hi)
HERO_XP = 9500
HERO_XP_SLACK = 0.15
DEATHS_A_RUN = 0.3
WIPE_SHARE = 0.15
DRIFT_LIMIT = 0.10
DRIFT_DAYS = 7
HERO_LEVEL = 51
# The trash drop table's quality weights (tuning.dat loot.trash).
TRASH_QUALITY = {0: 32, 1: 40, 2: 24.6, 3: 3, 4: 0.35, 5: 0.05}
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
            lo, hi = levels_band(r.get("mode", "normal"))
            if not lo <= m["levels"] <= hi:
                out.append(f"run {r['_run']}: member {m['serial']} gained {m['levels']:.2f} "
                           f"levels (target {lo}-{hi})")
    # Hero XP a run: the xp rows of members at hero levels, per run.
    for run, rows in runs.items():
        # gain_exp stops at 50 and at 54 + remorts. These characters are
        # ineligible for dungeon XP, so zero is the expected result.
        heroes = {m["serial"] for row in rows if row["_kind"] == "run"
                  for m in members(row.get("members", ""))
                  if m["level"] >= HERO_LEVEL and m["level"] != 50
                  and m["level"] < 54 + m["remorts"]}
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
    # Trash loot quality against loot.trash, three standard deviations --
    # Normal runs only: Hard and Nightmare multiply rare and up (loot.hard).
    counts = defaultdict(int)
    for rows in runs.values():
        if next((r["mode"] for r in rows if r.get("mode")), "normal") != "normal":
            continue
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


# ------------------------------------------------------------- autotune
# Phase 4 (wiki/dungeon-design.md, section 9, "A nightly auto-balancer").

AUTOTUNE_MIN_RUNS = 30      # runs under the tuning in force behind a measure
AUTOTUNE_STEP = 0.05        # at most 5% of a value a night
AUTOTUNE_SWITCH = "area/dungeon_autotune.txt"
AUTOTUNE_DEFAULTS = "area/dungeon/tuning.dat"
AUTOTUNE_OVERRIDES = "area/dungeon/tuning.live.dat"
AUTOTUNE_LOCK_WAIT = 30         # seconds for the tuning writers' lock (the game holds it ms)
AUTOTUNE_HOLD_WAIT = 300        # seconds a test's TOC_AUTOTUNE_HOLD may pause the commit
TUNE_MAX_TOKENS = 40            # dungeon_rules.h DTUNE_MAX_TOKENS
# The only fields it may move, and the absolute range each stays inside.
AUTOTUNE_LIMITS = {
    # Hard pays 1.25x Normal's levels and 1.4x its hero XP (Dec 6, 2026).
    ("xp.run.levels", "normal"): (3.5, 4.95), ("xp.run.levels", "hard"): (4.4, 6.2),
    ("xp.run.hero", "normal"): (6500, 11000), ("xp.run.hero", "hard"): (9100, 15400),
    ("role.hp", "trash"): (0.35, 1.2), ("role.hp", "boss"): (4, 8),
    ("role.dmg", "trash"): (0.7, 1.3), ("role.dmg", "mini"): (0.9, 1.7),
    ("role.dmg", "boss"): (1.0, 2.0),
    ("loot.trash", "rare"): (2, 4.5), ("loot.trash", "epic"): (0.3, 0.8),
    ("tier.mini", "rare"): (5, 11), ("tier.mini", "epic"): (1, 2.5),
    ("tier.mini", "legendary"): (0.1, 0.5),
    ("tier.boss", "rare"): (18, 34), ("tier.boss", "epic"): (3, 8),
    ("tier.boss", "legendary"): (2, 6),
}
BOSS_ROUNDS = (8, 30)
FLOOR_SECS = 90 * 60 / 4 * 0.6          # a floor's share of a run's usual hour
LOOT_A_RUN = {3: 1.4, 4: 0.28, 5: 0.07}  # rare, epic, legendary a member a run
COUNTED_ENDS = ("boss", "wipe", "empty", "limit")   # not staff CLOSE, not crash


def tuning_parse(text: str) -> tuple[str, dict[str, list[str]]]:
    """(version, key -> words) as dtune_parse reads it."""
    version, rows = "0", {}
    for line in text.splitlines():
        words = line.split("#", 1)[0].split()
        if len(words) < 2:
            continue
        if words[0] == "version":
            version = words[1]
        else:
            rows[words[0]] = words[1:]
    return version, rows


def tuning_read(path: Path) -> tuple[str, dict[str, list[str]]]:
    """(version, key -> words) as dtune_parse reads it; ({}, "0") if none."""
    if not path.exists():
        return "0", {}
    return tuning_parse(path.read_text(encoding="latin-1"))


# What strtod reads whole from a tuning word (letters, digits, "._-+").
STRTOD_WORD = re.compile(r"[+-]?(?:(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?"
                         r"|0[xX](?:[0-9a-fA-F]+\.?[0-9a-fA-F]*|\.[0-9a-fA-F]+)(?:[pP][+-]?\d+)?"
                         r"|(?i:inf|infinity|nan))")


def is_number(word: str) -> bool:
    """dungeon_rules.c's is_number_token: a word strtod reads whole."""
    return STRTOD_WORD.fullmatch(word) is not None


def named_fields(words: list[str]) -> list[tuple[str, list[str]]] | None:
    """A row of named fields as (name, values), or None when it is not one
    (a value first, a name with no number, a name twice): dtune_named_fields."""
    out: list[tuple[str, list[str]]] = []
    i = 0
    while i < len(words):
        name = words[i]
        if is_number(name) or any(n == name for n, _ in out):
            return None
        i += 1
        start = i
        while i < len(words) and is_number(words[i]):
            i += 1
        if i == start:
            return None
        out.append((name, words[start:i]))
    return out or None


def tuning_layer(defaults: dict[str, list[str]],
                 over_rows: dict[str, list[str]]) -> dict[str, list[str]]:
    """The overrides laid over the defaults as dtune_layer does: a key the
    defaults lack is dropped, a row replaces the default's whole, except an
    event.* row, laid field by field -- a field an older save's row lacks
    keeps the default's value (dtune_merge_fields)."""
    rows = dict(defaults)
    for key, words in over_rows.items():
        if key not in defaults:
            continue
        if key.startswith("event."):
            d, o = named_fields(defaults[key]), named_fields(words)
            if d is not None and o is not None:
                have = {name for name, _ in o}
                merged = list(words)
                for name, values in d:
                    if name not in have:
                        merged += [name, *values]
                if len(merged) <= TUNE_MAX_TOKENS:
                    rows[key] = merged
                    continue
        rows[key] = list(words)
    return rows


def tune_field(words: list[str], field: str) -> int | None:
    """The index of a named field's (first) value in a row's words."""
    for i in range(len(words) - 1):
        if words[i] == field:
            try:
                float(words[i + 1])
            except ValueError:
                return None
            return i + 1
    return None


def tune_number(x: float) -> str:
    return str(int(x)) if x == int(x) else f"{x:.3f}".rstrip("0").rstrip(".")


def ended_under(summary, dver: str, over: str) -> list[dict]:
    """The runs ended under these tuning.dat and tuning.live.dat versions."""
    return [r for r in ended(summary)
            if r.get("tuning", "").partition("/")[0] == dver
            and r.get("overrides", "").partition("/")[0] == over]


def autotune_measures(summary, runs, dver: str, over: str, effective: dict,
                      tune_hash: str | None = None) -> list[dict]:
    """Each measure: name, n, value, band, the factor that would bring it
    to target, and the fields it moves (empty: reported only). tune_hash,
    when given, is the effective tuning's hash as the game stamps it on a
    run (tuning=VERSION/HASH): only runs under exactly these values count."""
    # Nightmare runs (mode=nightmare tier=N) are harder on purpose: their
    # deaths, wipes and floor times must never ease the base rows.
    ends = [r for r in ended_under(summary, dver, over)
            if (tune_hash is None or r.get("tuning", "").partition("/")[2] == tune_hash)
            and r.get("reason") in COUNTED_ENDS
            and r.get("mode") != "nightmare"]
    out = [{"name": "runs under the tuning in force", "n": len(ends), "value": len(ends),
            "fields": []}]
    if not ends:
        return out
    boss = [r for r in ends if r.get("reason") == "boss"]
    out.append({"name": "clear rate", "n": len(ends), "value": len(boss) / len(ends),
                "fields": []})
    secs = sum(int(r.get("secs", "0") or 0) for r in ends)
    if secs > 0:
        out.append({"name": "quest points an hour", "n": len(ends), "fields": [],
                    "value": sum(int(r.get("qp", "0") or 0) for r in ends) * 3600 / secs})
        out.append({"name": "experience an hour", "n": len(ends), "fields": [],
                    "value": sum(int(r.get("xp", "0") or 0) for r in ends) * 3600 / secs})

    def aim(key, field, fallback):
        words = effective["defaults"].get(key, [])
        at = tune_field(words, field)
        return float(words[at]) if at is not None else fallback

    for mode in ("normal", "hard"):
        # Levels a run, below 50, finished runs.
        per = []
        for r in boss:
            if r.get("mode") != mode:
                continue
            gains = [m["levels"] for m in end_party(r.get("party", "")) if m["start"] < 50]
            if gains:
                per.append(statistics.mean(gains))
        if per:
            v, target = statistics.mean(per), aim("xp.run.levels", mode, 4.6)
            lo, hi = levels_band(mode)
            out.append({"name": f"levels a run ({mode})", "n": len(per), "value": v,
                        "band": (lo, hi), "factor": target / v if v > 0 else 1 + AUTOTUNE_STEP,
                        "fields": [("xp.run.levels", mode)]})
        # Hero XP a run, finished runs, from the run files.
        per = []
        for r in boss:
            rows = runs.get(r["_run"])
            if r.get("mode") != mode or rows is None:
                continue
            heroes = [m["serial"] for m in end_party(r.get("party", ""))
                      if m["start"] >= HERO_LEVEL]
            for serial in heroes:
                per.append(sum(int(x.get("xp", "0") or 0) for x in rows
                               if x["_kind"] == "xp" and x.get("member") == serial))
        if per:
            v, target = statistics.mean(per), aim("xp.run.hero", mode, HERO_XP)
            out.append({"name": f"hero XP a run ({mode})", "n": len(per), "value": v,
                        "band": (target * (1 - HERO_XP_SLACK), target * (1 + HERO_XP_SLACK)),
                        "factor": target / v if v > 0 else 1 + AUTOTUNE_STEP,
                        "fields": [("xp.run.hero", mode)]})
    # Deaths a run and wipes: only ever eased.
    deaths = sum(sum(1 for m in end_party(r.get("party", "")) if m["died"]) for r in ends)
    wipes = sum(1 for r in ends if r.get("reason") == "wipe")
    d, w = deaths / len(ends), wipes / len(ends)
    factor = 1.0
    if d > DEATHS_A_RUN:
        factor = min(factor, DEATHS_A_RUN / d)
    if w > WIPE_SHARE:
        factor = min(factor, WIPE_SHARE / w)
    out.append({"name": f"deaths a run (wipes {100 * w:.0f}%)", "n": len(ends), "value": d,
                "band": (0.0, DEATHS_A_RUN), "out": factor < 1.0,
                "target": f"at most {DEATHS_A_RUN} a run and {int(WIPE_SHARE * 100)}% wipes",
                "factor": factor,
                "fields": [("role.dmg", "trash"), ("role.dmg", "mini"), ("role.dmg", "boss")]})
    # Boss fight length: the boss's kill row's rounds= (when logged).
    rounds = [int(x["rounds"]) for r in boss for x in runs.get(r["_run"], [])
              if x["_kind"] == "kill" and x.get("role") == "boss"
              and x.get("rounds", "").isdigit()]
    if rounds:
        v = statistics.median(rounds)
        lo, hi = BOSS_ROUNDS
        out.append({"name": "boss fight rounds", "n": len(rounds), "value": v, "band": (lo, hi),
                    "factor": (hi if v > hi else lo) / v if v > 0 else 1.0,
                    "fields": [("role.hp", "boss")]})
    # Floor time against its share of the limit.
    floor_secs, counted = [], 0
    for r in ends:
        got = [int(x.get("secs", "0") or 0) for x in runs.get(r["_run"], [])
               if x["_kind"] == "floor" and int(x.get("secs", "0") or 0) > 0]
        if got:
            counted += 1
            floor_secs += got
    if floor_secs:
        v = statistics.median(floor_secs)
        lo, hi = 0.5 * FLOOR_SECS, 1.5 * FLOOR_SECS
        out.append({"name": "floor seconds", "n": counted, "value": v, "band": (lo, hi),
                    "factor": (hi if v > hi else lo) / v if v > 0 else 1.0,
                    "fields": [("role.hp", "trash")]})
    # Rare, epic and legendary drops a member a run (Normal runs with files).
    normal = [r for r in ends if r.get("mode") == "normal" and r["_run"] in runs]
    members_runs = sum(len(end_party(r.get("party", ""))) for r in normal)
    if normal and members_runs:
        for q, rate in LOOT_A_RUN.items():
            count = sum(1 for r in normal for x in runs[r["_run"]]
                        if x["_kind"] == "loot" and x.get("quality") == str(q))
            expected = rate * members_runs
            sd = math.sqrt(expected) or 1.0
            out.append({"name": f"{QUALITY_NAMES[q]} drops a member a run", "n": len(normal),
                        "value": count / members_runs,
                        "band": (rate - 3 * sd / members_runs, rate + 3 * sd / members_runs),
                        "factor": expected / count if count else 1 + AUTOTUNE_STEP,
                        "fields": [(k, QUALITY_NAMES[q]) for k in ("loot.trash", "tier.mini",
                                                                    "tier.boss")]})
    return out


def measure_out(m: dict) -> bool:
    if "out" in m:
        return m["out"]
    lo, hi = m["band"]
    return not lo <= m["value"] <= hi


def autotune_propose(measures, effective: dict) -> tuple[dict, list[str], list[str]]:
    """(key -> new words, reasons, notes) for the measures out of band."""
    rows = {k: list(v) for k, v in effective["rows"].items()}
    changed, reasons, notes = {}, [], []
    for m in measures:
        if not m.get("fields") or "band" not in m:
            continue
        lo, hi = m["band"]
        if not measure_out(m):
            continue
        if m["n"] < AUTOTUNE_MIN_RUNS:
            notes.append(f"{m['name']}: {m['value']:.3g} is outside its band but has only "
                         f"{m['n']} runs (needs {AUTOTUNE_MIN_RUNS}); left alone")
            continue
        factor = min(max(m["factor"], 1 - AUTOTUNE_STEP), 1 + AUTOTUNE_STEP)
        moves = []
        for key, field in m["fields"]:
            if (key, field) not in AUTOTUNE_LIMITS or key not in effective["defaults"]:
                continue
            words = rows.get(key)
            at = tune_field(words or [], field)
            if at is None:
                continue
            old = float(words[at])
            flo, fhi = AUTOTUNE_LIMITS[(key, field)]
            if old == 0:
                continue
            if not flo <= old <= fhi:
                notes.append(f"{key} {field} {words[at]} is outside the balancer's limits "
                             f"{tune_number(flo)}-{tune_number(fhi)}; left to staff")
                continue
            new = min(max(old * factor, flo), fhi)
            # Rounded toward the old value, so never past 5%.
            scale = 1 if key == "xp.run.hero" else 1000
            new = (math.floor(new * scale) if new > old else math.ceil(new * scale)) / scale
            if tune_number(new) == tune_number(old) or abs(new - old) > AUTOTUNE_STEP * old + 1e-9:
                continue
            moves.append(f"{field} {words[at]} -> {tune_number(new)}")
            words[at] = tune_number(new)
            changed[key] = words
        if moves:
            reasons.append(f"{m['fields'][0][0]} " + ", ".join(moves) +
                           f": {m['name']} {m['value']:.3g}, target "
                           + m.get("target", f"{tune_number(round(lo, 3))}-"
                                             f"{tune_number(round(hi, 3))}")
                           + f", over {m['n']} runs")
    return changed, reasons, notes


def autotune_text(over_version: str, over_rows: dict, changed: dict, reasons: list[str],
                  stamp: int) -> str:
    try:
        was = int(over_version)
    except ValueError:
        was = 0
    version = was + 1 if 0 < was < 2**31 - 2 else 1
    rows = dict(over_rows)
    rows.update(changed)
    lines = ["# The host's live overrides of tuning.dat (DUNGEON TUNE SAVE, or the auto-balancer).",
             "# Only the keys that differ; backed up by toc-state-sync, never",
             "# touched by a deploy. Promote a proven change to tuning.dat.",
             f"# autotune {stamp} ({time.strftime('%Y-%m-%d %H:%M', time.gmtime(stamp))} UTC), "
             f"from overrides version {over_version}"]
    lines += [f"# autotune-why {r}" for r in reasons]
    lines.append(f"version {version}")
    lines += [" ".join([k] + v) for k, v in rows.items()]
    return "\n".join(lines) + "\n"


def autotune_check(merc: Path, defaults: Path, text: str) -> tuple[bool, str]:
    """The game's own parser and validator (merc --dungeon-tune-check),
    reading the proposal on its standard input: nothing is written."""
    try:
        done = subprocess.run([str(merc), "--dungeon-tune-check", str(defaults), "/dev/stdin"],
                              input=text.encode("latin-1"), capture_output=True, timeout=60)
    except (OSError, subprocess.TimeoutExpired) as e:
        return False, f"the check could not run: {e}"
    said = (done.stdout + done.stderr).decode("latin-1", "replace").strip()
    return done.returncode == 0 and said.startswith("ok "), said


def autotune_log(root: Path, fields: str) -> None:
    row = f"{int(time.time())}\tautotune\trun=0\t{fields}\n"
    try:
        with open(root / "log" / "dungeons.tsv", "a", encoding="latin-1") as f:
            f.write(row[:2000])
    except OSError as e:
        print(f"autotune: could not log to log/dungeons.tsv: {e}", file=sys.stderr)


def switch_on(switch: Path) -> bool:
    """As the game reads it (dungeon_autotune.c, at_load): "on" first, alone."""
    try:
        text = switch.read_text(encoding="latin-1")
    except FileNotFoundError:
        text = ""
    return text.startswith("on") and text[2:3] in ("", " ", "\r", "\n")


def read_bytes_or_none(path: Path) -> bytes | None:
    try:
        return path.read_bytes()
    except FileNotFoundError:
        return None


def autotune_hold() -> None:
    """Tests only: TOC_AUTOTUNE_HOLD=<file> pauses here, past the check and
    before the commit, while <file> exists (<file>.waiting says it got
    here), so staff can act mid-run."""
    hold = os.environ.get("TOC_AUTOTUNE_HOLD")
    if not hold:
        return
    Path(hold + ".waiting").write_text("waiting\n")
    deadline = time.monotonic() + AUTOTUNE_HOLD_WAIT
    while os.path.exists(hold) and time.monotonic() < deadline:
        time.sleep(0.05)


def autotune_lock(folder: Path) -> tuple[int | None, str]:
    """The tuning writers' lock: an exclusive flock on area/dungeon, the one
    dungeon_tune_lock takes in the game. (fd, "") held; (None, "") when the
    file system has no flock (the re-check alone stands); (None, why) busy."""
    fd = os.open(folder, os.O_RDONLY)
    deadline = time.monotonic() + AUTOTUNE_LOCK_WAIT
    while True:
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            return fd, ""
        except OSError as e:
            if e.errno not in (errno.EWOULDBLOCK, errno.EAGAIN, errno.EINTR):
                os.close(fd)
                return None, ""
        if time.monotonic() >= deadline:
            os.close(fd)
            return None, f"the tuning lock on {folder} stayed busy {AUTOTUNE_LOCK_WAIT}s"
        time.sleep(0.05)


def autotune_commit(root: Path, live: Path, tmp: Path, measured: bytes | None) -> str:
    """tmp put in place of live under the lock, unless the switch is no
    longer on or live is not the file measured: "" done, else the conflict.
    An OSError from the rename goes to the caller."""
    try:
        fd, busy = autotune_lock(live.parent)
    except OSError as e:
        return f"cannot take the tuning lock: {e}"
    if busy:
        return busy
    try:
        if not switch_on(root / AUTOTUNE_SWITCH):
            return "DUNGEON AUTOTUNE was turned OFF while this run measured and checked"
        if read_bytes_or_none(live) != measured:
            return ("tuning.live.dat changed while this run measured and checked "
                    "(a staff TUNE SAVE or RESET); it is kept")
        os.replace(tmp, live)
        return ""
    finally:
        if fd is not None:
            os.close(fd)


def cmd_autotune(args) -> int:
    root = Path(args.root)
    switch = root / AUTOTUNE_SWITCH
    on = switch_on(switch)
    if not on and not args.dry_run:
        print("The dungeon auto-balancer is OFF (DUNGEON AUTOTUNE ON in the game); nothing done.")
        return 0
    defaults_path, live = root / AUTOTUNE_DEFAULTS, root / AUTOTUNE_OVERRIDES
    merc = Path(args.merc) if args.merc else root / "merc"
    if not (merc.is_file() and os.access(merc, os.X_OK)):
        print(f"autotune: no game binary at {merc} to check a change with; nothing done.",
              file=sys.stderr)
        return 4
    if not args.dry_run and not (os.access(live.parent, os.W_OK)
                                 and (not live.exists() or os.access(live, os.W_OK))):
        print(f"autotune: cannot write {live}; nothing done.", file=sys.stderr)
        return 3
    dver, defaults = tuning_read(defaults_path)
    # The very bytes measured: the commit refuses if the file is not these.
    measured = read_bytes_or_none(live)
    over, over_rows = tuning_parse((measured or b"").decode("latin-1"))
    effective = {"defaults": defaults, "rows": tuning_layer(defaults, over_rows)}
    # The runs measured are the ones under exactly the values in force. The
    # game stamps each run with its effective tuning's hash, and its own
    # check gives that hash for these files. A version alone is not enough:
    # values changed in tuning.dat without a version bump (d9a21d0f6, Dec 4,
    # 2026, version 16 before and after) pooled runs before and after the
    # change (review, Dec 4, 2026). With no runs under these versions there
    # is nothing to tell apart, and the check is not run.
    summary = read_summary(root / "log" / "dungeons.tsv")
    runs = read_runs(root / "log" / "dungeons")
    tune_hash = None
    if ended_under(summary, dver, over):
        ok, said = autotune_check(merc, defaults_path, (measured or b"").decode("latin-1"))
        if not ok:
            print(f"autotune: the game's check refused the tuning in force: {said}",
                  file=sys.stderr)
            if not args.dry_run:
                autotune_log(root, f"result=refused why={said.replace(chr(9), ' ')[:300]}")
            return 2
        tune_hash = said.splitlines()[0].split()[2]
    measures = autotune_measures(summary, runs, dver, over, effective, tune_hash)
    print(f"Dungeon auto-balancer: {'ON' if on else 'OFF'}{' (dry run)' if args.dry_run else ''}; "
          f"tuning.dat version {dver}, tuning.live.dat version {over}.")
    for m in measures:
        where = "" if "band" not in m else (" (OUT of band)" if measure_out(m) else " (in band)")
        print(f"  {m['name']:44} {m['value']:10.3f}  over {m['n']} runs{where}")
    changed, reasons, notes = autotune_propose(measures, effective)
    for n in notes:
        print("  note:", n)
    if not changed:
        print("Nothing to move: every measure is in its band or has too few runs.")
        if not args.dry_run:
            autotune_log(root, f"result=hold runs={measures[0]['n']} overrides={over}")
        return 0
    stamp = int(time.time())
    text = autotune_text(over, over_rows, changed, reasons, stamp)
    for r in reasons:
        print("  move:", r)
    ok, said = autotune_check(merc, defaults_path, text)
    if not ok:
        print(f"autotune: the game's check refused the proposal: {said}", file=sys.stderr)
        if not args.dry_run:
            autotune_log(root, f"result=refused why={said.replace(chr(9), ' ')[:300]}")
        return 2
    if args.dry_run:
        print("Dry run: tuning.live.dat would be --\n" + text, end="")
        return 0
    autotune_hold()
    tmp = live.with_name(live.name + ".autotune.tmp")
    try:
        with open(tmp, "w", encoding="latin-1") as f:
            f.write(text)
            f.flush()
            os.fsync(f.fileno())
        conflict = autotune_commit(root, live, tmp, measured)
    except OSError as e:
        try:
            tmp.unlink()
        except OSError:
            pass
        print(f"autotune: cannot write {live}: {e}; nothing done.", file=sys.stderr)
        return 3
    if conflict:
        try:
            tmp.unlink()
        except OSError:
            pass
        print(f"autotune: refused, nothing written: {conflict}.", file=sys.stderr)
        autotune_log(root, f"result=conflict stamp={stamp} overrides={over} "
                           f"keys={','.join(changed)} why={conflict}")
        return 5
    new_version = text.split("\nversion ", 1)[1].split("\n", 1)[0]
    autotune_log(root, f"result=changed stamp={stamp} overrides={over}>{new_version} "
                       f"keys={','.join(changed)} why=" + " | ".join(reasons))
    print(f"Wrote {live} version {new_version}; the game loads it at its next tick.")
    return 0


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--dir", default="dungeon-logs",
                        help="holds dungeons.tsv and dungeons/ (the game's log/ works)")
    parser.add_argument("--autotune", action="store_true",
                        help="the nightly auto-balancer (phase 4): see the module notes")
    parser.add_argument("--dry-run", action="store_true",
                        help="with --autotune: print the proposal, write nothing")
    parser.add_argument("--root", default=str(Path(__file__).resolve().parents[1]),
                        help="with --autotune: the game's tree (area/ and log/)")
    parser.add_argument("--merc", default=None,
                        help="with --autotune: the game binary that checks (ROOT/merc)")
    sub = parser.add_subparsers(dest="command")
    sub.add_parser("fetch")
    sub.add_parser("summary")
    fl = sub.add_parser("flags")
    fl.add_argument("--strict", action="store_true", help="exit 1 when anything is flagged")
    sub.add_parser("drift")
    sub.add_parser("scaling")
    one = sub.add_parser("run")
    one.add_argument("number", type=int)
    args = parser.parse_args(argv)
    if args.autotune:
        return cmd_autotune(args)
    if args.command is None:
        parser.error("a command, or --autotune")
    folder = Path(args.dir)
    if args.command == "fetch":
        return cmd_fetch(args, [], {})
    summary = read_summary(folder / "dungeons.tsv")
    runs = read_runs(folder / "dungeons")
    return {"summary": cmd_summary, "flags": cmd_flags, "drift": cmd_drift,
            "scaling": cmd_scaling, "run": cmd_run}[args.command](args, summary, runs)


if __name__ == "__main__":
    sys.exit(main())
