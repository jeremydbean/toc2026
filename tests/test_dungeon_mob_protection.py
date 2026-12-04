"""Random dungeons: a run's creatures leave it only by dying (Dec 2, 2026).

A level-59 mortal with trap the soul and an empty soul container bottled
dungeon guardians and bosses; the tick took a missing guardian for dead and
opened its stair, and a missing boss for slain and completed the run --
quest points paid with the guardian alive and no boss killed. A charmed
guardian was ORDERed to GIVE its vault key, and the vault opened and was
looted with the guardian alive.

Now, for a mortal (staff keep PURGE, SLAY, TRANSFER):
- trap the soul, charm person and dominate mind refuse a dungeon
  creature -- an ordinary enemy, a guardian, the boss -- by CAST, wand and
  ability alike; STEAL lifts nothing from one but coins; a creature gives,
  drops or puts away nothing while it lives (can_drop_obj); Farslay is
  refused from outside the creature's run, the scroll kept.
- a guardian or boss gone from the world without a kill (a staff PURGE
  here) opens no stair, completes nothing and pays nothing: the tick
  stands it up again at its post, a guardian with a new vault key when
  its run's key went with it, logged and said on WIZINFO.
- DUNGEON RECOVER <run> reports and stands a vanished one up; OPEN opens
  the guardian's stair and pays nothing (its key left on the floor);
  FINISH, on the last floor, completes the run with its completion
  rewards -- the one mode that pays. Each is logged.
- a vault key lying on the floor is picked up and opens its vault as
  before.

Synthetic Z characters in disposable worlds; the test clock frozen.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, room_of, \
    skip_reason

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
KEY = 39800
COFFER = 11002          # ancala.are: an ITEM_SOUL_CONTAINER, empty
FARSLAY_SCROLL = 20305  # quest1.are: a Scroll of Farslay
WAND = 3044             # a wand of magic missiles, its spell set by staff
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
LEVEL = 59
TOUGH = {"HMV": "30000 30000 30000 30000 900 900", "HMVP": "30000 30000 900"}

NO_BOTTLE = "no bottle will hold it"
NO_CHARM = "your charm finds no hold on it"
NO_DOMINATE = "its mind will not bend to yours"
NO_STEAL = "in the dungeon, you win it"
NO_FARSLAY = "fall only to those inside it"


def read(name: str) -> str:
    return (SRC / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    """A C function's text, from its signature to the next one at column 0."""
    at = text.index(signature)
    end = re.search(r"\n}\n", text[at:])
    assert end, signature
    return text[at:at + end.end()]


class SourceTests(unittest.TestCase):
    """The refusals are where every route reaches them: the spell
    functions (CAST, wands, scrolls, staves), do_cast before the mana,
    the ability, the commands; and absence is never taken for a death."""

    def test_hooks(self) -> None:
        magic, magic2 = read("magic.c"), read("magic2.c")
        self.assertIn("dungeon_creature_kept", body(magic, "void spell_charm_person("))
        self.assertIn("dungeon_creature_kept", body(magic2, "void spell_trap_the_soul_fixed("))
        self.assertIn("dungeon_farslay_refused", body(magic2, "void spell_vengence("))
        cast = body(magic, "void do_cast(")
        self.assertIn("dungeon_creature( victim )", cast)
        self.assertLess(cast.index("dungeon_creature( victim )"), cast.index("enough mana"),
                        "refused before the mana")
        self.assertIn("dungeon_creature_kept", body(read("abilities_mind.c"),
                                                    "static bool dominate_refused("))
        obj = read("act_obj.c")
        self.assertIn("dungeon_steal_refused", body(obj, "void do_steal("))
        recite = body(obj, "void do_recite(")
        self.assertLess(recite.index("dungeon_farslay_refused"), recite.index("extract_obj( scroll )"),
                        "the scroll is kept")
        self.assertIn("dungeon_creature( ch )", body(read("handler.c"), "bool can_drop_obj("))

    def test_absence_is_not_a_death(self) -> None:
        text = read("dungeon.c")
        update = body(text, "void dungeon_update(")
        self.assertNotIn("mini_dead = true", update)
        self.assertNotIn("boss_dead = true", update)
        self.assertNotIn("dungeon_complete", update)
        self.assertIn("dungeon_vanished", update)
        # Only a death, a floor that could not make its creature, staff's
        # RECOVER and (guardian only) a bonus floor, which has none, mark
        # one dead.
        self.assertEqual(text.count("mini_dead = true"), 4,
                         "dungeon_death, make_floor, RECOVER, bonus floor")
        self.assertEqual(text.count("boss_dead = true"), 3, "dungeon_death, make_floor, RECOVER")

    def test_farslay_is_scroll_only_for_mortals(self) -> None:
        """No class learns the rite below 70: a mortal reads it from a
        scroll, which the live test covers."""
        const = read("const.c")
        row = const[const.index('"vengence",'):][:200]
        self.assertRegex(row, r"\{ *70, *70, *70, *70, *70, *70 *\}")


def make(mud, name: str, **fields) -> None:
    fields = {**TOUGH, **fields}
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def plant(mud, name: str, vnum: int) -> None:
    path = mud.player_dir / name
    text = path.read_text(encoding="latin-1")
    obj = "#O\nVnum %d\nNest 0\nWear -1\nLev 1\nCond 100\nEnd\n\n" % vnum
    path.write_text(text.replace("#END", obj + "#END", 1), encoding="latin-1", newline="")


def run_of(staff) -> str:
    found = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)
    assert found
    return found[-1]


def stat(staff, run: str) -> str:
    return staff.must("dungeon stat " + run, "Run #")


def floor_of(text: str, n: int) -> dict:
    m = re.search(r"Floor %d: level (\d+), (\d+) rooms \(entry (\d+), stairs (\d+)\), "
                  r"layout [0-9a-f]{8}, trash \d+/\d+, guardian (\w+)([^\n]*)" % n, text)
    assert m, text
    return {"entry": int(m.group(3)), "stairs": int(m.group(4)), "guardian": m.group(5),
            "rest": m.group(6)}


def member_qp(text: str, name: str) -> int:
    m = re.search(r"%s\s+serial \d+.*?, (\d+) qp" % name, text)
    assert m, text
    return int(m.group(1))


def keys_where(staff) -> list[tuple[str, int]]:
    said = staff.sync(f"owhere {KEY}")
    return [(m.group(1), int(m.group(2)))
            for m in re.finditer(r"\[%d\] (.*?)(?:Room|room) \[\s*(\d+)\]" % KEY, said)]


def sn_of(staff, spell: str) -> int:
    m = re.search(r"Sn:\s*(\d+)", staff.must(f"vnum spell '{spell}'", "Sn:"))
    assert m
    return int(m.group(1))


@unittest.skipIf(SKIP is not None, SKIP or "")
class ProtectionLiveTests(unittest.TestCase):

    def assert_stays(self, staff, keyword: str, room: int) -> None:
        self.assertEqual(room_of(staff, keyword), room, f"{keyword} left its room")

    def test_creatures_leave_only_by_dying(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdmpstaff", Levl=70, Room=HALL)
            make(mud, "Zdmpmage", Cla=0, Levl=LEVEL, Room=HALL, Wimpy=0)
            plant(mud, "Zdmpmage", COFFER)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mage:
                login(staff, "Zdmpstaff", PW)
                login(mage, "Zdmpmage", PW)
                staff.sync("scroll 0")      # no pager: MWHERE runs long
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                for skill in ("trap the soul", "charm person", "dominate mind", "steal",
                              "scrolls", "wands"):
                    staff.must(f"set skill zdmpmage '{skill}' 100", "set to")
                trap_sn, charm_sn = sn_of(staff, "trap the soul"), sn_of(staff, "charm person")

                # Seeds at this level: one whose first guardian carries the
                # vault key, one whose key lies on the floor.
                held = lying = None
                for seed in range(1, 60):
                    staff.must(f"dungeon seed {seed}", f"seed {seed}")
                    staff.must(f"dungeon start test {LEVEL}", "Mind the stairs")
                    f1 = floor_of(stat(staff, run_of(staff)), 1)
                    where = keys_where(staff)
                    staff.must("dungeon close", "closed")
                    staff.sync(f"goto {HALL}")
                    if where and "carried by" in where[0][0] and where[0][1] == f1["stairs"]:
                        held = held or seed
                    elif where and where[0][0].strip() == "in":
                        lying = lying or seed
                    if held and lying:
                        break
                self.assertTrue(held and lying, (held, lying))

                # ---- run 1: the guardian holds the key.
                staff.must(f"dungeon seed {held}", f"seed {held}")
                mage.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                f1 = floor_of(stat(staff, run), 1)
                stairs = f1["stairs"]
                staff.sync(f"goto {stairs}")
                staff.must("peace", "peaceful")     # it will stand still and be talked at
                staff.must(f"transfer zdmpmage {stairs}", "")

                said = mage.sync("cast 'trap the soul' guardian")
                self.assertIn(NO_BOTTLE, said)
                self.assertIn("the copper coffer", mage.sync("inventory"), "the coffer is still empty")
                said = mage.sync("cast 'charm person' guardian")
                self.assertIn(NO_CHARM, said)
                self.assertIn(NO_DOMINATE, mage.sync("dominate guardian"))
                self.assertIn(NO_STEAL, mage.sync("steal key guardian"))
                mage.sync("order guardian give key zdmpmage")
                staff.must("force guardian give key zdmpmage", "")
                staff.must("force guardian drop key", "")
                self.assertNotIn("vault key", mage.sync("inventory"))

                # The same spells from wands: refused by the spell itself.
                for sn, refusal in ((trap_sn, NO_BOTTLE), (charm_sn, NO_CHARM)):
                    staff.must(f"load obj {WAND}", "You create")
                    staff.must(f"set obj wand v3 {sn}", "V3 on")
                    staff.must("set obj wand v2 5", "V2 on")
                    staff.must("set obj wand v0 60", "V0 on")
                    staff.must("give wand zdmpmage", "You give")
                    mage.must("hold wand", "You hold")
                    for _ in range(4):              # a wand fizzles 1 time in 100
                        said = mage.sync("zap guardian")
                        if "smoke and sparks" not in said:
                            break
                    self.assertIn(refusal, said)
                    mage.sync("remove wand")
                    mage.must("junk wand", "")
                    staff.must("peace", "peaceful")
                self.assert_stays(staff, "guardian", stairs)
                where = keys_where(staff)
                self.assertTrue(where and "carried by" in where[0][0] and where[0][1] == stairs, where)
                self.assertIn("guardian alive", stat(staff, run))

                # An ordinary enemy: the same.
                listed = staff.sync("mwhere foe")
                rooms = [int(r) for r in re.findall(r"\[\s*39810\][^\[\n]*\[\s*(\d+)\]", listed)]
                trash_room = next((r for r in rooms if r != stairs), None)
                self.assertIsNotNone(trash_room, listed)
                staff.sync(f"goto {trash_room}")
                staff.must("peace", "peaceful")
                staff.must(f"transfer zdmpmage {trash_room}", "")
                self.assertIn(NO_BOTTLE, mage.sync("cast 'trap the soul' foe"))
                self.assertIn(NO_CHARM, mage.sync("cast 'charm person' foe"))
                self.assertIn(NO_STEAL, mage.sync("steal map foe"))

                # Farslay from the hall: refused, and the scroll kept.
                staff.must(f"transfer zdmpmage {HALL}", "")
                staff.sync(f"goto {HALL}")
                staff.must(f"load obj {FARSLAY_SCROLL}", "You create")
                staff.must("give farslay zdmpmage", "You give")
                said = mage.sync("recite farslay 'guardian foe'")
                self.assertIn(NO_FARSLAY, said)
                self.assertIn("Scroll of Farslay", mage.sync("inventory"))
                self.assertIn("guardian alive", stat(staff, run))
                staff.must(f"transfer zdmpmage {stairs}", "")

                # A forced vanish: staff PURGE the guardian, key and all.
                # The tick stands it up again with a new key; nothing opens.
                before = member_qp(stat(staff, run), "Zdmpmage")
                staff.sync(f"goto {stairs}")
                staff.must("purge guardian", "")
                self.assertEqual(keys_where(staff), [])
                mark = len(mage.transcript)
                advance(staff, ticks=1)
                heard = mage.heard(mark)
                self.assertIn("takes up its post again", heard)
                self.assertNotIn("the stair down lies open", heard)
                shown = stat(staff, run)
                self.assertIn("guardian alive", shown)
                self.assertEqual(member_qp(shown, "Zdmpmage"), before)
                self.assert_stays(staff, "guardian", stairs)
                where = keys_where(staff)
                self.assertTrue(where and "carried by" in where[0][0] and where[0][1] == stairs, where)
                self.assertNotIn("Floor 2", shown)
                mage.sync("down")
                self.assertNotIn("Floor 2", stat(staff, run), "the stair stayed shut")
                self.assertIn("floor 1: the guardian left the world without a kill; it stands again",
                              mud.server_output())

                # DUNGEON RECOVER: a report, then OPEN (nothing paid, the
                # key left on the floor), then the stair works.
                self.assertIn(f"the guardian is alive in room {stairs}",
                              staff.must(f"dungeon recover {run}", "Floor 1"))
                staff.must(f"dungeon recover {run} open", "nothing paid")
                shown = stat(staff, run)
                self.assertIn("guardian dead, cleared", shown)
                self.assertEqual(member_qp(shown, "Zdmpmage"), before)
                where = keys_where(staff)
                self.assertTrue(where and where[0][0].strip() == "in" and where[0][1] == stairs,
                                where)
                self.assertIn("Dungeon RECOVER OPEN by Zdmpstaff: run #%s floor 1" % run,
                              mud.server_output())
                mage.sync("down")
                self.assertIn("Floor 2", stat(staff, run))

                # Floors 2 and 3: staff clear them; down to the boss.
                for n in (2, 3):
                    fl = floor_of(stat(staff, run), n)
                    staff.sync(f"goto {fl['entry']}")
                    staff.must("dungeon clear all", "slain")
                    staff.must(f"transfer zdmpmage {fl['stairs']}", "")
                    mage.sync("down")
                last = floor_of(stat(staff, run), 4)
                boss = last["stairs"]
                staff.sync(f"goto {boss}")
                staff.must("peace", "peaceful")
                staff.must(f"transfer zdmpmage {boss}", "")
                self.assertIn(NO_BOTTLE, mage.sync("cast 'trap the soul' boss"))
                self.assertIn(NO_CHARM, mage.sync("cast 'charm person' boss"))
                self.assertIn(NO_DOMINATE, mage.sync("dominate boss"))
                self.assertIn(NO_STEAL, mage.sync("steal key boss"))
                self.assert_stays(staff, "boss", boss)

                # The boss purged: it takes its throne again; no completion,
                # no quest points, no achievements.
                before = member_qp(stat(staff, run), "Zdmpmage")
                staff.must("purge boss", "")
                mark = len(mage.transcript)
                advance(staff, ticks=1)
                heard = mage.heard(mark)
                self.assertIn("takes its throne again", heard)
                self.assertNotIn("the way home is open", heard)
                self.assertNotIn("ACHIEVEMENT EARNED", heard)
                shown = stat(staff, run)
                self.assertNotIn("boss dead", shown)
                self.assertIn("Collapse: not set", shown)
                self.assertEqual(member_qp(shown, "Zdmpmage"), before)
                self.assert_stays(staff, "boss", boss)

                # RECOVER FINISH: the run completes and pays as a kill does.
                mark = len(mage.transcript)
                staff.must(f"dungeon recover {run} finish", "the run is complete")
                heard = mage.heard(mark)
                self.assertIn("the way home is open", heard)
                self.assertIn("the boss slain", heard)
                self.assertGreater(member_qp(stat(staff, run), "Zdmpmage"), before)
                self.assertIn("Dungeon RECOVER FINISH by Zdmpstaff: run #%s floor 4" % run,
                              mud.server_output())
                mage.must("dungeon leave", "up and out")

                # ---- run 2: the key lies on the floor; it opens its vault.
                staff.must(f"dungeon seed {lying}", f"seed {lying}")
                mage.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                shown = stat(staff, run)
                vault = re.search(r"Vault \d+, the door (\w+) of room (\d+), locked", shown)
                self.assertTrue(vault, shown)
                where = keys_where(staff)
                self.assertTrue(where and where[0][0].strip() == "in", where)
                # The floor's ordinary creatures slain first (they are
                # aggressive, and a fight refuses UNLOCK); the key stays.
                staff.sync(f"goto {floor_of(shown, 1)['entry']}")
                staff.must("dungeon clear", "slain")
                staff.must(f"transfer zdmpmage {where[0][1]}", "")
                mage.must("get key", "You get")
                staff.sync(f"goto {vault.group(2)}")
                staff.must("peace", "peaceful")         # the guardian may stand there
                staff.must(f"transfer zdmpmage {vault.group(2)}", "")
                mage.must(f"unlock {vault.group(1)}", "*Click*")
                staff.must(f"dungeon close {run}", "closed")


if __name__ == "__main__":
    unittest.main()
