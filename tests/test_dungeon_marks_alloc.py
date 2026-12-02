"""The gear-scaling marks cache (src/dungeon_compare.c, dg_build) under a
refused allocation.

A refused realloc used to raise the slot's capacity anyway, so the next
eligible piece was written past the old block; and a refused window left
the cache marked built, so the marks stayed empty until the next reboot.
Now a refused allocation frees what the build holds, leaves every mark
empty and the cache unbuilt, and the next use builds again.

TOC_DUNGEON_ALLOC_FAIL=N refuses the build's Nth allocation since boot,
once (1 is the window; the test asserts from the server's log which kind
it refused). It is for tests only: nothing that starts the game may name it.
Under the sanitizer build (TOC_SERVER_BINARY) an out-of-bounds write fails
the test through LiveMud's sanitizer check.
"""
from __future__ import annotations

import re
import subprocess
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
KNOB = "TOC_DUNGEON_ALLOC_FAIL"
# The 17th allocation is a growth past 64 pieces in this world (the test
# checks the server's log says so; if the world changes, pick another).
GROWTH = 17
ROW = re.compile(r"^\s+(\w+)\s+x\d\s+(\S+) \[(\d+)\]\s+(\S+) \[(\d+)\]$", re.M)


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 2]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def marks(staff) -> tuple[list, str]:
    out = staff.must("dungeon gear marks warrior 30", "Marks for a level 30 warrior")
    summary = re.search(r"^Median \S+, best \S+\.$", out, re.M)
    assert summary, out
    return ROW.findall(out), summary.group(0)


class NeverInProductionTests(unittest.TestCase):
    # Where the variable may be named: the code that reads it, the tests
    # that start servers with it, and writing about it.
    ALLOWED = ("src/dungeon_compare.c", "tests/")

    def test_nothing_that_starts_the_game_sets_it(self) -> None:
        files = subprocess.run(["git", "ls-files"], cwd=ROOT, capture_output=True,
                               text=True, check=True).stdout.split()
        self.assertIn("deploy/windows-vm/toc-game.service", files)
        offenders = []
        for name in files:
            if name.startswith(self.ALLOWED) or name.endswith(".md"):
                continue
            path = ROOT / name
            if not path.is_file() or path.is_symlink():
                continue
            try:
                text = path.read_bytes().decode("latin-1")
            except OSError:
                continue
            if KNOB in text:
                offenders.append(name)
        self.assertEqual(offenders, [], "only tests may refuse the marks' allocations")

    def test_the_start_paths_named(self) -> None:
        for name in ("scripts/docker-entrypoint.sh", "scripts/toc_run_game.sh",
                     "deploy/windows-vm/toc-game.service", "deploy/windows-vm/toc-deploy",
                     "deploy/windows-vm/toc-auto-deploy", "deploy/windows-vm/oracle.env.example",
                     "startup.sh", "toc.sh"):
            path = ROOT / name
            self.assertTrue(path.is_file(), name)
            self.assertNotIn(KNOB, path.read_text(encoding="latin-1"), name)


class SourceTests(unittest.TestCase):
    def test_capacity_follows_the_memory(self) -> None:
        build = body(src("dungeon_compare.c"), "static void dg_build( void )")
        # The capacity is raised only after the allocation succeeded.
        self.assertNotIn("cap[g] = cap[g] * 2", build)
        self.assertLess(build.index("pieces[g] = more;"), build.index("cap[g] = want;"))
        # Built is said last, after every allocation went through.
        self.assertGreater(build.index("dg_built = true;"), build.rindex("dg_alloc("))
        self.assertNotIn("malloc(", build)
        self.assertNotIn("realloc(", build.replace("dg_alloc(", ""))


@unittest.skipIf(SKIP is not None, SKIP or "")
class RefusedAllocationTests(unittest.TestCase):
    def run_world(self, knob: int | None) -> tuple[list, str, list, str, str]:
        env = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
        if knob is not None:
            env[KNOB] = str(knob)
        with LiveMud(clock="freeze", extra_env=env) as mud:
            make(mud, "Zdmastaff", Levl=70, Room=HALL)
            with mud.connect() as staff:
                login(staff, "Zdmastaff", PW)
                log = mud.root / "server-output.log"
                before = log.read_text(encoding="latin-1")
                rows1, sum1 = marks(staff)
                rows2, sum2 = marks(staff)
                after = log.read_text(encoding="latin-1")
        # Nothing built the marks before the command (it would have
        # spent the refusal out of sight).
        self.assertNotIn("dg_alloc: refused", before)
        return rows1, sum1, rows2, sum2, after

    def test_refused_allocations_leave_nothing_and_build_again(self) -> None:
        base_rows, base_sum, again_rows, again_sum, base_log = self.run_world(None)
        self.assertNotIn("dg_alloc", base_log)
        self.assertEqual((base_rows, base_sum), (again_rows, again_sum))
        self.assertEqual(len(base_rows), 15)
        self.assertTrue(all(int(r[2]) and int(r[4]) for r in base_rows), base_rows)

        for knob, said in ((1, r"refused \(TOC_DUNGEON_ALLOC_FAIL\): the window"),
                           (GROWTH, r"refused \(TOC_DUNGEON_ALLOC_FAIL\), growing from ([1-9]\d*) pieces")):
            with self.subTest(knob=knob):
                rows1, sum1, rows2, sum2, log = self.run_world(knob)
                self.assertIn("TOC_DUNGEON_ALLOC_FAIL is set (tests only)", log)
                self.assertRegex(log, said, f"allocation {knob} is no longer that kind; pick another")
                self.assertIn("no gear marks until the next use", log)
                # The failed build left no partial marks: every row empty.
                self.assertEqual(len(rows1), 15)
                self.assertEqual({(r[1], r[2], r[3], r[4]) for r in rows1},
                                 {("0.0", "0", "0.0", "0")}, rows1)
                # The very next use (the summary line asks again) built
                # them whole, and they stay.
                self.assertEqual(sum1, base_sum)
                self.assertEqual((rows2, sum2), (base_rows, base_sum))
                self.assertEqual(log.count("dg_alloc: refused"), 1)


if __name__ == "__main__":
    unittest.main()
