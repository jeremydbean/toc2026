"""The dungeon herald (mob 2411, dresden.are; src/dungeon_herald.c).

The owner asked for a herald "running around Dresden yelling instructions",
then: "don't get annoying, just make it clear." So these hold him to:

  - a few plain lines a state (closed: "open soon"; open: where, how to
    start, levels, rewards, HELP DUNGEON or the Oracle), each short and
    without colour codes of its own;
  - one SAY at most every 4 to 5 minutes (60 to 75 of his beats, a beat
    being a mobile update, PULSE_MOBILE = 16 pulses), only in his room;
  - never the same line to the same player within 30 minutes (450 beats);
  - one YELL to Dresden at most every 30 minutes, and none at all unless
    somebody in Dresden has not heard one of his yells since they came;
  - nothing to a player who is AFK or has started a run today;
  - he never leaves Dresden, and nobody fights, charms or lures him;
  - he is in all three Dresden copies (the seasonal build script).

The live worlds run on a frozen test clock: the herald counts beats only
under TESTCLOCK PULSE, so 160 pulses are exactly 10 of his beats.
"""
from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, find_binary, login, patch_player_file, \
    room_of, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zherald12"
HERALD = 2411
SQUARE = 2401          # Center of Oak Tree Square: his reset
NORTH = 2402           # Northern portion of the square
HALL = 39800           # the Dungeon Warden's hall (dungeon.are, not Dresden)
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
CHUNK = 160            # pulses: 10 beats
BEATS = CHUNK // 16
SAY_GAP = 60           # beats
REPEAT = 450
YELL_GAP = 450
SAY = re.compile(r"The dungeon herald says '(.*)'")       # to the line's last quote
YELL = re.compile(r"The dungeon herald yells '(.*)'")


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def herald_lines() -> list[str]:
    text = src("dungeon_herald.c")
    table = text[text.index("herald_lines[] =\n{"):]
    table = table[:table.index("};")]
    return re.findall(r'^\s*"([^"]*)",?\s*$', table, re.M)


def dresden_rooms() -> set[int]:
    text = (ROOT / "area" / "dresden.are").read_text(encoding="latin-1")
    rooms = text[text.index("\n#ROOMS\n"):]
    rooms = rooms[:rooms.index("\n#0\n")]
    return {int(v) for v in re.findall(r"^#(\d+)$", rooms, re.M)}


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def herald_room(staff) -> int:
    reply = staff.must("stat mob crier", "Vnum: %d" % HERALD)
    found = re.search(r"Room: (-?\d+)", reply)
    assert found, reply
    return int(found.group(1))


class Listener:
    """What one connection heard from the herald, by beat."""

    # Lines no test reads, typed in turn now and then: a player whose
    # last new line is AUTO_AFK_SECS (600 real seconds) old is marked AFK,
    # and a loaded machine takes longer than that over these tests.
    FRESH = ("score", "inventory", "equipment", "affects", "who", "weather",
             "practice", "skills")

    def __init__(self, client, fresh: bool = True) -> None:
        self.client = client
        self.fresh = fresh
        self.mark = len(client.transcript)
        self.says: list[tuple[int, str]] = []
        self.yells: list[tuple[int, str]] = []
        self.reads = 0

    def read(self, beat: int) -> None:
        # Reading to a barrier also keeps the character from idling into
        # the void over the ticks the pulses run. TIME and WORTH in turn:
        # one line typed 25 times running is spam ("PUT A LID ON IT"),
        # and the game makes the typist QUIT.
        self.reads += 1
        said = self.client.heard(self.mark, barrier=("time", "worth")[self.reads % 2])
        self.mark += len(said)
        self.says += [(beat, line) for line in SAY.findall(said)]
        self.yells += [(beat, line) for line in YELL.findall(said)]
        if self.fresh and self.reads % 10 == 0:
            # No pulse runs until the next chunk, so the herald says
            # nothing in between.
            self.client.sync(self.FRESH[(self.reads // 10) % len(self.FRESH)])
            self.mark = len(self.client.transcript)


def run_beats(test, staff, listeners, beat: int, beats: int, rooms=None) -> int:
    """Move the clock on `beats` beats, CHUNK pulses at a time, reading
    every listener after each chunk (a line read after chunk k came at a
    beat in (beat - BEATS, beat]). With `rooms`, the herald's room is
    checked after every chunk and returned in it."""
    for _ in range(beats // BEATS):
        staff.must(f"testclock pulse {CHUNK}", f"Test clock: ran {CHUNK} pulse")
        beat += BEATS
        for listener in listeners:
            listener.read(beat)
        if rooms is not None:
            here = herald_room(staff)
            test.assertIn(here, rooms["dresden"], f"the herald left Dresden for {here}")
            rooms["seen"].add(here)
    return beat


def check_spacing(test, listener: Listener) -> None:
    """At most one say every SAY_GAP beats, no line again within REPEAT,
    yells YELL_GAP apart (allowing a chunk's uncertainty)."""
    beats = [b for b, _ in listener.says]
    for a, b in zip(beats, beats[1:]):
        test.assertGreaterEqual(b - a, SAY_GAP - BEATS, listener.says)
    last: dict[str, int] = {}
    for b, line in listener.says + listener.yells:
        if line in last:
            test.assertGreaterEqual(b - last[line], REPEAT - BEATS, (line, listener.says))
        last[line] = b
    ybeats = [b for b, _ in listener.yells]
    for a, b in zip(ybeats, ybeats[1:]):
        test.assertGreaterEqual(b - a, YELL_GAP - BEATS, listener.yells)


class DataTests(unittest.TestCase):
    def test_lines_are_few_short_and_plain(self) -> None:
        lines = herald_lines()
        self.assertEqual(len(lines), 11, lines)
        closed, open_ = lines[:5], lines[5:]
        for line in lines:
            self.assertLessEqual(len(line), 75, line)
            self.assertNotIn("{", line)
            self.assertNotIn("'", line.replace("warden's", ""), line)
        self.assertTrue(all("open" in line.lower() for line in (closed[0], closed[4])))
        joined = " ".join(open_)
        for words in ("DUNGEON START", "HELP DUNGEON", "DOWN", "EAST", "5 to 59", "PRAY"):
            self.assertIn(words, joined)
        self.assertIn("HELP DUNGEON", " ".join(closed))
        # The source agrees with the table's layout.
        text = src("dungeon_herald.c")
        for name, value in (("HERALD_CLOSED_SAYS", 4), ("HERALD_CLOSED_YELL", 4),
                            ("HERALD_OPEN_FIRST", 5), ("HERALD_OPEN_SAYS", 5),
                            ("HERALD_OPEN_YELL", 10), ("HERALD_SAY_MIN", 60),
                            ("HERALD_YELL_MIN", 450), ("HERALD_REPEAT", 450)):
            self.assertRegex(text, r"#define %s\s+%d\b" % (name, value))

    def test_he_is_in_every_dresden_copy(self) -> None:
        for name in ("dresden.are", "dresden_halloween.are", "dresden_xmas.are"):
            text = (ROOT / "area" / name).read_text(encoding="latin-1")
            mob = re.search(r"^#2411\nherald dungeon crier~\nthe dungeon herald~\n.*?\n#", text,
                            re.M | re.S)
            self.assertIsNotNone(mob, name)
            act = re.search(r"^human~\n(\S+) ", mob.group(0), re.M).group(1)
            for flag in "AGMVX":          # npc, stay_area, noshove, nopurge, nokill
                self.assertIn(flag, act, name)
            for flag in "BF":             # never a sentinel, never aggressive
                self.assertNotIn(flag, act, name)
            self.assertRegex(mob.group(0), r"\n0 AB 0 0\n", name)    # immune to summon, charm
            self.assertRegex(text, r"(?m)^M 0 2411\s+1\s+2401\b", name)
            self.assertRegex(text, r"(?m)^M\s+2411 spec_dungeon_herald\b", name)
        check = subprocess.run([sys.executable, str(ROOT / "scripts" / "build_seasonal_areas.py"),
                                "--check"], capture_output=True, text=True, cwd=ROOT)
        self.assertEqual(check.returncode, 0, check.stdout + check.stderr)

    def test_registered_and_protected(self) -> None:
        self.assertIn('{ "spec_dungeon_herald",    spec_dungeon_herald     }', src("special.c"))
        self.assertIn("src/dungeon_herald.c", (ROOT / "CMakeLists.txt").read_text())
        fight = src("fight.c")
        safe = fight[fight.index("bool is_safe(CHAR_DATA *ch"):]
        self.assertIn("dungeon_herald_mob(victim)", safe[:safe.index("\n}\n")])
        spell = fight[fight.index("bool is_safe_spell(CHAR_DATA *ch"):]
        self.assertIn("dungeon_herald_mob(victim)", spell[:spell.index("\n}\n")])
        text = src("dungeon_herald.c")
        tell = text[text.index("static bool herald_may_tell("):]
        tell = tell[:tell.index("\n}\n")]
        for check in ("PLR_AFK", "fighting == NULL", "dungeon_ran_today", "POS_SLEEPING",
                      "CON_PLAYING"):
            self.assertIn(check, tell)
        self.assertIn("testclock_frozen()", text)

    def test_help(self) -> None:
        text = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        self.assertIn("0 'DUNGEON HERALD' HERALD~", text)
        self.assertIn("(HELP DUNGEON HERALD)", text)

    @unittest.skipIf(sys.platform.startswith("win"), "the game is POSIX-only")
    def test_every_season_loads(self) -> None:
        binary = find_binary()
        if binary is None:
            self.skipTest("no built server binary")
        with tempfile.TemporaryDirectory(prefix="toc-herald-") as tmp:
            root = Path(tmp)
            shutil.copytree(ROOT / "area", root / "area")
            for name in ("player", "gods", "heroes", "corpse", "backups", "log"):
                (root / name).mkdir(exist_ok=True)
            for season in ("none", "halloween", "xmas"):
                run = subprocess.run([str(binary), "--check-area"], cwd=root / "area",
                                     capture_output=True, text=True, timeout=600, errors="replace",
                                     env=dict(os.environ, TOC_SEASON=season))
                out = run.stdout + run.stderr
                self.assertEqual(run.returncode, 0, (season, out[-2000:]))
                self.assertIn("Validation OK", out, season)


@unittest.skipIf(SKIP is not None, SKIP or "")
class ClosedTests(unittest.TestCase):
    """Closed: "open soon" lines in turn, spaced, never repeated within
    half an hour; one yell, none again while nobody new comes; a newcomer
    brings the next yell only 30 minutes after the last; AFK hears
    nothing; he stays in Dresden and moves about it."""

    def test_closed_lines_and_rate_limits(self) -> None:
        lines = herald_lines()
        with LiveMud(clock="freeze") as mud:
            make(mud, "Zhcstaff", Levl=70, Room=HALL)
            make(mud, "Zhcmort", Levl=20, Room=SQUARE)
            make(mud, "Zhcnew", Levl=20, Room=SQUARE)
            make(mud, "Zhcafk", Levl=20, Room=SQUARE)
            rooms = {"dresden": dresden_rooms(), "seen": set()}
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as m, \
                    mud.connect(timeout=120) as afk:
                login(st, "Zhcstaff", PW)
                login(m, "Zhcmort", PW)
                login(afk, "Zhcafk", PW)
                self.assertEqual(herald_room(st), SQUARE)
                st.must("dungeon off", "CLOSED")
                m.must("follow crier", "You now follow the dungeon herald")
                afk.must("follow crier", "You now follow the dungeon herald")
                # WORTH typed once before AFK: a new line lifts a player's
                # own AFK, and the listeners alternate TIME and WORTH.
                afk.sync("worth")
                afk.must("afk", "You are now in AFK mode")
                mort, away = Listener(m), Listener(afk, fresh=False)

                beat = run_beats(self, st, [mort, away], 0, 700, rooms)
                self.assertTrue(mort.says, m.transcript[-2000:])
                self.assertEqual(mort.says[0][1], lines[0])
                self.assertEqual({line for _, line in mort.says}, set(lines[:4]))
                check_spacing(self, mort)
                self.assertEqual(len(mort.yells), 1, mort.yells)
                self.assertEqual(mort.yells[0][1], lines[4])
                self.assertLessEqual(mort.yells[0][0], 150 + BEATS)
                # Nobody new: no second yell in 700 beats.
                self.assertEqual(away.says + away.yells, [], "AFK heard the herald")

                # A newcomer: the next yell, which the first listener hears
                # too (the last was more than 30 minutes ago).
                with mud.connect(timeout=120) as n:
                    login(n, "Zhcnew", PW)
                    st.sync(f"transfer zhcnew {NORTH}")
                    new = Listener(n)
                    beat = run_beats(self, st, [mort, away, new], beat, 100, rooms)
                    self.assertEqual(len(new.yells), 1, new.yells)
                    self.assertEqual(len(mort.yells), 2, mort.yells)
                    first_second = mort.yells[1][0]
                    # A second newcomer right after: nothing until 30
                    # minutes after that yell.
                    afk.must("afk", "AFK mode removed")   # back: new to his yells
                    away.fresh = True
                    away.mark = len(afk.transcript)
                    beat = run_beats(self, st, [mort, away, new], beat, 600, rooms)
                    self.assertEqual(len(away.yells), 1, away.yells)
                    self.assertGreaterEqual(away.yells[0][0] - first_second, YELL_GAP - BEATS)
                    check_spacing(self, mort)
                    check_spacing(self, new)
                    check_spacing(self, away)
                # He walks (a wander is about 1 in 50 beats, so only "he
                # moved" is certain), and every room was Dresden's.
                self.assertGreaterEqual(len(rooms["seen"]), 2, rooms["seen"])


@unittest.skipIf(SKIP is not None, SKIP or "")
class OpenTests(unittest.TestCase):
    """Open: the instruction lines, DUNGEON START and HELP DUNGEON among
    them, each heard once in half an hour; nothing to somebody who started
    a run today."""

    def test_open_lines_and_a_run_today(self) -> None:
        lines = herald_lines()
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zhostaff", Levl=70, Room=HALL)
            make(mud, "Zhomort", Levl=20, Room=SQUARE)
            make(mud, "Zhorunner", Levl=20, Room=HALL)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as m, \
                    mud.connect(timeout=120) as r:
                login(st, "Zhostaff", PW)
                login(m, "Zhomort", PW)
                login(r, "Zhorunner", PW)
                st.must("dungeon on", "OPEN to players")
                r.must("dungeon start", "Mind the stairs")
                r.must("dungeon leave", "warden's hall")
                self.assertEqual(room_of(st, "Zhorunner"), HALL)
                st.sync(f"transfer zhorunner {SQUARE}")
                self.assertEqual(herald_room(st), SQUARE)
                m.must("follow crier", "You now follow the dungeon herald")
                r.must("follow crier", "You now follow the dungeon herald")
                mort, runner = Listener(m), Listener(r)

                run_beats(self, st, [mort, runner], 0, 700)
                heard = [line for _, line in mort.says]
                self.assertEqual(set(heard), set(lines[5:10]), heard)
                self.assertTrue(any("DUNGEON START" in line for line in heard))
                self.assertTrue(any("HELP DUNGEON" in line for line in heard))
                self.assertEqual([line for _, line in mort.yells], [lines[10]])
                check_spacing(self, mort)
                # Each line twice in 700 beats at most (450 apart).
                for line in lines[5:10]:
                    self.assertLessEqual(heard.count(line), 2, heard)
                self.assertEqual(runner.says + runner.yells, [],
                                 "a player who ran today heard the herald")
                self.assertEqual(room_of(st, "Zhorunner"), room_of(st, "Zhomort"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class PamphletTests(unittest.TestCase):
    """His bell and his pamphlet (owner, Dec 3, 2026): to each character
    the first time they meet while the dungeons are open, saved, and
    never again -- clear, and no spam."""

    BELL = "rings a brass handbell at you"

    def test_once_a_character(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zhpstaff", Levl=70, Room=HALL)
            make(mud, "Zhpnew", Levl=20, Room=NORTH)
            make(mud, "Zhpvet", Levl=20, Room=NORTH, HeraldPamphlet="1")
            make(mud, "Zhphero", Levl=60, Room=NORTH)
            make(mud, "Zhpstill", Levl=20, Room=SQUARE)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as new, \
                    mud.connect(timeout=120) as vet, mud.connect(timeout=120) as hero:
                login(st, "Zhpstaff", PW)
                for c, name in ((new, "Zhpnew"), (vet, "Zhpvet"), (hero, "Zhphero")):
                    login(c, name, PW)
                self.assertEqual(herald_room(st), SQUARE)

                # Closed: nothing yet.
                st.must("dungeon off", "CLOSED")
                self.assertNotIn(self.BELL, new.sync("south"))
                new.sync("north")
                st.must("dungeon on", "OPEN to players")

                # The first meeting: the bell, the pamphlet, how to read it.
                said = new.sync("south")
                self.assertIn(self.BELL, said)
                self.assertIn("hands you a pamphlet about the dungeons", said)
                self.assertIn("READ PAMPHLET", said)
                self.assertIn("a pamphlet about the dungeons", new.sync("inventory"))
                page = new.sync("read pamphlet")
                self.assertIn("THE DUNGEONS BENEATH THE HALL OF HEROES", page)
                self.assertIn("DUNGEON START", page)
                self.assertIn("HELP DUNGEON", page)
                # Never again: not walking in again, not after a quit.
                new.sync("north")
                self.assertNotIn(self.BELL, new.sync("south"))
                new.sync("north")
                new.sync("save")
                self.assertIn("HeraldPamphlet 1", (mud.player_dir / "Zhpnew").read_text(
                    encoding="latin-1"))
                # One already had; one above the dungeons' levels: none.
                self.assertNotIn(self.BELL, vet.sync("south"))
                self.assertNotIn(self.BELL, hero.sync("south"))
                self.assertNotIn("pamphlet", hero.sync("inventory"))

            # Logged in where he stands: at his next beat, once.
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as still, \
                    mud.connect(timeout=120) as new:
                login(st, "Zhpstaff", PW)
                login(still, "Zhpstill", PW)
                login(new, "Zhpnew", PW)
                st.must("dungeon on", "OPEN to players")
                self.assertNotIn(self.BELL, new.sync("south"))
                mark = len(still.transcript)
                st.must(f"testclock pulse {CHUNK}", f"Test clock: ran {CHUNK} pulse")
                st.must(f"testclock pulse {CHUNK}", f"Test clock: ran {CHUNK} pulse")
                heard = still.heard(mark)
                self.assertEqual(heard.count(self.BELL), 1, heard)
                self.assertIn("a pamphlet about the dungeons", still.sync("inventory"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class ProtectionTests(unittest.TestCase):
    """KILL, MURDER, CHARM PERSON and LURE all leave him be."""

    def test_nobody_fights_charms_or_lures_him(self) -> None:
        with LiveMud(clock="freeze") as mud:
            make(mud, "Zhpstaff", Levl=70, Room=HALL)
            make(mud, "Zhpmage", Cla=0, Gui=0, Levl=50, Room=SQUARE)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as m:
                login(st, "Zhpstaff", PW)
                login(m, "Zhpmage", PW)
                st.must("set skill zhpmage all 100", "skills set to 100")
                st.sync("set char zhpmage mana 3000")
                st.sync("restore zhpmage")
                self.assertEqual(herald_room(st), SQUARE)
                m.must("kill crier", "under the Dungeon Warden's protection")
                m.must("murder crier", "under the Dungeon Warden's protection")
                for _ in range(5):
                    m.must("cast 'charm person' crier", "I don't think so")
                stat = st.must("stat mob crier", "Vnum: %d" % HERALD)
                self.assertIn("Master: (none)", stat)
                self.assertIn("Immune: summon charm", stat)
                self.assertRegex(stat, r"Act 1: npc stay_area no_purge no_shove nokill\n")
                self.assertNotRegex(stat, r"(?i)affected by.*charm")
                # Lure from the north of the square: he will not come.
                st.sync(f"transfer zhpmage {NORTH}")
                reply = m.sync("cast lure south")
                self.assertNotIn("dungeon herald wanders in", reply.lower())
                self.assertEqual(herald_room(st), SQUARE)


if __name__ == "__main__":
    unittest.main()
