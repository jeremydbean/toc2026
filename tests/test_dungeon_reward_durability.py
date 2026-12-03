"""Dungeon rewards that must survive whole (review, Dec 3, 2026).

A finished run pays in one step -- the Nightmare unlock, theme mastery,
Marks, the hero's quest points, the achievements -- and is saved once,
after all of it: a world that stops abruptly straight after the boss must
not keep the unlock and lose the rest (the unlock used to be saved alone,
before mastery and Marks were paid). Both ways a run is finished are held:
the boss's death and staff DUNGEON RECOVER <run> FINISH. A crashed run
never reopens, so nothing is paid twice.

And a Warden's purchase charges only for what was handed over: a missing
object template (or any roll that makes nothing) costs no Marks.

Disposable worlds and synthetic Z characters only (tests/live_mud.py).
"""
from __future__ import annotations

import re
import time
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, dungeon_bounties_paid, login, \
    patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdurable12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
TUNING = ("timers start_cooldown 0", "floors hard 1", "boss.affixes count 0 0 0")


def kill_bounty_open() -> str:
    """A DRenown line whose only unpaid bounty is today's "slay 1 dungeon
    creature" (kind 2): the boss's kill completes it, and its Marks, gems
    and quest points are paid in the same blow that finishes the run."""
    day = int(time.time()) // 86400
    return "0 0 0 %d 0 0 0 0 0 %d %d 14 2 1 0 4 1 1 4 1 1 11 5 5 -" % (day, day, (day + 3) // 7)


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
    if fields:
        patch_player_file(mud, name, **fields)


def last_run(staff) -> str:
    return re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]


def marks_of(client) -> int:
    said = client.must("marks", "Dungeon Mark")
    return int(re.search(r"You have (\d+) Dungeon Marks?", said).group(1))


def mastery_of(staff, name: str, theme: str) -> int:
    said = staff.must(f"dungeon mastery {name}", "mastery:")
    m = re.search(r" %s (\d+) \(level" % theme, said)
    return int(m.group(1)) if m else 0


def pfile(mud, name: str) -> str:
    return (mud.player_dir / name).read_text(encoding="latin-1")


def saved(mud, name: str) -> tuple[int, int, int]:
    """(DungeonTier, DMastery crypt, DRenown marks) as written to disk."""
    text = pfile(mud, name)
    tier = re.search(r"^DungeonTier (\d+)", text, re.M)
    mastery = re.search(r"^DMastery crypt (\d+)", text, re.M)
    renown = re.search(r"^DRenown\s+(-?\d+)", text, re.M)
    return (int(tier.group(1)) if tier else 0, int(mastery.group(1)) if mastery else 0,
            int(renown.group(1)) if renown else 0)


def crash(mud) -> None:
    """Stop the world with no clean save: SIGKILL, then boot it again."""
    assert mud.proc is not None
    mud.proc.kill()
    mud.proc.wait(timeout=15)
    mud.restart()


def ready(staff) -> None:
    staff.must("dungeon on", "OPEN")
    for line in TUNING:
        staff.must("dungeon tune set " + line, "Tuning now")
    staff.must("dungeon theme crypt", "next run")


def clear_boss(test, staff, me, name: str, wanted: str) -> str:
    """Take `name` to its run's boss at 1 hit point and kill it."""
    run = last_run(staff)
    stairs = int(re.search(r"stairs (\d+)\)", staff.must(f"dungeon stat {run}", "Run #")).group(1))
    staff.sync(f"goto {stairs}")
    staff.must("set char boss hp 1", "Hit Points")
    staff.must("restore boss", "restored.")
    staff.must("set char boss ac 2000", "armour set to 2000")
    staff.must(f"restore {name}", "restored.")
    staff.must(f"transfer {name} {stairs}", "")
    staff.sync(f"goto {HALL}")
    me.heard(len(me.transcript))
    mark = len(me.transcript)
    me.sync("kill boss")
    heard = ""
    for i in range(20):
        heard = me.heard(mark, barrier="worth" if i % 2 else "time")
        if wanted in heard or "You have been KILLED" in heard:
            break
        advance(staff, rounds=1)
    test.assertIn(wanted, heard, heard[-3000:])
    return heard


class SourceTests(unittest.TestCase):
    def test_one_save_after_every_completion_reward(self) -> None:
        dungeon = src("dungeon.c")
        complete = body(dungeon, "static void dungeon_complete(")
        self.assertNotIn("save_char_obj(", complete)
        saver = body(dungeon, "static void dungeon_save_finished(")
        self.assertIn("save_char_obj( ch );", saver)
        # The boss's death: after the run is paid and after the kill's
        # bounty credit, which can pay Marks, gems and quest points too.
        death = body(dungeon, "void dungeon_death(")
        self.assertGreater(death.index("dungeon_save_finished( run );"),
                           death.index("dungeon_renown_kill( mch, role );"))
        self.assertGreater(death.index("dungeon_save_finished( run );"),
                           death.index("dungeon_complete( run );"))
        # Staff RECOVER FINISH, the other way a run is finished.
        self.assertIn("dungeon_complete( run );\n        dungeon_save_finished( run );", dungeon)
        self.assertEqual(dungeon.count("dungeon_complete( run );"), 2)
        self.assertEqual(dungeon.count("dungeon_save_finished( run );"), 2)
        # The tier code no longer saves on its own, ahead of the rest.
        self.assertNotIn("save_char_obj", body(src("dungeon_tiers.c"),
                                               "void dungeon_tier_cleared("))

    def test_a_purchase_is_charged_after_the_goods(self) -> None:
        buy = body(src("dungeon_renown.c"), "static void drn_buy( CHAR_DATA *ch, CHAR_DATA *warden")
        self.assertGreater(buy.index("drn_spend("), buy.index("case W_CACHE:"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveCrashTests(unittest.TestCase):
    def test_a_crash_after_completion_keeps_every_reward(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdrstaff", Levl=70, Room=HALL)
            make(mud, "Zdrhero", Levl=30, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500",
                 DungeonTier=1, DRenown=kill_bounty_open())

            # 1. The boss's death, then SIGKILL before anything else saves.
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zdrstaff", PW)
                login(me, "Zdrhero", PW)
                ready(staff)
                staff.must("set char zdrhero hp 30000", "Hit Points")
                staff.must("set char zdrhero hitroll 100", "")
                staff.must("set char zdrhero damroll 50", "")
                self.assertEqual(saved(mud, "Zdrhero"), (1, 0, 0))
                me.must("dungeon start nightmare 2", "Nightmare 2")
                heard = clear_boss(self, staff, me, "zdrhero", "Nightmare 2 beaten")
                self.assertIn("mastery of the crypt", heard)
                self.assertRegex(heard, r"You earn \d+ Dungeon Marks? \(the run")
                self.assertIn("bounty complete", heard)     # paid by the boss's kill
                self.assertRegex(heard, r"You earn \d+ Dungeon Marks? \(a bounty\)")
                marks = marks_of(me)
                points = mastery_of(staff, "zdrhero", "crypt")
                self.assertGreater(marks, 0)
                self.assertEqual(points, 3)          # Hard 2 x (1 + 2 x 0.25)
                crash(mud)
            self.assertEqual(saved(mud, "Zdrhero"), (2, points, marks))

            # Back in: the same balance, the run gone (crashed), nothing paid twice.
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zdrstaff", PW)
                login(me, "Zdrhero", PW)
                self.assertEqual(marks_of(me), marks)
                self.assertEqual(mastery_of(staff, "zdrhero", "crypt"), points)
                self.assertIn("Best Nightmare tier: 2", me.must("dungeon", "Best Normal"))
                me.sync("save")
                self.assertEqual(saved(mud, "Zdrhero"), (2, points, marks))

                # 2. Staff RECOVER FINISH: the other way a run is finished.
                ready(staff)
                staff.sync(f"transfer zdrhero {HALL}")
                me.must("dungeon start nightmare 3", "Nightmare 3")
                run = last_run(staff)
                mark = len(me.transcript)
                staff.must(f"dungeon recover {run} finish", "")
                heard = me.heard(mark)
                for _ in range(5):
                    if "Nightmare 3 beaten" in heard:
                        break
                    heard = me.heard(mark)
                self.assertIn("Nightmare 3 beaten", heard)
                marks2 = marks_of(me)
                points2 = mastery_of(staff, "zdrhero", "crypt")
                self.assertGreater(marks2, marks)
                self.assertEqual(points2, points + 4)    # 2 x 1.75 = 3.5, rounded
                crash(mud)
            self.assertEqual(saved(mud, "Zdrhero"), (3, points2, marks2))


def drop_object(area: Path, vnum: int) -> None:
    """Remove one object template from a disposable world's dungeon.are."""
    path = area / "dungeon.are"
    text = path.read_text(encoding="latin-1")
    start = text.index(f"\n#{vnum}\n") + 1
    end = text.index("\n#", start + 1) + 1
    path.write_text(text[:start] + text[end:], encoding="latin-1")


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveShopTests(unittest.TestCase):
    def test_nothing_made_costs_nothing(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdrsstaff", Levl=70, Room=HALL)
            make(mud, "Zdrsbuyer", Levl=30, Room=HALL, DRenown=dungeon_bounties_paid())
            # The socket token's template is gone from this world.
            drop_object(mud.root / "area", 39880)
            mud.restart()
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zdrsstaff", PW)
                login(me, "Zdrsbuyer", PW)
                staff.must("load obj 39880", "No object has that vnum")
                staff.must("dungeon marks set zdrsbuyer 1000", "has 1000 Dungeon Marks now")
                said = me.must("buy 2 token", "")
                self.assertNotIn("Dungeon Marks spent", said)
                self.assertNotIn("socket token", me.sync("inventory"))
                self.assertEqual(marks_of(me), 1000)
                self.assertIn("0 spent in all", me.must("marks", "spent in all"))
                rows = (mud.root / "log" / "dungeons.tsv")
                buys = [r for r in rows.read_text(encoding="latin-1").splitlines()
                        if "\trenown\t" in r and "action=buy" in r] if rows.exists() else []
                self.assertEqual(buys, [])
                # A ware whose template is there is still sold and charged.
                me.must("buy scroll", "hands you a warden's portal scroll")
                self.assertEqual(marks_of(me), 970)


if __name__ == "__main__":
    unittest.main()
