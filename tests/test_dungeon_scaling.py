"""Gear scaling (wiki/dungeon-design.md, section 2; the agent notes, "Dungeons:
wave B compare, scaling, logging").

Each member's worn gear is scored with the Gear Finder's model for their
class and placed between the world's median and best gear at their level:
g = 0 at median gear or worse, 1 at the best in every slot. A floor's
enemies get HP x (1 + 0.15 g) and damage x (1 + 0.10 g), within
`gearscale`'s cap; rewards never move with it. Synthetic characters only.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, \
    skip_reason
from test_dungeon_core import DEATH, advance_until_said, weaken_guardian

try:
    import webadmin.server as server
except ImportError as error:        # fastapi missing
    server = None
    SERVER_SKIP = f"webadmin.server needs its dependencies: {error}"
else:
    SERVER_SKIP = None

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdgscale12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
CLASSES = ["mage", "cleric", "thief", "warrior", "monk", "necromancer"]
LEVEL = 30
GEAR = re.compile(r"gear ([\d.-]+), median ([\d.-]+), best ([\d.-]+), g ([\d.]+)")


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


def gear_of(staff, name: str) -> tuple[float, float, float, float]:
    m = GEAR.search(staff.must(f"dungeon gear {name.lower()}", "median"))
    assert m, name
    return tuple(float(x) for x in m.groups())      # score, median, best, g


def marks(staff, cls: str, level: int) -> dict[str, tuple[int, int, int]]:
    """slot -> (count, median vnum, best vnum)."""
    text = staff.must(f"dungeon gear marks {cls} {level}", "Median")
    out = {}
    for m in re.finditer(r"^\s+(\w+)\s+x(\d)\s+\S+ \[(\d+)\]\s+\S+ \[(\d+)\]", text, re.M):
        out[m.group(1)] = (int(m.group(2)), int(m.group(3)), int(m.group(4)))
    assert out, text
    return out


def carried(reply: str, which: int = -1) -> int:
    """How many things an INVENTORY in `reply` lists ("( 2) x" counts two);
    `which` picks the listing when the reply holds several."""
    listing = reply.split("You are carrying:")[which]
    count = 0
    for line in listing.splitlines()[1:]:
        line = line.strip()
        if not line or line.startswith("<"):        # its end, or the prompt
            break
        if line == "Nothing.":
            continue
        m = re.match(r"\(\s*(\d+)\)", line)
        count += int(m.group(1)) if m else 1
    return count


def batch(client, *lines: str) -> str:
    """Type these lines and read everything up to a barrier typed after
    them: the game answers one connection's lines in order, so all of their
    replies are in it, however slow the server is."""
    mark = len(client.transcript)
    for line in lines:
        client.send(line)
    return client.heard(mark)


def dress(staff, me, pieces: list[int], tries: int = 4) -> str:
    """Strip `me` and put on exactly these prototypes; what is left over.

    Each step is read to a barrier, never a timed window: the two
    connections race otherwise. Under load staff's PURGE ran before the
    wearer's DROP ALL, so what they had on (a run's loot, the last set)
    stayed on the floor, came back with GET ALL and took a slot from a
    piece that then stayed in the pack (CI run 46984784379: "Gloombite of
    the Wastes"). Naked and empty-handed is confirmed by EQUIPMENT and
    INVENTORY, the pieces by INVENTORY's count before WEAR ALL, a bounded
    number of times."""
    loads = [f"load obj {vnum}" for vnum in pieces if vnum]
    seen = ""
    for _ in range(tries):
        stripped = batch(me, "remove all", "drop all", "equipment", "inventory")
        # Staff's own pack must not join the pieces: emptied, then counted.
        made = batch(staff, "drop all", "purge", "inventory", *loads, "drop all")
        worn = stripped.split("You are using:")[-1].split("You are carrying:")[0]
        if "Nothing." not in worn or carried(stripped) or carried(made):
            seen = f"not stripped: {stripped!r}; staff: {made!r}"
            continue
        if "Room purged." not in made or made.count("You create") != len(loads):
            seen = f"staff's room or loads: {made!r}"
            continue
        dressed = batch(me, "get all", "inventory", "wear all", "inventory")
        got = carried(dressed, 1)
        if got != len(loads):
            seen = f"picked up {got} of {len(loads)}: {dressed!r}"
            continue
        left = "You are carrying:" + dressed.split("You are carrying:")[-1]
        return "" if carried(left) == 0 else left.split("\n\n")[0]
    raise AssertionError(f"dress: no clean {len(loads)}-piece dressing in {tries} "
                         f"tries; last {seen}")


def set_of(m: dict, which: int) -> list[int]:
    return [v[which] for v in m.values() for _ in range(v[0])]


class SourceTests(unittest.TestCase):
    def test_scaling_and_rewards(self) -> None:
        dungeon = src("dungeon.c")
        mob = body(dungeon, "static CHAR_DATA *dungeon_mob_new(")
        # Phase 2a: gear scaling is one factor of dscale_enemy (dungeon_rules.c),
        # after party scaling and before Hard mode.
        self.assertIn("dscale_enemy( tu, role, party, gear, run->hard, &hp_mult, &dmg_mult );", mob)
        self.assertIn("* hp_mult", mob)
        self.assertIn("* dmg_mult", mob)
        rules = src("dungeon_rules.c")
        self.assertIn("h *= 1.0 + tu->gs_hp * gear;", rules)
        self.assertIn("d *= 1.0 + tu->gs_dmg * gear;", rules)
        party = body(dungeon, "static double dungeon_party_gear(")
        self.assertIn("dungeon_gear_factor( ch )", party)
        self.assertIn("URANGE( run->tune.gs_floor, sum, run->tune.gs_cap )", party)
        # Measured at each floor's making (the first is the run's start).
        self.assertIn("double gear = dungeon_party_gear( run ),",
                      body(dungeon, "static bool dungeon_make_floor("))
        # Rewards never look at gear.
        for fn in ("bool dungeon_award_kill(", "static void dungeon_pay_qp(",
                   "static void dungeon_floor_clear("):
            self.assertNotIn("gear", body(dungeon, fn), fn)
        self.assertIn("gearscale         hp 0.15 dmg 0.10 floor 0 cap 1",
                      (ROOT / "area" / "dungeon" / "tuning.dat").read_text())

    def test_factor_is_clamped(self) -> None:
        factor = body(src("dungeon_compare.c"), "double dungeon_gear_factor( CHAR_DATA *ch )")
        self.assertIn("URANGE( 0.0, ( score - median ) / ( best - median ), 1.0 )", factor)
        self.assertIn("if ( best - median <= 0.01 )", factor)

    def test_weights_come_from_the_tuning(self) -> None:
        compare = src("dungeon_compare.c")
        self.assertIn('"weights.%.20s"', compare)
        self.assertIn('dtune_find( t, "weights.all" )', compare)


@unittest.skipIf(SKIP is not None, SKIP or "")
class ScalingLive(unittest.TestCase):
    def test_factor_by_class_scaling_and_rewards(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zgsstaff", Levl=70, Room=HALL)
            for i, cls in enumerate(CLASSES):
                make(mud, "Zgs" + cls[:4], Levl=LEVEL, Cla=i, Room=HALL, Alig=0)
            with mud.connect() as staff:
                login(staff, "Zgsstaff", PW)

                # The Gear Finder's score, in C, matches the website's.
                if server is not None:
                    parser = server.load_area_parser(server.AREA_PATH)
                    for cls in ("warrior", "mage", "thief"):
                        for slot, (_n, med, best) in list(marks(staff, cls, LEVEL).items())[:8]:
                            for vnum in (med, best):
                                obj = parser.objects.get(vnum)
                                if obj is None:
                                    continue
                                kind = int(obj.item_type) if str(obj.item_type).isdigit() else 0
                                natural = server._gear_natural_slot(obj, kind)
                                want, _ = server.gear_item_score(obj, kind, natural,
                                                                 list(obj.values),
                                                                 server.CLASS_WEIGHTS[cls])
                                said = staff.must(f"dungeon gear score {vnum} {cls}", "Object")
                                got = float(re.search(r": ([\d.-]+) \(slot", said).group(1))
                                with self.subTest(cls=cls, vnum=vnum):
                                    self.assertAlmostEqual(got, want, delta=0.01)

                # Each class: nothing worn and median gear are 0; the best in
                # every slot is 1. Alignment-bound pieces can refuse a
                # Balanced wearer, so a Kind and a Ruthless try follow.
                whole = []
                for i, cls in enumerate(CLASSES):
                    name = "Zgs" + cls[:4]
                    with self.subTest(cls=cls), mud.connect() as me:
                        login(me, name, PW)
                        m = marks(staff, cls, LEVEL)
                        if cls == "monk":
                            self.assertNotIn("wield", m)
                        dress(staff, me, [])
                        score, median, best, g = gear_of(staff, name)
                        self.assertEqual(g, 0.0)
                        self.assertLess(median, best)
                        dress(staff, me, set_of(m, 1))
                        score, median, best, g = gear_of(staff, name)
                        self.assertEqual(g, 0.0)
                        self.assertLessEqual(score, median + 0.1)
                        left = "?"
                        for align in (0, 1000, -1000):
                            staff.must(f"set char {name.lower()} align {align}", "Alignment")
                            left = dress(staff, me, set_of(m, 2))
                            if not left:
                                break
                        score, median, best, g = gear_of(staff, name)
                        if not left:
                            self.assertAlmostEqual(score, best, delta=0.2)
                            self.assertEqual(g, 1.0)
                            whole.append(cls)
                        else:
                            # The world's best pieces for this class at this
                            # level want opposite alignments (the mage's
                            # shield of the rose is for the Kind): g is
                            # what is worn, by the same arithmetic.
                            self.assertAlmostEqual(g, min(1.0, (score - median) / (best - median)),
                                                   delta=0.002)
                            self.assertGreater(g, 0.8)
                        dress(staff, me, [])

                # Fighters and the cleric wear every best piece at once.
                self.assertTrue({"warrior", "thief", "cleric", "monk"} <= set(whole), whole)

                # A run: the thief naked, then in the best gear, then capped.
                staff.must("dungeon on", "OPEN")
                thief = "Zgsthie"
                m = marks(staff, "thief", LEVEL)
                results = []
                for label, pieces, cap in (("naked", [], None), ("best", set_of(m, 2), None),
                                           ("capped", set_of(m, 2), "0.5")):
                    with mud.connect() as me:
                        login(me, thief, PW)
                        staff.sync(f"goto {HALL}")
                        staff.must(f"set char {thief.lower()} align 0", "Alignment")
                        self.assertEqual(dress(staff, me, pieces), "")
                        if cap:
                            staff.must(f"dungeon tune set gearscale cap {cap}", "")
                        staff.must("dungeon seed 777", "seed 777")
                        me.must("dungeon start", "Mind the stairs")
                        run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"),
                                         re.M)[-1]
                        stat = staff.must(f"dungeon stat {run}", "Run #")
                        stairs = int(re.search(r"Floor 1: level \d+, \d+ rooms \(entry \d+, "
                                               r"stairs (\d+)\)", stat).group(1))
                        staff.sync(f"goto {stairs}")
                        hp = int(re.search(r"Hp: \d+/(\d+)",
                                           staff.must("stat mob guardian", "Hp:")).group(1))
                        weaken_guardian(self, staff)
                        staff.must(f"set char {thief.lower()} hp 5000", "Hit Points")
                        staff.must(f"restore {thief.lower()}", "restored.")  # never stunned
                        staff.must(f"transfer {thief.lower()} {stairs}", "")
                        staff.sync(f"goto {HALL}")
                        mark = len(me.transcript)
                        me.heard(mark)          # the transfer's room, read first
                        mark = len(me.transcript)
                        me.sync("kill guardian")
                        advance_until_said(staff, me, "stair down lies open", mark,
                                           fail_on=DEATH)
                        # Closing the run writes its file out.
                        staff.must(f"dungeon close {run}", "closed")
                        rows = run_rows(mud, run)
                        gen = next(r for r in rows if r[1] == "floor-gen")
                        xp = [r for r in rows if r[1] == "xp"]
                        self.assertTrue(xp, rows)
                        levels = re.search(r"levels=([\d.]+)", xp[0][2]).group(1)
                        results.append((label, hp, gen[2], levels))
                        if cap:
                            staff.must("dungeon tune reset", "")
                (_, hp0, gen0, lv0), (_, hp1, gen1, lv1), (_, hp2, gen2, lv2) = results
                self.assertIn("g=0.000 hp_scale=1.000 dmg_scale=1.000", gen0)
                self.assertIn("g=1.000 hp_scale=1.150 dmg_scale=1.100", gen1)
                self.assertIn("g=0.500 hp_scale=1.075 dmg_scale=1.050", gen2)
                self.assertAlmostEqual(hp1 / hp0, 1.15, delta=0.01)
                self.assertAlmostEqual(hp2 / hp0, 1.075, delta=0.01)
                # The same kill pays the same, however geared.
                self.assertEqual(lv0, lv1)
                self.assertEqual(lv0, lv2)


def run_rows(mud, run: str) -> list[list[str]]:
    folder = mud.root / "log" / "dungeons"
    files = list(folder.glob(f"*-{run}.tsv"))
    assert files, sorted(p.name for p in folder.glob("*"))
    return [line.split("\t", 2) for line in files[0].read_text(encoding="latin-1").splitlines()]


if __name__ == "__main__":
    unittest.main()
