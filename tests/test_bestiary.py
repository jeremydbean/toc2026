"""The BESTIARY (owner, 2026-12-01): every kind of creature an area and a
holiday has, slain and seen, with achievements and a back-credit from the
play log.

What has to stay true:

- area/bestiary.dat is what tools/build_bestiary.py writes from the world
  today (a stale file fails here), and it counts killable kinds only: no
  shopkeeper, trainer, healer, banker, questmaster or pet, nothing nobody
  may attack, nothing only in rooms nobody can reach, no treasure goblin,
  and the holiday visitors in their holidays rather than in an area.
- A kind an area loads more than one of is named; a unique one is "???"
  until the character has seen it.
- A kill credits the killer's group in the room, keeps across a save, a
  reload and a remort, and the last kind of an area earns its
  achievement; ten areas complete earn the first meta at login.
- A renamed holiday mobile counts for its holiday only in that holiday.
- The back-credit is gathered from every copy of log/progress.tsv (the
  live file, rotated ones and the git versions the next one does not
  hold whole);
  nothing is written when a source is missing. It is applied once per
  generation of the file per character; a later generation tops up.
- A holiday's vnums stay below its id scale, a holiday with no kinds earns
  nothing, and a saved holiday set keeps known holidays' ids only.
"""
from __future__ import annotations

import contextlib
import copy
import dataclasses
import io
import importlib.util
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "webadmin"))

from live_mud import (  # noqa: E402
    LiveMud, create_character, login, patch_player_file, skip_reason)

SKIP = skip_reason()
PW = "Zbeasts1"

PLAINS_ROOM = 331          # Sorbus the Hermit's room, plains.are
SORBUS = 301
PLAINS = {300, 301, 305, 309}
BEGGAR_ROOM = 2442         # the beggar's river road, dresden.are
BEGGAR = 2432


def load(name: str):
    spec = importlib.util.spec_from_file_location(name, ROOT / "tools" / ("%s.py" % name))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


BUILD = load("build_bestiary")
BACKFILL = load("bestiary_backfill")


def source(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def run(client, command: str, settle: float = 1.4) -> str:
    mark = len(client.transcript)
    client.send(command)
    client.drain(settle)
    return client.transcript[mark:]


def make(mud: LiveMud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as client:
        create_character(client, name, PW)
        client.drain(1.0)
        client.send("quit")
        if not client.wait_closed():
            raise AssertionError("character did not leave the world")
    if fields:
        patch_player_file(mud, name, **fields)


def add_lines(mud: LiveMud, name: str, lines) -> None:
    path = mud.player_dir / name
    text = path.read_text(encoding="latin-1")
    at = text.index("\nEnd\n")
    path.write_text(text[:at] + "\n" + "\n".join(lines) + text[at:], encoding="latin-1")


def saved(mud: LiveMud, name: str) -> str:
    return (mud.player_dir / name).read_text(encoding="latin-1")


def set_ids(text: str, name: str) -> set:
    """The ids of one AchSet line of a saved file."""
    found = re.search(r"^AchSet %s (.*?) ?~$" % re.escape(name), text, re.MULTILINE)
    out = set()
    if not found:
        return out
    for token in found.group(1).split():
        a, _, b = token.partition("-")
        out.update(range(int(a), int(b or a) + 1))
    return out


def quit_out(test, client) -> None:
    """QUIT, and see the connection close. The kills here run on the wall
    clock in a live world: one of three characters once did not close
    after its kill (repeat run, Dec 3, 2026) -- QUIT refuses while fighting,
    and something can still be swinging at a fighter when its kill dies.
    A refused QUIT flees and tries again; any other refusal fails with the
    transcript."""
    for _ in range(5):
        mark = len(client.transcript)
        client.send("quit")
        if client.wait_closed(20.0):
            return
        if "You are fighting" not in client.transcript[mark:]:
            break
        client.send("flee")
        client.drain(1.0)
    test.fail("did not quit:\n" + client.transcript[-1500:])


def kill(client, keyword: str, timeout: float = 40.0) -> str:
    mark = len(client.transcript)
    client.send("kill %s" % keyword)
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        client.drain(1.0)
        if "is DEAD" in client.transcript[mark:]:
            client.drain(1.5)
            break
    return client.transcript[mark:]


class GeneratedListTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.areas = BUILD.bd.world_files()
        cls.data = BUILD.build(cls.areas)
        cls.mobs = {m.vnum: m for a in cls.areas for m in a.mobiles}
        cls.listed = {v for a in cls.data["areas"] for v, _c, _n in a["mobs"]}

    def test_the_file_is_what_the_generator_writes(self) -> None:
        on_disk = (ROOT / "area" / "bestiary.dat").read_text(encoding="latin-1")
        self.assertEqual(on_disk, BUILD.render(self.data),
                         "area/bestiary.dat is stale: run tools/build_bestiary.py")
        self.assertIn("area/bestiary.dat text eol=lf",
                      (ROOT / ".gitattributes").read_text(encoding="utf-8"))

    def test_only_killable_kinds_are_counted(self) -> None:
        shops = {s.keeper for a in self.areas for s in a.shops}
        self.assertTrue(shops)
        self.assertFalse(shops & self.listed, "a shopkeeper is in a bestiary")
        protected = BUILD.ACT_IS_HEALER | BUILD.ACT_GAIN | BUILD.ACT_PET | BUILD.ACT_TRAIN \
            | BUILD.ACT_PRACTICE | BUILD.ACT_NOKILL | BUILD.ACT_QUESTM
        for vnum in self.listed:
            act, _act2, aff, aff2 = BUILD.act_flags(self.mobs[vnum])
            self.assertFalse(act & protected, vnum)
            self.assertFalse(aff & BUILD.AFF_CHARM or aff2 & BUILD.AFF2_GHOST, vnum)
        specs = {s.vnum: s.spec.lower() for a in self.areas for s in a.specials}
        for vnum in self.listed:
            self.assertNotIn(specs.get(vnum, ""), BUILD.PROTECTED_SPECS, vnum)
        # The treasure goblin, the Oracle, Hermie, Herbie, the dummy.
        for vnum in (29941, 29942, 29940, 97, 98, 99, 2400):
            self.assertNotIn(vnum, self.listed)
        # The holiday visitors are their holidays', never an area's.
        holidays = {h["key"]: {v for v, *_ in h["mobs"]} for h in self.data["holidays"]}
        for key, vnum in (("halloween", 29910), ("xmas", 29911), ("pilgrim", 29850)):
            self.assertIn(vnum, holidays[key])
            self.assertNotIn(vnum, self.listed)

    def test_pet_shop_stock_is_not_counted(self) -> None:
        rooms = {r.vnum: r for a in self.areas for r in a.rooms}
        stock = set()
        for a in self.areas:
            for reset in a.resets:
                before = rooms.get(reset.arg3 - 1)
                if reset.command == "M" and before is not None \
                        and "M" in BUILD.bd.flag_letters(before.flags.text):
                    stock.add(reset.arg1)
        self.assertTrue(stock, "the world has pet shops")
        self.assertFalse(stock & self.listed)

    def test_unreachable_and_safe_rooms_do_not_count(self) -> None:
        """Sorbus counts; with every way into his room gone, or his room
        made safe, he does not."""
        plains = next(a for a in self.data["areas"] if a["file"] == "plains.are")
        self.assertEqual(PLAINS, {v for v, _c, _n in plains["mobs"]})

        cut = copy.deepcopy(self.areas)
        for area in cut:
            for room in area.rooms:
                room.exits = [e for e in room.exits if e.to_room != PLAINS_ROOM]
        data = BUILD.build(cut)
        plains = next(a for a in data["areas"] if a["file"] == "plains.are")
        self.assertNotIn(SORBUS, {v for v, _c, _n in plains["mobs"]})

        safe = copy.deepcopy(self.areas)
        for area in safe:
            for room in area.rooms:
                if room.vnum == PLAINS_ROOM:
                    room.flags = dataclasses.replace(room.flags, text="DK")
        data = BUILD.build(safe)
        plains = next(a for a in data["areas"] if a["file"] == "plains.are")
        self.assertNotIn(SORBUS, {v for v, _c, _n in plains["mobs"]})

    def test_copies_and_holidays(self) -> None:
        plains = next(a for a in self.data["areas"] if a["file"] == "plains.are")
        copies = {v: c for v, c, _n in plains["mobs"]}
        self.assertEqual(1, copies[SORBUS])
        self.assertGreater(copies[309], 1, "the cute rabbit")
        halloween = next(h for h in self.data["holidays"] if h["key"] == "halloween")
        self.assertEqual(1, halloween["id"])
        kinds = {v: k for v, k, *_ in halloween["mobs"]}
        self.assertEqual("renamed", kinds[BEGGAR])
        self.assertEqual("visitor", kinds[29910])
        self.assertEqual({1, 2, 3}, {h["id"] for h in self.data["holidays"]})

    def test_a_holiday_vnum_past_the_id_scale_is_left_out(self) -> None:
        """A holiday kill is saved as id * 100000 + vnum: a holiday mobile
        numbered 100000 or more would read as another holiday's."""
        name = "dresden_halloween.are"
        big = BUILD.HOLIDAY_SCALE + BEGGAR
        changed = copy.deepcopy(BUILD.read_area_file(ROOT / "area" / name, name))
        for mob in changed.mobiles:
            if mob.vnum == BEGGAR:
                mob.vnum = big
        for reset in changed.resets:
            if reset.arg1 == BEGGAR and reset.command in ("M", "H"):
                reset.arg1 = big
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            data = BUILD.build(self.areas, copies={name: changed})
        halloween = next(h for h in data["holidays"] if h["key"] == "halloween")
        vnums = {v for v, *_ in halloween["mobs"]}
        self.assertNotIn(big, vnums)
        self.assertIn("mobile %d is too large for a holiday id" % big, err.getvalue())
        self.assertIn("BESTIARY_HOLIDAY_SCALE   100000L", source("merc.h"))

    def test_the_code_is_wired(self) -> None:
        self.assertIn("bestiary_arrival( ch );", source("handler.c"))
        self.assertIn("bestiary_note_seen( ch, victim );       /* considered", source("act_info.c"))
        self.assertIn("bestiary_note_seen( ch, victim );   /* a foe fought", source("fight.c"))
        self.assertIn("bestiary_record_kill(credit, victim);", source("achievements.c"))
        self.assertIn("bestiary_login( ch, is_new_character );", source("comm.c"))
        self.assertIn("bestiary_boot( );", source("db.c"))
        self.assertIn('"bestiary",\tdo_bestiary', source("interp.c"))
        self.assertIn("src/bestiary.c", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))
        self.assertRegex(source("merc.h"), r"#define BESTIARY_MIN_KINDS\s+3\b")

    def test_the_credit_file_is_kept_off_github(self) -> None:
        """backups/: the deploy's rsync never deletes it and the state sync
        never pushes it. The deploy starts the backfill only once the game
        is back and healthy -- never during the stop -- in its own unit at
        idle priority, writing the file as the game's user."""
        self.assertIn('"../backups/bestiary-credit.tsv"', source("bestiary.c"))
        sync = (ROOT / "deploy" / "windows-vm" / "toc-state-sync").read_text()
        dirs = re.search(r'STATE_DIRS="([^"]*)"', sync).group(1).split()
        self.assertNotIn("backups", dirs)
        deploy = (ROOT / "deploy" / "windows-vm" / "toc-deploy").read_text()
        self.assertIn("--exclude 'backups/'", deploy)
        self.assertNotIn("timeout 300", deploy)
        body = deploy[deploy.index("start_bestiary_backfill() {"):]
        body = body[:body.index("\n}\n")]
        self.assertIn("--owner toc:toc", body)
        self.assertIn("systemd-run", body)
        self.assertIn("IOSchedulingClass=idle", body)
        called = deploy.index("        start_bestiary_backfill ||")
        self.assertLess(deploy.index("systemctl start toc-game"), called)
        self.assertLess(deploy.index('say "healthy at $after"'), called)
        self.assertIn("backups/", (ROOT / ".gitignore").read_text(encoding="utf-8"))


class BackfillToolTests(unittest.TestCase):
    """tools/bestiary_backfill.py on a synthetic tree: never real logs."""

    def setUp(self) -> None:
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)
        (self.tmp / "area").mkdir()
        shutil.copy2(ROOT / "area" / "bestiary.dat", self.tmp / "area" / "bestiary.dat")
        (self.tmp / "player").mkdir()
        (self.tmp / "log").mkdir()
        for name, ident, serial in (("Zalpha", 101, 70001), ("Zbeta", 202, 70002),
                                    ("Zgamma", 202, 70003)):
            (self.tmp / "player" / name).write_text(
                "#PLAYER\nName %s~\nId   %d\nSerial %d\nEnd\n\n#END\n" % (name, ident, serial),
                encoding="latin-1")

    @staticmethod
    def row(kind: str, ident: int, vnum: int, area: str = "plains.are") -> str:
        return "1767000000\t%s\t%d\t20\t0\t0\t100\t100\t%d\t4\t%s\t-\n" % (kind, ident, vnum, area)

    def test_rows_become_credit(self) -> None:
        rows = [
            self.row("slain", 70001, 301),
            self.row("reward", 70001, 309),                  # a group member's pay
            self.row("consider", 70001, 305),
            self.row("engage", 70001, 99999),                # tracked nowhere
            self.row("kill", 101, 300),                      # a legacy Id, one file
            self.row("slain", 202, 300),                     # a legacy Id two files share
            self.row("slain", 70002, BEGGAR, "dresden_halloween.are"),
            self.row("slain", 70003, BEGGAR, "dresden.are"),  # out of season
            self.row("loot", 70003, 301),
        ]
        (self.tmp / "log" / "progress.tsv").write_text("".join(rows[:5]), encoding="latin-1")
        (self.tmp / "log" / "progress.tsv.1").write_text("".join(rows[5:]), encoding="latin-1")
        out = self.tmp / "backups" / "bestiary-credit.tsv"
        self.assertEqual(0, BACKFILL.main(["--root", str(self.tmp), "--no-state-repo"]))
        text = out.read_text(encoding="latin-1")
        self.assertEqual("# generation 2", text.splitlines()[0])
        lines = {line.split("\t")[0]: line.split("\t")[1:]
                 for line in text.splitlines() if not line.startswith("#")}
        self.assertEqual(["300-301,309", "300-301,305,309", "-"], lines["Zalpha"])
        self.assertEqual(["%d" % BEGGAR, "%d" % BEGGAR, "%d" % (100000 + BEGGAR)], lines["Zbeta"])
        self.assertEqual(["%d" % BEGGAR, "%d" % BEGGAR, "-"], lines["Zgamma"])
        self.assertEqual(oct(out.stat().st_mode & 0o777), oct(0o640))
        # Once: a second run leaves it alone.
        out.write_text("# generation 2\nkept\n")
        BACKFILL.main(["--root", str(self.tmp), "--no-state-repo"])
        self.assertEqual("# generation 2\nkept\n", out.read_text())

    def test_a_missing_source_writes_nothing(self) -> None:
        """The state clone expected but missing, a clone with no history of
        the log, or no log here: exit non-zero and write no file, so the
        next run (and the game's next login) is not cheated by a partial
        one."""
        out = self.tmp / "backups" / "bestiary-credit.tsv"
        (self.tmp / "log" / "progress.tsv").write_text(
            self.row("slain", 70001, 301), encoding="latin-1")
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            status = BACKFILL.main(["--root", str(self.tmp), "--state-repo",
                                    str(self.tmp / "none")])
        self.assertNotEqual(0, status)
        self.assertIn("nothing written", err.getvalue())
        self.assertFalse(out.exists())
        self.assertEqual([], [p.name for p in (self.tmp / "backups").glob(".bestiary-credit.*")]
                         if (self.tmp / "backups").exists() else [])
        # A failure is not tried again for a day (each cause below is, here).
        stamp = self.tmp / "backups" / BACKFILL.BACKOFF_FILE
        self.assertTrue(stamp.exists())
        if shutil.which("git"):
            stamp.unlink()
            empty = self.tmp / "empty-state"
            empty.mkdir()
            subprocess.run(["git", "init", "-q"], cwd=empty, check=True)
            with contextlib.redirect_stderr(io.StringIO()):
                self.assertNotEqual(0, BACKFILL.main(["--root", str(self.tmp),
                                                      "--state-repo", str(empty)]))
            self.assertFalse(out.exists())
        # An empty log/ (and no state clone asked for).
        (self.tmp / "log" / "progress.tsv").unlink()
        stamp.unlink(missing_ok=True)
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertNotEqual(0, BACKFILL.main(["--root", str(self.tmp), "--no-state-repo"]))
        self.assertFalse(out.exists())

    def test_force_writes_the_next_generation(self) -> None:
        out = self.tmp / "backups" / "bestiary-credit.tsv"
        log = self.tmp / "log" / "progress.tsv"
        log.write_text(self.row("slain", 70001, 301), encoding="latin-1")
        self.assertEqual(0, BACKFILL.main(["--root", str(self.tmp), "--no-state-repo"]))
        self.assertEqual("# generation 2", out.read_text().splitlines()[0])
        log.write_text(self.row("slain", 70001, 301) + self.row("slain", 70001, 305),
                       encoding="latin-1")
        self.assertEqual(0, BACKFILL.main(["--root", str(self.tmp), "--no-state-repo",
                                           "--force"]))
        text = out.read_text()
        self.assertEqual("# generation 3", text.splitlines()[0])
        self.assertIn("Zalpha\t301,305\t", text)
        # Never backwards: the game would skip a generation it has had.
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertNotEqual(0, BACKFILL.main(["--root", str(self.tmp), "--no-state-repo",
                                                  "--force", "--generation", "3"]))
        self.assertEqual(0, BACKFILL.main(["--root", str(self.tmp), "--no-state-repo",
                                           "--force", "--generation", "7"]))
        self.assertEqual("# generation 7", out.read_text().splitlines()[0])

    @unittest.skipUnless(shutil.which("git"), "git is required")
    def test_the_git_history_before_each_trim_is_read(self) -> None:
        repo = self.tmp / "state"
        (repo / "log").mkdir(parents=True)
        env = dict(os.environ, GIT_AUTHOR_NAME="t", GIT_AUTHOR_EMAIL="t@t",
                   GIT_COMMITTER_NAME="t", GIT_COMMITTER_EMAIL="t@t")

        def commit(text: str) -> None:
            (repo / "log" / "progress.tsv").write_text(text, encoding="latin-1")
            subprocess.run(["git", "add", "-A"], cwd=repo, env=env, check=True)
            subprocess.run(["git", "commit", "-qm", "sync"], cwd=repo, env=env, check=True)

        subprocess.run(["git", "init", "-q"], cwd=repo, check=True)
        first = self.row("slain", 70001, 300)
        commit(first)
        commit(first + self.row("slain", 70001, 305))           # grows
        commit(self.row("slain", 70001, 309))                    # trimmed: smaller
        commit(self.row("slain", 70001, 309) + self.row("consider", 70001, 301))
        self.assertEqual(2, len(BACKFILL.history_blobs(repo)))
        # The game's own log beside it (nothing new in it).
        (self.tmp / "log" / "progress.tsv").write_text(
            self.row("slain", 70001, 309), encoding="latin-1")
        self.assertEqual(0, BACKFILL.main(["--root", str(self.tmp), "--state-repo", str(repo)]))
        text = (self.tmp / "backups" / "bestiary-credit.tsv").read_text(encoding="latin-1")
        self.assertIn("Zalpha\t300,305,309\t300-301,305,309\t-", text)


@unittest.skipIf(SKIP, SKIP or "")
class LiveBestiaryTests(unittest.TestCase):
    def test_seen_kills_groups_achievements_and_remort(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zbeastone", Levl=54, Room=PLAINS_ROOM, Cla=0, Hit=60, Dam=60,
                 HMV="3000 3000 100 100 100 100", HMVP="3000 100 100")
            make(mud, "Zbeasttwo", Levl=50, Room=PLAINS_ROOM, Hit=60, Dam=60,
                 HMV="3000 3000 100 100 100 100", HMVP="3000 100 100")
            make(mud, "Zbeastbeg", Levl=50, Room=BEGGAR_ROOM, Hit=60, Dam=60,
                 HMV="3000 3000 100 100 100 100", HMVP="3000 100 100")
            # Every Plains kind but Sorbus already slain.
            add_lines(mud, "Zbeastone", ["AchSet bestiary-slain 300 305 309 ~"])
            boot = mud.server_output()
            rows = re.search(r"Achievements: (\d+) rows, (\d+) of them the bestiary's", boot)
            self.assertIsNotNone(rows, boot[-2000:])
            data = BUILD.build()
            expected = sum(1 for a in data["areas"] if len(a["mobs"]) >= 3)
            expected += sum(1 for n in (10, 25, 50) if n <= expected) + 1 + len(data["holidays"])
            self.assertEqual(expected, int(rows.group(2)))

            with mud.connect(timeout=120) as one, mud.connect(timeout=120) as two, \
                    mud.connect(timeout=120) as beg:
                login(one, "Zbeastone", PW)
                login(two, "Zbeasttwo", PW)
                login(beg, "Zbeastbeg", PW)
                for c in (one, two, beg):
                    run(c, "scroll 0", 0.8)
                # Seen: Sorbus is in the room; the druid and Shudde-M'ell
                # are unique and unseen; the rabbit is common.
                view = run(two, "bestiary plains", 3.0)
                self.assertIn("Plains of the North", view)
                self.assertIn("Sorbus the Hermit", view)
                self.assertIn("the cute rabbit", view)
                self.assertNotIn("Aruncus", view)
                self.assertEqual(2, view.count("???"), view)
                overview = run(two, "bestiary", 3.0)
                self.assertRegex(overview, r"Plains of the North\s+0/4")
                self.assertIn("BESTIARY HOLIDAYS", overview)
                self.assertIn("Pilgrim's Bounty", run(two, "bestiary holidays", 3.0))
                # The ordinary beggar seen out of season does not name
                # Hallows End's unique one.
                hallows = run(beg, "bestiary hallows", 3.0)
                self.assertIn("Hallows End", hallows)
                self.assertNotIn("pumpkin-bowl", hallows)

                run(two, "follow zbeastone", 1.0)
                run(one, "group zbeasttwo", 1.0)
                fight = kill(one, "hermit")
                self.assertIn("is DEAD", fight, fight[-1500:])
                self.assertIn("Scourge of Plains of the North", fight, fight[-1500:])
                two.drain(2.0)
                self.assertIn("Plains of the North (1/4)", two.transcript)
                # Out of season the beggar is the ordinary one.
                beggar = kill(beg, "beggar")
                self.assertIn("is DEAD", beggar, beggar[-1500:])
                self.assertIn("City of Dresden (1/", beggar)
                self.assertNotIn("Hallows End", beggar)
                for c in (one, two, beg):
                    quit_out(self, c)

            first = saved(mud, "Zbeastone")
            self.assertTrue(PLAINS <= set_ids(first, "bestiary-slain"))
            self.assertIn(SORBUS, set_ids(first, "bestiary-seen"))
            self.assertRegex(first, r"Achv bestiary-plains \d+")
            # New, and no credit file: not marked; a later file's line for
            # it could only repeat what it holds.
            self.assertRegex(first, r"(?m)^BestVer 0$")
            second = saved(mud, "Zbeasttwo")
            self.assertEqual({SORBUS}, set_ids(second, "bestiary-slain"))
            self.assertNotIn("Achv bestiary-plains", second)
            self.assertNotIn("bestiary-holiday", saved(mud, "Zbeastbeg"))

            # A remort keeps it all, and a reload reads it back.
            with mud.connect(timeout=120) as one:
                login(one, "Zbeastone", PW)
                run(one, "scroll 0")
                self.assertIn("4 of 4 kinds slain", run(one, "bestiary plains", 3.0))
                run(one, "remort %s cleric none human" % PW, 4.0)
                one.send("quit")
                self.assertTrue(one.wait_closed())
            again = saved(mud, "Zbeastone")
            self.assertTrue(PLAINS <= set_ids(again, "bestiary-slain"))
            self.assertRegex(again, r"Achv bestiary-plains \d+")

    def test_back_credit_once_and_the_meta_at_login(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zcredit", Levl=20, Room=4207)
            make(mud, "Zscholar", Levl=20, Room=4207)
            serial = int(re.search(r"(?m)^Serial (\d+)$", saved(mud, "Zcredit")).group(1))
            # No credit file yet (the deploy's backfill failed): an old
            # character is not marked, so a later run still reaches them.
            patch_player_file(mud, "Zcredit", BestVer=0)
            with mud.connect(timeout=120) as client:
                login(client, "Zcredit", PW)
                client.drain(1.0)
                client.send("quit")
                self.assertTrue(client.wait_closed())
            self.assertRegex(saved(mud, "Zcredit"), r"(?m)^BestVer 0$")
            # A rotated copy beside the game's own log: synthetic rows.
            rows = ["1767000000\t%s\t%d\t20\t0\t0\t100\t100\t%d\t4\tplains.are\t-\n"
                    % (kind, serial, vnum) for kind, vnum in
                    (("slain", 300), ("consider", 305), ("engage", 99999))]
            (mud.root / "log" / "progress.tsv.1").write_text("".join(rows), encoding="latin-1")
            self.assertEqual(0, BACKFILL.main(["--root", str(mud.root), "--no-state-repo"]))
            patch_player_file(mud, "Zcredit", BestVer=0)

            # Ten smallest areas complete: their rows and the first meta.
            data = BUILD.build()
            small = sorted((a for a in data["areas"] if len(a["mobs"]) >= 3),
                           key=lambda a: len(a["mobs"]))[:10]
            vnums = sorted({v for a in small for v, _c, _n in a["mobs"]})
            add_lines(mud, "Zscholar", ["AchSet bestiary-slain %s ~" % " ".join(map(str, vnums))])

            with mud.connect(timeout=120) as client:
                login(client, "Zcredit", PW)
                client.drain(1.5)
                self.assertIn("Your bestiary remembers 1 slain and 2 seen.", client.transcript)
                client.send("quit")
                self.assertTrue(client.wait_closed())
            text = saved(mud, "Zcredit")
            self.assertEqual({300}, set_ids(text, "bestiary-slain"))
            self.assertEqual({300, 305}, set_ids(text, "bestiary-seen"))
            self.assertRegex(text, r"(?m)^BestVer 2$")
            with mud.connect(timeout=120) as client:
                login(client, "Zcredit", PW)
                client.drain(1.5)
                self.assertNotIn("Your bestiary remembers", client.transcript)
                client.send("quit")
                self.assertTrue(client.wait_closed())

            # A rerun (--force) from a fuller log is the next generation:
            # the character gets only what it lacks, once.
            more = ["1767000000\t%s\t%d\t20\t0\t0\t100\t100\t%d\t4\tplains.are\t-\n"
                    % (kind, serial, vnum) for kind, vnum in
                    (("slain", 305), ("consider", 309))]
            with open(mud.root / "log" / "progress.tsv.1", "a", encoding="latin-1") as fh:
                fh.write("".join(more))
            self.assertEqual(0, BACKFILL.main(["--root", str(mud.root), "--no-state-repo",
                                               "--force"]))
            for expect in ("Your bestiary remembers 1 slain and 1 seen.", None):
                with mud.connect(timeout=120) as client:
                    login(client, "Zcredit", PW)
                    client.drain(1.5)
                    if expect:
                        self.assertIn(expect, client.transcript)
                    else:
                        self.assertNotIn("Your bestiary remembers", client.transcript)
                    client.send("quit")
                    self.assertTrue(client.wait_closed())
            text = saved(mud, "Zcredit")
            self.assertEqual({300, 305}, set_ids(text, "bestiary-slain"))
            self.assertEqual({300, 305, 309}, set_ids(text, "bestiary-seen"))
            self.assertRegex(text, r"(?m)^BestVer 3$")

            with mud.connect(timeout=120) as client:
                login(client, "Zscholar", PW)
                client.drain(1.0)
                client.send("quit")
                self.assertTrue(client.wait_closed())
            text = saved(mud, "Zscholar")
            self.assertRegex(text, r"Achv bestiary-areas-10 \d+")
            for area in small:
                self.assertRegex(text, r"Achv bestiary-%s \d+" % re.escape(area["key"]))
            self.assertNotIn("Achv bestiary-areas-25", text)

    def test_a_broken_holiday_and_junk_holiday_ids(self) -> None:
        """A holiday whose only mobile is past the id scale is left with no
        kinds: it gets no achievement (target 0 would be everyone's at
        login). A saved holiday set keeps known holidays' ids only."""
        with LiveMud() as mud:
            make(mud, "Zjunk", Levl=20, Room=4207)
            dat = mud.root / "area" / "bestiary.dat"
            text = dat.read_text(encoding="latin-1")
            text = text.replace("\nend\n", "\nholiday\t9\tzempty\tZempty Fair\t-\n"
                                "hmob\t%d\tvisitor\t1\ta stray giant\nend\n"
                                % (100000 + BEGGAR))
            dat.write_text(text, encoding="latin-1")
            good = 100000 + BEGGAR
            add_lines(mud, "Zjunk", [
                "AchSet bestiary-holiday 7 %d 500001-500300 9999999 ~" % good,
                "AchSet bestiary-holiday-seen 1-9999999 ~",
            ])
            mud.restart()
            boot = mud.server_output()
            self.assertIn("is too large for a holiday id", boot)
            with mud.connect(timeout=120) as client:
                login(client, "Zjunk", PW)
                client.drain(1.0)
                client.send("quit")
                self.assertTrue(client.wait_closed())
            saved_text = saved(mud, "Zjunk")
            self.assertNotIn("bestiary-holiday-zempty", saved_text)
            self.assertEqual({good}, set_ids(saved_text, "bestiary-holiday"))
            seen = set_ids(saved_text, "bestiary-holiday-seen")
            # The whole range read as known holidays' ids only, and the
            # budget not spent on the junk before them.
            self.assertTrue(seen)
            self.assertTrue(all(i // 100000 in (1, 2, 3, 9) and i % 100000 for i in seen))
            self.assertIn(100001, seen)

    def test_a_holiday_kill_counts_in_its_holiday(self) -> None:
        with LiveMud(extra_env={"TOC_SEASON": "halloween"}) as mud:
            make(mud, "Zhallow", Levl=50, Room=BEGGAR_ROOM, Hit=60, Dam=60,
                 HMV="3000 3000 100 100 100 100", HMVP="3000 100 100")
            with mud.connect(timeout=120) as client:
                login(client, "Zhallow", PW)
                run(client, "scroll 0")
                self.assertIn("Hallows End (holiday)", client.sync("bestiary", timeout=60))
                fight = kill(client, "beggar")
                self.assertIn("is DEAD", fight, fight[-1500:])
                self.assertIn("Hallows End (1/", fight)
                # Read to a barrier, not for a fixed 3 s: the kill's lag
                # (a round, do_kill) can still be running when the fight
                # ends at once, and under load BESTIARY HALLOWS answered
                # after the window -- '' in CI 47079765294 (the beggar was
                # dead and counted: the lines above passed).
                self.assertIn("the pumpkin-bowl beggar",
                              client.sync("bestiary hallows", timeout=60))
                client.send("quit")
                self.assertTrue(client.wait_closed())
            text = saved(mud, "Zhallow")
            self.assertEqual({100000 + BEGGAR}, set_ids(text, "bestiary-holiday"))
            self.assertIn(100000 + BEGGAR, set_ids(text, "bestiary-holiday-seen"))
            self.assertIn(BEGGAR, set_ids(text, "bestiary-slain"))


if __name__ == "__main__":
    unittest.main()
