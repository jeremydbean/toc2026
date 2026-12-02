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


if __name__ == "__main__":
    unittest.main()
