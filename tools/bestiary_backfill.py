#!/usr/bin/env python3
"""Gather the bestiary's back-credit from the play log, on the host, once.

Per-mobile kills have been written to log/progress.tsv since 2026-10-22
(src/playlog.c): its third column is the character -- the file's Id
before 2026-11-12 (below 65536, and two characters could share one), the
character's serial since -- the ninth the foe's vnum and the eleventh the
area file it stood in. The kinds read here:

    slain, kill, reward   a kill credited to that character (reward is
                          one a group member was paid for: the bestiary
                          shares a kill with the group, as quests do)
    engage, consider, flee, death, fled, parted
                          the creature was seen (fought, or sized up)

Every copy on the host is read: the live log/progress.tsv and any rotated
copy beside it (progress.tsv.*, gzipped or not), and every version of
log/progress.tsv in the state-sync clone's git history that came just
before the game trimmed the file, plus the newest -- the file is only
ever appended to between trims, so those versions hold every row once.
The ids are matched to characters through the player files' Id and
Serial lines; a legacy Id two files share credits neither.

What it writes is BESTIARY_CREDIT_FILE in src/bestiary.c --
backups/bestiary-credit.tsv under the game's root by default, which the
state sync never pushes and the deploy never deletes -- a first line
"# generation N", then one line a character: name, then slain, seen and
holiday-kill ids as "a-b,c" ranges. The game applies a character's line
once per generation (BestVer holds the last one applied), adding only
what the character does not already hold. Only vnums area/bestiary.dat
tracks are kept.

    python3 tools/bestiary_backfill.py --root /srv/toc/current
        [--state-repo /srv/toc/state-repo | --no-state-repo] [--out FILE]
        [--force [--generation N]] [--owner USER:GROUP]

Without --force it does nothing when the output exists: toc-deploy runs it
after every deploy and only the first does the work. --force writes the
next generation (the old file's plus one, or --generation), so a rerun
tops up every character credited from an older one.

Nothing is written -- and it exits 2 -- when a source it needs is not
there: the state-sync clone (given, or the default) missing, unreadable
or with no history of log/progress.tsv, no progress.tsv in log/, or no
rows at all. A partial file would be applied as if it were whole. It
prints counts only, never a name.
"""
from __future__ import annotations

import argparse
import gzip
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

KILL_KINDS = {"slain", "kill", "reward"}
SEEN_KINDS = {"engage", "consider", "flee", "death", "fled", "parted"}
LEGACY_ID_LIMIT = 65536
HOLIDAY_SCALE = 100000
GENERATION_PREFIX = "# generation "
INCOMPLETE = 2          # the exit status when a source is missing


class Incomplete(Exception):
    """A source the credit needs is missing or unreadable."""


# ------------------------------------------------------------ the bestiary

def read_bestiary(path: pathlib.Path):
    """(tracked vnums, holidays) from area/bestiary.dat; a holiday is
    (id, copies set, {vnum: kind})."""
    tracked = set()
    holidays = []
    current = None
    for line in path.read_text(encoding="latin-1").splitlines():
        if not line or line.startswith("#"):
            continue
        cols = line.split("\t")
        if cols[0] == "mob" and len(cols) >= 2:
            tracked.add(int(cols[1]))
        elif cols[0] == "holiday" and len(cols) >= 5:
            copies = set() if cols[4] == "-" else set(cols[4].split())
            current = (int(cols[1]), copies, {})
            holidays.append(current)
        elif cols[0] == "hmob" and len(cols) >= 3 and current is not None:
            vnum = int(cols[1])
            tracked.add(vnum)
            current[2][vnum] = cols[2]
    return tracked, holidays


# ------------------------------------------------------------ the players

def read_players(dirs):
    """(serial -> name, legacy id -> name) from the player files; a legacy
    Id more than one file holds maps to None."""
    serials, legacy = {}, {}
    for directory in dirs:
        directory = pathlib.Path(directory)
        if not directory.is_dir():
            continue
        for path in sorted(directory.iterdir()):
            if not path.is_file():
                continue
            name = ident = serial = None
            try:
                with open(path, encoding="latin-1", errors="replace") as fh:
                    for line in fh:
                        if line.startswith("Name ") and name is None:
                            name = line[5:].strip().rstrip("~").strip()
                        elif line.startswith("Id ") and ident is None:
                            ident = line[3:].strip()
                        elif line.startswith("Serial ") and serial is None:
                            serial = line[7:].strip()
                        elif line.startswith("#O") or line.startswith("#END"):
                            break
            except OSError:
                continue
            if not name or not name.isalpha():
                continue
            if serial and serial.isdigit():
                serials[int(serial)] = name
            if ident and ident.isdigit():
                key = int(ident)
                legacy[key] = None if key in legacy and legacy[key] != name else name
    return serials, legacy


# ------------------------------------------------------------ the rows

def rows_from_lines(lines, credit):
    for line in lines:
        cols = line.rstrip("\r\n").split("\t")
        if len(cols) < 11:
            continue
        kind = cols[1]
        if kind not in KILL_KINDS and kind not in SEEN_KINDS:
            continue
        try:
            ident, vnum = int(cols[2]), int(cols[8])
        except ValueError:
            continue
        credit(ident, kind, vnum, cols[10])


def local_copies(log_dir: pathlib.Path):
    """The live file and any rotated copy beside it."""
    out = []
    if not log_dir.is_dir():
        return out
    for path in sorted(log_dir.iterdir()):
        name = path.name
        if path.is_file() and (name == "progress.tsv" or name.startswith("progress.tsv.")) \
                and not name.endswith(".tmp"):
            out.append(path)
    return out


def read_local(path: pathlib.Path):
    opener = gzip.open if path.name.endswith(".gz") else open
    with opener(path, "rt", encoding="latin-1", errors="replace") as fh:
        for line in fh:
            yield line


def git(repo, *args, data=None):
    return subprocess.run(
        ["git", "-c", "safe.directory=" + str(repo), "-C", str(repo)] + list(args),
        input=data, capture_output=True, check=True).stdout


def history_blobs(repo: pathlib.Path, path: str = "log/progress.tsv"):
    """The versions to read: each one just before a trim, and the newest.
    Oldest first."""
    raw = git(repo, "log", "--format=%H", "--raw", "--no-abbrev", "--", path)
    blobs = []
    for line in raw.decode("latin-1").splitlines():
        if line.startswith(":"):
            fields = line.split()
            if len(fields) >= 4 and set(fields[3]) != {"0"}:
                blobs.append(fields[3])
    blobs.reverse()
    if not blobs:
        return []
    sizes = {}
    checked = git(repo, "cat-file", "--batch-check",
                  data=("\n".join(blobs) + "\n").encode()).decode().splitlines()
    for line in checked:
        parts = line.split()
        if len(parts) == 3 and parts[1] == "blob":
            sizes[parts[0]] = int(parts[2])
    keep = []
    for i, blob in enumerate(blobs):
        if blob not in sizes:
            continue
        nxt = next((b for b in blobs[i + 1:] if b in sizes), None)
        if nxt is None or sizes[nxt] < sizes[blob]:
            if not keep or keep[-1] != blob:
                keep.append(blob)
    return keep


def read_blobs(repo: pathlib.Path, blobs):
    """Each blob's lines, through one git cat-file --batch."""
    if not blobs:
        return
    proc = subprocess.Popen(
        ["git", "-c", "safe.directory=" + str(repo), "-C", str(repo), "cat-file", "--batch"],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    try:
        for blob in blobs:
            proc.stdin.write((blob + "\n").encode())
            proc.stdin.flush()
            header = proc.stdout.readline().split()
            if len(header) != 3 or header[1] != b"blob":
                continue
            body = proc.stdout.read(int(header[2]))
            proc.stdout.read(1)        # the newline after the body
            for line in body.decode("latin-1").splitlines():
                yield line
    finally:
        proc.stdin.close()
        proc.wait()
        proc.stdout.close()


# ------------------------------------------------------------ the output

def ranges(ids):
    ids = sorted(ids)
    out, i = [], 0
    while i < len(ids):
        j = i
        while j + 1 < len(ids) and ids[j + 1] == ids[j] + 1:
            j += 1
        out.append(str(ids[i]) if i == j else "%d-%d" % (ids[i], ids[j]))
        i = j + 1
    return ",".join(out) or "-"


def gather(root: pathlib.Path, state_repo, dat: pathlib.Path, player_dirs):
    tracked, holidays = read_bestiary(dat)
    serials, legacy = read_players(player_dirs)
    slain, seen, holiday = {}, {}, {}
    stats = {"rows": 0, "credited_rows": 0, "unknown_ids": 0, "sources": 0}

    def credit(ident, kind, vnum, area_file):
        stats["rows"] += 1
        name = serials.get(ident) if ident >= LEGACY_ID_LIMIT else legacy.get(ident)
        if name is None:
            stats["unknown_ids"] += 1
            return
        if vnum not in tracked:
            return
        stats["credited_rows"] += 1
        seen.setdefault(name, set()).add(vnum)
        if kind not in KILL_KINDS:
            return
        slain.setdefault(name, set()).add(vnum)
        for hid, copies, kinds in holidays:
            how = kinds.get(vnum)
            if how is None or (how == "renamed" and area_file not in copies):
                continue
            holiday.setdefault(name, set()).add(hid * HOLIDAY_SCALE + vnum)

    copies = local_copies(root / "log")
    if not copies:
        raise Incomplete("no log/progress.tsv under the root")
    for path in copies:
        stats["sources"] += 1
        rows_from_lines(read_local(path), credit)
    if state_repo is not None:
        repo = pathlib.Path(state_repo)
        if not (repo / ".git").exists():
            raise Incomplete("no state-sync clone at the given path")
        try:
            blobs = history_blobs(repo)
            if not blobs:
                raise Incomplete("the state-sync clone has no history of log/progress.tsv")
            stats["sources"] += len(blobs)
            rows_from_lines(read_blobs(repo, blobs), credit)
        except (OSError, subprocess.CalledProcessError) as exc:
            raise Incomplete("the state-sync clone could not be read (%s)"
                             % type(exc).__name__) from exc
    if stats["rows"] == 0:
        raise Incomplete("no rows in any copy of the log")
    return slain, seen, holiday, stats


def read_generation(path: pathlib.Path) -> int:
    """The generation an existing credit file names; 1 for one that names
    none (written before generations), 0 when there is no file."""
    try:
        with open(path, encoding="latin-1", errors="replace") as fh:
            first = fh.readline().strip()
    except FileNotFoundError:
        return 0
    if first.startswith(GENERATION_PREFIX):
        number = first[len(GENERATION_PREFIX):].strip()
        if number.isdigit():
            return int(number)
    return 1


def write_credit(out: pathlib.Path, slain, seen, holiday, generation: int = 1,
                 owner=None) -> int:
    names = sorted(set(slain) | set(seen) | set(holiday), key=str.lower)
    lines = ["%s%d" % (GENERATION_PREFIX, generation),
             "# The bestiary's back-credit, tools/bestiary_backfill.py.",
             "# name<TAB>slain<TAB>seen<TAB>holiday kills (id*100000+vnum)"]
    for name in names:
        lines.append("\t".join((name, ranges(slain.get(name, ())),
                                ranges(seen.get(name, ())),
                                ranges(holiday.get(name, ())))))
    out.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(prefix=".bestiary-credit.", dir=str(out.parent))
    try:
        with os.fdopen(fd, "w", encoding="latin-1", errors="replace", newline="\n") as fh:
            fh.write("\n".join(lines) + "\n")
            fh.flush()
            os.fsync(fh.fileno())
        os.chmod(tmp, 0o640)
        if owner:
            user, _, group = owner.partition(":")
            shutil.chown(tmp, user or None, group or None)
        os.replace(tmp, out)
    except BaseException:
        try:
            os.unlink(tmp)
        except OSError:
            pass
        raise
    return len(names)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--root", default="/srv/toc/current",
                        help="the game's root: area/, log/, player/, backups/")
    parser.add_argument("--state-repo", default="/srv/toc/state-repo",
                        help="the state-sync clone (git history of log/); it must "
                             "be there and readable")
    parser.add_argument("--no-state-repo", action="store_true",
                        help="the live log copies only (a host with no state sync)")
    parser.add_argument("--out", help="default: ROOT/backups/bestiary-credit.tsv")
    parser.add_argument("--force", action="store_true",
                        help="write it again, as the next generation, even if it exists")
    parser.add_argument("--generation", type=int,
                        help="the generation to write (default: the old file's plus one); "
                             "must be above any the game has applied")
    parser.add_argument("--owner", help="USER:GROUP for the file (the game's user)")
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root)
    out = pathlib.Path(args.out) if args.out else root / "backups" / "bestiary-credit.tsv"
    if out.exists() and not args.force:
        print("bestiary_backfill: %s exists; nothing to do." % out.name)
        return 0
    dat = root / "area" / "bestiary.dat"
    if not dat.is_file():
        print("bestiary_backfill: no area/bestiary.dat under the root.", file=sys.stderr)
        return 1
    previous = read_generation(out)
    generation = args.generation if args.generation is not None else previous + 1
    if generation <= previous or generation < 1:
        print("bestiary_backfill: generation %d is not above the file's %d."
              % (generation, previous), file=sys.stderr)
        return 1
    state_repo = None if args.no_state_repo else args.state_repo
    try:
        slain, seen, holiday, stats = gather(root, state_repo, dat,
                                             [root / "player", root / "gods"])
    except Incomplete as exc:
        print("bestiary_backfill: %s; nothing written." % exc, file=sys.stderr)
        return INCOMPLETE
    written = write_credit(out, slain, seen, holiday, generation, args.owner)
    print("bestiary_backfill: generation %d; %d sources, %d rows, %d credited, %d with "
          "no known character; %d characters written." % (
              generation, stats["sources"], stats["rows"], stats["credited_rows"],
              stats["unknown_ids"], written))
    return 0


if __name__ == "__main__":
    sys.exit(main())
