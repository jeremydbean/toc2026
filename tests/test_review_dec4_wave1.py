"""Wave 1 of the Dec 4, 2026 review: the recent dungeon, LCK and ability
features (the untrained-skill luck fix has its own test_luck_untrained).

- Cooldowns: every ability with one can wait at once (MAX_COOLDOWNS, with
  a compile-time check against the table).
- A worn set's bonus is never saved, and neither are the bits only it
  gives (affect_is_unsaved): a set's detect hidden is not written to AfBy.
- A floor's end carries out a player's dungeon gear, gems and draughts it
  finds lying there; only the run's fixtures and untouched loot go with it.
- Every place a dungeon creature's blow is scaled sets damroll too.
- Ascendance and a set's spell wait for an awake fighter outside a safe
  room, after the training dummy's round limit.
- A Nightmare tier's levels: off the XP gap, on a re-stood guardian and a
  bonus floor.
- A set's pool bonus comes off the pool's carry as well as its maximum.
- Bounties: an elite's kill counts once; a named unique is no guardian.
- Smaller: the jeweler takes no fee she cannot earn, REMORT puts the kit
  back before LEGACY reads the skills, GMCP off forgets the dungeon maps.

Synthetic Z characters in a throwaway world.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
ROOT = Path(__file__).resolve().parents[1]
PW = "Zrevfour1"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
WEAR = ("You wear", "You wield", "You hold")
AFF_DETECT_HIDDEN = 0x20


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, head: str) -> str:
    start = text.index(head)
    return text[start:text.index("\n}\n", start)]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def char_section(text: str) -> str:
    return text[:text.index("#O\n")] if "#O\n" in text else text


class SourceTests(unittest.TestCase):
    def test_every_cooldown_fits(self) -> None:
        table = body(src("abilities_round.c"), "} ability_cooldowns[] =")
        count = len(re.findall(r"\{ &gsn_\w+,", table))
        slots = int(re.search(r"#define MAX_COOLDOWNS\s+(\d+)", src("merc.h")).group(1))
        self.assertGreaterEqual(count, 24)
        self.assertGreaterEqual(slots, count)
        self.assertIn("_Static_assert( MAX_COOLDOWNS >= sizeof( ability_cooldowns )",
                      src("abilities_round.c"))

    def test_unsaved_affects_share_one_test(self) -> None:
        handler = src("handler.c")
        self.assertIn("paf->type == gsn_dungeon_set", body(handler, "bool affect_is_unsaved("))
        self.assertIn("affect_is_unsaved( paf )", body(handler, "static void granted_affect_bits("))
        self.assertIn("affect_is_unsaved( paf )", body(handler, "void affect_bits_for_save("))
        self.assertIn("if ( affect_is_unsaved( paf ) )", src("save.c"))

    def test_fixtures_and_untouched_loot(self) -> None:
        dungeon = src("dungeon.c")
        fixture = body(dungeon, "bool dungeon_is_fixture(")
        self.assertIn("OBJ_VNUM_DUNGEON_KEY && vnum <= OBJ_VNUM_DUNGEON_MAP", fixture)
        self.assertIn("OBJ_VNUM_DEVENT_CHEST && vnum <= OBJ_VNUM_DEVENT_PRIZE", fixture)
        free = body(dungeon, "static void dungeon_free_floor(")
        self.assertNotIn("DUNGEON_TEMPLATE_HI", free)
        # A creature's carried things; the rest at any depth in what the
        # floor destroys (dungeon_free_rescue, Dec 4 post-fix audit).
        self.assertEqual(free.count("dungeon_free_keeps("), 1)
        self.assertIn("dungeon_free_rescue( obj, dest );", free)
        self.assertIn("dungeon_free_keeps( in )", body(dungeon, "static void dungeon_free_rescue("))
        self.assertIn("obj->dungeon_spill = true", body(src("dungeon_loot.c"), "static void dl_place("))
        self.assertIn("obj->dungeon_spill = true", body(src("dungeon_events.c"),
                                                        "static void dev_make_merchant("))
        handler = src("handler.c")
        self.assertIn("obj->dungeon_spill = false", body(handler, "void obj_from_obj("))
        self.assertIn("obj->dungeon_spill = false", body(handler, "void obj_to_char("))

    def test_every_blow_scaling_sets_damroll(self) -> None:
        events = src("dungeon_events.c")
        for head in ("static void dev_scale(", "static void dev_affixes_made("):
            self.assertIn("mob->damroll = mob->damage[DICE_BONUS];", body(events, head), head)
        cursed = src("dungeon.c")
        at = cursed.index("blow * tu->cursed_dmg")
        self.assertIn("mob->damroll = mob->damage[DICE_BONUS];", cursed[at:at + 400])

    def test_round_strikes_wait_their_turn(self) -> None:
        violence = body(src("fight.c"), "void violence_update(")
        strikes = violence.index("hero_round_strikes( ch );")
        self.assertLess(violence.index("dummy_round_limit( ch, victim )"), strikes)
        self.assertLess(violence.index("ROOM_SAFE"), strikes)
        self.assertEqual(violence.count("dummy_round_limit("), 1)
        for name, head in (("abilities_mind.c", "void ascendance_round_strike("),
                           ("dungeon_sets.c", "void dungeon_set_round(")):
            text = body(src(name), head)
            self.assertIn("!IS_AWAKE(ch)", text, head)
            self.assertIn("ROOM_SAFE", text, head)
            self.assertNotIn("POS_STUNNED", text, head)

    def test_nightmare_levels(self) -> None:
        dungeon = src("dungeon.c")
        award = body(dungeon, "bool dungeon_award_kill(") if "bool dungeon_award_kill(" in dungeon \
            else body(dungeon, "dungeon_award_kill(")
        self.assertRegex(award, r"hard_levels : 0 \)\s+- dungeon_tier_levels\( run->id \)")
        self.assertIn("+ dungeon_tier_levels( run->id )", body(dungeon, "static bool dungeon_stand_again("))
        bonus = dungeon[dungeon.index("foe = fl->level + ( run->hard ? tu->hard_levels : 0 )"):][:200]
        self.assertIn("dungeon_tier_levels( run->id )", bonus)

    def test_set_pools_take_the_carry(self) -> None:
        pools = body(src("dungeon_sets.c"), "void dungeon_set_saved_pools(")
        self.assertIn("long long *carry_hit", pools)
        self.assertIn("dset_pool_less( max_hit, carry_hit, hp )", pools)
        self.assertIn("&s_carry_hit,", src("save.c")[src("save.c").index("dungeon_set_saved_pools( ch"):][:120])

    def test_bounties(self) -> None:
        renown = body(src("dungeon_renown.c"), "void dungeon_renown_kill(")
        elite = renown[renown.index("case DRENOWN_KILL_ELITE:"):]
        elite = elite[:elite.index("break;")]
        self.assertNotIn("DB_KILLS", elite)
        self.assertIn("DB_ELITES", elite)
        self.assertIn("role == DROLE_MINI && dungeon_unique_mob( victim )", src("dungeon.c"))

    def test_smaller_fixes(self) -> None:
        add = body(src("jeweler.c"), "void do_add(")
        self.assertLess(add.index("if ( gsn_socket <= 0 )"), add.index("spend_copper( ch, fee )"))
        remort = body(src("act_info.c"), "void do_remort(")
        self.assertEqual(remort.count("full_kit_revoke( ch );"), 1)
        self.assertLess(remort.index("full_kit_revoke( ch );"),
                        remort.index("legacy_remort_before( ch, kept_legacy );"))
        self.assertIn("d->gmcp_dungeon = false;", body(src("gmcp.c"), "void gmcp_on_disabled("))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_a_sets_power_is_not_saved_in_afby(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zrfstaff", Levl=70, Room=HALL)
            make(mud, "Zrfwar", Levl=40, Room=HALL, Cla=3)
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zrfstaff", PW)
                login(me, "Zrfwar", PW)
                for slot, noun in (("head", "visor"), ("body", "hauberk"),
                                   ("legs", "greaves"), ("hands", "grips")):
                    staff.must(f"dungeon sets make gravewarden {slot} 40 legendary warrior",
                               "You make")
                    staff.must("give gravewarden zrfwar", "You give")
                    me.must("wear " + noun, *WEAR)
                # Four pieces: the Gravewarden's power, detect hidden.
                self.assertRegex(staff.sync("stat char zrfwar"), r"(?i)detect.hidden")
                me.must("save", "Saving")
                text = char_section((mud.player_dir / "Zrfwar").read_text(encoding="latin-1"))
                m = re.search(r"^AfBy (\d+)$", text, re.M)
                afby = int(m.group(1)) if m else 0
                self.assertEqual(afby & AFF_DETECT_HIDDEN, 0, "the set's power was saved")
                # Taken off and saved again: nothing of it left.
                me.must("remove grips", "You stop using")
                self.assertNotRegex(staff.sync("stat char zrfwar"), r"(?i)detect.hidden")

    def test_a_floors_end_carries_out_a_players_dungeon_things(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zrfstaff", Levl=70, Room=HALL)
            make(mud, "Zrflead", Levl=30, Room=HALL, Wimpy=0, Dungeon="0 0 0 0 1500")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as lead:
                login(staff, "Zrfstaff", PW)
                login(lead, "Zrflead", PW)
                staff.sync("scroll 0")
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                lead.must("dungeon start", "Mind the stairs")
                run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
                staff.must(f"dungeon goto {run}", "")
                staff.must("dungeon clear", "slain")
                # A player's dungeon piece, draught and gem, dropped; and a
                # run fixture (a shrine) set down beside them.
                staff.must("dungeon sets make gravewarden head 30 epic warrior", "You make")
                staff.must("drop gravewarden", "You drop")
                staff.must("load obj 39837", "You create")
                staff.must("drop draught", "You drop")
                staff.must("load obj 39905", "You create")
                staff.must("drop all", "")
                staff.must("load obj 39801", "You create")
                if "shrine" in staff.sync("inventory").lower():
                    staff.must("drop shrine", "You drop")
                floor = staff.sync("look").lower()
                self.assertIn("visor", floor)
                shrines = floor.count("shrine of pale stone")

                staff.sync(f"goto {HALL}")
                before = staff.sync("look").lower()
                staff.must(f"dungeon close {run}", "closed")
                hall = staff.sync("look").lower()
                self.assertIn("visor", hall, "a player's dungeon piece comes out")
                self.assertIn("healing draught", hall, "and their draught")
                self.assertGreater(hall.count("lies here") + hall.count("is here"),
                                   before.count("lies here") + before.count("is here"))
                self.assertGreaterEqual(shrines, 1)
                self.assertNotIn("shrine of pale stone", hall, "a fixture goes with the floor")


if __name__ == "__main__":
    unittest.main()
