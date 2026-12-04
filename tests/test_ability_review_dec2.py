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
  The same from an object (EAT a smoke pellet, QUAFF, RECITE, ZAP,
  BRANDISH): refused in a Divine Refuge before the item is used up.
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
import unittest

from live_mud import LiveMud, advance, login, patch_player_file, skip_reason
from test_new_abilities_phase1 import body, make, src, until, PW

# Long module: its worlds serve each line at once (LiveMud(fast_input=True));
# none of its tests leans on a pulse between one client's commands (CI phase 2).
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
        with LiveMud(fast_input=True, fixtures=True, clock="freeze") as mud:
            make(mud, "Zrvxstaff", Levl=70, Room=FLOOR)
            make(mud, "Zrvxnec", Cla=NECRO, Gui=NECRO, Levl=58, Room=FLOOR, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as nec:
                login(st, "Zrvxstaff", PW)
                login(nec, "Zrvxnec", PW)
                ready(st, "Zrvxnec", "soul exchange", hit=30000)
                until(nec, "cast 'create skeleton'", ("lock together", "skeleton stands up"))
                for _ in range(CROWD):
                    st.must(f"load mob {TROLL}", "You create")
                # Each aggressive troll attacks the necromancer: aggression
                # passes of the test clock (a frozen clock holds aggr_update
                # too), and no round runs meanwhile.
                for _ in range(40):
                    if all(fighting(st, f"{i}.troll") == "zrvxnec" for i in range(1, CROWD + 1)):
                        break
                    advance(st, aggr=2)
                else:
                    self.fail("the trolls never all attacked")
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
        with LiveMud(fast_input=True, fixtures=True, clock="freeze") as mud:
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
                # until() returns the cast's whole reply, read to a barrier.
                said = until(c, "psychic scream", ("You loose a psychic scream",))
                self.assertEqual(said.count("A hedge mage panics!"), CROWD, said[-3000:])
                st.sync("purge")

                # And every villager runs -- north into the lava pit, where
                # each dies in the middle of the scream's walk.
                st.sync(f"goto {BOUT_RING}")
                st.sync(f"transfer zrvmpsi {BOUT_RING}")
                for _ in range(CROWD):
                    st.must(f"load mob {VILLAGER}", "You create")
                # All still here: FREEZE holds wandering too (a villager
                # that walked off on the wall clock left 33, 2026-12-02).
                self.assertEqual(c.sync("look").count("A nervous villager"), CROWD)
                said = until(c, "psychic scream", ("You loose a psychic scream",))
                self.assertEqual(said.count("A nervous villager panics!"), CROWD, said[-3000:])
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
                self.assertEqual(c.sync("look").count("A nervous villager"), CROWD)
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
        with LiveMud(fast_input=True, fixtures=True, clock="freeze") as mud:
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


# ---------------------------------------------------------------------------

class HostileRoomSpellTests(unittest.TestCase):
    """Finding 6: CALM, FAERIE FOG and SMOKE CLOUD are hostile acts."""

    def test_hostile_room_spells(self) -> None:
        hero, magic, trick = src("abilities_hero.c"), src("magic.c"), src("abilities_trick.c")
        self.assertIn("fun == spell_calm || fun == spell_faerie_fog || fun == spell_smoke_cloud",
                      body(hero, "bool hostile_room_spell( int sn )"))
        self.assertIn("hero_untouchable( ch, vch, true ) || dungeon_pk_refused( ch, vch )",
                      body(hero, "bool hostile_room_spell_spares("))
        self.assertIn("!hostile_room_spell( sn )", body(hero, "bool hero_spell_refuses("))
        cast = body(magic, "void do_cast(")
        self.assertIn("if ( hostile_room_spell( sn ) && hero_spell_refuses( ch, sn ) )", cast)
        self.assertIn("else if ( victim == NULL && hostile_room_spell( sn ) )\n\tescape_grace_break( ch );",
                      cast)
        for name in ("void spell_calm(", "void spell_faerie_fog("):
            text = body(magic, name)
            self.assertIn("escape_grace_break( ch );", text)
            self.assertIn("hostile_room_spell_spares(", text)
        self.assertIn("escape_grace_break( ch );", body(trick, "void spell_smoke_cloud("))
        self.assertIn("hero_untouchable( rch, rch, true )", body(trick, "static bool smoke_may_touch("))

    @unittest.skipIf(SKIP is not None, SKIP or "")
    def test_shelter_holds_and_refuge_forbids_them(self) -> None:
        with LiveMud(fast_input=True, fixtures=True, clock="freeze") as mud:
            make(mud, "Zrvhstaff", Levl=70, Room=FLOOR)
            make(mud, "Zrvhclr", Cla=CLERIC, Gui=CLERIC, Levl=58, Room=FLOOR, Wimpy=0)
            make(mud, "Zrvhthief", Cla=THIEF, Gui=THIEF, Levl=59, Room=FLOOR, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as clr, \
                    mud.connect(timeout=120) as thief:
                login(st, "Zrvhstaff", PW)
                login(clr, "Zrvhclr", PW)
                login(thief, "Zrvhthief", PW)
                ready(st, "Zrvhclr", "divine refuge", "smoke cloud")
                ready(st, "Zrvhthief")
                st.must(f"load mob {GUARD}", "You create")
                clr.sync("kill guard")
                escape(clr, "refuge", "divine light folds around you", "goes unanswered")
                st.sync("peace")
                self.assertIn("Divine Refuge", clr.sync("affects"))

                # Faerie fog passes over the refuge (a level 59 at a 58
                # reveals four times in five without it).
                mark = len(clr.transcript)
                for _ in range(6):
                    until(thief, "cast 'faerie fog'", ("You conjure a cloud of purple smoke",))
                self.assertNotIn("You are revealed!", clr.heard(mark))

                # A mobile's smoke (a pellet) too.
                was = hitroll(st, "zrvhclr")
                st.must(f"load obj {PELLET}", "You create")
                st.sync("give pellet guard")
                st.sync("force guard eat pellet")
                self.assertIn("smoke", thief.heard(len(thief.transcript)) + thief.sync("look"))
                self.assertEqual(hitroll(st, "zrvhclr"), was)

                # Calm: a wave over the room, not into the refuge.
                mark = len(clr.transcript)
                until(thief, "cast calm", ("wave of calm",))
                self.assertNotIn("A wave of calm passes over you", clr.heard(mark))
                self.assertNotIn("'calm'", clr.sync("affects"))

                # From inside the refuge: none of the three.
                for spell in ("calm", "faerie fog", "smoke cloud"):
                    self.assertIn("forbids harmful magic", clr.sync(f"cast '{spell}'"), spell)

    @unittest.skipIf(SKIP is not None, SKIP or "")
    def test_casting_one_ends_the_grace_and_vanish(self) -> None:
        with LiveMud(fast_input=True, fixtures=True, clock="freeze") as mud:
            make(mud, "Zrvgstaff", Levl=70, Room=FLOOR)
            thieves = {"Zrvgcalm": "calm", "Zrvgfog": "faerie fog", "Zrvgsmoke": "smoke cloud"}
            for name in thieves:
                make(mud, name, Cla=THIEF, Gui=THIEF, Levl=58, Room=FLOOR, Wimpy=0)
            with mud.connect(timeout=120) as st:
                login(st, "Zrvgstaff", PW)
                clients = {}
                try:
                    for name, spell in thieves.items():
                        c = clients[name] = mud.connect(timeout=120)
                        login(c, name, PW)
                        ready(st, name, "vanish")
                        st.must(f"load mob {GUARD}", "You create")
                        c.sync("kill guard")
                        escape(c, "vanish", "vanish into the shadows", "every eye is still on you")
                        st.sync("peace")
                        st.sync("purge guard")
                        aff = c.sync("affects")
                        self.assertIn("Escape Grace", aff)
                        self.assertIn("'vanish'", aff)
                        mark = len(c.transcript)
                        until(c, f"cast '{spell}'", ("wave of calm", "purple smoke",
                                                     "thick grey smoke billows out"))
                        said = c.heard(mark)
                        self.assertIn("your moment of grace is over", said, spell)
                        self.assertIn("step out of the shadows", said, spell)
                        aff = c.sync("affects")
                        self.assertNotIn("Escape Grace", aff, spell)
                        self.assertNotIn("'vanish'", aff, spell)
                        st.sync(f"transfer {name.lower()} {GALLERY}")
                finally:
                    for c in clients.values():
                        c.close()

    @unittest.skipIf(SKIP is not None, SKIP or "")
    def test_no_hostile_effect_on_a_player_inside_a_dungeon(self) -> None:
        env = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
        with LiveMud(fast_input=True, clock="freeze", extra_env=env) as mud:
            make(mud, "Zrvdstaff", Levl=70, Room=HALL)
            make(mud, "Zrvdcaster", Cla=THIEF, Gui=THIEF, Levl=30, Room=HALL, Wimpy=0)
            make(mud, "Zrvdtarget", Cla=THIEF, Gui=THIEF, Levl=30, Room=HALL, Wimpy=0)
            for name in ("Zrvdcaster", "Zrvdtarget"):
                patch_player_file(mud, name, Pk_State=1)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as a, \
                    mud.connect(timeout=120) as b:
                login(st, "Zrvdstaff", PW)
                login(a, "Zrvdcaster", PW)
                login(b, "Zrvdtarget", PW)
                ready(st, "Zrvdcaster")
                st.must("dungeon on", "OPEN")
                b.must("follow zrvdcaster", "")
                a.must("group zrvdtarget", "")
                a.must("dungeon start", "Mind the stairs")
                b.must("follow self", "")
                where = re.search(r"Room: (\d+)", stat(st, "zrvdcaster"))
                self.assertTrue(where)
                st.sync(f"goto {where.group(1)}")
                st.must("dungeon clear", "slain")
                st.sync("peace")
                # Two players in the PK window, outside the group: a murder
                # is refused down here, and so is each hostile room spell.
                self.assertIn("Not down here", a.sync("murder zrvdtarget"))
                mark = len(b.transcript)
                until(a, "cast calm", ("wave of calm",))
                for _ in range(6):
                    until(a, "cast 'faerie fog'", ("You conjure a cloud of purple smoke",))
                said = b.heard(mark)
                self.assertNotIn("A wave of calm passes over you", said)
                self.assertNotIn("You are revealed!", said)
                self.assertNotIn("'calm'", b.sync("affects"))
                was = hitroll(st, "zrvdtarget")
                until(a, "cast 'smoke cloud'", ("thick grey smoke billows out",))
                self.assertEqual(hitroll(st, "zrvdtarget"), was)


# ---------------------------------------------------------------------------

WHISTLE = 2405          # the lure whistle: a wand (spell in value 3)
ARMOR_POTION = 3089     # a potion of armor (limbo)
ITEM_SCROLL, ITEM_WAND, ITEM_STAFF, ITEM_POTION = 2, 3, 4, 10


class ObjectHostileRoomSpellTests(unittest.TestCase):
    """Finding 6 from an object (live-reproduced, Dec 2): a sheltered
    cleric ate a smoke pellet, Divine Refuge held, and a guard's hit roll
    fell. EAT, QUAFF, RECITE, ZAP and BRANDISH now refuse a hostile room
    spell from a Divine Refuge before the item is used up (it is kept);
    outside one it still works, ending the grace and Vanish; a dungeon
    still spares the other players; mobiles and benign items as before."""

    def test_every_verb_asks_before_the_item_is_used(self) -> None:
        objs, magic = src("act_obj.c"), src("magic.c")
        hero = body(src("abilities_hero.c"), "bool hero_item_spell_refuses(")
        self.assertIn("IS_NPC(ch)", hero)
        self.assertIn("hostile_room_spell( obj->value[slot] ) && hero_spell_refuses(", hero)
        for verb, item in (("void do_eat(", "obj"), ("void do_quaff(", "obj"),
                           ("void do_recite(", "scroll"), ("void do_brandish(", "staff"),
                           ("void do_zap(", "wand")):
            text = body(objs, verb)
            call = "hero_item_spell_refuses( ch, %s )" % item
            self.assertIn(call, text, verb)
            # Before the item, a charge or the lag is spent.
            used = min(i for i in (text.find("extract_obj("), text.find("WAIT_STATE("),
                                   text.find("value[2]")) if i >= 0)
            self.assertLess(text.index(call), used, verb)
        cast = body(magic, "void obj_cast_spell(")
        self.assertIn("if ( hostile_room_spell( sn ) && hero_spell_refuses( ch, sn ) )", cast)

    @unittest.skipIf(SKIP is not None, SKIP or "")
    def test_refuge_refuses_every_item_and_keeps_it(self) -> None:
        with LiveMud(fast_input=True, fixtures=True, clock="freeze") as mud:
            make(mud, "Zrvostaff", Levl=70, Room=FLOOR)
            make(mud, "Zrvoclr", Cla=CLERIC, Gui=CLERIC, Levl=58, Room=FLOOR, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as clr:
                login(st, "Zrvostaff", PW)
                login(clr, "Zrvoclr", PW)
                ready(st, "Zrvoclr", "divine refuge", "scrolls", "wands", "staves")
                # The smoke cloud's number, from a pellet (a pill of it).
                st.must(f"load obj {PELLET}", "You create")
                found = re.search(r"Values: \d+ (\d+) ", stat(st, "pellet", "obj"))
                self.assertTrue(found)
                smoke = int(found.group(1))
                st.sync("drop pellet")
                st.sync("purge")
                st.must(f"load mob {GUARD}", "You create")
                clr.sync("kill guard")
                escape(clr, "refuge", "divine light folds around you", "goes unanswered")
                st.sync("peace")
                self.assertIn("Divine Refuge", clr.sync("affects"))
                guard = hitroll(st, "guard", "mob")

                def make_item(vnum: int, keyword: str, kind: int | None, slot: int,
                              spell: int, charges: bool = False) -> None:
                    st.must(f"load obj {vnum}", "You create")
                    first = "pellet" if vnum == PELLET else "whistle"
                    if kind is not None:
                        st.must(f"set obj {first} type {kind}", "Type on")
                    st.must(f"set obj {first} v{slot} {spell}", "V%d on" % slot)
                    if charges:
                        st.must(f"set obj {first} v2 3", "V2 on")
                    st.must(f"set obj {first} name {keyword}", "Keywords on")
                    st.must(f"give {keyword} zrvoclr", "You give")

                items = (
                    ("pellet", PELLET, None, 1, "eat pellet", None),
                    ("flask", PELLET, ITEM_POTION, 1, "quaff flask", None),
                    ("parchment", PELLET, ITEM_SCROLL, 1, "recite parchment", None),
                    ("whistle", WHISTLE, None, 3, "zap guard", "hold whistle"),
                    ("rod", WHISTLE, ITEM_STAFF, 3, "brandish", "hold rod"),
                )
                for keyword, vnum, kind, slot, use, hold in items:
                    make_item(vnum, keyword, kind, slot, smoke, charges=vnum == WHISTLE)
                    if hold:
                        self.assertIn("You hold", clr.sync(hold), keyword)
                    said = clr.sync(use)
                    self.assertIn("forbids harmful magic", said, keyword)
                    self.assertNotIn("billows out", said, keyword)
                    self.assertNotIn("You eat", said, keyword)
                    self.assertNotIn("You quaff", said, keyword)
                    self.assertNotIn("You recite", said, keyword)
                    self.assertNotIn("You zap", said, keyword)
                    self.assertNotIn("You brandish", said, keyword)
                    # Kept, every charge with it.
                    kept = stat(st, keyword, "obj")
                    self.assertRegex(kept, r"Carried by: Zrvoclr", keyword)
                    if hold:
                        self.assertRegex(kept, r"Values: \d+ 3 3 ", keyword)
                        clr.sync(f"remove {keyword}")
                    self.assertEqual(hitroll(st, "guard", "mob"), guard, keyword)
                    self.assertIn("Divine Refuge", clr.sync("affects"), keyword)

                # A benign item works from the refuge as ever.
                st.must(f"load obj {ARMOR_POTION}", "You create")
                st.must("give armor zrvoclr", "You give")
                self.assertIn("You quaff", clr.sync("quaff armor"))
                self.assertNotIn("potion of armor", clr.sync("inventory"))
                self.assertIn("'armor'", clr.sync("affects"))

                # A mobile's pellet smokes the room as ever, and passes over
                # the refuge.
                was = hitroll(st, "zrvoclr")
                st.must(f"load obj {PELLET}", "You create")
                st.sync("give pellet guard")
                st.sync("force guard eat pellet")
                self.assertLess(hitroll(st, "guard", "mob"), guard)
                self.assertEqual(hitroll(st, "zrvoclr"), was)

    @unittest.skipIf(SKIP is not None, SKIP or "")
    def test_a_pellet_outside_the_refuge_ends_the_grace_and_vanish(self) -> None:
        with LiveMud(fast_input=True, fixtures=True, clock="freeze") as mud:
            make(mud, "Zrvqstaff", Levl=70, Room=FLOOR)
            make(mud, "Zrvqthief", Cla=THIEF, Gui=THIEF, Levl=58, Room=FLOOR, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as c:
                login(st, "Zrvqstaff", PW)
                login(c, "Zrvqthief", PW)
                ready(st, "Zrvqthief", "vanish")
                st.must(f"load obj {PELLET}", "You create")
                st.must("give pellet zrvqthief", "You give")
                st.must(f"load mob {GUARD}", "You create")
                c.sync("kill guard")
                escape(c, "vanish", "vanish into the shadows", "every eye is still on you")
                st.sync("peace")
                aff = c.sync("affects")
                self.assertIn("Escape Grace", aff)
                self.assertIn("'vanish'", aff)
                guard = hitroll(st, "guard", "mob")
                said = c.sync("eat pellet")
                self.assertIn("thick grey smoke billows out", said)
                self.assertIn("your moment of grace is over", said)
                self.assertIn("step out of the shadows", said)
                aff = c.sync("affects")
                self.assertNotIn("Escape Grace", aff)
                self.assertNotIn("'vanish'", aff)
                self.assertNotIn("smoke pellet", c.sync("inventory"))
                self.assertLess(hitroll(st, "guard", "mob"), guard)

    @unittest.skipIf(SKIP is not None, SKIP or "")
    def test_a_pellet_in_a_dungeon_spares_the_other_player(self) -> None:
        env = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
        with LiveMud(fast_input=True, clock="freeze", extra_env=env) as mud:
            make(mud, "Zrvestaff", Levl=70, Room=HALL)
            make(mud, "Zrvecaster", Cla=THIEF, Gui=THIEF, Levl=30, Room=HALL, Wimpy=0)
            make(mud, "Zrvetarget", Cla=THIEF, Gui=THIEF, Levl=30, Room=HALL, Wimpy=0)
            for name in ("Zrvecaster", "Zrvetarget"):
                patch_player_file(mud, name, Pk_State=1)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as a, \
                    mud.connect(timeout=120) as b:
                login(st, "Zrvestaff", PW)
                login(a, "Zrvecaster", PW)
                login(b, "Zrvetarget", PW)
                ready(st, "Zrvecaster")
                st.must("dungeon on", "OPEN")
                b.must("follow zrvecaster", "")
                a.must("group zrvetarget", "")
                a.must("dungeon start", "Mind the stairs")
                b.must("follow self", "")
                where = re.search(r"Room: (\d+)", stat(st, "zrvecaster"))
                self.assertTrue(where)
                st.sync(f"goto {where.group(1)}")
                st.must("dungeon clear", "slain")
                st.sync("peace")
                self.assertIn("Not down here", a.sync("murder zrvetarget"))
                was_a, was_b = hitroll(st, "zrvecaster"), hitroll(st, "zrvetarget")
                st.must(f"load obj {PELLET}", "You create")
                st.must("give pellet zrvecaster", "You give")
                self.assertIn("thick grey smoke billows out", a.sync("eat pellet"))
                self.assertLess(hitroll(st, "zrvecaster"), was_a)     # the eater's own smoke
                self.assertEqual(hitroll(st, "zrvetarget"), was_b)


# ---------------------------------------------------------------------------

class SmokePetPolicyTests(unittest.TestCase):
    """POLICY (owner's session decision, 2026-12-02; the owner may overturn
    it): a pet or charmie is hindered by smoke only where its master is."""

    def test_the_rule_is_in_the_smoke(self) -> None:
        may = body(src("abilities_trick.c"), "static bool smoke_may_touch(")
        self.assertIn("owner = rch->master;", may)
        self.assertIn("!is_safe_spell( caster, owner, true ) && !dungeon_pk_refused( caster, rch )", may)
        self.assertIn("POLICY", src("abilities_trick.c"))

    @unittest.skipIf(SKIP is not None, SKIP or "")
    def test_a_pet_has_its_masters_protection(self) -> None:
        with LiveMud(fast_input=True, fixtures=True, clock="freeze") as mud:
            make(mud, "Zrvpstaff", Levl=70, Room=FLOOR)
            make(mud, "Zrvpthief", Cla=THIEF, Gui=THIEF, Levl=30, Room=FLOOR, Wimpy=0)
            make(mud, "Zrvpsafe", Cla=MAGE, Gui=MAGE, Levl=30, Room=FLOOR, Wimpy=0)
            make(mud, "Zrvppk", Cla=MAGE, Gui=MAGE, Levl=30, Room=GALLERY, Wimpy=0)
            for name in ("Zrvpthief", "Zrvppk"):
                patch_player_file(mud, name, Pk_State=1)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as thief, \
                    mud.connect(timeout=120) as safe, mud.connect(timeout=120) as pk:
                login(st, "Zrvpstaff", PW)
                login(thief, "Zrvpthief", PW)
                login(safe, "Zrvpsafe", PW)
                login(pk, "Zrvppk", PW)
                for name in ("Zrvpthief", "Zrvpsafe", "Zrvppk"):
                    ready(st, name)

                def charm(client, room: int) -> None:
                    st.sync(f"goto {room}")
                    st.must(f"load mob {RAT}", "You create")
                    # Charm person is a coin flip (number_percent() < 50, and
                    # a lost concentration besides): 8 tries all failed in
                    # CI 47079765294. 30 fail together about once in 10^8;
                    # the clock is frozen, so the rat stays to be tried.
                    for _ in range(30):
                        if "now follows you" in client.sync("cast 'charm person' rat"):
                            st.sync("peace")
                            return
                        st.sync("peace")
                    raise AssertionError("the charm never landed")

                charm(safe, FLOOR)
                charm(pk, GALLERY)
                pk.sync("south")
                st.sync(f"goto {FLOOR}")
                st.must(f"load mob {GUARD}", "You create")

                def rats() -> dict:
                    """Each charmed rat's hit roll, by its master."""
                    out = {}
                    for i in (1, 2):
                        text = stat(st, f"{i}.rat", "mob")
                        master = re.search(r"Master: (\S+)", text).group(1).lower()
                        out[master] = int(re.search(r"Hit: (-?\d+)", text).group(1))
                    return out

                before, guard = rats(), hitroll(st, "guard", "mob")
                self.assertEqual(set(before), {"zrvpsafe", "zrvppk"})
                until(thief, "cast 'smoke cloud'", ("thick grey smoke billows out",))
                after = rats()
                # An unrelated owner outside the PK window: the pet is spared.
                self.assertEqual(after["zrvpsafe"], before["zrvpsafe"])
                # An enemy mobile, and the pet of an owner the thief may
                # attack, are hindered.
                self.assertLess(hitroll(st, "guard", "mob"), guard)
                self.assertLess(after["zrvppk"], before["zrvppk"])

                # The same rule when they walk back into the smoke.
                for client in (safe, pk):
                    client.sync("north")
                self.assertEqual(rats(), before)        # left the smoke: none
                for client in (safe, pk):
                    client.sync("south")
                again = rats()
                self.assertEqual(again["zrvpsafe"], before["zrvpsafe"])
                self.assertLess(again["zrvppk"], before["zrvppk"])


if __name__ == "__main__":
    unittest.main()
