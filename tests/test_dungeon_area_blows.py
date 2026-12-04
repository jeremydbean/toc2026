"""Dungeon blows on the whole room, and instant kills on a boss (review of
the December 3 update, Dec 3, 2026).

1. A boss's Fire Enchanted and a unique's burst asked is_safe_spell whom to
   pass over, and its rule for a mobile and a player more than five levels
   apart spared a party's lowest member who was not fighting the creature:
   START lets a party spread five levels and Hard's creatures stand three
   above the floor. They now ask dungeon_area_spares: every member of the
   creature's run is fair; staff, the dungeon's own, a pet or charmed
   creature, a safe room and anyone not of the run are still spared.

2. An instant kill on a boss took its tenth from the greater of the boss's
   hit points and what it had at its last round, so every blow landed since
   that round came back with it. Since Dec 4 the tenth comes off the
   boss's own hit points, whatever took them (a shield's reflection
   included), and only Farslay's set-to-one is read from before it
   (tests/test_review_dec4_postfix2.py).

Live tests boot a disposable world on a frozen test clock with synthetic
Z characters.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, \
    skip_reason
from test_dungeon_themes_more import seed_for

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdareview12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
WAND = 3044             # limbo: a wand of magic missiles; staff set its spell
AFFIXES = ("strong", "stoneskin", "fire", "vampiric", "summoner", "frenzied")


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


def detail_rows(mud, run: str, kind: str) -> list[dict[str, str]]:
    rows = []
    for path in (mud.root / "log" / "dungeons").glob(f"*-{run}.tsv"):
        for line in path.read_text(encoding="latin-1").splitlines():
            f = line.split("\t")
            if len(f) >= 3 and f[1] == kind:
                rows.append(dict(kv.split("=", 1) for kv in f[2].split(" ") if "=" in kv))
    return rows


def last_run(staff) -> str:
    return re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]


def level_of(staff, who: str) -> int:
    return int(re.search(r"Lv: (\d+)", staff.must(f"stat mob {who}", "Lv:")).group(1))


def hp_of(staff, who: str) -> tuple[int, int]:
    m = re.search(r"Hp: (-?\d+)/(\d+)", staff.must(f"stat mob {who}", "Hp:"))
    return int(m.group(1)), int(m.group(2))


class SourceTests(unittest.TestCase):
    def test_area_blows_ask_the_dungeon_not_the_level_rule(self) -> None:
        dungeon, unique = src("dungeon.c"), src("dungeon_unique.c")
        affixes = body(dungeon, "static void dungeon_affixes_act(")
        fire = affixes[:affixes.index("DAFFIX_VAMPIRIC")]
        self.assertIn("dungeon_area_spares( ch, vch )", fire)
        self.assertNotIn("is_safe_spell(", fire)
        burst = body(unique, "bool dungeon_unique_use(")
        burst = burst[burst.index("case DUNIQUE_BURST"):burst.index("case DUNIQUE_DRAIN")]
        self.assertIn("dungeon_area_spares( ch, vch )", burst)
        self.assertNotIn("is_safe_spell(", burst)
        spares = body(dungeon, "bool dungeon_area_spares(")
        for kept in ("is_staff( vch )", "vch->dungeon_tag != 0", "dungeon_member_of( run, vch )",
                     "AFF_CHARM", "ACT_PET", "ROOM_SAFE", "hero_untouchable"):
            self.assertIn(kept, spares)

    def test_every_landed_blow_keeps_the_boss_hp(self) -> None:
        fight = src("fight.c")
        blow = fight[fight.index("\tvictim->hit -= dam;"):]
        self.assertLess(blow.index("dungeon_boss_struck( victim )"), blow.index("enc_taken"))
        # The tenth comes off what the boss has now: nothing to keep but
        # what Farslay noted, which a landed blow makes stale.
        self.assertIn("run->boss_hp_before = 0;", body(src("dungeon.c"), "void dungeon_boss_struck("))
        self.assertIn("had = victim->hit;", body(src("dungeon.c"), "bool dungeon_boss_cheats_death("))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_area_blows_and_an_instant_kill(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdarstaff", Levl=70, Room=HALL)
            make(mud, "Zdarlead", Levl=30, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
            make(mud, "Zdarheal", Levl=25, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as lead, \
                    mud.connect(timeout=120) as heal:
                login(staff, "Zdarstaff", PW)
                login(lead, "Zdarlead", PW)
                login(heal, "Zdarheal", PW)
                staff.must("dungeon on", "OPEN")
                for key in ("timers start_cooldown 0", "floors normal 1", "floors hard 1",
                            "boss.affixes count 1 1 1"):
                    staff.must(f"dungeon tune set {key}", "Tuning now")
                for a in AFFIXES:
                    staff.must(f"dungeon tune set boss.affix.weight {a} "
                               f"{1 if a == 'fire' else 0}", "Tuning now")
                staff.must("set skill zdarlead 'wands' 100", "set to")
                # Passive: a new character assists the group by default.
                heal.must("autoassist", "Autoassist removed.")
                heal.must("follow zdarlead", "")
                lead.must("group zdarheal", "")

                def fight_in(room: int, foe: str, rounds: int) -> None:
                    """Both members at the foe, the leader fighting it and
                    the healer -- the party's lowest -- standing by."""
                    staff.sync(f"goto {room}")
                    for name in ("zdarlead", "zdarheal"):
                        staff.must(f"set char {name} hp 30000", "Hit Points")
                        staff.must(f"restore {name}", "restored.")
                        staff.must(f"transfer {name} {room}", "")
                    staff.must(f"set char {foe} hp 200000", "Hit Points")   # it outlasts the test
                    staff.must(f"restore {foe}", "restored.")
                    self.assertGreater(level_of(staff, foe) - 25, 5,
                                       "the healer is more than five levels below it")
                    lead.sync(f"kill {foe}")
                    self.assertIn("Fighting: (none)", staff.must("stat char zdarheal", "Fighting:"))
                    advance(staff, rounds=rounds)
                    lead.sync("flee")
                    staff.must("peace", "peaceful")

                # ---- 1a: a Hard boss's Fire Enchanted burns both members.
                staff.must("dungeon theme ember", "next run")
                said = lead.must("dungeon start hard", "Mind the stairs")
                self.assertRegex(said, r"waits on this floor: .*Fire Enchanted")
                run = last_run(staff)
                staff.must(f"dungeon goto {run}", "")
                staff.must("dungeon clear", "slain")              # the floor's own first
                stat = staff.must(f"dungeon stat {run}", "Run #")
                stairs = int(re.search(r"stairs (\d+)\)", stat).group(1))
                mark = len(heal.transcript)
                fight_in(stairs, "boss", 6)
                self.assertIn("flame rolls out across the chamber", heal.heard(mark))
                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")
                fire = [r for r in detail_rows(mud, run, "affix") if r["affix"] == "fire"]
                self.assertEqual(len(fire), 2, fire)              # every 3 rounds of 6
                self.assertEqual([r["n"] for r in fire], ["2", "2"],
                                 "the passive healer burns with the leader")

                # ---- 1b: a unique's burst on a Hard floor, the same.
                staff.must("dungeon tune set boss.affixes count 0 0 0", "Tuning now")
                staff.must("dungeon theme fungal", "next run")
                seed = seed_for(0, 10, 3, 0)                      # Sporemother Ilka, burst:gas
                staff.must(f"dungeon seed {seed}", f"seed {seed}")
                lead.must("dungeon start hard", "Mind the stairs")
                run = last_run(staff)
                stat = staff.must(f"dungeon stat {run}", "Run #")
                self.assertIn("(burst:gas) in room", stat)
                room = int(re.search(r"Unique: .* in room (\d+)", stat).group(1))
                staff.sync(f"goto {room}")
                staff.must("dungeon clear", "slain")
                fight_in(room, "unique", 6)
                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")
                used = detail_rows(mud, run, "unique-ability")
                self.assertEqual([u["round"] for u in used], ["3", "6"], used)
                self.assertTrue(all(u["ability"] == "burst:gas" for u in used), used)
                self.assertEqual([u["n"] for u in used], ["2", "2"],
                                 "the passive healer is caught in the burst")

                # ---- 2: an instant kill after blows since the boss's round.
                heal.sync("follow self")
                lead.must("dungeon start", "Mind the stairs")
                run = last_run(staff)
                staff.must(f"dungeon goto {run}", "")
                staff.must("dungeon clear", "slain")
                stat = staff.must(f"dungeon stat {run}", "Run #")
                stairs = int(re.search(r"stairs (\d+)\)", stat).group(1))
                staff.sync(f"goto {stairs}")
                staff.must("set char zdarlead hp 30000", "Hit Points")
                staff.must("restore zdarlead", "restored.")
                staff.must(f"transfer zdarlead {stairs}", "")
                staff.must("set char boss hp 200000", "Hit Points")
                staff.must("restore boss", "restored.")
                lead.sync("kill boss")
                advance(staff, rounds=1)                          # the boss's round
                staff.must("peace", "peaceful")
                at_round, top = hp_of(staff, "boss")
                staff.must(f"load obj {WAND}", "You create")
                staff.must("set obj wand v2 20", "V2 on")
                staff.must("set obj wand v1 20", "V1 on")
                staff.must("give wand zdarlead", "You give")
                lead.must("hold wand", "You hold")
                # Blows between rounds: magic missiles, no round in between.
                for _ in range(6):
                    lead.sync("zap boss")
                    staff.must("peace", "peaceful")
                hit, top = hp_of(staff, "boss")
                self.assertLess(hit, at_round, "the missiles landed")
                ray = int(re.search(r"Sn:\s*(\d+)",
                                    staff.must("vnum spell 'death ray'", "Sn:")).group(1))
                staff.must(f"set obj wand v3 {ray}", "V3 on")
                reeled = ""
                for _ in range(5):                                # a 1-in-100 spark
                    reeled = lead.sync("zap boss")
                    if "smoke and sparks" not in reeled:
                        break
                self.assertIn("will not fall to it", reeled)
                after, _ = hp_of(staff, "boss")
                self.assertEqual(after, hit - top // 10,
                                 "the tenth comes off what the blows left, not off the round's")
                staff.must("peace", "peaceful")
                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")


if __name__ == "__main__":
    unittest.main()
