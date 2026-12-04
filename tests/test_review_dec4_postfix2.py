"""Post-fix audit 2 of the Dec 4, 2026 review: a boss's hit points, a
spilled container, and the lunge at a way that is shut.

1. A fire or frost shield's reflection takes hit points off the striker
   outside damage(), so a dungeon boss's kept hit points (boss_hp_seen)
   never heard of it, and an instant kill's conversion -- the greater of
   those and what it had -- gave the reflection back. The tenth now comes
   off the boss's own hit points, whatever took them, and never raises
   them; only Farslay, which sets them to one before it kills, is read
   from what the boss had just before (dungeon_boss_before_instant_kill).
   A dungeon boss is still never one-shot, and staff still kill outright.

7. What a rotted creature's corpse spilled is marked (dungeon_spill) and
   goes with the floor; a container among it took with it whatever a
   player PUT in since. A creature's corpse on a dungeon floor now marks
   everything it holds as untouched (dungeon_corpse_untouched), the rot
   keeps each mark, and a floor's end sends a player's things out of
   anything it destroys, at any depth, less any run key.

11. A creature idling by a way might lunge at a player trying it -- even
    a shut or locked vault door that then refused the step. Only a way
    that would let the player through draws the lunge.

Live tests boot a disposable world on a frozen test clock with synthetic
Z characters.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, room_of, \
    skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zpostfix12"
HALL = 39800
LO = 40000
SLOT, FLOOR_ROOMS = 160, 30
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
WAND = 3044             # limbo: a wand of magic missiles ("a wooden stick")
BOX = 3033              # limbo: a box -- the creature's container
BAG = 3032              # limbo: a bag -- the player's own
BLADE = 3005            # Hassan's scimitar: in the player's bag
DAGGER = 3701           # a sub issue dagger: put straight in the box
BEAR = 3715             # school: a bear, to be slain
FLAMING_HOT = 1 << 3    # AFF2_FLAMING_HOT (D): a fire shield
PASS_DOOR = 1 << 20     # AFF_PASS_DOOR (U)
SIGHT = 512             # infravision
BACK = {"north": "south", "south": "north", "east": "west", "west": "east"}


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    """The definition, past any prototype of the same name."""
    start = text.rindex(signature)
    return text[start:text.index("\n}\n", start) + 2]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def run_of(staff) -> str:
    return re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]


def hp_of(staff, who: str) -> tuple[int, int]:
    m = re.search(r"Hp: (-?\d+)/(\d+)", staff.must(f"stat mob {who}", "Hp:"))
    return int(m.group(1)), int(m.group(2))


def detail_rows(mud, run: str, kind: str) -> list[dict[str, str]]:
    rows = []
    for path in (mud.root / "log" / "dungeons").glob(f"*-{run}.tsv"):
        for line in path.read_text(encoding="latin-1").splitlines():
            f = line.split("\t")
            if len(f) >= 3 and f[1] == kind:
                rows.append(dict(kv.split("=", 1) for kv in f[2].split(" ") if "=" in kv))
    return rows


def fighting(staff, who: str) -> str:
    return re.search(r"Fighting: (\S+)", staff.must(f"stat char {who}", "Fighting:")).group(1)


class SourceTests(unittest.TestCase):
    def test_the_tenth_comes_off_what_the_boss_has(self) -> None:
        dungeon = src("dungeon.c")
        cheat = body(dungeon, "bool dungeon_boss_cheats_death(")
        self.assertIn("had = victim->hit;", cheat)
        self.assertIn("if ( before > 0 && victim->hit <= 1 )", cheat)
        self.assertIn("UMIN( before, victim->max_hit )", cheat)
        self.assertNotIn("UMAX( victim->hit", cheat, "the conversion never raises them")
        self.assertIn("is_staff( killer )", cheat, "staff kill outright")
        self.assertLess(cheat.index("run->boss_hp_before = 0;"), cheat.index("is_staff( killer )"),
                        "what Farslay noted is used once, or forgotten")
        for name in ("dungeon.c", "fight.c", "dungeon.h"):
            self.assertNotIn("boss_hp_seen", src(name))
        # Farslay, both ways: what the boss had, before it is set to one.
        magic2 = src("magic2.c")
        for head in ("void spell_vengence(", "void do_farslay("):
            fn = body(magic2, head)
            self.assertLess(fn.index("dungeon_boss_before_instant_kill( victim );"),
                            fn.index("victim->hit = 1;"), head)
        # The death ray and the fatality set nothing first: they reach
        # raw_kill, which asks the boss before anything else dies.
        self.assertNotIn("victim->hit = 1", body(magic2, "void spell_death_ray("))
        raw = body(src("fight.c"), "static void raw_kill_internal(")
        self.assertLess(raw.index("dungeon_boss_cheats_death( ch, victim )"),
                        raw.index("dungeon_death( victim, ch )"))
        # A blow and a round leave nothing pending.
        self.assertIn("run->boss_hp_before = 0;", body(dungeon, "void dungeon_boss_round("))
        self.assertIn("run->boss_hp_before = 0;", body(dungeon, "void dungeon_boss_struck("))

    def test_a_players_things_come_out_of_what_the_floor_destroys(self) -> None:
        dungeon = src("dungeon.c")
        rescue = body(dungeon, "static void dungeon_free_rescue(")
        self.assertIn("dungeon_free_keeps( in )", rescue)
        self.assertIn("dungeon_strip_keys( in->contains );", rescue, "less any run key")
        self.assertIn("dungeon_free_rescue( in, dest );", rescue, "at any depth")
        free = body(dungeon, "static void dungeon_free_floor(")
        self.assertLess(free.index("dungeon_free_rescue( obj, dest );"),
                        free.index("extract_obj( obj );"))
        keeps = body(dungeon, "static bool dungeon_free_keeps(")
        self.assertIn("!dungeon_is_fixture( obj )", keeps)
        self.assertIn("!obj->dungeon_spill", keeps)
        untouched = body(dungeon, "void dungeon_corpse_untouched(")
        self.assertIn("dungeon_room( corpse->in_room )", untouched)
        fight = src("fight.c")
        self.assertLess(fight.index("progress_drop( ch, victim, corpse );"),
                        fight.index("dungeon_corpse_untouched( corpse );"))
        update = src("update.c")
        self.assertIn("bool untouched = t_obj->dungeon_spill;", update)
        self.assertIn("t_obj->dungeon_spill = untouched;", update)

    def test_only_a_passable_way_draws_the_lunge(self) -> None:
        dungeon = src("dungeon.c")
        held = body(dungeon, "static bool dungeon_held_back(")
        self.assertIn("!dungeon_way_passable( ch, door, run, f, idx )", held)
        self.assertLess(held.index("dungeon_way_passable"), held.index("multi_hit"))
        way = body(dungeon, "static bool dungeon_way_passable(")
        for shut in ("EX_CLOSED", "dungeon_vault_lock( ch->in_room, pexit )", "EX_WIZLOCKED",
                     "can_see_room", "!fl->mini_dead", "EX_SECRET"):
            self.assertIn(shut, way)
        for kept in ("is_staff( ch )", "escape_grace_holds( ch )", "AFF2_GHOST"):
            self.assertIn(kept, held)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_a_reflection_then_an_instant_kill(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpfbstaff", Levl=70, Room=HALL)
            make(mud, "Zpfblead", Levl=30, Room=HALL, Wimpy=0, AfBy2=FLAMING_HOT,
                 Dungeon="0 0 0 0 1500")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as lead:
                login(staff, "Zpfbstaff", PW)
                login(lead, "Zpfblead", PW)
                staff.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                for key in ("timers start_cooldown 0", "floors normal 1",
                            "boss.affixes count 0 0 0"):
                    staff.must(f"dungeon tune set {key}", "Tuning now")
                staff.must("set skill zpfblead 'wands' 100", "set to")
                lead.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                staff.must(f"dungeon goto {run}", "")
                staff.must("dungeon clear", "slain")
                stat = staff.must(f"dungeon stat {run}", "Run #")
                stairs = int(re.search(r"stairs (\d+)\)", stat).group(1))
                staff.sync(f"goto {stairs}")
                staff.must("set char zpfblead hp 30000", "Hit Points")
                staff.must("restore zpfblead", "restored.")
                staff.must(f"transfer zpfblead {stairs}", "")
                ray = int(re.search(r"Sn:\s*(\d+)",
                                    staff.must("vnum spell 'death ray'", "Sn:")).group(1))
                staff.must(f"load obj {WAND}", "You create")
                staff.must(f"set obj wand v3 {ray}", "V3 on")
                staff.must("set obj wand v2 20", "V2 on")
                staff.must("set obj wand v1 20", "V1 on")
                staff.must("give wand zpfblead", "You give")
                lead.must("hold wand", "You hold")

                def burned(top: int) -> int:
                    """The boss fights the shielded leader a few rounds; its
                    hit points after, the reflection's included."""
                    staff.must(f"set char boss hp {top}", "Hit Points")
                    staff.must("restore boss", "restored.")
                    mark = len(lead.transcript)
                    lead.sync("kill boss")
                    advance(staff, rounds=3)
                    staff.must("peace", "peaceful")
                    self.assertIn("flaming aura", lead.heard(mark).lower(),
                                  "the shield burned the boss")
                    hit, _ = hp_of(staff, "boss")
                    self.assertLess(hit, top)
                    return hit

                def ray_at_boss() -> str:
                    said = ""
                    for _ in range(5):                    # a 1-in-100 spark
                        said = lead.sync("zap boss")
                        if "smoke and sparks" not in said:
                            break
                    return said

                # ---- Normal hit points: the tenth off what it has now.
                # The conversion's own row has what it left; the boss may
                # strike back at the zap, and the shield burn it again.
                wanted = []
                for _ in range(2):                        # and again, after more
                    hit = burned(200000)
                    said = ray_at_boss()
                    self.assertIn("will not fall to it", said)
                    after, top = hp_of(staff, "boss")
                    wanted.append(hit - top // 10)
                    self.assertLessEqual(after, wanted[-1], "the reflection is not given back")
                    staff.must("peace", "peaceful")

                # ---- Low: its tenth is more than it has left, so it falls.
                hit = burned(3000)
                staff.must("set char boss hp 100000", "Hit Points")   # no restore
                self.assertLess(hp_of(staff, "boss")[0], 100000 // 10)
                said = ray_at_boss()
                self.assertNotIn("will not fall to it", said)
                self.assertIn("boss slain", staff.must(f"dungeon stat {run}", "Run #"))
                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")
                kills = [r for r in detail_rows(mud, run, "affix") if r["affix"] == "instant-kill"]
                self.assertEqual([int(r["amount"]) for r in kills], wanted, kills)

    def test_a_spilled_box_keeps_what_a_player_put_in_it(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpfsstaff", Levl=70, Room=HALL)
            make(mud, "Zpfslead", Levl=30, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as lead:
                login(staff, "Zpfsstaff", PW)
                login(lead, "Zpfslead", PW)
                staff.sync("scroll 0")
                lead.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                lead.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                staff.must("goto zpfslead", "")
                staff.must("dungeon clear", "slain")

                # A creature holding a box with a wand in it dies; its corpse
                # rots and leaves the box (and the wand in it) on the floor.
                staff.must(f"load mob {BEAR}", "You create")
                staff.must(f"load obj {BOX}", "You create")
                staff.must("set obj box v0 500", "V0 on")
                staff.must(f"load obj {WAND}", "You create")
                staff.must("put wand box", "You put")
                staff.must("give box bear", "You give")
                staff.must("slay bear", "")
                self.assertIn("a box", staff.sync("look in corpse"))
                staff.must("set obj corpse timer 1", "Timer on")
                mark = len(staff.transcript)
                advance(staff, ticks=1)
                self.assertIn("leaving what it held on the ground", staff.heard(mark))
                self.assertIn("small box", staff.sync("look").lower())

                # The player's own bag with a blade in it, and a dagger, go
                # into the spilled box: a nested PUT and a plain one.
                for vnum in (BAG, BLADE, DAGGER):
                    staff.must(f"load obj {vnum}", "You create")
                for what in ("bag", "scimitar", "dagger"):
                    staff.must(f"give {what} zpfslead", "You give")
                lead.must("put scimitar bag", "You put")
                lead.must("put bag box", "You put")
                lead.must("put dagger box", "You put")
                inside = lead.sync("look in box").lower()
                for thing in ("a bag", "a sub issue dagger", "a wand of magic missiles"):
                    self.assertIn(thing, inside)

                # The floor ends: the player's things come out to the hall,
                # the box and the wand nobody took go with it.
                staff.sync(f"goto {HALL}")
                before = staff.sync("look").lower()
                staff.must(f"dungeon close {run}", "closed")
                hall = staff.sync("look").lower()
                self.assertEqual(hall.count("a small bag"), before.count("a small bag") + 1, hall)
                self.assertEqual(hall.count("sub issue dagger"), before.count("sub issue dagger") + 1,
                                 hall)
                self.assertEqual(hall.count("a small box"), before.count("a small box"), hall)
                self.assertEqual(hall.count("wooden stick"), before.count("wooden stick"), hall)
                staff.must("get bag", "You get")
                self.assertIn("hassan's scimitar", staff.sync("look in bag").lower(),
                              "the bag comes out whole")

    def test_a_locked_way_draws_no_lunge(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpflstaff", Levl=70, Room=HALL)
            make(mud, "Zpflmort", Levl=30, Room=HALL, Wimpy=0, AfBy=SIGHT, Dungeon="0 0 0 0 1500")
            make(mud, "Zpflpass", Levl=30, Room=HALL, Wimpy=0, AfBy=SIGHT | PASS_DOOR)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort, \
                    mud.connect(timeout=120) as passer:
                login(staff, "Zpflstaff", PW)
                login(mort, "Zpflmort", PW)
                login(passer, "Zpflpass", PW)
                for c in (staff, mort, passer):
                    c.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                for key in ("timers start_cooldown 0", "floors normal 2"):
                    staff.must(f"dungeon tune set {key}", "Tuning now")
                passer.must("follow zpflmort", "")
                mort.must("group zpflpass", "")
                mort.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                shown = staff.must(f"dungeon stat {run}", "Run #")
                slot = int(re.search(r"slot (\d+)", shown).group(1))
                lo = LO + slot * SLOT
                vaults = [(int(v), w, int(r)) for v, w, r, locked in re.findall(
                    r"Vault (\d+), the door (\w+) of room (\d+)(, locked)?", shown)
                    if locked and lo <= int(v) < lo + FLOOR_ROOMS]
                self.assertTrue(vaults, shown)
                _, way, room = vaults[0]
                for name in ("zpflmort", "zpflpass"):
                    staff.must(f"set char {name} hp 30000", "Hit Points")
                    staff.must(f"restore {name}", "restored.")
                # The floor's ordinary creatures gone; its guardian, which
                # strikes first, stands idle by the vault's locked door.
                stairs = int(re.search(r"Floor 1: level \d+, \d+ rooms \(entry \d+, stairs (\d+)\)",
                                       shown).group(1))
                staff.sync(f"goto {room}")
                staff.must("dungeon clear", "slain")
                staff.sync(f"goto {stairs}")             # the guardian here, not one elsewhere
                staff.must(f"transfer guardian {room}", "")
                staff.sync(f"goto {room}")
                self.assertIn("(Guardian)", staff.sync("look"))
                staff.sync(f"goto {HALL}")

                # A shut, locked vault door: tried again and again, never a
                # lunge -- on foot, or by PASS DOOR, which its lock refuses.
                for name, client in (("zpflmort", mort), ("zpflpass", passer)):
                    staff.must(f"transfer {name} {room}", "")
                    for _ in range(12):
                        said = client.sync(way)
                        self.assertNotIn("lunges into your path", said, said)
                        self.assertEqual(room_of(staff, name), room, said)
                    self.assertEqual(fighting(staff, name), "(none)")
                    staff.must(f"transfer {name} {HALL}", "")

                # An open way out of the same room: sometimes it lunges.
                staff.must(f"transfer zpflmort {room}", "")
                exits = mort.sync("exits")
                ways = [w for w in BACK if w != way and re.search(rf"^{w}\b", exits, re.M | re.I)]
                self.assertTrue(ways, exits)
                for _ in range(16):
                    said = mort.sync(ways[0])
                    if "lunges into your path" in said:
                        break
                    staff.must(f"transfer zpflmort {room}", "")
                else:
                    self.fail("nothing ever lunged at an open way")
                self.assertNotEqual(fighting(staff, "zpflmort"), "(none)")
                staff.sync(f"goto {room}")
                staff.must("peace", "peaceful")
                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")


if __name__ == "__main__":
    unittest.main()
