"""Random dungeons: Dungeon Marks, the Warden's shop, REFORGE and the
bounties (src/dungeon_renown.c; owner, 2026-12-02: "expand the dungeons
even more. Make this more valuable for players.").

Marks are paid at a floor clear and at a finished run to the members who
stood on that floor -- more for Hard, for a party of two or more and for
the first run of the day -- up to a daily cap; staff test runs pay none.
Hollis Vane sells gem pouches, socket tokens (ADD SOCKET takes one instead
of coin), portal scrolls (a second DUNGEON PORTAL on a floor), the warden's
cache (a rare or epic piece made for the buyer, under the loot ceilings),
healing draughts and titles. Mirabel REFORGEs one stat line of a piece
within its quality's amounts and share of the ceiling, for Marks and coin,
dearer each time. Three daily bounties and a weekly one are drawn from the
date and the character, pay a cache once, and are drawn anew at the day's
and the week's turn. Everything saves under DRenown; an older file loads
with none; bad renown tuning is refused like any other.
"""
from __future__ import annotations

import re
import sys
import time
import unittest
from collections import Counter
from pathlib import Path

from live_mud import LiveMud, carried_copper, create_character, login, patch_player_file, \
    room_of, skip_reason

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.build_dungeon_gems import kill_value as kv  # noqa: E402

SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
RUN_TUNING = ("timers start_cooldown 0", "floors normal 2", "floors hard 2",
              "boss.affixes count 0 0 0")
# The bounty kinds, as dungeon_renown.c numbers them (saved by number).
DB_FLOORS, DB_KILLS, DB_RUN, DB_SALVAGE, DB_RUNS = 1, 2, 4, 7, 11


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 2]


def today() -> int:
    return int(time.time()) // 86400


def week(day: int) -> int:
    return (day + 3) // 7


def renown_line(marks: int = 0, day: int | None = None, done: int = 0,
                slots=((DB_RUN, 1), (DB_RUN, 1), (DB_RUN, 1), (DB_RUNS, 5)),
                bday: int | None = None) -> str:
    """A DRenown line: the balance, and bounties already drawn for today
    (bday) and this week, with `done` bits already paid."""
    d = today() if day is None else day
    b = d if bday is None else bday
    parts = [marks, marks, 0, d, 0, 0, 0, 0, 0, b, week(b), done]
    for kind, goal in slots:
        parts += [kind, goal, 0]
    return " ".join(str(p) for p in parts) + " -"


# Every bounty already paid today and this week: a run's Marks are then
# only the floor and run pay, whatever the draw would have been.
ALL_DONE = renown_line(done=15)


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def run_of(staff) -> str:
    found = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)
    assert found
    return found[-1]


def floor_of(staff, run: str, n: int) -> dict:
    text = staff.must(f"dungeon stat {run}", "Run #")
    m = re.search(r"Floor %d: level (\d+), (\d+) rooms \(entry (\d+), stairs (\d+)\)" % n, text)
    assert m, text
    return {"entry": int(m.group(3)), "stairs": int(m.group(4))}


def heard(client) -> int:
    """A mark on a client taken after reading what it was already sent."""
    client.heard(len(client.transcript))
    return len(client.transcript)


def clear_floor(staff, run: str, n: int, members) -> None:
    """Staff slay floor n whole (the guardian, or the boss, too)."""
    f = floor_of(staff, run, n)
    staff.sync(f"goto {f['entry']}")
    staff.must("dungeon clear all", "slain")
    staff.sync(f"goto {HALL}")


def go_down(staff, run: str, n: int, members) -> None:
    f = floor_of(staff, run, n)
    for client, name in members:
        staff.must(f"transfer {name} {f['stairs']}", "")
        client.heard(len(client.transcript))
        client.sync("down")


def whole_run(staff, members, start: str = "dungeon start") -> dict:
    """members[0] starts a two-floor run; staff clear both floors, the
    party going down between. What each member heard."""
    marks = {name: heard(client) for client, name in members}
    members[0][0].must(start, "Mind the stairs")
    run = run_of(staff)
    clear_floor(staff, run, 1, members)
    go_down(staff, run, 1, members)
    clear_floor(staff, run, 2, members)
    said = {name: client.heard(marks[name]) for client, name in members}
    for client, _ in members:
        client.must("dungeon leave", "")
    return said


def earned_lines(text: str) -> list[tuple[int, str]]:
    """What a member was paid, sorted: the boss's floor clears in the same
    blow that ends the run, in either order."""
    return sorted((int(n), why) for n, why in
                  re.findall(r"You earn (\d+) Dungeon Marks? \(([^)]*)\)", text))


def marks_of(client) -> int:
    said = client.must("marks", "Dungeon Mark")
    return int(re.search(r"You have (\d+) Dungeon Marks?", said).group(1))


def renown_rows(mud) -> list[str]:
    path = mud.root / "log" / "dungeons.tsv"
    if not path.exists():
        return []
    return [r for r in path.read_text(encoding="latin-1").splitlines() if "\trenown\t" in r]


def earned(mud, name: str) -> set[str]:
    text = (mud.player_dir / name).read_text(encoding="latin-1")
    return set(re.findall(r"^Achv (\S+) \d+", text, re.M))


def gem_total(client) -> int:
    m = re.search(r"You carry (\d+) gems?:", client.must("gems", "gem"))
    return int(m.group(1)) if m else 0


# ------------------------------------------------------------ the source

class SourceTests(unittest.TestCase):
    def test_tuning_rows_and_the_c_defaults_agree(self) -> None:
        tuning = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        rows = {}
        for key in ("renown.marks", "renown.shop", "renown.reforge", "renown.bounty"):
            m = re.search(r"^%s\s+(.*)$" % re.escape(key), tuning, re.M)
            self.assertIsNotNone(m, key)
            words = m.group(1).split()
            rows[key] = {words[i]: float(words[i + 1]) for i in range(0, len(words), 2)}
        c = src("dungeon_renown.c")
        table = re.findall(r'\{ "(renown\.\w+)",\s+"(\w+)",\s+([\d.]+),\s+([\d.]+),\s+'
                           r'([\d.]+),\s+(true|false) \}', c)
        self.assertEqual(len(table), sum(len(r) for r in rows.values()))
        for key, name, default, lo, hi, _ in table:
            with self.subTest(field=f"{key} {name}"):
                self.assertEqual(rows[key][name], float(default))
                self.assertLessEqual(float(lo), float(default))
                self.assertLessEqual(float(default), float(hi))
        self.assertEqual(rows["renown.marks"]["daily_cap"], 300)
        self.assertEqual(rows["renown.shop"]["cache"], 250)

    def test_hooks_are_one_line_each(self) -> None:
        dungeon = src("dungeon.c")
        for hook in ("dungeon_renown_floor_cleared( ch, run->id, run->hard, "
                     "dungeon_active_count( run ),",
                     "dungeon_renown_run_complete( ch, run->id, run->hard, present,",
                     "dungeon_renown_kill( mch, role );",
                     "dungeon_renown_status( ch );",
                     "if ( dungeon_renown_command( ch, arg, argument ) )"):
            self.assertEqual(dungeon.count(hook), 1, hook)
        self.assertEqual(dungeon.count("dungeon_renown_validate( eff, err, errsz )"), 2)
        self.assertIn("dungeon_renown_floor_cleared",
                      body(dungeon, "static void dungeon_floor_clear("))
        self.assertIn("dungeon_renown_run_complete", body(dungeon, "static void dungeon_complete("))
        self.assertIn("dungeon_renown_kill", body(dungeon, "void dungeon_death("))
        jeweler = src("jeweler.c")
        self.assertIn("dungeon_renown_salvaged( ch );",
                      body(jeweler, "static void jeweler_salvage_one("))
        self.assertIn("if ( dungeon_renown_token_pays( ch, jeweler, obj ) )",
                      body(jeweler, "void do_add( CHAR_DATA *ch"))
        self.assertIn("!dungeon_renown_portal_scroll( ch )", src("dungeon_portal.c"))
        act_obj = src("act_obj.c")
        self.assertIn("if ( dungeon_renown_shop_buy( ch, argument, count ) )",
                      body(act_obj, "void do_buy( CHAR_DATA *ch"))
        self.assertIn("if ( dungeon_renown_shop_list( ch, argument ) )",
                      body(act_obj, "void do_list( CHAR_DATA *ch"))
        save = src("save.c")
        self.assertIn("dungeon_renown_save( ch, fp );", save)
        self.assertIn('if ( !str_cmp( word, "DRenown" ) )', save)
        interp = src("interp.c")
        for row in ('{ "marks",', '{ "bounty",', '{ "reforge",'):
            self.assertGreater(interp.index(row), interp.index('{ "add",            do_add,'))
        self.assertIn("src/dungeon_renown.c", (ROOT / "CMakeLists.txt").read_text())
        header = src("dungeon_renown.h")
        self.assertIn("int   dungeon_renown_tier_bonus    ( int tier );", header)
        self.assertIn("void  dungeon_renown_run_tier      ( int run_id, int tier );", header)

    def test_help_achievements_and_goods(self) -> None:
        area = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        for key in ("\n0 MARKS 'DUNGEON MARKS' 'WARDEN SHOP'~\n", "\n0 BOUNTY BOUNTIES~\n",
                    "\n0 REFORGE~\n", "dungeon marks           your Dungeon Marks",
                    "dungeon bounty          today's", "MARKS, BOUNTY, REFORGE"):
            self.assertIn(key, area)
        # The goods: treasure, bound (no drop), worth nothing to a shop.
        for vnum in (39880, 39881):
            self.assertRegex(area, r"#%d\n[^\n]+~\n[^\n]+~\n[^\n]+~\n\w+~\n8 H A\n0 0 0 0 0\n"
                                   r"1 1 0 P\n" % vnum)
        commands = (ROOT / "area" / "commands.are").read_text(encoding="latin-1")
        self.assertIn("0 REDEEM 'ACHIEVEMENT MARKS'~", commands)
        ach = src("achievements.c")
        for key, ctr in (("bounty-first", "ACH_CTR_DUNGEON_BOUNTIES"),
                         ("bounty-50", "ACH_CTR_DUNGEON_BOUNTIES"),
                         ("reforge-first", "ACH_CTR_DUNGEON_REFORGES"),
                         ("marks-1000", "ACH_CTR_MARKS_SPENT")):
            self.assertRegex(ach, r'\{ "%s", .*ACH_REQ_COUNTER, \d+, %s \}' % (key, ctr))
        self.assertIn('"dungeon-bounties", "dungeon-reforges", "marks-spent"', ach)
        # No literal of the quality accessor's mark (dungeon_compare.c alone).
        self.assertNotIn('"Quality: ', src("dungeon_renown.c"))


# ------------------------------------------------------------ live worlds

@unittest.skipIf(SKIP is not None, SKIP or "")
class MarksTests(unittest.TestCase):
    """A floor and a run pay by the rules: the first of the day, a party,
    Hard mode, the daily cap; staff test runs pay none; the log by serial."""

    def test_marks_by_the_rules(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zrnmstaff", Levl=70, Room=HALL)
            make(mud, "Zrnmone", Levl=20, Room=HALL, DRenown=ALL_DONE)
            make(mud, "Zrnmtwo", Levl=20, Room=HALL, DRenown=ALL_DONE)
            with mud.connect() as staff, mud.connect() as me, mud.connect() as pal:
                login(staff, "Zrnmstaff", PW)
                login(me, "Zrnmone", PW)
                login(pal, "Zrnmtwo", PW)
                staff.must("dungeon on", "OPEN")
                for line in RUN_TUNING:
                    staff.must("dungeon tune set " + line, "Tuning now")
                self.assertEqual(marks_of(me), 0)
                self.assertNotIn("Dungeon Marks:", me.sync("score"))

                # A staff test run pays nobody.
                staff.must("dungeon start test 20", "Mind the stairs")
                run = run_of(staff)
                f1 = floor_of(staff, run, 1)
                staff.sync(f"goto {f1['entry']}")
                said = staff.must("dungeon clear all", "slain")
                self.assertNotIn("Dungeon Mark", said)
                staff.must("dungeon close " + run, "closed")
                self.assertEqual(marks_of(staff), 0)

                # Alone, the first run of the day: 4 a floor, 10 + 15.
                said = whole_run(staff, [(me, "zrnmone")])["zrnmone"]
                self.assertEqual(earned_lines(said),
                                 [(4, "a floor cleared"), (4, "a floor cleared"),
                                  (25, "the run, your first today")], said[-2000:])
                self.assertEqual(marks_of(me), 33)

                # A party of two: a quarter more each (5 a floor; the run 12.5
                # rounds to 13), the second member's first run of the day 15.
                pal.must("follow zrnmone", "")
                me.must("group zrnmtwo", "")
                said = whole_run(staff, [(me, "zrnmone"), (pal, "zrnmtwo")])
                self.assertEqual(earned_lines(said["zrnmone"]),
                                 [(5, "a floor cleared"), (5, "a floor cleared"), (13, "the run")],
                                 said["zrnmone"][-2000:])
                self.assertEqual(earned_lines(said["zrnmtwo"]),
                                 [(5, "a floor cleared"), (5, "a floor cleared"),
                                  (28, "the run, your first today")], said["zrnmtwo"][-2000:])
                pal.must("follow self", "")

                # Hard, alone: half as much again (6 a floor, 15 the run).
                said = whole_run(staff, [(me, "zrnmone")], "dungeon start hard")["zrnmone"]
                self.assertEqual(earned_lines(said),
                                 [(6, "a floor cleared"), (6, "a floor cleared"),
                                  (15, "the run")], said[-2000:])
                self.assertEqual(marks_of(me), 33 + 23 + 27)

                # The daily cap: two short of it, the next floor pays 2 and
                # the rest nothing.
                said = me.must("marks", "earned today")
                so_far = int(re.search(r"(\d+) earned today", said).group(1))
                self.assertEqual(so_far, 83)
                staff.must("dungeon tune set renown.marks daily_cap %d" % (so_far + 2),
                           "Tuning now")
                said = whole_run(staff, [(me, "zrnmone")])["zrnmone"]
                self.assertIn("You earn 2 Dungeon Marks (a floor cleared).  That is all a day "
                              "allows.", said)
                self.assertIn("You have earned all the Dungeon Marks a day allows (85).", said)
                self.assertEqual(marks_of(me), 85)
                staff.must("dungeon tune reset renown.marks", "")

                # STATUS and SCORE show them.
                self.assertRegex(me.must("dungeon", "Dungeon Marks:"),
                                 r"Dungeon Marks: 85 \(85 of the 300 a day allows earned today\)")
                self.assertRegex(me.sync("score"), r"Dungeon Marks:\s+85")
                me.must("save", "Saving")

                rows = renown_rows(mud)
                earns = [r for r in rows if "action=earn" in r]
                self.assertEqual(len([r for r in earns if "Zrnm" not in r]), len(earns))
                self.assertTrue(all("serial=" in r for r in rows), rows)
                self.assertEqual(sum(int(re.search(r"marks=(\d+)", r).group(1)) for r in earns
                                     if re.search(r"serial=(\d+)", r).group(1)
                                     == re.search(r"serial=(\d+)", earns[0]).group(1)), 85)


@unittest.skipIf(SKIP is not None, SKIP or "")
class ShopTests(unittest.TestCase):
    """LIST and BUY at Hollis Vane: every ware delivered and paid for, the
    token and the scroll used, the cache under the ceiling and aimed,
    titles, a refusal, and Big Spender Below."""

    def test_the_wares(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zrnsstaff", Levl=70, Room=HALL)
            make(mud, "Zrnsmort", Levl=30, Room=HALL, Cla=3, NewPlat=2000)
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zrnsstaff", PW)
                login(me, "Zrnsmort", PW)
                staff.must("dungeon on", "OPEN")
                for line in RUN_TUNING:
                    staff.must("dungeon tune set " + line, "Tuning now")
                staff.must("dungeon marks set zrnsmort 3000", "has 3000 Dungeon Marks now")

                # Mirabel's tray, then a pointer to the warden's.
                said = me.must("list", "[Lv Price] Item")
                self.assertIn("Hollis Vane trades for Dungeon Marks: LIST MARKS.", said)
                said = me.must("list marks", "Hollis Vane trades for Dungeon Marks; you have 3000")
                for ware, price in (("pouch", 40), ("token", 150), ("scroll", 30), ("cache", 250),
                                    ("draught", 10), ("title", 100)):
                    self.assertRegex(said, r"\[\s+%d\] %s " % (price, ware))

                # A pouch: three gems of the buyer's level.
                gems = gem_total(me)
                me.must("buy pouch", "hands you a gem pouch; in it:")
                self.assertEqual(gem_total(me), gems + 3)
                self.assertEqual(marks_of(me), 2960)

                # Draughts: three a ware, of the buyer's level (30: strong).
                me.must("buy 2 draught", "hands you 6 healing draughts")
                self.assertIn("( 6) a strong healing draught", me.sync("inventory"))
                self.assertEqual(marks_of(me), 2940)

                # A token, bound, then ADD SOCKET takes it and no coin.
                me.must("buy token", "hands you a warden's socket token")
                me.must("drop token", "You can't let go of")
                staff.must("dungeon loot 30 rare body warrior", "You make")
                staff.must("give rare zrnsmort", "You give")
                before = re.search(r"has (\d) sockets?", me.must("socket rare", "socket"))
                count = int(before.group(1)) if before else 0
                had = carried_copper(me)
                said = me.must("add socket rare", "warden's socket token", "all a")
                if "all a" not in said:
                    self.assertIn("It has %d socket" % (count + 1), said)
                    self.assertEqual(carried_copper(me), had)
                    self.assertNotIn("socket token", me.sync("inventory"))
                me.must("drop rare", "You drop")

                # A portal scroll: a second portal on a floor, once.
                me.must("buy scroll", "hands you a warden's portal scroll")
                me.must("dungeon start", "Mind the stairs")
                me.must("dungeon portal", "shimmering portal")
                me.must("dungeon portal", "")
                self.assertNotEqual(room_of(staff, "Zrnsmort"), HALL)
                me.must("dungeon portal", "You read a warden's portal scroll")
                self.assertEqual(room_of(staff, "Zrnsmort"), HALL)
                me.must("dungeon portal", "")
                me.must("dungeon portal", "one a floor")
                me.must("dungeon leave", "")
                self.assertEqual(room_of(staff, "Zrnsmort"), HALL)

                # The cache: a rare for a warrior, under the rare share.
                staff.must("dungeon tune set renown.shop cache_epic 0", "Tuning now")
                me.must("buy cache", "opens the warden's cache for you")
                me.must("give rare zrnsstaff", "You give")
                score = staff.must("dungeon loot score rare warrior", "(top ")
                m = re.search(r": rare, level 30, for a warrior: .*, ([\d.]+)% \(top 90%\)", score)
                self.assertTrue(m, score)
                self.assertLessEqual(float(m.group(1)), 90.0)
                staff.must("look rare", "made for a warrior")
                # An epic binds to its buyer.
                staff.must("dungeon tune set renown.shop cache_epic 100", "Tuning now")
                me.must("buy cache", "binds itself to you")
                staff.must("dungeon tune reset renown.shop", "")

                # Titles: bought once, worn again for nothing.
                me.must("buy title deepwalker", "You are Zrnsmort the Deep-Walker now.")
                me.must("buy title deepwalker", "That title is yours already")
                me.must("title default", "class title again")
                me.must("marks title", "deepwalker")
                me.must("marks title deepwalker", "the Deep-Walker now")

                # Spent so far: 40 + 20 + 150 + 30 + 250 + 250 + 100 = 840.
                said = me.must("marks", "spent in all")
                self.assertIn("840 spent in all", said)
                self.assertEqual(marks_of(me), 3000 - 840)
                # Too dear: refused, nothing taken.
                staff.must("dungeon marks set zrnsmort 5", "has 5")
                me.must("buy cache", "That comes to 250 Dungeon Marks; you have 5.")
                self.assertEqual(marks_of(me), 5)
                # 160 more crosses 1,000 spent: Big Spender Below.
                staff.must("dungeon marks set zrnsmort 200", "has 200")
                me.must("buy 4 pouch", "hands you gem pouches")
                me.must("save", "Saving")
                self.assertIn("marks-1000", earned(mud, "Zrnsmort"))
                rows = [r for r in renown_rows(mud) if "action=buy" in r]
                self.assertEqual(len(rows), 8, rows)
                self.assertTrue(all("Zrnsmort" not in r for r in rows))


AFFIX_APPLIES = {"damroll": "damage roll", "hitroll": "hit roll", "hp": "hp", "mana": "mana",
                 "armour": "armor class", "saves": "save vs spell", "str": "strength",
                 "dex": "dexterity", "int": "intelligence", "wis": "wisdom",
                 "con": "constitution"}


def reforge_caps(level: int, quality: str) -> dict[str, int]:
    """The most a single-stat affix gives at a level and quality, by the
    name LOOK uses (dungeon_loot.c's amounts: magic 60%, rare 80%, epic
    90%, legendary all)."""
    pct = {"magic": 0.6, "rare": 0.8, "epic": 0.9, "legendary": 1.0}[quality]
    caps: dict[str, int] = {}
    text = (ROOT / "area" / "dungeon" / "names" / "affixes.dat").read_text(encoding="latin-1")
    for line in text.splitlines():
        words = line.split()
        if len(words) != 12 or line.startswith("#") or words[3] not in AFFIX_APPLIES:
            continue
        lo, hi = int(words[4]), int(words[5])
        amount = max(1, int((lo + (hi - lo) * (level - 1) / 58.0) * pct + 0.5))
        name = AFFIX_APPLIES[words[3]]
        caps[name] = max(caps.get(name, 0), amount)
    return caps


def lines_of(text: str) -> list[tuple[str, int]]:
    return [(name, int(n)) for name, n in re.findall(r"^\s+\d\) (.+?) ([+-]\d+)\s*$", text,
                                                       re.M)]


def share_of(staff, keyword: str, cls: str) -> float:
    said = staff.must(f"dungeon loot score {keyword} {cls}", "(top ")
    m = re.search(r", ([\d.]+)% \(top (\d+)%\)", said)
    assert m, said
    return float(m.group(1))


@unittest.skipIf(SKIP is not None, SKIP or "")
class ReforgeTests(unittest.TestCase):
    """REFORGE at Mirabel: the price, dearer each time, the line within the
    quality's amounts, the piece within its share, the limit, refusals,
    the history line, Second Fire and the log."""

    def test_reforge(self) -> None:
        caps = reforge_caps(30, "rare")
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zrnfstaff", Levl=70, Room=HALL, Cla=3, NewPlat=5000)
            make(mud, "Zrnfmort", Levl=30, Room=HALL, Cla=3, NewPlat=2000)
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zrnfstaff", PW)
                login(me, "Zrnfmort", PW)
                staff.must("dungeon marks set zrnfmort 1000", "has 1000")
                staff.must("dungeon loot 30 rare body warrior", "You make")
                staff.must("give rare zrnfmort", "You give")

                # Away from Mirabel, nothing.
                staff.sync("transfer zrnfmort 4649")
                me.must("reforge rare 1", "Only a jeweler reforges")
                staff.sync(f"transfer zrnfmort {HALL}")

                said = me.must("reforge rare", "stat lines:")
                before = lines_of(said)
                self.assertTrue(before, said)
                self.assertRegex(said, r"costs 40 Dungeon Marks and .+ \(reforged 0 times so far\)")
                had = carried_copper(me)
                said = me.must("reforge rare 1", "She heats")
                self.assertEqual(had - carried_copper(me), 2 * kv(30))
                self.assertEqual(marks_of(me), 960)
                after = lines_of(me.must("reforge rare", "stat lines:"))
                self.assertEqual(len(after), len(before))
                added = list((Counter(after) - Counter(before)).elements())
                removed = list((Counter(before) - Counter(after)).elements())
                self.assertLessEqual(len(added), 1, (before, after))
                self.assertEqual(len(added), len(removed), (before, after))
                kept = list((Counter(before) - Counter(removed)).elements())
                for name, amount in added:
                    self.assertIn(name, caps)
                    self.assertGreaterEqual(abs(amount), 1)
                    self.assertLessEqual(abs(amount), caps[name], (name, amount))
                    # Never the stat of another line it keeps.
                    self.assertNotIn(name, [n for n, _ in kept])
                said = me.must("reforge rare", "stat lines:")
                self.assertRegex(said, r"costs 60 Dungeon Marks .+\(reforged 1 time so far\)")
                me.must("look rare", "Reforged at Mirabel's bench: 1 time.")

                # Within its share, every time (staff reforge their own).
                staff.must("dungeon marks set zrnfstaff 100000", "has 100000")
                staff.must("dungeon tune set renown.reforge step 0", "Tuning now")
                staff.must("dungeon loot 40 epic hands warrior", "You make")
                for i in range(15):
                    n = len(lines_of(staff.must("reforge epic", "stat lines:")))
                    staff.must("reforge epic %d" % (i % n + 1), "She heats",
                               "nothing else would fit")
                    self.assertLessEqual(share_of(staff, "epic", "warrior"), 96.0)
                    for name, amount in lines_of(staff.must("reforge epic", "stat lines:")):
                        self.assertLessEqual(abs(amount), max(reforge_caps(40, "epic").values()))
                staff.must("dungeon tune reset renown.reforge", "")

                # A limit: most 1 refuses the second.
                staff.must("dungeon tune set renown.reforge most 1", "Tuning now")
                me.must("reforge rare", "as often as a piece may be")
                me.must("reforge rare 1", "reforged as often as a piece may be")
                staff.must("dungeon tune reset renown.reforge", "")

                # Refusals: worn, junk, too poor.
                me.must("wear rare", "You wear")
                me.must("reforge rare 1", "Take it off first")
                me.must("remove rare", "You stop")
                staff.must("dungeon loot 30 junk head warrior", "You make")
                staff.must("give junk zrnfmort", "You give")
                me.must("reforge junk 1", "only magic and finer")
                staff.must("dungeon marks set zrnfmort 10", "has 10")
                me.must("reforge rare 1", "costs 60 Dungeon Marks; you have 10")
                me.must("save", "Saving")
                self.assertIn("reforge-first", earned(mud, "Zrnfmort"))
                rows = [r for r in renown_rows(mud) if "action=reforge" in r]
                self.assertEqual(len(rows), 1, rows)
                self.assertIn("marks=40", rows[0])
                self.assertIn("coin=%d" % (2 * kv(30)), rows[0])


@unittest.skipIf(SKIP is not None, SKIP or "")
class BountyTests(unittest.TestCase):
    """The bounties: drawn the same for the same day and character, paid
    once when met (Marks, a gem, quest points), the weekly too, and new
    ones at the day's turn; First and Bounty Hunter."""

    def test_bounties(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zrnbstaff", Levl=70, Room=HALL)
            make(mud, "Zrnbmort", Levl=20, Room=HALL)
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zrnbstaff", PW)
                login(me, "Zrnbmort", PW)
                first = me.must("bounty", "Today's bounties")
                self.assertEqual(len(re.findall(r"^\s+[123]\) .+ 0/\d+\s*$", first, re.M)), 3)
                self.assertEqual(len(re.findall(r"^\s+4\) .+ 0/\d+\s*$", first, re.M)), 1)
                me.must("dungeon bounty", "This week's bounty")
                me.send("quit")
                self.assertTrue(me.wait_closed())
            # Drawn again for the same day (the file says another day): the same.
            patch_player_file(mud, "Zrnbmort", DRenown=renown_line(bday=today() - 9))
            with mud.connect() as me:
                login(me, "Zrnbmort", PW)
                again = me.must("bounty", "Today's bounties")
                strip = lambda t: re.findall(r"^\s+\d\) .+$", t, re.M)  # noqa: E731
                self.assertEqual(strip(again), strip(first))
                me.send("quit")
                self.assertTrue(me.wait_closed())

            # Set: run, a floor, salvage one; the weekly two runs.
            slots = ((DB_RUN, 1), (DB_FLOORS, 1), (DB_SALVAGE, 1), (DB_RUNS, 2))
            patch_player_file(mud, "Zrnbmort", DRenown=renown_line(slots=slots),
                              Cla=3, NewPlat=100)
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zrnbstaff", PW)
                login(me, "Zrnbmort", PW)
                staff.must("dungeon on", "OPEN")
                for line in RUN_TUNING:
                    staff.must("dungeon tune set " + line, "Tuning now")
                qp = int(re.search(r"Quest Points:\s+(\d+)", me.sync("score")).group(1))
                gems = gem_total(me)
                said = whole_run(staff, [(me, "zrnbmort")])["zrnbmort"]
                self.assertIn("A daily bounty complete: Clear 1 dungeon floor.", said)
                self.assertIn("A daily bounty complete: Complete a dungeon.", said)
                self.assertNotIn("The weekly bounty complete", said)
                self.assertEqual(said.count("You earn 30 Dungeon Marks (a bounty)."), 2)
                self.assertEqual(said.count("You earn 10 quest points (a bounty)."), 2)
                self.assertIn("Bounty Hunter", said)
                self.assertEqual(gem_total(me), gems + 2)
                self.assertRegex(me.must("bounty", "Today's"), r"1\) Complete a dungeon\.\s+done")
                # Paid once: the second run pays no daily, and the weekly.
                said = whole_run(staff, [(me, "zrnbmort")])["zrnbmort"]
                self.assertNotIn("A daily bounty complete", said)
                self.assertIn("The weekly bounty complete: Complete 2 dungeons.", said)
                self.assertIn("You earn 120 Dungeon Marks (the weekly bounty).", said)
                self.assertIn("You earn 40 quest points (a bounty).", said)
                self.assertEqual(gem_total(me), gems + 5)
                # Salvage one piece: the third.
                staff.must("dungeon loot 20 junk head warrior", "You make")
                staff.must("give junk zrnbmort", "You give")
                said = me.must("salvage junk", "A daily bounty complete: Salvage 1 dungeon piece")
                self.assertIn("You earn 30 Dungeon Marks (a bounty).", said)
                self.assertEqual(int(re.search(r"Quest Points:\s+(\d+)", me.sync("score"))
                                     .group(1)), qp + 10 * 3 + 40)
                me.must("dungeon", "Bounties: 3 of 3 done today, the weekly done")
                me.must("save", "Saving")
                self.assertIn("bounty-first", earned(mud, "Zrnbmort"))
                saved = (mud.player_dir / "Zrnbmort").read_text(encoding="latin-1")
                self.assertRegex(saved, r"(?m)^DRenown \d+ \d+ 0 %d \d+ %d 4 0 0 %d %d 15 "
                                        % (today(), today(), today(), week(today())), )
                rows = [r for r in renown_rows(mud) if "action=bounty" in r]
                self.assertEqual(len(rows), 4, rows)
                me.send("quit")
                self.assertTrue(me.wait_closed())

            # The day turns: yesterday's paid bounties give way to new ones.
            text = (mud.player_dir / "Zrnbmort").read_text(encoding="latin-1")
            line = re.search(r"^DRenown (.*)$", text, re.M).group(1).split()
            line[9] = str(today() - 1)      # the daily drawn yesterday
            line[10] = str(week(today()) - 1)
            patch_player_file(mud, "Zrnbmort", DRenown=" ".join(line))
            with mud.connect() as me:
                login(me, "Zrnbmort", PW)
                said = me.must("bounty", "Today's bounties")
                self.assertNotIn("done, paid", said)
                self.assertEqual(len(re.findall(r"^\s+\d\) .+ 0/\d+\s*$", said, re.M)), 4)


@unittest.skipIf(SKIP is not None, SKIP or "")
class SaveAndTuningTests(unittest.TestCase):
    """An older file loads with no Marks; Marks and titles survive a
    reboot; a malformed line loads what it can; renown tuning is checked
    like the rest (TUNE SET and RELOAD refused, the old table kept)."""

    def test_saves_and_tuning(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zrntstaff", Levl=70, Room=HALL)
            make(mud, "Zrntmort", Levl=20, Room=HALL)
            self.assertNotIn("DRenown", (mud.player_dir / "Zrntmort").read_text())
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zrntstaff", PW)
                login(me, "Zrntmort", PW)
                self.assertEqual(marks_of(me), 0)
                me.must("marks", "0 earned and 0 spent in all")

                for line, why in (("renown.shop pouch 0", "outside"),
                                  ("renown.marks bogus 3", "no field"),
                                  ("renown.bounty qp -1", "outside"),
                                  ("renown.marks hard inf", "not a number"),
                                  ("renown.shop pouch 2.5", "not a whole number"),
                                  ("renown.reforge marks", "takes")):
                    with self.subTest(line=line):
                        said = staff.must("dungeon tune set " + line, "Refused", "takes")
                        self.assertIn(why, said)
                staff.must("dungeon tune set renown.shop pouch 55", "Tuning now")
                self.assertIn("[   55] pouch", me.must("list marks", "pouch"))
                staff.must("dungeon tune reset renown.shop", "")
                overrides = mud.root / "area" / "dungeon" / "tuning.live.dat"
                overrides.write_text("version 12\nrenown.marks floor 4 run 10 hard 50 party 25 "
                                     "tier 25 first_day 15 daily_cap -5\n", encoding="latin-1")
                staff.must("dungeon reload", "Refused, and the old table kept")
                overrides.unlink()
                staff.must("dungeon reload", "Tuning reloaded")

                staff.must("dungeon marks set zrntmort 777", "has 777")
                staff.must("dungeon marks set zrntmort 300", "has 300")
                me.must("buy title lantern", "the Warden's Lantern now")
                me.must("save", "Saving")
            mud.restart()
            with mud.connect() as me:
                login(me, "Zrntmort", PW)
                self.assertEqual(marks_of(me), 200)
                me.must("marks title", "lantern")
                me.send("quit")
                self.assertTrue(me.wait_closed())
            # A malformed line: what can be read loads, the rest is new.
            patch_player_file(mud, "Zrntmort", DRenown="55 x 3")
            with mud.connect() as me:
                login(me, "Zrntmort", PW)
                self.assertEqual(marks_of(me), 55)
                me.must("bounty", "Today's bounties")


if __name__ == "__main__":
    unittest.main()
