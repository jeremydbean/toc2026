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
copy beside it (progress.tsv.*, gzipped or not), and the versions of
log/progress.tsv in the state-sync clone's git history. A version is
passed over only when the next one begins with every byte of it (the
file was only appended to between the two snapshots); any other change --
a trim, a rotation, a rewrite, however large the new file has grown by
the next snapshot -- keeps it. The same row in two copies counts once
(the exact line, epoch and all: two kills are two lines).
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
or with no history of log/progress.tsv, a version git lists but cannot
hand over whole, no progress.tsv in log/, or no rows at all. A partial file would be applied as if it were whole. It
prints counts only, never a name.
"""
from __future__ import annotations

import argparse
import gzip
import hashlib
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

def rows_from_lines(lines, credit, dedupe=None):
    for line in lines:
        line = line.rstrip("\r\n")
        cols = line.split("\t")
        if len(cols) < 11:
            continue
        kind = cols[1]
        if kind not in KILL_KINDS and kind not in SEEN_KINDS:
            continue
        try:
            ident, vnum = int(cols[2]), int(cols[8])
        except ValueError:
            continue
        if dedupe is not None and not dedupe.fresh(line):
            continue
        credit(ident, kind, vnum, cols[10])


class Dedupe:
    """The same row read from two copies (the live log and a git version,
    two versions either side of a trim) counts once. Keyed on the exact
    line -- its epoch, ids and every column -- so two kills of one kind
    are two rows. A line written n times into one copy counts n times
    (the most any one copy holds). Only a 16-byte digest a row is kept."""

    def __init__(self):
        self.most = {}          # digest -> the most copies of it any source held
        self.here = {}          # digest -> copies in the source being read

    def next_source(self):
        self.here = {}

    def fresh(self, line: str) -> bool:
        key = hashlib.blake2b(line.encode("latin-1", "replace"), digest_size=16).digest()
        count = self.here.get(key, 0) + 1
        self.here[key] = count
        if count <= self.most.get(key, 0):
            return False
        self.most[key] = count
        return True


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


def _batch(repo):
    return subprocess.Popen(
        ["git", "-c", "safe.directory=" + str(repo), "-C", str(repo), "cat-file", "--batch"],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)


def _batch_body(proc, blob: str, chunks: int = 1 << 20):
    """Ask the running cat-file --batch for one blob; yields its body in
    chunks. Incomplete when git does not have it whole."""
    proc.stdin.write((blob + "\n").encode())
    proc.stdin.flush()
    header = proc.stdout.readline().split()
    if len(header) != 3 or header[1] != b"blob" or header[0].decode() != blob:
        raise Incomplete("a version of the log in the state-sync clone is missing")
    left = int(header[2])
    while left > 0:
        chunk = proc.stdout.read(min(chunks, left))
        if not chunk:
            raise Incomplete("a version of the log in the state-sync clone was cut short")
        left -= len(chunk)
        yield chunk
    if proc.stdout.read(1) != b"\n":
        raise Incomplete("a version of the log in the state-sync clone was cut short")


def _batch_close(proc, failed=False):
    """Close a cat-file --batch; its exit status. After a failure (or a
    reader that stopped mid-blob) it is killed: git may be blocked writing
    the rest of a body nobody will read."""
    if failed:
        proc.kill()
    try:
        proc.stdin.close()
    except OSError:
        pass
    status = proc.wait()
    proc.stdout.close()
    return status


def _continuity(repo, blobs, sizes):
    """{i: True} for each version i the next one (i + 1) begins with,
    byte for byte. Streams each version once through one cat-file
    --batch, hashing; never holds a version whole."""
    def wanted(i):
        whole = i + 1 < len(blobs) and sizes[blobs[i + 1]] >= sizes[blobs[i]]
        prefix = i > 0 and sizes[blobs[i]] >= sizes[blobs[i - 1]]
        return whole, prefix

    whole_digest = {}
    contained = {}
    proc = _batch(repo)
    try:
        for i, blob in enumerate(blobs):
            whole, prefix = wanted(i)
            if not whole and not prefix:
                continue
            cut = sizes[blobs[i - 1]] if prefix else -1
            hasher = hashlib.sha256()
            done = 0
            head = None
            if cut == 0:
                head = hasher.copy().digest()
            for chunk in _batch_body(proc, blob):
                if head is None and done + len(chunk) >= cut >= 0:
                    hasher.update(chunk[:cut - done])
                    head = hasher.copy().digest()
                    hasher.update(chunk[cut - done:])
                else:
                    hasher.update(chunk)
                done += len(chunk)
            if done != sizes[blob]:
                raise Incomplete("a version of the log in the state-sync clone was cut short")
            if whole:
                whole_digest[i] = hasher.digest()
            if prefix:
                contained[i - 1] = head is not None and head == whole_digest.get(i - 1)
    except BaseException:
        _batch_close(proc, failed=True)
        raise
    status = _batch_close(proc)
    if status != 0:
        raise Incomplete("git cat-file failed in the state-sync clone")
    return contained


def history_blobs(repo: pathlib.Path, path: str = "log/progress.tsv"):
    """The versions to read, oldest first: every version except one the
    next version provably holds whole (it begins with every byte of it:
    nothing but appends between the two snapshots). A trim, a rotation or
    any rewrite keeps the older version, whatever the sizes. Incomplete
    when a version git lists is missing."""
    raw = git(repo, "log", "--format=%H", "--raw", "--no-abbrev", "--", path)
    blobs = []
    for line in raw.decode("latin-1").splitlines():
        if line.startswith(":"):
            fields = line.split()
            if len(fields) >= 4 and set(fields[3]) != {"0"}:
                blobs.append(fields[3])
    blobs.reverse()
    # The same blob twice in a row (a mode change, a revert) is one version.
    blobs = [b for i, b in enumerate(blobs) if i == 0 or blobs[i - 1] != b]
    if not blobs:
        return []
    sizes = {}
    checked = git(repo, "cat-file", "--batch-check",
                  data=("\n".join(blobs) + "\n").encode()).decode().splitlines()
    for line in checked:
        parts = line.split()
        if len(parts) == 3 and parts[1] == "blob":
            sizes[parts[0]] = int(parts[2])
    if any(blob not in sizes for blob in blobs):
        raise Incomplete("a version of the log in the state-sync clone is missing")
    contained = _continuity(repo, blobs, sizes)
    return [blob for i, blob in enumerate(blobs) if not contained.get(i)]


def read_blobs(repo: pathlib.Path, blobs, on_blob=None):
    """Each blob's lines, through one git cat-file --batch, streamed (one
    line in memory at a time). on_blob() is called before each blob.
    Incomplete when a blob is missing or cut short, or git fails."""
    if not blobs:
        return
    proc = _batch(repo)
    try:
        for blob in blobs:
            if on_blob is not None:
                on_blob()
            carry = b""
            for chunk in _batch_body(proc, blob):
                chunk = carry + chunk
                lines = chunk.split(b"\n")
                carry = lines.pop()
                for line in lines:
                    yield line.decode("latin-1")
            if carry:
                yield carry.decode("latin-1")
    except BaseException:       # GeneratorExit too: a reader that stopped early
        _batch_close(proc, failed=True)
        raise
    status = _batch_close(proc)
    if status != 0:
        raise Incomplete("git cat-file failed in the state-sync clone")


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

    dedupe = Dedupe()
    copies = local_copies(root / "log")
    if not copies:
        raise Incomplete("no log/progress.tsv under the root")
    for path in copies:
        stats["sources"] += 1
        dedupe.next_source()
        try:
            rows_from_lines(read_local(path), credit, dedupe)
        except (OSError, EOFError) as exc:      # EOFError: a gzip cut short
            raise Incomplete("a copy of the log could not be read (%s)"
                             % type(exc).__name__) from exc
    if state_repo is not None:
        repo = pathlib.Path(state_repo)
        if not (repo / ".git").exists():
            raise Incomplete("no state-sync clone at the given path")
        try:
            blobs = history_blobs(repo)
            if not blobs:
                raise Incomplete("the state-sync clone has no history of log/progress.tsv")
            stats["sources"] += len(blobs)
            rows_from_lines(read_blobs(repo, blobs, dedupe.next_source), credit, dedupe)
        except (OSError, ValueError, subprocess.CalledProcessError) as exc:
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
