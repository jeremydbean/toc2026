"""The new abilities, stage 3a (owner, 2026-12-01): escapes, hero powers,
Heroism.

Fifteen abilities for heroes, taught by Freddy the training guru to level
51 and up: an escape for every class (each ends the fight, names the
aggressive mobiles in it and leaves a grace in which none attacks of its
own accord), eight powers, and Heroism for every class. Their round effects
run whether the bearer fights or not. The release is version 2 of the
launch grant (the agents' notes, "Stage 3a: Escapes, Hero Powers,
Heroism"). Synthetic Z characters in disposable worlds.
"""
from __future__ import annotations

import re
import sys
import time
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, login, patch_player_file, skip_reason
from test_new_abilities_phase1 import body, make, skill_rows, src, until, PW, GALLERY

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "webadmin"))
import help_index  # noqa: E402

SKIP = skip_reason()
TROLL = 32704           # fixture world: an aggressive level-55 sentinel
MOBLIN = 30226          # a Hyrule native
FREDDY_ROOM = 4652      # the Chamber of Training

# name: (levels by class mage..necro, 62 = none)
NEW = {
    "frozen tomb": [53, 62, 62, 62, 62, 62],
    "vanish": [62, 62, 54, 62, 62, 62],
    "divine refuge": [62, 52, 62, 62, 62, 62],
    "feign death": [62, 62, 62, 62, 52, 62],
    "soul exchange": [62, 62, 62, 62, 62, 54],
    "intimidating roar": [62, 62, 62, 53, 62, 62],
    "last stand": [62, 62, 62, 58, 62, 62],
    "spellsurge": [57, 62, 62, 62, 62, 62],
    "hymn of renewal": [62, 55, 62, 62, 62, 62],
    "shadow dance": [62, 62, 58, 62, 62, 62],
    "bladestorm": [62, 62, 62, 55, 62, 62],
    "touch of karma": [62, 62, 62, 62, 54, 62],
    "seven-sided strike": [62, 62, 62, 62, 57, 62],
    "army of the dead": [62, 62, 62, 62, 62, 56],
    "heroism": [51, 51, 51, 51, 51, 51],
}
ESCAPES = ("frozen tomb", "vanish", "divine refuge", "feign death", "soul exchange",
           "intimidating roar")
COMMANDS = {
    "frozen tomb": "do_tomb", "vanish": "do_vanish", "divine refuge": "do_refuge",
    "feign death": "do_feign", "soul exchange": "do_soulexchange",
    "intimidating roar": "do_roar", "last stand": "do_laststand",
    "spellsurge": "do_spellsurge", "hymn of renewal": "do_hymn",
    "shadow dance": "do_shadowdance", "bladestorm": "do_bladestorm",
    "touch of karma": "do_karma", "seven-sided strike": "do_sevenstrike",
    "army of the dead": "do_army", "heroism": "do_heroism",
}


def hero() -> str:
    return src("abilities_hero.c")


class SourceTests(unittest.TestCase):
    def test_the_fifteen_have_their_classes_levels_and_a_delay(self) -> None:
        rows = skill_rows()
        for name, levels in NEW.items():
            with self.subTest(name=name):
                self.assertIn(name, rows)
                self.assertEqual(rows[name]["levels"], levels)
                self.assertEqual(rows[name]["fun"], "spell_null")
                # Owner: nothing without its delay.
                self.assertGreater(rows[name]["beats"], 0)
                for c, lv in enumerate(levels):
                    self.assertEqual(rows[name]["ratings"][c] > 0, lv < 62, (name, c))
        for name in ("escape grace", "cowering", "heroism spent"):
            self.assertEqual(rows[name]["levels"], [72] * 6, name)
        merc = src("merc.h")
        self.assertGreaterEqual(int(re.search(r"#define MAX_SKILL\s+(\d+)", merc).group(1)),
                                len(rows) + 1)

    def test_freddy_sells_and_teaches_them_to_heroes_only(self) -> None:
        from test_class_skill_coverage import tables
        _, _, _, trainers = tables()
        freddy = [t for t in trainers if t[0] == -1 and set(NEW) <= set(t[2]) and set(NEW) <= set(t[3])]
        self.assertEqual(len(freddy), 1)
        const = src("const.c")
        self.assertIn("59,            CLASS_ANY,      GUILD_ANY,", const)
        self.assertGreaterEqual(int(re.search(r"#define MAX_GAIN\s+(\d+)", src("merc.h")).group(1)),
                                len(NEW))
        gate = body(hero(), "bool hero_trainer_refuses(")
        self.assertIn("vnum != MOB_VNUM_TRAINING_GURU", gate)
        self.assertIn("ch->level >= LEVEL_HERO", gate)
        gain = body(src("skills.c"), "void do_gain(")
        self.assertLess(gain.index("hero_trainer_refuses( ch, trainer, gmdata.vnum )"),
                        gain.index("one_argument(argument,arg)"))
        practice = body(src("act_info.c"), "void do_practice(")
        self.assertIn("hero_trainer_refuses( ch, gm, gmdata.vnum )", practice)

    def test_every_command_refuses_mobiles_and_lags(self) -> None:
        text = hero()
        interp = src("interp.c")
        for name, fn in COMMANDS.items():
            with self.subTest(fn=fn):
                code = body(text, "void %s(" % fn)
                self.assertIn("ability_ready( ch, gsn_", code)
                self.assertIn("WAIT_STATE( ch, skill_table[gsn_", code)
                self.assertIn("cooldown_refuses( ch, gsn_", code)
                # The missed roll keeps the lag: WAIT_STATE comes first.
                self.assertLess(code.index("WAIT_STATE"), code.index("ability_roll"))
                self.assertIn('do_%s,' % fn[3:], interp.replace(" ", ""))
        ready = body(src("abilities_round.c"), "bool ability_ready(")
        self.assertIn("if ( IS_NPC(ch) || ch->pcdata == NULL )\n        return false;", ready)

    def test_cooldowns_are_in_the_one_table(self) -> None:
        table = body(src("abilities_round.c"), "} ability_cooldowns[] =")
        for name in NEW:
            gsn = "gsn_" + re.sub(r"[^a-z]+", "_", name)
            with self.subTest(name=name):
                self.assertRegex(table, r"&%s,\s+\d+ \}" % gsn)
        for name in ESCAPES:
            gsn = "gsn_" + re.sub(r"[^a-z]+", "_", name)
            self.assertRegex(table, r"&%s,\s+600 \}" % gsn)
        self.assertRegex(table, r"&gsn_spellsurge,\s+1200 \}")

    def test_the_grace_stops_every_automatic_attack(self) -> None:
        update = src("update.c")
        aggr = body(update, "void aggr_update( void )")
        self.assertIn("!escape_grace_holds( vch )", aggr)
        self.assertIn("is_cowering(ch)", aggr)
        hate = body(update, "void hate_update( void )")
        self.assertIn("escape_grace_holds(wch)", hate)
        self.assertIn("!escape_grace_holds(ch->hunting)", src("hunt.c"))
        assist = body(src("fight.c"), "void check_assist(")
        self.assertIn("!is_cowering(rch)", assist)
        self.assertIn("!escape_grace_holds(vch)", assist)
        self.assertIn("&& !escape_grace_holds(rch))", assist)
        self.assertIn("!escape_grace_holds( victim->master )", body(src("fight.c"), "bool damage("))
        # The escapes' round effects count in a fight or out of one.
        violence = body(src("fight.c"), "void violence_update( void )")
        self.assertLess(violence.index("round_effects_pulse( );"),
                        violence.index("FOR_EACH_CHARACTER( iter, ch )"))
        self.assertIn("|| round_affect_free_running( paf ) )",
                      body(src("abilities_round.c"), "bool round_affect_holds("))
        for fn in ("do_tomb", "do_vanish", "do_refuge", "do_feign"):
            code = body(hero(), "void %s(" % fn)
            self.assertIn("escape_warn( ch );", code)
            self.assertIn("escape_finish( ch,", code)
        self.assertIn("grace_give( ch, ESCAPE_GRACE_ROUNDS );", body(hero(), "void do_soulexchange("))
        self.assertIn("is aggressive: it will attack again if you stay.",
                      body(hero(), "static void escape_warn_one("))

    def test_hyrule_the_goblin_and_ganon(self) -> None:
        text = hero()
        refused = body(text, "static bool escape_refused(")
        self.assertIn("hyrule_native( rch )", refused)
        self.assertIn("chamber && hyrule_foe( rch )", refused)
        self.assertIn("escape_refused( ch, gsn_vanish, true )", body(text, "void do_vanish("))
        for fn, sn in (("do_tomb", "frozen_tomb"), ("do_refuge", "divine_refuge"),
                       ("do_feign", "feign_death"), ("do_soulexchange", "soul_exchange")):
            code = body(text, "void %s(" % fn)
            self.assertLess(code.index("escape_refused( ch, gsn_%s, false )" % sn), code.index("WAIT_STATE"))
        cows = body(text, "static bool roar_cows(")
        self.assertIn("!hyrule_native( vch )", cows)
        self.assertIn("!is_treasure_goblin( vch )", cows)
        karma = body(text, "void karma_reflect(")
        self.assertIn("is_treasure_goblin( ch )", karma)
        self.assertIn("is_safe_spell( victim, ch, true )", karma)
        self.assertIn("amount = UMIN( amount, ch->hit - 1 );", karma)
        self.assertIn("damage( victim, ch, amount, gsn_touch_of_karma, DAM_ENERGY );", karma)
        # Every blow through one_hit or damage(); the bonuses before Ganon's
        # share a round, the karma after the blow, the shelter before all.
        dmg = body(src("fight.c"), "bool damage(")
        self.assertLess(dmg.index("hero_untouchable( ch, victim, true )"), dmg.index("is_safe( ch, victim )"))
        self.assertLess(dmg.index("hero_damage_bonus( ch, dt, dam )"), dmg.index("ganon_round_share("))
        self.assertIn("exact == 0 && !hyrule_silver_arrow_finish", dmg[dmg.index("immune = false;"):
                                                                     dmg.index("hero_damage_bonus(")])
        self.assertLess(dmg.index("karma = hero_blow_landed("), dmg.index("karma_reflect( victim, ch, karma )"))
        self.assertNotIn("->hit -=", text.replace("paf->modifier -= back", ""))
        self.assertNotIn("raw_kill", text)
        for fn in ("do_sevenstrike", "hero_round_strikes"):
            sig = "void %s(" % fn
            self.assertIn("strike_each(", body(text, sig))
        self.assertIn("one_hit( ch, targets[i], TYPE_UNDEFINED );", body(text, "static void strike_each("))
        # Shadow Dance's mid-fight backstab is never a fatality.
        backstab = body(src("fight.c"), "void do_backstab(")
        self.assertIn("ch->fighting != NULL && !shadow_dancing( ch )", backstab)
        self.assertLess(backstab.index("if ( ch->fighting != NULL )\n        chance = 0;"),
                        backstab.index("fatality(ch,victim)"))

    def test_bladestorm_holds_against_bash_trip_stun_and_flight(self) -> None:
        fight = src("fight.c")
        self.assertIn('bladestorm_shrugs( ch, victim, "bash" )', body(fight, "void do_bash("))
        self.assertIn('bladestorm_shrugs( ch, victim, "trip" )', body(fight, "void do_trip("))
        self.assertIn('bladestorm_shrugs( ch, victim, "stun" )', body(fight, "void do_stunning_blow("))
        flee = body(fight, "void do_flee(")
        self.assertLess(flee.index("bladestorm_holds( ch )"), flee.index("move_char( ch, door"))

    def test_vanish_ends_where_it_should(self) -> None:
        # Through escape_grace_break, which ends the grace as well.
        self.assertIn("escape_grace_break( ch );", body(src("fight.c"), "bool damage("))
        self.assertIn("vanish_break( ch );", body(src("magic.c"), "void do_cast("))
        self.assertIn("vanish_break( ch );", body(hero(), "void escape_grace_break("))
        self.assertIn("vanish_break ( ich );", body(src("magic.c"), "void spell_faerie_fog("))
        self.assertIn("vanish_break( victim );", body(src("magic.c"), "void spell_sleep("))
        self.assertIn("vanish_break ( ch );", body(src("act_move.c"), "void do_visible("))
        self.assertIn("vanish_break( ch );", body(src("act_move.c"), "void do_sleep("))

    def test_the_grant_rows_and_the_release(self) -> None:
        abilities = src("abilities.c")
        table = abilities[abilities.index("new_ability_table[] ="):]
        table = table[:table.index("};")]
        self.assertEqual(sorted(re.findall(r'\{ "([^"]+)",\s+2 \}', table)), sorted(NEW))
        # Stage 3b raised it to 3, stage 4 to 4 (_stage3b.py, _stage4.py).
        self.assertGreaterEqual(int(re.search(r"#define NEW_ABILITIES_VERSION\s+(\d+)",
                                              src("merc.h")).group(1)), 2)

    def test_the_help_and_the_changes(self) -> None:
        entries = help_index.load_helps(ROOT / "area")
        for topic in list(NEW) + ["tomb", "refuge", "feign", "soulexchange", "roar", "laststand",
                                  "hymn", "shadowdance", "karma", "sevenstrike", "army"]:
            with self.subTest(topic=topic):
                self.assertIsNotNone(help_index.lookup(entries, topic, 1), topic)
        page = help_index.lookup(entries, "new abilities", 1).text.lower()
        for name in NEW:
            self.assertIn(name, page)
        self.assertIn("freddy the training guru", page)
        self.assertRegex((ROOT / "area" / "changes.dat").read_text(encoding="latin-1"),
                         r"@ 20261201heroabilities 2026-12-01\n(?:.+\n)*.*HELP NEW ABILITIES\.\n")


class ReviewFixTests(unittest.TestCase):
    """The stage 3a review's fixes (2026-12-01), one check each."""

    def test_escapes_against_players_work_three_times_in_four(self) -> None:
        text = hero()
        self.assertIn("#define ESCAPE_PVP_PCT  75", text)
        self.assertIn('getenv( "TOC_ESCAPE_PVP_PCT" )', body(text, "int escape_pvp_pct("))
        falters = body(text, "static bool escape_falters(")
        self.assertIn("escape_against_players( ch )", falters)
        self.assertIn("falters against a determined foe!", falters)
        # A failed try is a try: the whole cost, the cooldown, the lag.
        self.assertIn("hero_pay( ch, mana, move );", falters)
        self.assertIn("cooldown_start( ch, sn,", falters)
        side = body(text, "static bool players_side(")
        self.assertIn("!IS_NPC(rch->master) && rch->master != ch", side)
        for fn, sn in (("do_tomb", "frozen_tomb"), ("do_vanish", "vanish"),
                       ("do_refuge", "divine_refuge"), ("do_feign", "feign_death"),
                       ("do_soulexchange", "soul_exchange"), ("do_roar", "intimidating_roar"),
                       ("do_laststand", "last_stand")):
            with self.subTest(fn=fn):
                code = body(text, "void %s(" % fn)
                at = code.index("escape_falters( ch, gsn_%s," % sn)
                self.assertLess(code.index("ability_roll"), at)
                self.assertLess(code.index("WAIT_STATE"), at)
                # Refused outright in a DUEL or the arena, before any cost.
                refuse = code.index("escape_refused( ch, gsn_%s," % sn) if "escape_refused" in code \
                    else code.index("escape_duel_arena_refuses( ch, gsn_%s )" % sn)
                self.assertLess(refuse, code.index("WAIT_STATE"))
        refused = body(text, "static bool escape_refused(")
        self.assertLess(refused.index("escape_duel_arena_refuses( ch, sn )"), refused.index("for ("))
        duel = body(text, "static bool escape_duel_arena_refuses(")
        self.assertIn("duel_with[0] != '\\0'", duel)
        self.assertIn("ROOM_ARENA", duel)
        # The PvP after-battle wait is kept, never cut short.
        self.assertIn("escape_mark_players( ch );", body(text, "static void escape_finish("))
        self.assertIn("UMAX( ch->battleticks, BATTLE_TICKS )", body(text, "static void pvp_mark("))
        self.assertIn("escape_mark_players( ch );", body(text, "void do_soulexchange("))
        # Roar peels players only on the roll.
        roar = body(text, "void do_roar(")
        self.assertLess(roar.index("escape_falters("), roar.index("stop_fighting( vch, false );"))

    def test_vanish_gives_no_stealth_after_a_fight_with_a_player(self) -> None:
        vanish = body(hero(), "void do_vanish(")
        self.assertLess(vanish.index("if ( ch->battleticks > 0 )"), vanish.index("af.bitvector2 = AFF2_STEALTH;"))
        self.assertLess(vanish.index("escape_finish( ch, 0 );"), vanish.index("if ( ch->battleticks > 0 )"))

    def test_shadow_dance_wants_a_fight_and_lifts_the_gate_only_in_one(self) -> None:
        self.assertIn("not_fighting( ch )", body(hero(), "void do_shadowdance("))
        backstab = body(src("fight.c"), "void do_backstab(")
        self.assertIn("!( shadow_dancing( ch ) && ch->fighting != NULL )", backstab)

    def test_striking_ends_the_grace(self) -> None:
        brk = body(hero(), "void escape_grace_break(")
        self.assertIn("vanish_break( ch );", brk)
        self.assertIn("affect_strip( ch, gsn_escape_grace );", brk)
        self.assertIn("escape_grace_break( ch );", body(src("fight.c"), "bool damage("))
        cast = body(src("magic.c"), "void do_cast(")
        self.assertIn("if ( skill_table[sn].target == TAR_CHAR_OFFENSIVE )\n\t    escape_grace_break( ch );", cast)

    def test_round_bonuses_never_reach_the_file(self) -> None:
        save = body(src("save.c"), "void fwrite_char(")
        self.assertIn("hero_saved_pools( ch, &s_hit,", save)
        self.assertIn("s_hit, s_max_hit, s_mana, s_max_mana, ch->move, ch->max_move", save)
        pools = body(hero(), "void hero_saved_pools(")
        self.assertIn("round_pool_bonus( ch, APPLY_HIT )", pools)
        self.assertIn("spellsurge_drain( ch )", pools)
        settle = body(hero(), "void hero_effects_settle(")
        self.assertIn("affect_strip( ch, gsn_spellsurge );", settle)
        self.assertIn("ch->hit = ch->max_hit;", settle)
        extract = src("handler.c").split("void extract_char( CHAR_DATA *ch, bool fPull )", 1)[1]
        self.assertIn("hero_effects_settle( ch );", extract[:600])
        reset = body(src("handler.c"), "void reset_char(")
        self.assertIn("if ( ch->hit > ch->max_hit )\n\tch->hit = ch->max_hit;", reset)
        self.assertIn("if ( ch->mana > ch->max_mana )\n\tch->mana = ch->max_mana;", reset)

    def test_skills_and_spells_list_every_mortal_level(self) -> None:
        skills = src("skills.c")
        self.assertIn("#define SKILL_LIST_LEVELS   LEVEL_IMMORTAL", skills)
        for fn in ("void do_spells(", "void do_skills("):
            code = body(skills, fn)
            self.assertNotIn("LEVEL_HERO1", code)
            # The full kit's extra list slot sits after the levels (2026-12-02).
            self.assertIn("if ( lev < 0 || lev >= SKILL_LIST_SLOTS )", code)

    def test_karma_and_hymn_read_the_bearers_level(self) -> None:
        text = hero()
        self.assertIn("karma_round_cap( ch->level )", body(text, "static void hero_each_round("))
        self.assertIn("dice( UMAX( 1, ch->level / 5 ), 8 )", body(text, "static void hymn_round("))
        rounds = body(src("abilities_round.c"), "void affect_to_char_rounds(")
        self.assertIn("ch->affected->level  = paf->level;", rounds)

    def test_karma_is_an_exact_blow_that_never_kills(self) -> None:
        karma = body(hero(), "void karma_reflect(")
        self.assertLess(karma.index("karma_exact_blow = true;"),
                        karma.index("damage( victim, ch, amount, gsn_touch_of_karma, DAM_ENERGY );"))
        dmg = body(src("fight.c"), "bool damage(")
        self.assertIn("karma_exact_blow = false;", dmg[:dmg.index("hero_untouchable(")])
        self.assertIn("exact == 0 && karma_exact == 0", dmg)
        self.assertIn("dam = karma_exact;", dmg)
        clamp = dmg.index("dam = URANGE( 0, dam, victim->hit - 1 );")
        self.assertLess(dmg.index("ability_absorb( victim, dam, ward_permille )"), clamp)
        self.assertLess(clamp, dmg.index("victim->hit -= dam;"))

    def test_running_past_an_aggressive_mobile_respects_the_grace(self) -> None:
        move = src("act_move.c")
        run = move[move.index("if(runner == 1)"):]
        run = run[:run.index("aggrostab( ch, fch)")]
        self.assertIn("!escape_grace_holds(ch)", run)
        self.assertIn("!is_cowering(fch)", run)

    def test_bladestorm_sweeps_awake_and_never_flees(self) -> None:
        strikes = body(hero(), "void hero_round_strikes(")
        self.assertIn("!IS_AWAKE(ch)", strikes)
        self.assertIn("ROOM_SAFE", strikes)
        dmg = body(src("fight.c"), "bool damage(")
        self.assertLess(dmg.index("if ( bladestorm_holds( victim ) )\n\t;"),
                        dmg.index("else if ( afk_escape_attack( victim, ch ) )"))
        self.assertIn("bladestorm_holds( victim )", body(src("act_comm.c"), "bool afk_escape_attack("))

    def test_the_army_costs_nothing_of_the_undead_budget(self) -> None:
        used = body(src("magic2.c"), "static int undead_budget_used(")
        self.assertIn("!is_affected( gch, gsn_army_of_the_dead )", used)

    def test_the_help_says_so(self) -> None:
        entries = help_index.load_helps(ROOT / "area")
        for topic in ("frozen tomb", "vanish", "divine refuge", "feign death", "soul exchange",
                      "intimidating roar", "last stand"):
            with self.subTest(topic=topic):
                page = " ".join(help_index.lookup(entries, topic, 1).text.split())
                self.assertIn("Against other players it works about three times in four; a failed "
                              "attempt still uses the cooldown. Not usable in duels or the arena.", page)
        for topic in ("frozen tomb", "divine refuge"):
            page = " ".join(help_index.lookup(entries, topic, 1).text.split())
            self.assertIn("protects from blows and spells, not from hunger, thirst, disasters or "
                          "death traps", page)
        page = " ".join(help_index.lookup(entries, "bladestorm", 1).text.split())
        self.assertIn("WIMPY and WIMPY AFK do not try either", page)
        page = " ".join(help_index.lookup(entries, "army of the dead", 1).text.split())
        self.assertIn("do not count against the undead servants", page)
        page = " ".join(help_index.lookup(entries, "shadow dance", 1).text.split())
        self.assertIn("Needs a fight", page)


# ---------------------------------------------------------------------------

def skills_in_file(mud, name: str) -> dict:
    text = (mud.player_dir / name).read_text(encoding="latin-1")
    return {m.group(2): int(m.group(1)) for m in re.finditer(r"^Sk (\d+) '(.+)'$", text, re.M)}


def fighting(st, mob: str) -> str:
    """Whom the mobile fights, from the staff's STAT. STAT looks in the
    staff's room first and then the whole world, so the fixture troll is
    checked by its vnum: once it was gone (a fatality killed it), STAT
    found a magma troll in the Ashen Wastes and read "(none)" from it
    (Validate 47431680571, Dec 4, 2026)."""
    said = st.sync(f"stat mob {mob}")
    if mob == "troll" and f"Vnum: {TROLL} " not in said:
        raise AssertionError(
            "the fixture troll (vnum %d) is not in the staff's room: STAT found\n%s\n"
            "the room:\n%s" % (TROLL, said[-500:], st.sync("look")[-900:]))
    found = re.search(r"Fighting: (\S+)", said)
    assert found, mob
    return found.group(1)


def max_hp(st, name: str) -> tuple[int, int]:
    found = re.search(r"Hp: (-?\d+)/(\d+)", st.sync(f"stat char {name}"))
    assert found, name
    return int(found.group(1)), int(found.group(2))


def clear(st, mob: str = "troll") -> None:
    """Stop the fights here and take every such mobile out of the world."""
    st.sync("peace")
    for _ in range(4):
        if "aren't here" in st.sync(f"slay {mob}"):
            break


def heard(client, text: str, mark: int, timeout: float = 60) -> None:
    """Wait until text has arrived anywhere after mark -- even inside the
    reply to a sync, which expect() would have passed over."""
    deadline = time.monotonic() + timeout
    while text not in client.transcript[mark:]:
        if time.monotonic() > deadline:
            raise AssertionError("never heard %r:\n%s" % (text, client.transcript[-1500:]))
        client.drain(0.3)


def escape(client, command: str, landed: str, missed: str) -> int:
    """Type an escape until it lands (a 100% skill still misses now and
    then), listening rather than syncing: sync waits out the escape's lag,
    and the grace's rounds run meanwhile. Returns where its reply begins."""
    for _ in range(6):
        mark = len(client.transcript)
        client.send(command)
        if client.expect(landed, missed, timeout=30) == landed:
            return mark
        client.drain(3.5)
    raise AssertionError("%r never landed:\n%s" % (command, client.transcript[-1500:]))


def grace_then_attack(test, st, client, name: str, rounds: int, since: float,
                      mob: str = "troll") -> None:
    """After an escape: no automatic attack until the grace's rounds are
    over -- `rounds` combat rounds of three seconds, the first of which may
    be cut short -- then the aggressive mobile attacks again. Timed from
    the moment the escape's reply arrived (escape()), by the staff's STAT;
    the hero's own screen can show the prompt of the new fight before the
    line that ended the grace. `since` is when the escape's reply came."""
    started = since
    while time.monotonic() - started < 90:
        if fighting(st, mob).lower() == name.lower():
            elapsed = time.monotonic() - started
            test.assertGreater(elapsed, 3.0 * (rounds - 1) - 0.5, "attacked inside the grace")
            client.drain(2.0)
            test.assertIn("Your moment of grace is over", client.transcript)
            return
        client.drain(0.3)
    test.fail("the troll never attacked again after the grace")


@unittest.skipIf(SKIP is not None, SKIP or "")
class GrantAndFreddyTests(unittest.TestCase):
    def test_release_two_and_the_heroes_gate(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zsthwar", Cla=3, Gui=3, Levl=58, Room=4207)
            make(mud, "Zsthmage", Cla=0, Gui=0, Levl=57, Room=4207)
            make(mud, "Zsthlow", Cla=3, Gui=3, Levl=30, Room=4207)
            make(mud, "Zsthnew", Cla=3, Gui=3, Room=4207)
            make(mud, "Zsthfred", Cla=3, Gui=3, Levl=50, Room=FREDDY_ROOM, Trai=20, Prac=20)
            make(mud, "Zsthhero", Cla=3, Gui=3, Levl=51, Room=FREDDY_ROOM, Trai=20, Prac=20)
            self.assertRegex((mud.player_dir / "Zsthnew").read_text(encoding="latin-1"), r"\nAbilVer \d+\n")
            # Characters who had the first release's grant.
            for name in ("Zsthwar", "Zsthmage", "Zsthlow"):
                patch_player_file(mud, name, AbilVer=1)

            with mud.connect(timeout=120) as c:
                login(c, "Zsthwar", PW)
                c.sync("look")
                said = c.transcript
                self.assertNotIn("NEW ABILITIES HAVE ARRIVED", said)
                self.assertIn("New abilities are yours, at 20%, free:", said)
                self.assertIn("HELP NEW ABILITIES", said)
                # SKILLS lists the hero levels too (it stopped below 52).
                listing = c.sync("skills")
                self.assertIn("last stand", listing)
                self.assertIn("Level 58:", listing)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            sk = skills_in_file(mud, "Zsthwar")
            for name in ("intimidating roar", "last stand", "bladestorm", "heroism"):
                self.assertEqual(sk.get(name), 20, name)
            # Only release 2: nothing of release 1, nothing of other classes.
            for name in ("provoke", "war cry", "frozen tomb", "vanish", "spellsurge"):
                self.assertNotIn(name, sk)
            self.assertRegex((mud.player_dir / "Zsthwar").read_text(encoding="latin-1"), r"\nAbilVer \d+\n")
            # A second login gives nothing and says nothing.
            with mud.connect(timeout=120) as c:
                login(c, "Zsthwar", PW)
                c.sync("look")
                self.assertNotIn("New abilities are yours", c.transcript)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertEqual(skills_in_file(mud, "Zsthwar"), sk)

            with mud.connect(timeout=120) as c:
                login(c, "Zsthmage", PW)
                c.sync("look")
                c.send("quit")
                self.assertTrue(c.wait_closed())
            sk = skills_in_file(mud, "Zsthmage")
            for name in ("frozen tomb", "spellsurge", "heroism"):
                self.assertEqual(sk.get(name), 20, name)
            self.assertNotIn("mana ward", sk)

            # Below the hero levels: nothing yet, and a line saying more come.
            with mud.connect(timeout=120) as c:
                login(c, "Zsthlow", PW)
                c.sync("look")
                self.assertIn("4 more new abilities are yours to GAIN as you level", c.transcript)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertFalse(set(NEW) & set(skills_in_file(mud, "Zsthlow")))

            # Freddy: heroes only.
            with mud.connect(timeout=120) as c:
                login(c, "Zsthfred", PW)
                self.assertIn("I teach heroes only", c.sync("gain heroism"))
                self.assertIn("I teach heroes only", c.sync("gain list"))
                self.assertIn("I teach heroes only", c.sync("practice heroism"))
                self.assertIn("practice sessions left", c.sync("practice"))
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertNotIn("heroism", skills_in_file(mud, "Zsthfred"))
            with mud.connect(timeout=120) as c:
                login(c, "Zsthhero", PW)
                listing = c.sync("gain list")
                self.assertIn("heroism", listing)
                self.assertIn("intimidating roar", listing)
                self.assertNotIn("frozen tomb", listing)
                self.assertIn("trains you in the art of heroism", c.sync("gain heroism"))
                self.assertIn("beyond your powers", c.sync("gain frozen tomb"))
                self.assertRegex(c.sync("practice heroism"), r"You (practice|are now learned)")
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertGreater(skills_in_file(mud, "Zsthhero").get("heroism", 0), 1)


@unittest.skipIf(SKIP is not None, SKIP or "")
class EscapeTests(unittest.TestCase):
    def test_each_escape_ends_the_fight_and_the_grace_holds_then_lapses(self) -> None:
        heroes = (("Zesmage", 0), ("Zesclr", 1), ("Zesthief", 2), ("Zesmonk", 4), ("Zesnec", 5))
        own = {"Zesmage": "frozen tomb", "Zesclr": "divine refuge", "Zesthief": "vanish",
               "Zesmonk": "feign death", "Zesnec": "soul exchange"}
        # A tomb and a refuge of five rounds, to look at them on a loaded
        # machine; the grace after them is the same two rounds. The test
        # clock runs (not frozen): the graces are timed on the wall clock,
        # and only the attack after VISIBLE is driven by TESTCLOCK AGGR.
        with LiveMud(fixtures=True, clock=True,
                     extra_env={"TOC_SHELTER_ROUNDS": "5"}) as mud:
            make(mud, "Zesstaff", Levl=70, Room=GALLERY)
            for name, cls in heroes:
                make(mud, name, Cla=cls, Gui=cls, Levl=58, Room=GALLERY, Wimpy=0)
            clients = {}
            with mud.connect(timeout=120) as st:
                login(st, "Zesstaff", PW)
                try:
                    for name, _ in heroes:
                        clients[name] = mud.connect(timeout=120)
                        login(clients[name], name, PW)
                        n = name.lower()
                        st.must(f"set skill {n} all 100", "skills set to 100")
                        # SET SKILL ALL stops at level 51.
                        st.must(f"set skill {n} '{own[name]}' 100", "skill set to 100")
                        # No fatality: a thief's backstab could kill the
                        # 55,000-hp troll outright, 5-7% a stab, and it stabs
                        # when the troll's aggression engages it (aggrostab).
                        # At 1% the chance is none (fight.c); these bouts are
                        # about the escapes, not the kill.
                        st.must(f"set skill {n} fatality 1", "skill set to 1")
                        st.sync(f"set char {n} hp 8000")
                        st.sync(f"set char {n} mana 4000")
                        st.sync(f"restore {n}")
                        st.sync(f"transfer {n} 32700")
                    st.sync("goto 32700")

                    def bout(name: str, command: str, landed: str, missed: str) -> float:
                        c = clients[name]
                        st.sync(f"transfer {name.lower()} 32701")
                        st.sync("goto 32701")
                        st.must(f"load mob {TROLL}", "You create")
                        reply = c.sync("kill troll")
                        who = fighting(st, "troll")
                        if who.lower() != name.lower():
                            self.fail("%s's KILL TROLL did not start the fight (the troll "
                                      "fights %s); KILL said:\n%s\n%s's screen:\n%s"
                                      % (name, who, reply[-600:], name, c.transcript[-900:]))
                        mark = escape(c, command, landed, missed)
                        self.assertIn("is aggressive: it will attack again if you stay.",
                                      c.transcript[mark:])
                        return time.monotonic()

                    def done(name: str) -> None:
                        clear(st)
                        st.sync(f"transfer {name.lower()} 32700")

                    # Soul Exchange wants a servant.
                    nec = clients["Zesnec"]
                    st.sync("transfer zesnec 32701")
                    st.sync("goto 32701")
                    st.must(f"load mob {TROLL}", "You create")
                    nec.sync("kill troll")
                    self.assertIn("no undead servant here", nec.sync("soulexchange"))
                    done("Zesnec")

                    # Hyrule's own do not let go.
                    monk = clients["Zesmonk"]
                    st.sync("transfer zesmonk 32701")
                    st.must(f"load mob {MOBLIN}", "You create")
                    st.sync("set char zesmonk move 30000")
                    monk.sync("kill moblin")
                    self.assertIn("answers to Hyrule", monk.sync("feign"))
                    clear(st, "moblin")
                    st.sync("transfer zesmonk 32700")

                    # Frozen Tomb: untouchable and still, then the grace.
                    mage = clients["Zesmage"]
                    since = bout("Zesmage", "tomb", "sealed in a frozen tomb", "Frost creeps over you")
                    self.assertIn("sealed in ice and cannot act", mage.sync("look"))
                    self.assertEqual(fighting(st, "troll"), "(none)")
                    aff = mage.sync("affects")
                    self.assertRegex(aff, r"Frozen Tomb: sealed in ice.*\d more rounds?\.")
                    self.assertRegex(aff, r"Escape Grace: aggressive foes hold off, \d more rounds?\.")
                    self.assertRegex(mage.sync("cd"), r"Frozen Tomb\s+ready in \d+m \d\ds")
                    grace_then_attack(self, st, mage, "Zesmage", 5 + 2, since)
                    done("Zesmage")

                    # Divine Refuge.
                    clr = clients["Zesclr"]
                    since = bout("Zesclr", "refuge", "divine light folds around you", "goes unanswered")
                    self.assertIn("refuge", clr.sync("kill troll"))
                    self.assertIn("forbids harmful magic", clr.sync("cast 'cause light' troll"))
                    grace_then_attack(self, st, clr, "Zesclr", 5 + 2, since)
                    done("Zesclr")

                    # Feign Death.
                    since = bout("Zesmonk", "feign", "drop as if dead", "nobody believes it")
                    grace_then_attack(self, st, monk, "Zesmonk", 2, since)
                    done("Zesmonk")

                    # Vanish: the grace, then still unseen until VISIBLE.
                    thief = clients["Zesthief"]
                    mark = len(thief.transcript)
                    bout("Zesthief", "vanish", "vanish into the shadows", "every eye is still on you")
                    self.assertIn("Skill: 'vanish' hides you in stealth", thief.sync("affects"))
                    heard(thief, "Your moment of grace is over", mark)
                    thief.drain(6)
                    self.assertNotEqual(fighting(st, "troll").lower(), "zesthief")
                    self.assertIn("step out of the shadows you vanished into", thief.sync("visible"))
                    # Aggression passes by the test clock, not 40 seconds of
                    # wall clock: on a loaded CI runner the troll had not
                    # attacked when 40 seconds ran out (2026-12-04). Each
                    # pass attacks about half the time; forty is a count,
                    # however slow the machine. A miss says where things stood.
                    for _ in range(40):
                        if fighting(st, "troll").lower() == "zesthief":
                            break
                        advance(st, aggr=1)
                    else:
                        self.fail("never attacked after VISIBLE in 40 aggression passes:\n"
                                  + st.sync("stat mob troll")[-1500:]
                                  + thief.sync("affects")[-800:])
                    done("Zesthief")

                    # Soul Exchange: the servant takes the fight.
                    st.sync("transfer zesnec 32701")
                    until(nec, "cast 'create skeleton'", ("lock together", "skeleton stands up"))
                    st.must(f"load mob {TROLL}", "You create")
                    nec.sync("kill troll")
                    mark = escape(nec, "soulexchange", "takes up your fight", "slips back")
                    self.assertIn("is aggressive", nec.transcript[mark:])
                    self.assertEqual(fighting(st, "troll").lower(), "skeleton")
                    clear(st, "skeleton")
                    done("Zesnec")

                finally:
                    for c in clients.values():
                        c.close()


@unittest.skipIf(SKIP is not None, SKIP or "")
class WarriorPowerTests(unittest.TestCase):
    def test_roar_last_stand_and_heroism(self) -> None:
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zpwstaff", Levl=70, Room=GALLERY)
            make(mud, "Zpwwar", Cla=3, Gui=3, Levl=58, Room=32700, Wimpy=0)
            make(mud, "Zpwthief", Cla=2, Gui=2, Levl=58, Room=32700, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as w, \
                    mud.connect(timeout=120) as t:
                login(st, "Zpwstaff", PW)
                login(w, "Zpwwar", PW)
                login(t, "Zpwthief", PW)
                for n in ("zpwwar", "zpwthief"):
                    st.must(f"set skill {n} all 100", "skills set to 100")
                for skill in ("intimidating roar", "last stand"):
                    st.must(f"set skill zpwwar '{skill}' 100", "skill set to 100")
                for n in ("zpwwar", "zpwthief"):
                    st.sync(f"set char {n} hp 8000")
                    st.sync(f"set char {n} end 30000")
                    st.sync(f"restore {n}")
                # Heroism: the group in the room, then spent.
                t.sync("follow zpwwar")
                w.must("group zpwthief", "joins your group")
                t_mark = len(t.transcript)
                said = until(w, "heroism", ("call your companions to heroism",))
                self.assertIn("Heroism fills you", said)
                aff = t.sync("affects")
                self.assertRegex(aff, r"Heroism: hasted, 10% more damage, \d more rounds?\.")
                self.assertIn("Skill: 'heroism spent'", aff)
                self.assertIn("still spent from your last heroism", t.sync("heroism"))
                self.assertRegex(w.sync("cd"), r"Heroism\s+ready in \d+m \d\ds")
                heard(t, "The heroism leaves you.", t_mark)
                self.assertIn("Skill: 'heroism spent'", t.sync("affects"))

                # Roar: two trolls on the warrior; one is left.
                st.sync("transfer zpwwar 32701")
                st.sync("goto 32701")
                st.must(f"load mob {TROLL}", "You create")
                st.must(f"load mob {TROLL}", "You create")
                w.sync("kill troll")
                deadline = time.monotonic() + 40
                while not (fighting(st, "1.troll") == fighting(st, "2.troll") == "Zpwwar"):
                    self.assertLess(time.monotonic(), deadline, "both trolls never fought")
                    w.drain(0.5)
                said = until(w, "roar", ("You loose an intimidating roar",))
                self.assertIn("is aggressive", said)
                self.assertIn("cowers before you", said)
                foes = sorted([fighting(st, "1.troll"), fighting(st, "2.troll")])
                self.assertEqual(foes, ["(none)", "Zpwwar"])
                # The cowed one starts nothing for a while.
                cowed = "1.troll" if fighting(st, "1.troll") == "(none)" else "2.troll"
                started = time.monotonic()
                while time.monotonic() - started < 3.0:
                    self.assertEqual(fighting(st, cowed), "(none)")
                    w.drain(0.3)
                self.assertRegex(w.sync("cd"), r"Intimidating Roar\s+ready in \d+m \d\ds")

                # Last Stand: 30% more, then back.
                _, before = max_hp(st, "zpwwar")
                w_mark = len(w.transcript)
                until(w, "laststand", ("make your last stand",))
                hp, during = max_hp(st, "zpwwar")
                self.assertEqual(during, before + before * 30 // 100)
                self.assertRegex(w.sync("affects"), r"Last Stand: max hp \+\d+, \d more rounds?\.")
                heard(w, "Your last stand is over", w_mark)
                hp, after = max_hp(st, "zpwwar")
                self.assertEqual(after, before)
                self.assertLessEqual(hp, after)
                st.sync("peace")


@unittest.skipIf(SKIP is not None, SKIP or "")
class PvpEscapeTests(unittest.TestCase):
    """Escapes against players (owner, 2026-12-01): about three times in
    four; a failed try spends the cooldown and the fight goes on; never in
    a DUEL. TOC_ESCAPE_PVP_PCT fixes the roll."""

    def heroes(self, mud, st, *pairs) -> None:
        for name, cls in pairs:
            make(mud, name, Cla=cls, Gui=cls, Levl=58, Room=32701, Wimpy=0, Pk_State=1)

    def ready(self, st, name: str, *skills: str) -> None:
        n = name.lower()
        st.must(f"set skill {n} all 100", "skills set to 100")
        for skill in skills:
            st.must(f"set skill {n} '{skill}' 100", "skill set to 100")
        st.sync(f"set char {n} hp 8000")
        st.sync(f"set char {n} end 30000")
        st.sync(f"restore {n}")

    def test_a_failed_escape_spends_the_cooldown_and_a_duel_refuses(self) -> None:
        with LiveMud(fixtures=True, extra_env={"TOC_ESCAPE_PVP_PCT": "0"}) as mud:
            make(mud, "Zpvstaff", Levl=70, Room=32701)
            self.heroes(mud, None, ("Zpvmonk", 4), ("Zpvwar", 3))
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as mo, \
                    mud.connect(timeout=120) as w:
                login(st, "Zpvstaff", PW)
                login(mo, "Zpvmonk", PW)
                login(w, "Zpvwar", PW)
                self.ready(st, "Zpvmonk", "feign death")
                self.ready(st, "Zpvwar", "intimidating roar")
                w.sync("murder zpvmonk")
                self.assertIn("Fighting: Zpvwar", st.sync("stat char zpvmonk"))
                escape(mo, "feign", "falters against a determined foe", "nobody believes it")
                mo.drain(1.0)
                self.assertNotIn("drop as if dead", mo.transcript)
                self.assertIn("Fighting: Zpvmonk", st.sync("stat char zpvwar"))
                self.assertRegex(mo.sync("cd"), r"Feign Death\s+ready in \d+m \d\ds")
                st.sync("peace")
                st.sync("restore all")
                # A DUEL: refused outright, nothing spent.
                st.must("duel zpvwar zpvmonk", "forced a duel")
                self.assertIn("No intimidating roar in a duel", w.sync("roar"))
                self.assertNotIn("Intimidating Roar", w.sync("cd"))
                st.sync("peace")

    def test_a_landed_escape_ends_the_fight_without_hiding_you(self) -> None:
        with LiveMud(fixtures=True, extra_env={"TOC_ESCAPE_PVP_PCT": "100"}) as mud:
            make(mud, "Zpvstaff", Levl=70, Room=32701)
            self.heroes(mud, None, ("Zpvthief", 2), ("Zpvwar", 3))
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as th, \
                    mud.connect(timeout=120) as w:
                login(st, "Zpvstaff", PW)
                login(th, "Zpvthief", PW)
                login(w, "Zpvwar", PW)
                self.ready(st, "Zpvthief", "vanish")
                self.ready(st, "Zpvwar")
                w.sync("murder zpvthief")
                self.assertIn("Fighting: Zpvwar", st.sync("stat char zpvthief"))
                mark = escape(th, "vanish", "vanish into the shadows", "every eye is still on you")
                th.drain(1.0)
                self.assertIn("the shadows will not hide you yet", th.transcript[mark:])
                self.assertIn("Fighting: (none)", st.sync("stat char zpvwar"))
                self.assertNotIn("'vanish' hides you", th.sync("affects"))
                self.assertRegex(th.sync("cd"), r"Vanish\s+ready in \d+m \d\ds")


if __name__ == "__main__":
    unittest.main()
