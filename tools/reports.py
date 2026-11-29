#!/usr/bin/env python3
"""Read, investigate and answer players' BUG, TYPO and IDEA reports.

Owner, 2026-11-29: "dramatically improve the notes/bugs/etc reports for
you so you can both read them and fix them and reply to them right from
this". Everything is read from the synced state on GitHub (log/play.tsv,
area/notes.txt, player/), so it works from any checkout after a fetch.

    tools/reports.py list [--all] [--days N]   reports, unanswered first
    tools/reports.py show <id>                 one report with its context:
                                               the character, the room,
                                               the commands before it and
                                               what the game said back
    tools/reports.py reply <id> "short answer" [--now]
        Adds the answer to area/bug_replies.dat; commit it with the fix and
        it is posted to the player as a note when the fix goes live (the
        boot after the deploy, src/bugreply.c). --now also sends it on the
        live game at once, through the admin queue (ssh toc-oracle), under
        the same id, so the boot after the deploy does not post it twice.
    tools/reports.py backlog                   report lines in the report
                                               files, older than the journal

Keep answers short and plain: what was wrong, what changed, what to do
now. A few sentences.

A report's id is <yyyymmdd>-<hhmmss>-<player>-<kind> (UTC), e.g.
20261129-032826-ravagger-bug. Replies written before this tool had ids of
their own; a reply note to the player after the report is shown as
"answered?" with its id, for a look.
"""
from __future__ import annotations

import argparse
import datetime as dt
import re
import shlex
import time
import subprocess
import sys
import textwrap
from dataclasses import dataclass
from pathlib import Path

import os

ROOT = Path(os.environ.get("TOC_REPORTS_ROOT") or Path(__file__).resolve().parents[1])
REPLIES = ROOT / "area" / "bug_replies.dat"
# The live host, and the tests' stand-ins for it.
SSH = os.environ.get("TOC_REPORTS_SSH", "ssh")
HOST = os.environ.get("TOC_REPORTS_HOST", "toc-oracle")
QUEUE = os.environ.get("TOC_REPORTS_QUEUE", "/srv/toc/current/area/webadmin.queue")
LIVE_LOG = os.environ.get("TOC_REPORTS_LIVE_LOG", "/srv/toc/current/log/toc.log")
POLLS = int(os.environ.get("TOC_REPORTS_POLLS", "10"))
SHORT = 400          # characters: past this, --long is needed
CLASSES = ["mage", "cleric", "thief", "warrior", "monk", "necromancer"]


def git_show(ref: str, path: str) -> str:
    out = subprocess.run(["git", "-C", str(ROOT), "show", f"{ref}:{path}"],
                         capture_output=True)
    return out.stdout.decode("latin-1") if out.returncode == 0 else ""


def git_files(ref: str, prefix: str) -> list[str]:
    out = subprocess.run(["git", "-C", str(ROOT), "ls-tree", "--name-only", ref, prefix],
                         capture_output=True, text=True)
    return out.stdout.split()


def utc(ts: int) -> dt.datetime:
    return dt.datetime.fromtimestamp(ts, dt.timezone.utc)


@dataclass
class Report:
    ts: int
    player: str
    level: str
    room: str
    area: str
    kind: str
    text: str
    state: str
    last: str

    @property
    def id(self) -> str:
        return f"{utc(self.ts):%Y%m%d-%H%M%S}-{self.player.lower()}-{self.kind}"


def reports(ref: str) -> list[Report]:
    found = []
    for line in git_show(ref, "log/play.tsv").splitlines():
        f = line.split("\t")
        if len(f) >= 8 and f[1] == "report" and f[0].isdigit():
            f += [""] * (10 - len(f))
            found.append(Report(int(f[0]), f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9]))
    return sorted(found, key=lambda r: r.ts)


def reply_notes(ref: str) -> list[tuple[str, int, str]]:
    """(player, stamp, id) for every "Re: your report" note on the board."""
    found = []
    for block in git_show(ref, "area/notes.txt").split("\nSender"):
        to = re.search(r"^To\s+(.+?)~", block, re.M)
        stamp = re.search(r"^Stamp\s+(\d+)", block, re.M)
        subj = re.search(r"^Subject Re: your report \[([^\]]+)\]~", block, re.M)
        if to and stamp and subj:
            found.append((to.group(1).strip().lower(), int(stamp.group(1)), subj.group(1)))
    return found


def answered(ref: str) -> dict[str, str]:
    """id -> where its answer is: posted (a note on the board, synced) or
    pending (in area/bug_replies.dat here, not yet live)."""
    done = {}
    for _, _, rid in reply_notes(ref):
        done[rid] = "posted"
    if REPLIES.exists():
        for m in re.finditer(r"^@ (\S+) ", REPLIES.read_text(encoding="latin-1"), re.M):
            done.setdefault(m.group(1), "pending (ships with the next deploy)")
    return done


def status_of(r: Report, done: dict[str, str], notes: list[tuple[str, int, str]]) -> str:
    if r.id in done:
        return "answered: " + done[r.id]
    later = [rid for who, stamp, rid in notes
             if who == r.player.lower() and r.ts <= stamp <= r.ts + 30 * 86400]
    if later:
        return "answered? a reply to them since: " + ", ".join(later)
    return "UNANSWERED"


def find(ref: str, rid: str) -> Report:
    for r in reports(ref):
        if r.id == rid:
            return r
    sys.exit(f"no report {rid}; tools/reports.py list --all shows the ids")


def character(ref: str, name: str) -> str:
    text = git_show(ref, f"player/{name}")
    if not text:
        return "(no player file on GitHub)"
    want = {}
    for key in ("Levl", "Cla", "Gui", "Race", "Trai", "Prac", "Plyd"):
        m = re.search(rf"^{key}\s+(.+?)~?$", text, re.M)
        if m:
            want[key] = m.group(1).strip()
    cls = want.get("Cla", "?")
    if cls.isdigit() and int(cls) < len(CLASSES):
        cls = CLASSES[int(cls)]
    hours = int(want.get("Plyd", "0")) // 3600 if want.get("Plyd", "0").isdigit() else "?"
    return (f"level {want.get('Levl', '?')} {want.get('Race', '?')} {cls} (guild {want.get('Gui', '?')}), "
            f"{want.get('Trai', '0')} trains, {want.get('Prac', '0')} practices, {hours} h played")


def room_name(ref: str, area: str, vnum: str) -> str:
    text = git_show(ref, f"area/{area}") if area.endswith(".are") else ""
    m = re.search(rf"^#{re.escape(vnum)}\n([^~\n]*)~", text, re.M)
    return m.group(1).strip() if m else "?"


def cmd_list(args) -> None:
    done = answered(args.ref)
    notes = reply_notes(args.ref)
    since = dt.datetime.now(dt.timezone.utc) - dt.timedelta(days=args.days)
    rows = [(r, status_of(r, done, notes)) for r in reports(args.ref)
            if utc(r.ts) >= since and r.text.strip()]
    if not args.all:
        rows = [(r, st) for r, st in rows if st == "UNANSWERED"]
    if not rows:
        print("No unanswered reports." if not args.all else "No reports in that window.")
        return
    rows.sort(key=lambda x: (x[1] != "UNANSWERED", -x[0].ts))
    for r, status in rows:
        print(f"{r.id}  [{status}]  L{r.level} in {r.area} {r.room}")
        print(textwrap.indent(textwrap.fill(r.text, 76), "    "))


def cmd_show(args) -> None:
    r = find(args.ref, args.id)
    done = answered(args.ref)
    print(f"{r.id}: {r.kind.upper()} from {r.player}, {utc(r.ts):%Y-%m-%d %H:%M} UTC")
    print(f"  status: {status_of(r, done, reply_notes(args.ref))}")
    print(f"  said:   {r.text}")
    print(f"  who:    {character(args.ref, r.player)}")
    print(f"  where:  room {r.room} ({room_name(args.ref, r.area, r.room)}, {r.area}); {r.state}")
    print(f"  last commands (oldest first): {r.last}")
    print("  the journal around it (command -> what the game said):")
    for line in git_show(args.ref, "log/play.tsv").splitlines():
        f = line.split("\t")
        if len(f) < 13 or not f[0].isdigit() or f[2] != r.player or f[1] != "cmd":
            continue
        ts = int(f[0])
        if r.ts - args.minutes * 60 <= ts <= r.ts + 120:
            said = f[12].replace(" // ", " / ")
            print(f"    {utc(ts):%H:%M:%S} [{f[4]}] {f[10]} {f[11]}".rstrip()
                  + f"  ->  {said[:160]}")


def wrap_reply(text: str) -> str:
    return "\n".join(textwrap.fill(p.strip(), 72) for p in text.split("\n\n") if p.strip())


# Appends stdin to the queue file named by its one argument, under the lock
# the game reads it with.
QUEUE_SCRIPT = ("import fcntl,sys\n"
                "f=open(sys.argv[1],'a',encoding='latin-1')\n"
                "fcntl.lockf(f.fileno(),fcntl.LOCK_EX)\n"
                "f.write(sys.stdin.read())\n")


def remote(*argv: str) -> list[str]:
    """ssh runs its command through the remote user's shell, joined with
    spaces and never quoted: separate arguments were split again there, and
    the multi-line script broke the shell's syntax (review, 2026-11-29).
    One string, each word quoted for that shell."""
    return [SSH, HOST, shlex.join(argv)]


def queue_now(rid: str, player: str, text: str) -> None:
    # The reply goes on stdin, never on a command line.
    line = f"reply|{rid}|{player}|{' '.join(text.split())}\n"
    done = subprocess.run(remote("sudo", "-u", "toc", "python3", "-c", QUEUE_SCRIPT, QUEUE),
                          input=line, text=True, capture_output=True)
    if done.returncode != 0:
        sys.exit("could not reach the live game's queue: " + done.stderr.strip()[-200:])
    for attempt in range(POLLS):
        out = subprocess.run(remote("sudo", "grep", "-F", "--", f"'{rid}'", LIVE_LOG),
                             capture_output=True, text=True).stdout.strip().splitlines()
        if out:
            print("live game:", out[-1].split(" :: ", 1)[-1])
            return
        if attempt + 1 < POLLS:
            time.sleep(2)
    print("queued; the game has not logged it yet (is it running?)")


def cmd_reply(args) -> None:
    r = find(args.ref, args.id)
    text = args.text.strip()
    if not text:
        sys.exit("say something")
    if len(text) > SHORT and not args.long:
        sys.exit(f"{len(text)} characters: keep it short and plain (under {SHORT}), "
                 "or pass --long")
    have = REPLIES.read_text(encoding="latin-1") if REPLIES.exists() else ""
    if re.search(rf"^@ {re.escape(r.id)} ", have, re.M):
        sys.exit(f"{r.id} already has a reply in {REPLIES.relative_to(ROOT)}")
    today = dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%d")
    entry = f"\n@ {r.id} {today} {r.player}\n{wrap_reply(text)}\n"
    with REPLIES.open("a", encoding="latin-1") as f:
        if have and not have.endswith("\n"):
            f.write("\n")
        f.write(entry)
    print(f"added to {REPLIES.relative_to(ROOT)}: posted to {r.player} as a note when the "
          "next deploy boots -- commit it with the fix.")
    if args.now:
        queue_now(r.id, r.player, text)


def cmd_backlog(args) -> None:
    for path in sorted(git_files(args.ref, "area/")):
        name = Path(path).name
        if not re.match(r"(bugs|typos|ideas)\.txt", name):
            continue
        lines = [l for l in git_show(args.ref, path).splitlines() if l.strip()]
        if not lines:
            continue
        when = name.split(".txt")[-1].lstrip(".") or "open (not cleared)"
        print(f"== {name}  ({len(lines)} lines; cleared {when})")
        for l in lines[-args.lines:]:
            print("   " + l[:150])


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--ref", default="origin/main", help="git ref of the synced state")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("list"); p.add_argument("--all", action="store_true")
    p.add_argument("--days", type=int, default=30); p.set_defaults(fn=cmd_list)
    p = sub.add_parser("show"); p.add_argument("id")
    p.add_argument("--minutes", type=int, default=10); p.set_defaults(fn=cmd_show)
    p = sub.add_parser("reply"); p.add_argument("id"); p.add_argument("text")
    p.add_argument("--now", action="store_true"); p.add_argument("--long", action="store_true")
    p.set_defaults(fn=cmd_reply)
    p = sub.add_parser("backlog"); p.add_argument("--lines", type=int, default=10)
    p.set_defaults(fn=cmd_backlog)
    args = ap.parse_args()
    if args.ref.startswith("origin/"):
        subprocess.run(["git", "-C", str(ROOT), "fetch", "-q", "origin"], capture_output=True)
    args.fn(args)


if __name__ == "__main__":
    main()
