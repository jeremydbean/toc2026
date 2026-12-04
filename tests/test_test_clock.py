"""TESTCLOCK: the live tests move game time themselves (src/testclock.c).

Tests that waited in real time for a combat round or a tick failed on a
loaded CI runner (2026-12-01). TESTCLOCK runs the main loop's own round
and tick functions at once, and only in a server started with
TOC_TEST_CLOCK; anywhere else it is no command at all. Nothing that starts
the real game may set that variable. Synthetic Z characters in a
disposable world.
"""
from __future__ import annotations

import os
import re
import subprocess
import time
import unittest
from pathlib import Path

from live_mud import (SPARRING_FLOOR, SPARRING_GUARD, LiveMud, advance, create_character,
                      login, patch_player_file, skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zclockpw12"


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def cpu_seconds(pid: int) -> float:
    """User and system CPU a process has used: /proc on Linux, ps elsewhere."""
    stat = Path(f"/proc/{pid}/stat")
    if stat.exists():
        fields = stat.read_text().rsplit(")", 1)[1].split()
        return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")
    said = subprocess.run(["ps", "-o", "cputime=", "-p", str(pid)], capture_output=True,
                          text=True, check=True).stdout.strip()      # [[dd-]hh:]mm:ss.cc
    secs = 0.0
    for part in said.split("-")[-1].split(":"):
        secs = secs * 60 + float(part)
    return secs


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


class NeverInProductionTests(unittest.TestCase):
    # Where the variable may be named at all: the clock itself, the tests
    # that start servers with it, and writing about it.
    ALLOWED = ("src/testclock.c", "src/testclock.h", "tests/")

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
            if "TOC_TEST_CLOCK" in text:
                offenders.append(name)
        self.assertEqual(offenders, [], "only tests may start a server with the test clock")

    def test_the_start_paths_named(self) -> None:
        # Read by name too, so a moved file cannot slip out of the scan.
        for name in ("scripts/docker-entrypoint.sh", "scripts/toc_run_game.sh",
                     "deploy/windows-vm/toc-game.service", "deploy/windows-vm/toc-deploy",
                     "deploy/windows-vm/toc-auto-deploy", "deploy/windows-vm/oracle.env.example",
                     "startup.sh", "toc.sh"):
            path = ROOT / name
            self.assertTrue(path.is_file(), name)
            self.assertNotIn("TOC_TEST_CLOCK", path.read_text(encoding="latin-1"), name)


class FastInputNeverInProductionTests(unittest.TestCase):
    """TOC_TEST_FAST_INPUT=1 (comm.c, loop_stall) serves a test's commands
    between pulses. tests/live_mud.py sets it for a world that asks
    (LiveMud(fast_input=True)); nothing that starts a real game may
    (Dec 4, 2026)."""

    ALLOWED = ("src/comm.c", "tests/")

    def test_nothing_that_starts_the_game_sets_it(self) -> None:
        files = subprocess.run(["git", "ls-files"], cwd=ROOT, capture_output=True,
                               text=True, check=True).stdout.split()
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
            if "TOC_TEST_FAST_INPUT" in text:
                offenders.append(name)
        self.assertEqual(offenders, [], "only tests may start a server serving between pulses")
        harness = (ROOT / "tests" / "live_mud.py").read_text(encoding="utf-8")
        # Only a world that asks: never inherited, never the default.
        self.assertIn('env.pop("TOC_TEST_FAST_INPUT", None)', harness)
        self.assertIn("fast_input: bool = False", harness)

    def test_between_pulses_nothing_moves_but_the_command(self) -> None:
        comm = src("comm.c")
        stall = comm.split("static void loop_stall(", 1)[1].split("\n}\n", 1)[0]
        # Input, commands and output -- never the world's update.
        self.assertNotIn("update_handler", stall)
        self.assertIn("loop_run_commands( TRUE )", stall)
        ready = comm.split("static bool loop_line_ready(", 1)[1].split("\n}\n", 1)[0]
        # A lagged line waits for the pulses, which count its lag down.
        self.assertIn("d->character->wait > 0", ready)
        runner = comm.split("static int loop_run_commands(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("if ( fast && !loop_line_ready( d ) )", runner)
        # Off in a real game and by default: only TOC_TEST_FAST_INPUT=1.
        switch = comm.split("static bool loop_fast_input(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn('getenv( "TOC_TEST_FAST_INPUT" )', switch)
        self.assertIn('!strcmp( env, "1" )', switch)
        self.assertNotIn("testclock", switch)
        # A line held by lag (incomm) is not read past: its socket is not
        # watched, or more input would wake the select at once, every time.
        self.assertRegex(stall, r"if \( d->incomm\[0\] == '\\0' \)\s*FD_SET\( d->descriptor, &in_set \);")
        # Output with no command behind it (a new connection's greeting) is
        # written when the socket takes it, and a SHUTDOWN typed between
        # pulses ends the wait.
        self.assertIn("FD_SET( d->descriptor, &wait_out );", stall)
        self.assertIn("select( maxdesc + 1, &in_set, &wait_out, NULL, &left )", stall)
        self.assertRegex(stall, r"loop_write_output\( &out_set \);\s*/\*[^*]*\*/\s*if \( merc_down \)\s*return;")
        # nanny or a command may close the connection: nothing of a released
        # descriptor is touched after.
        self.assertEqual(runner.count("if ( !desc_is_live( d ) )"), 2)


@unittest.skipIf(SKIP is not None, SKIP or "")
class FastInputLiveTests(unittest.TestCase):
    """What loop_stall does with input it may not run yet (review, Dec 4,
    2026): a line held by lag, with more typed behind it, must wait without
    the wait between pulses spinning on the socket; and the next lines run
    in order once the lag is out."""

    def test_a_lagged_line_with_more_behind_it_waits_without_a_spin(self) -> None:
        with LiveMud(fast_input=True) as mud:
            make(mud, "Zfaststaff", Levl=70, Room=4207)
            make(mud, "Zfastthief", Cla=2, Gui=2, Levl=50, Room=4207)
            log = (mud.root / "server-output.log").read_text(encoding="latin-1")
            self.assertIn("TEST: commands are served between pulses", log)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as t:
                login(st, "Zfaststaff", PW)
                login(t, "Zfastthief", PW)
                st.must("set skill zfastthief search 100", "skill set to 100")
                t.sync("look")
                # SEARCH's lag is 24 pulses: six seconds.
                t.send("search north")
                t.send("say one")
                time.sleep(1.0)     # a pulse has taken SAY ONE in; the lag holds it
                before = cpu_seconds(mud.proc.pid)
                t.send("say two")   # more input behind the held line
                time.sleep(3.0)
                spent = cpu_seconds(mud.proc.pid) - before
                self.assertNotIn("You say 'one'", t.transcript, "the lag held it")
                self.assertLess(spent, 1.0, "the wait between pulses spun on the socket "
                                "for %.2f s of three" % spent)
                t.expect("You say 'two'", timeout=30)
                said = re.sub(r"\x1b\[[0-9;]*m|\{[0-9A-F]{2}", "", t.transcript)
                self.assertLess(said.index("You say 'one'"), said.index("You say 'two'"))


class SourceTests(unittest.TestCase):
    def test_no_command_table_row_and_a_hook_before_the_lookup(self) -> None:
        interp = src("interp.c")
        table = interp.split("cmd_table	[] =", 1)[1].split("/* End of list. */", 1)[0]
        self.assertNotIn('"testclock"', table)
        body = interp.split("static void interpret_body( CHAR_DATA *ch, char *argument )\n{", 1)[1]
        self.assertLess(body.index("testclock_command( ch, command, argument )"),
                        body.index("full_name_command( ch, command, argument, trust, &rest )"))
        # After the freeze and petrify refusals, which come first.
        self.assertLess(body.index("PLR_FREEZE"), body.index("testclock_command("))

    def test_the_same_functions_as_the_main_loop_and_no_reentry(self) -> None:
        update = src("update.c")
        handler = update.split("void update_handler( void )\n{", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("run_pulse( TRUE );", handler)
        pulse = update.split("static void run_pulse( bool whole )\n{", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("update_round( );", pulse)
        self.assertIn("update_tick( );", pulse)
        self.assertNotIn("violence_update", pulse)
        self.assertNotIn("char_update", pulse)
        # Frozen, the wall clock's pulses run no game-driven update and do
        # not even count towards one: PULSE n holds the same rounds however
        # it is split (2026-12-02: 228 pulses held 18 to 21 rounds), and no
        # aggressive mobile jumps a test's mortal on the wall clock
        # (2026-12-03: test_dungeon_mudlet_map, test_dungeon_phase3b).
        self.assertIn("bool held = testclock_frozen();", pulse)
        for counter in ("pulse_area", "pulse_violence", "pulse_point"):
            self.assertIn(f"whole && !held && --{counter} <= 0", pulse)
        for counter in ("pulse_room", "pulse_mobile", "pulse_disaster", "pulse_hunting",
                        "pulse_aggr", "pulse_dtrap", "pulse_event"):
            self.assertRegex(pulse, rf"!held && --{counter}\s*<= ?0")
        # Only the bookkeeping is left to the wall clock.
        self.assertIn("if ( whole && --pulse_memory <= 0 )", pulse)
        # A frozen ROUND or TICK runs that much of the world's time first.
        world = update.split("void update_world_pulse( void )\n{", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("run_pulse( FALSE );", world)
        # Nor do mobiles wander on the wall clock (2026-12-02: a villager
        # walked off and a 34-mobile scream counted 33).
        mobiles = update.split("void mobile_update( void )\n{", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("!IS_SET(ch->act, ACT_SENTINEL)\n\t&& !testclock_frozen()", mobiles)
        tick = update.split("void update_tick( void )\n{", 1)[1].split("\n}\n", 1)[0]
        order = [tick.index(f) for f in ("weather_update", "char_update", "btick_update",
                                         "obj_update", "room_aff_update", "component_update")]
        self.assertEqual(order, sorted(order))
        clock = src("testclock.c")
        self.assertIn("world = PULSE_VIOLENCE;", clock)
        self.assertIn("world = update_tick_pulses( );", clock)
        self.assertIn("update_world_pulse( );", clock)
        self.assertIn('getenv( "TOC_TEST_CLOCK" )', clock)
        self.assertIn("get_trust( ch ) < IMPLEMENTOR", clock)
        self.assertIn("clock_driving || update_handler_active()", clock)
        self.assertIn("log_string( line );", clock)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_without_the_variable_it_is_no_command(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zclockoff", Levl=70, Room=4207)
            with mud.connect(timeout=120) as st:
                login(st, "Zclockoff", PW)
                said = st.sync("testclock round 1")
                self.assertIn("Huh?", said)
                self.assertNotIn("Test clock", said)
                self.assertNotIn("testclock", st.sync("wizhelp").lower())
            self.assertNotIn("TESTCLOCK", (mud.root / "server-output.log")
                             .read_text(encoding="latin-1"))

    def test_rounds_and_ticks_exactly_under_a_frozen_clock(self) -> None:
        with LiveMud(fixtures=True, clock="freeze") as mud:
            make(mud, "Zclockstaff", Levl=70, Room=SPARRING_FLOOR)
            # Two thieves: Tumble waits a minute of the wall clock between uses.
            make(mud, "Zclockthief", Cla=2, Gui=2, Levl=50, Room=SPARRING_FLOOR, Wimpy=0)
            make(mud, "Zclockrogue", Cla=2, Gui=2, Levl=50, Room=SPARRING_FLOOR, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as t, \
                    mud.connect(timeout=120) as r:
                login(st, "Zclockstaff", PW)
                login(t, "Zclockthief", PW)
                login(r, "Zclockrogue", PW)
                # Only staff of the top rank; a mortal is answered Huh?.
                self.assertIn("Huh?", t.sync("testclock round"))
                self.assertIn("Test clock: frozen.", st.sync("testclock"))
                self.assertIn("a count is 1 to 1000", st.sync("testclock round 0"))
                self.assertIn("Syntax: TESTCLOCK", st.sync("testclock hours"))
                for n in ("zclockthief", "zclockrogue"):
                    st.must(f"set skill {n} tumble 100", "skill set to 100")
                    st.sync(f"set char {n} hp 4000")
                    st.sync(f"restore {n}")

                # Out of a fight, a round effect ends at the next tick -- and
                # under a frozen clock, only at the tick the test runs.
                tumble(t)
                self.assertIn("Tumble: far harder to hit, 3 more rounds.", t.sync("affects"))
                advance(st, rounds=5)
                self.assertIn("Tumble: far harder to hit, 3 more rounds.", t.sync("affects"))
                mark = len(t.transcript)
                self.assertIn("Test clock: ran 1 tick.", advance(st, ticks=1))
                self.assertIn("You stop tumbling and find your feet.", t.heard(mark))
                self.assertNotIn("Tumble:", t.sync("affects"))

                # In a fight it counts down one a round, and nothing else
                # moves it: real seconds pass and it is where it was.
                st.must(f"load mob {SPARRING_GUARD}", "You create")
                st.sync("set mob sparring hp 60000")
                st.sync("restore sparring")
                r.sync("kill guard")
                tumble(r)
                self.assertIn("Tumble: far harder to hit, 3 more rounds.", r.sync("affects"))
                r.drain(4.0)        # more than a round of the wall clock
                self.assertIn("Tumble: far harder to hit, 3 more rounds.", r.sync("affects"))
                advance(st, rounds=1)
                self.assertIn("Tumble: far harder to hit, 2 more rounds.", r.sync("affects"))
                mark = len(r.transcript)
                self.assertIn("Test clock: ran 2 rounds.", advance(st, rounds=2))
                self.assertIn("You stop tumbling and find your feet.", r.heard(mark))
                self.assertNotIn("Tumble:", r.sync("affects"))
                st.sync("peace")
                st.must("testclock thaw", "Test clock: running.")
                self.assertIn("Test clock: running.", st.sync("testclock"))
            log = (mud.root / "server-output.log").read_text(encoding="latin-1")
            self.assertIn("TESTCLOCK: test clock on, frozen", log)
            # Every use is logged, the refused ones too.
            self.assertIn("TESTCLOCK: Zclockstaff: round 1", log)
            self.assertIn("TESTCLOCK: Zclockstaff: hours", log)

    def test_a_frozen_clock_holds_aggression_until_advanced(self) -> None:
        with LiveMud(fixtures=True, clock="freeze") as mud:
            make(mud, "Zclockag", Levl=70, Room=SPARRING_FLOOR)
            make(mud, "Zclockprey", Levl=50, Room=SPARRING_FLOOR, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as p:
                login(st, "Zclockag", PW)
                login(p, "Zclockprey", PW)
                # Level 50 by its file alone: the pools a level-50 body has
                # (live_mud.default_pools), not a fresh character's 20.
                self.assertRegex(st.sync("stat char zclockprey"),
                                 r"Hp: 510/510\s+Mana: 345/345\s+End: 394/394")
                st.sync("set char zclockprey hp 30000")
                st.sync("restore zclockprey")
                st.must(f"load mob {TROLL}", "You create")
                # Unfrozen, an aggressive troll attacks on half of the
                # once-a-second passes; frozen, never on the wall clock.
                p.drain(4.0)
                self.assertEqual(troll_fighting(st), "(none)")
                advance_until_fighting(self, st, aggr=1)
                st.sync("peace")
                st.sync("purge troll")

                # A frozen ROUND runs a round's worth of the world's pulses
                # (three aggression passes) before the round.
                st.must(f"load mob {TROLL}", "You create")
                p.drain(2.0)
                self.assertEqual(troll_fighting(st), "(none)")
                advance_until_fighting(self, st, rounds=1)
                st.sync("peace")
                st.sync("purge troll")

                # And PULSE runs everything the main loop does.
                st.must(f"load mob {TROLL}", "You create")
                advance_until_fighting(self, st, pulses=4)
                st.sync("peace")
            log = (mud.root / "server-output.log").read_text(encoding="latin-1")
            self.assertIn("TESTCLOCK: Zclockag: aggr 1", log)


TROLL = 32704           # fixture: an aggressive level-55 sentinel


def troll_fighting(st) -> str:
    import re
    found = re.search(r"Fighting: (\S+)", st.sync("stat mob troll"))
    assert found, st.transcript[-800:]
    return found.group(1).lower()


def advance_until_fighting(test, st, limit: int = 40, **step) -> None:
    for _ in range(limit):
        advance(st, **step)
        if troll_fighting(st) == "zclockprey":
            return
    test.fail(f"the troll never attacked in {limit} steps of {step}")


def tumble(client) -> None:
    for _ in range(6):
        if "rolling tumble" in client.sync("tumble"):
            return
    raise AssertionError("never tumbled:\n" + client.transcript[-1500:])

if __name__ == "__main__":
    unittest.main()
