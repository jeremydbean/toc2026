"""Ganon for a party of three or four of the best-geared mortals
(owner, 2026-11-18: "tweak ganon to die to a team of ~3-4 of the highest
geared mortals").

Simulations with copies of the top mortals' own characters found three ways
to make him a free kill, each fixed here:
- CONFUSE stunned a guardian for game hours: it threw nothing and barely
  fought back. Hyrule's guardians refuse it, before any mana.
- A guardian threw only at whom it could see, so a kick of dirt in its
  eyes, an invisible attacker or one with no light in Ganon's dark chamber
  took none of its volley. It throws at whoever is fighting it now; only
  wizinvis staff above it are passed over.
- Each landed Silver Arrow blow took a tenth of his health, so a hasted
  thief landing several a round ended him in three rounds. It is a
  thirty-fifth now, and his fireballs are 250-305: a party of three or four
  wins, one or two do not (wiki/hyrule-area.md, "Ganon's Fight").

Synthetic characters in a throwaway world.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zganonpass1"
GANON = 30225
ROOM = 32703            # fixture room: nothing walks in


def make(mud, name, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        c.wait_closed()
    patch_player_file(mud, name, **fields)


@unittest.skipIf(SKIP is not None, SKIP or "")
class GanonExploitTests(unittest.TestCase):
    def test_confuse_refused_and_ganon_throws_at_his_fighter(self) -> None:
        with LiveMud(fixtures=True, clock="freeze") as mud:
            make(mud, "Zganongod", Levl=70, Room=4207)
            make(mud, "Zganonhero", Levl=56, Room=4207)
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as hero:
                login(god, "Zganongod", PW)
                login(hero, "Zganonhero", PW)
                god.must("set skill zganonhero confuse 100", "")
                god.must("restore zganonhero", "")
                god.must("goto %d" % ROOM, "")
                god.must("load mob %d" % GANON, "Ganon")
                god.must("transfer zganonhero %d" % ROOM, "")
                hero.sync("look")
                said = hero.sync("confuse ganon")
                self.assertIn("too vast to cloud", said, said)
                self.assertNotIn("looks very confused", said)
                # He throws at the one fighting him (sight no longer
                # decides it: the source test below holds that).
                god.must("set char zganonhero hp 60000", "")
                god.sync("restore zganonhero")
                mark = len(hero.transcript)
                hero.send("kill ganon")
                # A round at a time, as whole pulses (his volley may come
                # from his mobile update as well as the round), for up to
                # thirty rounds of the test clock.
                said = ""
                for _ in range(30):
                    god.sync("restore zganonhero")
                    advance(god, pulses=12)
                    said = hero.heard(mark)
                    if "hurls a ball of fire straight at you" in said:
                        break
                self.assertIn("hurls a ball of fire straight at you", said)

    def test_one_fighter_takes_at_most_a_fiftieth_a_round(self) -> None:
        # Owner, 2026-11-24: one of the best-geared mortals finished him
        # alone. A fighter whose every landed blow is past the share takes
        # at most a fiftieth of his maximum off him a round (never under
        # 100), and is not told about it (owner, 2026-11-25). His pool is set to 5,000 here, so the
        # share is 100 and every blow that lands at +500 damage is past it
        # (CI, 2026-11-25: at his full size and seven seconds his dodges
        # and parries sometimes left no blow past the share).
        # A frozen test clock: a round is one advance(), so every reading
        # is held to exactly the one round it spans (CI, 2026-12-01: the
        # wall-clock version guessed how many rounds a stretch held).
        with LiveMud(fixtures=True, clock="freeze") as mud:
            make(mud, "Zganonsmith", Levl=70, Room=4207)
            make(mud, "Zganonbrute", Levl=59, Room=4207)
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as hero:
                login(god, "Zganonsmith", PW)
                login(hero, "Zganonbrute", PW)
                god.must("goto %d" % ROOM, "")
                god.must("load mob %d" % GANON, "Ganon")
                hp, most = self.ganon_hp(god)
                self.assertEqual(hp, most)
                self.assertTrue(14000 < most < 16000, most)   # rolled near 15,000
                god.must("set char ganon hp 5000", "")
                god.sync("restore ganon")
                hp, most = self.ganon_hp(god)
                self.assertEqual((hp, most), (5000, 5000))
                share = 100
                god.must("set char zganonbrute hp 60000", "")
                god.must("set char zganonbrute hitroll 500", "hitroll set")
                god.must("set char zganonbrute damroll 500", "damroll set")
                # He disarms, and a fighter with no hand to hand never lands
                # a punch whatever the hitroll: a run in which he disarmed
                # the brute early landed nothing and proved nothing (CI,
                # 2026-12-01; reproduced under load). With the skill a
                # punch lands for about what the sword did; the extra
                # attacks put more blows past the share each round.
                for skill in ("hand to hand", "second attack", "third attack",
                              "enhanced damage"):
                    god.must("set skill zganonbrute '%s' 100" % skill, "skill set")
                god.sync("restore zganonbrute")
                god.must("transfer zganonbrute %d" % ROOM, "")
                hero.sync("look")
                # He parries and dodges too, so he is read after every round
                # until a blow has landed and four rounds have passed. Each
                # round -- KILL's own first blows are one -- is held to the
                # share. Out of the fight he heals a tenth a pulse; if the
                # fight breaks, KILL takes it up again, a round of its own.
                mark = len(hero.transcript)
                prev, fighting = self.ganon_reading(god)
                self.assertEqual(prev, most)
                taken = 0
                rounds = 0
                hero.sync("kill ganon")
                for _ in range(30):
                    rounds += 1
                    hp, fighting = self.ganon_reading(god)
                    self.assertLessEqual(prev - hp, share, hero.transcript[mark:])
                    taken += max(0, prev - hp)
                    prev = hp
                    if taken > 0 and rounds >= 4:
                        break
                    if fighting:
                        advance(god, rounds=1)
                    else:
                        hero.sync("kill ganon")
                god.sync("peace")
                self.assertGreater(taken, 0, hero.transcript[mark:])
                self.assertLessEqual(taken, rounds * share, hero.transcript[mark:])
                self.assertNotIn("overwhelm", hero.transcript[mark:])

    @staticmethod
    def ganon_reading(god) -> tuple[int, bool]:
        """His hit points now, and whether he is in a fight."""
        said = god.sync("stat mob ganon")
        found = re.search(r"Hp: (\d+)/\d+", said)
        assert found, said
        return int(found.group(1)), "Fighting: (none)" not in said

    @staticmethod
    def ganon_hp(god) -> tuple[int, int]:
        said = god.sync("stat mob ganon")
        found = re.search(r"Hp: (\d+)/(\d+)", said)
        assert found, said
        return int(found.group(1)), int(found.group(2))


class GanonTuningSourceTests(unittest.TestCase):
    def test_numbers_and_rules(self) -> None:
        fight = (ROOT / "src" / "fight.c").read_text(encoding="latin-1")
        self.assertIn("#define HYRULE_GANON_INSTANT_KILL_DIVISOR 35", fight)
        # Owner, 2026-11-24: no Silver Arrow share during the fight.
        self.assertNotIn("HYRULE_SILVER_ARROW_GANON_DAMAGE_DIVISOR", fight)
        # Owner, 2026-11-24: one fighter's share a round, and the finishing
        # SHOOT is never held back by it.
        self.assertIn("#define HYRULE_GANON_ROUND_SHARE  50", fight)
        share = fight.split("One fighter's share of Ganon a round", 1)[1][:400]
        self.assertIn("!hyrule_silver_arrow_finish", share)
        self.assertIn("violence_round++;", fight)
        special = (ROOT / "src" / "special.c").read_text(encoding="latin-1")
        target = special.split("static bool ganon_may_target", 1)[1].split("\n}\n", 1)[0]
        self.assertNotIn("can_see", target)
        self.assertIn("wizinvis_hides( victim, mob )", target)
        magic2 = (ROOT / "src" / "magic2.c").read_text(encoding="latin-1")
        confuse = magic2.split("void do_confuse", 1)[1]
        self.assertLess(confuse.index("is_hyrule_guardian( victim )"),
                        confuse.index("mana_cost = ch->level + 50"))


if __name__ == "__main__":
    unittest.main()
