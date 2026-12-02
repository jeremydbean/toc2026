"""Review findings on the new abilities, Dec 2, 2026 (the agent notes, "Open
work as of Dec 2, 2026" items 5, 6, 7, 9 and 11).

- 5: Soul Exchange turned at most 32 mobiles onto the servant; the 33rd
  kept fighting the necromancer. Every one is turned now.
- 11: Psychic Scream and Psionic Storm stopped at 32 targets, and a
  round's re-flight of panicked fighters at 32. Every eligible target is
  reached (CHAR_SET), safely when a flight or a blow kills mid-way.
- 6: CALM, FAERIE FOG and SMOKE CLOUD (TAR_IGNORE) reached a character in
  a Frozen Tomb or Divine Refuge, a player inside a dungeon from another
  player, and casting them never ended the caster's escape grace or
  Vanish. Divine Refuge now forbids them too.
- 7: Touch of Karma's exact reflection was cut by the striker's Hyrule
  relics and absorbed by their Aegis and Mana Ward (spending them).
- 9: POLICY (owner's session decision, 2026-12-02; the owner may overturn
  it): Smoke Cloud judges a player's pet or charmie by its master's
  is_safe_spell protection.

Synthetic Z characters in disposable worlds; every round moves by the test
clock (LiveMud(clock="freeze")).
"""
from __future__ import annotations

import re
import time
import unittest

from live_mud import LiveMud, advance, login, patch_player_file, skip_reason
from test_new_abilities_phase1 import body, make, src, until, PW

SKIP = skip_reason()
FLOOR = 32700           # fixture world: the sparring floor, north to the gallery
GALLERY = 32701
BOUT_RING = 32707       # north into the lava pit
ARENA = 32711           # the duelling ring (ROOM_ARENA)
GUARD = 32700           # a sentinel that never starts a fight
HEDGE_MAGE = 32702      # a sentinel spec_cast_mage: panics in place
TROLL = 32704           # an aggressive level-55 cave troll
RAT = 32705             # an alley rat
VILLAGER = 32706        # a plain mobile a scream sends running
PELLET = 2404           # a smoke pellet: a pill of smoke cloud
RED_RING = 30579        # the Red Ring of Hyrule (a fifth off every blow)
HALL = 39800            # the dungeon hall
MAGE, CLERIC, THIEF, WARRIOR, MONK, NECRO = range(6)
CROWD = 34              # more than the old lists' 32


def stat(st, who: str, kind: str = "char") -> str:
    return st.sync(f"stat {kind} {who}")


def hp(st, name: str) -> int:
    found = re.search(r"Hp: (-?\d+)/\d+", stat(st, name))
    assert found, name
    return int(found.group(1))


def mana(st, name: str) -> int:
    found = re.search(r"Mana: (-?\d+)/\d+", stat(st, name))
    assert found, name
    return int(found.group(1))


def hitroll(st, who: str, kind: str = "char") -> int:
    found = re.search(r"Hit: (-?\d+)", stat(st, who, kind))
    assert found, who
    return int(found.group(1))


def fighting(st, mob: str) -> str:
    found = re.search(r"Fighting: (\S+)", stat(st, mob, "mob"))
    assert found, mob
    return found.group(1).lower()


def escape(client, command: str, landed: str, missed: str) -> None:
    """Type an escape until it lands, listening (sync would wait out its
    lag first)."""
    for _ in range(8):
        client.send(command)
        if client.expect(landed, missed, timeout=30) == landed:
            client.heard(len(client.transcript))
            return
        client.drain(3.5)
    raise AssertionError("%r never landed:\n%s" % (command, client.transcript[-1500:]))


def ready(st, name: str, *skills: str, hit: int = 8000) -> None:
    n = name.lower()
    st.must(f"set skill {n} all 100", "skills set to 100")
    for skill in skills:
        st.must(f"set skill {n} '{skill}' 100", "skill set to 100")
    st.sync(f"set char {n} hp {hit}")
    st.sync(f"set char {n} mana 8000")
    st.sync(f"restore {n}")


# ---------------------------------------------------------------------------

class SoulExchangeTests(unittest.TestCase):
    """Finding 5: every attacker turns on the servant."""

    def test_soul_exchange_keeps_no_list(self) -> None:
        soul = body(src("abilities_hero.c"), "void do_soulexchange(")
        self.assertNotIn("FOES_MAX", soul)
        self.assertIn("rch_next = rch->next_in_room;", soul)

    @unittest.skipIf(SKIP is not None, SKIP or "")
    def test_soul_exchange_turns_every_attacker(self) -> None:
        with LiveMud(fixtures=True, clock="freeze") as mud:
            make(mud, "Zrvxstaff", Levl=70, Room=FLOOR)
            make(mud, "Zrvxnec", Cla=NECRO, Gui=NECRO, Levl=58, Room=FLOOR, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as nec:
                login(st, "Zrvxstaff", PW)
                login(nec, "Zrvxnec", PW)
                ready(st, "Zrvxnec", "soul exchange", hit=30000)
                until(nec, "cast 'create skeleton'", ("lock together", "skeleton stands up"))
                for _ in range(CROWD):
                    st.must(f"load mob {TROLL}", "You create")
                # Each aggressive troll attacks the necromancer (aggr_update
                # runs on the wall clock); no round runs meanwhile.
                deadline = time.monotonic() + 120
                while any(fighting(st, f"{i}.troll") != "zrvxnec" for i in range(1, CROWD + 1)):
                    self.assertLess(time.monotonic(), deadline, "the trolls never all attacked")
                    nec.drain(0.5)
                escape(nec, "soulexchange", "takes up your fight", "slips back")
                turned = [fighting(st, f"{i}.troll") for i in range(1, CROWD + 1)]
                self.assertEqual(turned, ["skeleton"] * CROWD, turned)


# ---------------------------------------------------------------------------

class MindCrowdTests(unittest.TestCase):
    """Finding 11: a scream and a storm reach everyone eligible."""

    def test_scream_storm_and_the_reflight_keep_no_fixed_list(self) -> None:
        hero, mind = src("abilities_hero.c"), src("abilities_mind.c")
        self.assertNotIn("MIND_FOES_MAX", mind)
        for name in ("void do_psychicscream(", "void do_psionicstorm("):
            text = body(mind, name)
            self.assertIn("char_set_add( &targets, vch )", text)
            self.assertIn("char_data_released( vch )", text)
            # Freed on every way out after the list is made (the first
            # return, ability_ready's, is before it; the last is the end).
            self.assertEqual(text.count("char_set_free( &targets );"),
                             text.count("return;"), name)
        pulse = body(hero, "void round_effects_pulse(")
        self.assertIn("char_set_add( &panic, ch );", pulse)
        self.assertIn("char_set_free( &panic );", pulse)

    @unittest.skipIf(SKIP is not None, SKIP or "")
    def test_scream_and_storm_reach_every_target(self) -> None:
        with LiveMud(fixtures=True, clock="freeze") as mud:
            make(mud, "Zrvmstaff", Levl=70, Room=GALLERY)
            make(mud, "Zrvmpsi", Cla=WARRIOR, Gui=WARRIOR, Levl=50, NumRemorts=5,
                 ListRemorts="0 0  2 2  1 1  4  5 ~", Room=GALLERY, AbilVer=4, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as c:
                login(st, "Zrvmstaff", PW)
                login(c, "Zrvmpsi", PW)
                for name in ("psychic scream", "psionic storm"):
                    st.must("set skill zrvmpsi '%s' 100" % name, "skill set to 100")
                st.sync("set char zrvmpsi hp 30000")
                st.sync("set char zrvmpsi mana 30000")
                st.sync("restore zrvmpsi")

                # Psychic Scream: every hedge mage panics (in place).
                for _ in range(CROWD):
                    st.must(f"load mob {HEDGE_MAGE}", "You create")
                said = until(c, "psychic scream", ("You loose a psychic scream",))
                self.assertEqual(said.count("A hedge mage panics!"), CROWD)
                st.sync("purge")

                # And every villager runs -- north into the lava pit, where
                # each dies in the middle of the scream's walk.
                st.sync(f"goto {BOUT_RING}")
                st.sync(f"transfer zrvmpsi {BOUT_RING}")
                for _ in range(CROWD):
                    st.must(f"load mob {VILLAGER}", "You create")
                said = until(c, "psychic scream", ("You loose a psychic scream",))
                self.assertEqual(said.count("A nervous villager panics!"), CROWD)
                self.assertNotIn("villager", c.sync("look"))

                # Psionic Storm: every villager is struck; half of them die
                # of it in the middle of the storm's walk.
                st.sync(f"goto {GALLERY}")
                st.sync(f"transfer zrvmpsi {GALLERY}")
                for _ in range(CROWD):
                    st.must(f"load mob {VILLAGER}", "You create")
                for i in range(1, CROWD + 1, 2):
                    st.must(f"set char {i}.villager hp 1", "Hit Points")
                    st.sync(f"restore {i}.villager")
                said = until(c, "psionic storm", ("A psionic storm breaks from your mind!",))
                self.assertEqual(said.count("Your psionic storm"), CROWD, said[-3000:])
                self.assertEqual(said.count("is DEAD!!"), CROWD // 2, said[-3000:])
                st.sync("peace")


# ---------------------------------------------------------------------------

class KarmaTests(unittest.TestCase):
    """Finding 7: karma's reflection is exact past relics and wards."""

    def test_karma_is_exact_past_relics_and_wards(self) -> None:
        dmg = body(src("fight.c"), "bool damage( CHAR_DATA *ch, CHAR_DATA *victim, int dam, int dt, int dam_type )")
        self.assertIn("if ( karma_exact == 0 )\n\tdam = apply_hyrule_relic_damage_reduction(", dmg)
        absorb = dmg[:dmg.index("dam = ability_absorb( victim, dam, ward_permille );")]
        self.assertIn("exact == 0 && karma_exact == 0", absorb[-200:])

    @unittest.skipIf(SKIP is not None, SKIP or "")
    def test_the_reflection_passes_relics_aegis_and_mana_ward(self) -> None:
        with LiveMud(fixtures=True, clock="freeze") as mud:
            make(mud, "Zrvkstaff", Levl=70, Room=ARENA)
            make(mud, "Zrvkmonk", Cla=MONK, Gui=MONK, Levl=58, Room=ARENA, Wimpy=0)
            make(mud, "Zrvkmage", Cla=MAGE, Gui=MAGE, Levl=58, Room=ARENA, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as monk, \
                    mud.connect(timeout=120) as mage:
                login(st, "Zrvkstaff", PW)
                login(monk, "Zrvkmonk", PW)
                login(mage, "Zrvkmage", PW)
                ready(st, "Zrvkmonk", "touch of karma", hit=30000)
                ready(st, "Zrvkmage", "mana ward", hit=30000)
                until(monk, "karma", ("Karma settles over you",))
                cap = 58 * 4            # karma_round_cap: what one round reflects

                def blast() -> tuple[int, int, int]:
                    """An acid blast at the monk until one lands: the monk's
                    loss, the mage's loss and the mage's mana spent on it."""
                    for _ in range(8):
                        m0, s0, n0 = hp(st, "zrvkmonk"), hp(st, "zrvkmage"), mana(st, "zrvkmage")
                        mage.sync("cast 'acid blast' zrvkmonk")
                        m1, s1, n1 = hp(st, "zrvkmonk"), hp(st, "zrvkmage"), mana(st, "zrvkmage")
                        if m1 < m0:
                            return m0 - m1, s0 - s1, n0 - n1
                    raise AssertionError("the acid blast never landed")

                def next_round() -> None:
                    st.sync("peace")
                    advance(st, rounds=1)      # karma's cap is whole again

                # The Red Ring takes a fifth off any blow -- not karma's:
                # half the blow comes back, within the round's cap. (The
                # blast's own cost, for the mana ward below.) Karma lasts
                # four rounds; a round between the cases makes its cap whole.
                st.must(f"load obj {RED_RING}", "You create")
                st.sync("give ring zrvkmage")
                self.assertIn("You wear the Red Ring", mage.sync("wear ring"))
                took, back, cost = blast()
                self.assertEqual(back, min(took // 2, cap), "the ring cut karma's share")
                mage.sync("remove ring")
                next_round()

                # An aegis neither shrinks it nor is spent on it.
                self.assertIn("aegis forms around", st.sync("cast aegis zrvkmage"))
                shield = re.search(r"absorbs (\d+) more damage", mage.sync("affects"))
                self.assertTrue(shield)
                mark = len(mage.transcript)
                took, back, _ = blast()
                self.assertEqual(back, min(took // 2, cap), "the aegis absorbed karma's share")
                self.assertIn("absorbs %s more damage" % shield.group(1), mage.sync("affects"))
                self.assertNotIn("Your aegis absorbs the blow", mage.transcript[mark:])
                next_round()

                # A mana ward takes no mana for it.
                self.assertIn("humming ward", mage.sync("cast 'mana ward'"))
                took, back, spent = blast()
                self.assertEqual(back, min(took // 2, cap), "the mana ward took karma's share")
                self.assertEqual(spent, cost, "the mana ward paid for karma's share")
                next_round()

                # Never a killing blow: ring, aegis and ward on, a few hit
                # points left -- the reflection takes exactly its share, and
                # never the last point.
                st.sync("set char zrvkmage hp 10")
                st.sync("restore zrvkmage")
                mage.sync("wear ring")
                left = hp(st, "zrvkmage")
                self.assertLess(left, 200)
                took, back, _ = blast()
                self.assertEqual(hp(st, "zrvkmage"), max(1, left - min(took // 2, cap)))
                self.assertIn("absorbs %s more damage" % shield.group(1), mage.sync("affects"))
                st.sync("peace")


if __name__ == "__main__":
    unittest.main()
