"""Waves 3 and 4 of the Dec 4, 2026 review: the core engine, and gameplay
exploits and world bugs.

Wave 3, the engine:
- The pager sends a page longer than its buffer in pieces (show_string);
  a battle prompt never grows the output buffer past its cap.
- An area spell or skill stops when the blow kills or moves its user, and
  never follows a next-in-room the blow took with it (still_in_room).
- act() keeps a format's trailing '$' (an emote ending in one read past
  the end of its string).
- A string too long to keep in a player file refuses that file, never
  ends the game (fread_string_dup).
- A lockout that began while a connection sat at the password prompt
  holds there; a player's address may hold only so many connections at
  the login prompts, and an address only so many free MSSP polls.
- CAST, ZAP, BRANDISH and the item spells read nothing of a caster or a
  target the spell killed, and nothing of a wand the spell took.
- Persistence and memory: corpse ids are checked before they name a file,
  fread_obj's renewed object keeps its nest, a pet record's unknown key is
  skipped, a stash restore's malformed value is trapped, affects keep
  their level, free_char frees hates, a draft note and creation data.

Wave 4, gameplay:
- The wanderers and the herald are protected, and a bottle never lets one
  out; Farslay is a player's own; a charmie or pet steals nothing and is
  not stolen from; call lightning asks is_safe_spell, teleport leaves a
  protected mobile be; a portal is no way out of a fight, and leaves a
  mount behind properly, as PRAY does; a bounced object never lands in a
  dungeon, a pet's pack or a protected mobile's; a castle guard must be
  awake and see; ORACLE BAN keeps rank.

Synthetic Z characters in throwaway worlds.
"""
from __future__ import annotations

import re
import time
import unittest
from pathlib import Path

from live_mud import (DO, IAC, TELOPT_MSSP, LiveMud, create_character, login,
                      patch_player_file, skip_reason)

SKIP = skip_reason()
ROOT = Path(__file__).resolve().parents[1]
PW = "Zcorerev1"
BIG_PAGE_END = "END-OF-BIG-PAGE"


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
    if fields:
        patch_player_file(mud, name, **fields)


def wait_for_log(mud: LiveMud, text: str, timeout: float = 15.0) -> bool:
    path = mud.root / "log" / "toc.log"
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if path.exists() and text in path.read_text(encoding="latin-1"):
            return True
        time.sleep(0.25)
    return False


class BigHelpMud(LiveMud):
    """A world with one help entry of 20,000 characters and no line break:
    longer than show_string's buffer (4 * MAX_STRING_LENGTH)."""

    def _launch(self) -> None:
        assert self.root is not None
        built = self.root / "area" / "built"
        built.mkdir(exist_ok=True)
        text = ("abcdefghij" * 2000) + BIG_PAGE_END
        (built / "zbighelp.are").write_text(
            "#AREA   { ALL } Tests   Big Help~\n\n#HELPS\n\n"
            f"0 ZBIGPAGE~\n{text}\n~\n\n0 $~\n\n#$\n", encoding="latin-1")
        listing = built / "built.lst"
        lines = [line for line in (listing.read_text().split() if listing.exists() else [])
                 if line not in ("$", "built/zbighelp.are")]
        lines.append("built/zbighelp.are")
        listing.write_text("\n".join(lines + ["$"]) + "\n")
        super()._launch()


class EngineSourceTests(unittest.TestCase):
    def test_the_pager_and_the_battle_prompt_stay_in_bounds(self) -> None:
        comm = src("comm.c")
        pager = body(comm, "void show_string(")
        self.assertIn("scan >= buffer + sizeof(buffer) - 1", pager)
        output = body(comm, "bool process_output(")
        self.assertIn("d->outsize < 32000", output)

    def test_act_keeps_a_trailing_dollar(self) -> None:
        self.assertRegex(body(src("comm.c"), "void act_new("),
                         r"if \( \*str == '\\0' \)\s*\{[^}]*'\$'")

    def test_a_string_too_long_to_keep_is_malformed(self) -> None:
        db = src("db.c")
        dup = body(db, "static char *fread_string_dup(")
        self.assertIn("fread_malformed(", dup)
        self.assertEqual(db.count("str_dup( top_string + sizeof(char *) )"), 0)
        self.assertEqual(db.count("fread_string_dup( top_string + sizeof(char *) )"), 2)

    def test_area_blows_stop_with_their_user(self) -> None:
        magic = src("magic.c")
        for head in ("void spell_call_lightning(", "void spell_earthquake(",
                     "void spell_holy_word(", "void spell_dispel_breath(",
                     "void spell_gas_breath(", "void spell_blizzard("):
            self.assertIn("gone_after_blow( ch, room )", body(magic, head), head)
        for head in ("void spell_holy_word(", "void spell_dispel_breath(",
                     "void spell_gas_breath("):
            self.assertIn("still_in_room( vch_next, room )", body(magic, head), head)
        magic2 = src("magic2.c")
        mind = body(magic2, "void do_mindblast(")
        self.assertIn("gone_after_blow( ch, room )", mind)
        # A mobile the blow released is not written to (post-fix audit).
        self.assertIn("if ( !char_data_released( ch ) )\n\t\t WAIT_STATE", mind)
        meteor = body(magic2, "void spell_meteor_swarm(")
        self.assertIn("gone_after_blow( ch, struck_in )", meteor)
        self.assertIn("still_in_room( gch_next, struck_in )", meteor)
        fight = src("fight.c")
        crane = body(fight, "void do_crane_dance(")
        self.assertIn("gone_after_blow( ch, room )", crane)
        self.assertIn("if ( !char_data_released( ch ) )\n                WAIT_STATE", crane)
        self.assertIn("gone_after_blow( ch, was_in_room )", body(fight, "void do_shoot("))
        self.assertIn("bool still_in_room(", fight)

    def test_casting_and_devices_read_nothing_gone(self) -> None:
        magic = src("magic.c")
        cast = body(magic, "void do_cast(")
        self.assertIn("gone_after_blow( ch, cast_room )", cast)
        # The victim is found among those here before its master is read.
        self.assertLess(cast.index("if ( victim == vch )"), cast.index("victim->master != ch"))
        item = body(magic, "void obj_cast_spell(")
        self.assertIn("gone_after_blow( ch, cast_room )", item)
        self.assertNotIn("victim->in_room != NULL  /* victim survived */", item)
        obj = src("act_obj.c")
        zap = body(obj, "void do_zap(")
        self.assertIn("if ( obj == wand )", zap)
        self.assertIn("get_eq_char( ch, WEAR_HOLD ) != wand", zap)
        self.assertLess(zap.index("get_eq_char( ch, WEAR_HOLD ) != wand"),
                        zap.index("hyrule_after_zap( ch, victim, wand )"))
        after = zap[zap.index("hyrule_after_zap( ch, victim, wand )"):]
        self.assertIn("if ( gone_after_blow( ch, room )\n\t    ||   get_eq_char( ch, WEAR_HOLD ) != wand )", after)
        self.assertNotIn("if ( ch->in_room == NULL ) return;", zap)
        brandish = body(obj, "void do_brandish(")
        self.assertIn("get_eq_char( ch, WEAR_HOLD ) != staff", brandish)
        self.assertIn("gone_after_blow( ch, room )", brandish)

    def test_persistence_and_memory(self) -> None:
        corpses = src("corpses.c")
        self.assertIn("char owner[MAX_INPUT_LENGTH];", body(corpses, "void corpse_registry_moved("))
        path = body(corpses, "bool corpse_record_path(")
        self.assertIn("isalnum( (unsigned char) id[i] )", path)
        self.assertIn("isalpha( (unsigned char) owner[i] )", path)
        save = src("save.c")
        fobj = body(save, "void fread_obj(")
        self.assertIn("obj = create_object(pIndex,0);", fobj)
        self.assertIn("rgObjNest[iNest] = obj;", fobj[fobj.index("create_object(pIndex,0)"):])
        self.assertIn("&&  obj->pIndexData != NULL)", fobj)
        pet = body(save, "void fread_pet(")
        # The no-match fallback is reached: after the switch, not inside it.
        tail = pet[pet.index('KEYS( "ShD"'):]
        self.assertLess(tail.index("\n\t}\n"), tail.index('bug("Fread_pet: no match.",0);'))
        self.assertIn("snapshot_read_stash_objects( ch, fp )", body(save, "int snapshot_read_stash("))
        stash = body(save, "static bool snapshot_read_stash_objects(")
        self.assertIn("fread_aside_trap = &trap;", stash)
        self.assertIn("fread_aside_trap = aside_trap;", stash)
        handler = src("handler.c")
        for head in ("void affect_to_char(", "void affect_to_obj("):
            fn = body(handler, head)
            self.assertIn("paf_new->level          =  paf->level;", fn, head)
            self.assertIn("free_affect( paf_new );", fn, head)
        self.assertIn("moved[i] = NULL;", src("resurrect.c"))
        free = body(src("db.c"), "void free_char(")
        for want in ("remove_all_hates( ch );", "note_discard( ch );",
                     "free_mem( ch->gen_data, sizeof(*ch->gen_data) );"):
            self.assertIn(want, free)
        # A signal interrupting the poll retries the pass, never ends the
        # game: the poll (loop_poll_input since phase 2 of the CI speedup)
        # answers FALSE on EINTR and the loop goes round again.
        comm = src("comm.c")
        poll = body(comm, "static bool loop_poll_input(")
        self.assertRegex(poll, r"if \( errno == EINTR \)\s*return FALSE;")
        loop = body(comm, "void game_loop_unix(")
        self.assertRegex(loop, r"if \( !loop_poll_input\( control, &out_set \) \)\s*continue;")
        archive = body(save, "void player_archive_dormant(")
        # durable_dir_sync flushes the directory a path is in: each
        # directory is named by a "." inside it, the archive first.
        self.assertLess(archive.index('durable_dir_sync( PLAYER_ARCHIVE_DIR "." );'),
                        archive.index('durable_dir_sync( PLAYER_DIR "." );'))

    def test_login_lock_and_guard_limits(self) -> None:
        comm = src("comm.c")
        old = comm[comm.index("case CON_GET_OLD_PASSWORD:"):]
        self.assertLess(old.index("login_lock_remaining( d ) > 0"),
                        old.index("password_matches( argument, ch->pcdata->pwd )"))
        name = comm[comm.index("case CON_GET_NAME:"):]
        self.assertLess(name.index("login_lock_remaining( d ) > 0"),
                        name.index("check_parse_name( argument )"))
        guard = src("connguard.c")
        self.assertIn('"TOC_GUARD_TRUSTED_PENDING", GUARD_TRUSTED_PENDING', guard)
        self.assertIn("else if ( guard_mssp_free( d ) )", guard)
        self.assertIn("d->first_line_read", body(guard, "static bool guard_mssp_free("))


class GameplaySourceTests(unittest.TestCase):
    def test_protected_mobiles(self) -> None:
        protected = body(src("fight.c"), "bool is_protected_npc(")
        self.assertIn("is_unfindable_mob(victim)", protected)
        self.assertIn("dungeon_herald_mob(victim)", protected)
        move = src("act_move.c")
        bottle = move[move.index("if (obj->item_type == ITEM_SOUL_CONTAINER && obj->value[3] != 0)"):]
        bottle = bottle[:bottle.index("temp_ch = create_mobile( pMobIndex );")]
        for vnum in ("MOB_VNUM_TREASURE_GOBLIN", "MOB_VNUM_CARTOGRAPHER",
                     "MOB_VNUM_BLACK_MARKET", "MOB_VNUM_DUNGEON_HERALD"):
            self.assertIn(vnum, bottle)

    def test_farslay_and_steal(self) -> None:
        vengence = body(src("magic2.c"), "void spell_vengence(")
        self.assertLess(vengence.index("if ( IS_NPC(ch) )"), vengence.index("act(\"A strange mist"))
        obj = src("act_obj.c")
        recite = body(obj, "void do_recite(")
        self.assertIn("farslay_scroll && ( IS_NPC(ch) || IS_AFFECTED(ch, AFF_CHARM) )", recite)
        steal = body(obj, "void do_steal(")
        self.assertIn("IS_AFFECTED(ch, AFF_CHARM) || ( IS_NPC(ch) && IS_SET(ch->act, ACT_PET) )", steal)
        self.assertIn("IS_AFFECTED(victim, AFF_CHARM) || IS_SET(victim->act, ACT_PET)", steal)
        self.assertNotIn("!IS_NPC(ch) && ( chance <= 0", steal)

    def test_spells_ask_who_may_be_moved_or_struck(self) -> None:
        magic = src("magic.c")
        self.assertIn("!is_safe_spell( ch, vch, true )", body(magic, "void spell_call_lightning("))
        teleport = body(magic, "void spell_teleport(")
        self.assertIn("is_protected_npc( victim )", teleport)
        self.assertIn("dungeon_creature_kept( ch, victim,", teleport)

    def test_movement_bounce_guards_and_rank(self) -> None:
        enter = body(src("act_move.c"), "void do_enter(")
        self.assertIn("ch->fighting != NULL", enter)
        self.assertIn("bladestorm_holds( ch )", enter)
        self.assertIn("is_held( ch )", enter)
        self.assertLess(enter.index("release_mount( ch );"), enter.index("char_from_room( ch );"))
        oracle = src("oracle.c")
        pray = body(oracle, "void do_pray(")
        self.assertEqual(pray.count("release_mount("), 2)
        self.assertIn("victim_outranks( ch, victim )", body(oracle, "void do_oracle("))
        bounce = body(src("act_obj.c"), "void do_bounce(")
        for want in ("!dungeon_creature( victim )", "!dungeon_room( victim->in_room )",
                     "!IS_SET(victim->act, ACT_PET)",
                     "!IS_AFFECTED(victim, AFF_CHARM)", "!is_protected_npc( victim )",
                     "random_scatter_room( NULL )"):
            self.assertIn(want, bounce)
        self.assertNotIn("random_room_index( )", bounce)
        guard = body(src("special.c"), "bool spec_castle_guard_agg(")
        self.assertIn("!IS_AWAKE(mob)", guard)
        self.assertIn("mob->fighting != NULL", guard)
        self.assertIn("can_see( mob, victim )", guard)


@unittest.skipIf(SKIP is not None, SKIP or "")
class EngineLiveTests(unittest.TestCase):
    def test_a_page_longer_than_the_pager_buffer_arrives_whole(self) -> None:
        with BigHelpMud(clock="freeze") as mud:
            make(mud, "Zcorepager")
            with mud.connect(timeout=120) as c:
                login(c, "Zcorepager", PW)
                c.must("scroll 20", "Scroll set to 20 lines.")
                said = c.must("help zbigpage", BIG_PAGE_END, timeout=60)
                self.assertGreaterEqual(said.count("abcdefghij"), 1990)
                # Still answering.
                c.must("score", "Zcorepager")

    def test_an_emote_ending_in_a_dollar_keeps_it(self) -> None:
        with LiveMud(clock="freeze") as mud:
            make(mud, "Zcoredollar")
            with mud.connect(timeout=120) as c:
                login(c, "Zcoredollar", PW)
                said = c.must("emote counts the cost in $", "cost in $")
                self.assertRegex(said, r"counts the cost in \$")
                c.must("score", "Zcoredollar")

    def test_a_string_too_long_refuses_the_file_not_the_game(self) -> None:
        with LiveMud(clock="freeze") as mud:
            make(mud, "Zcorelong")
            make(mud, "Zcoreokay")
            path = mud.player_dir / "Zcorelong"
            text = path.read_text(encoding="latin-1")
            # A description past the largest block alloc_mem keeps.
            text = re.sub(r"(?m)^Desc .*?~\n", "", text, flags=re.S)
            end = text.index("\nEnd\n")
            text = text[:end] + "\nDesc " + ("z" * 40000) + "~" + text[end:]
            path.write_text(text, encoding="latin-1")
            with mud.connect(timeout=120) as c:
                c.expect("by what name", "name:")
                c.send("Zcorelong")
                said = c.expect("could not be read", "password", timeout=60)
                if said == "password":
                    c.send(PW)
                    c.expect("could not be read", timeout=60)
            # The game is still up: somebody else comes in.
            with mud.connect(timeout=120) as c:
                login(c, "Zcoreokay", PW)
                c.must("score", "Zcoreokay")

    def test_a_lockout_holds_at_an_open_password_prompt(self) -> None:
        with LiveMud(extra_env={"TOC_THROTTLE_LOOPBACK": "1"}) as mud:
            make(mud, "Zcorelock")
            with mud.connect(timeout=90) as waiting:
                waiting.expect("by what name", "name:", timeout=90)
                waiting.send("Zcorelock")
                waiting.expect("password", timeout=90)
                # Five wrong passwords from other connections lock the
                # address out while this one sits at its prompt.
                for _ in range(5):
                    with mud.connect(timeout=90) as c:
                        got = c.expect("by what name", "too many failed login", timeout=90)
                        if got == "too many failed login":
                            break
                        c.send("Zcorelock")
                        c.expect("password", timeout=90)
                        c.send("wrongpassword")
                        c.expect("wrong password", timeout=90)
                waiting.send(PW)
                said = waiting.expect("locked out", "mv>", timeout=90)
                self.assertEqual(said, "locked out", waiting.transcript[-400:])
                self.assertTrue(waiting.wait_closed())

    def test_a_players_address_holds_only_so_many_at_the_prompts(self) -> None:
        env = {"TOC_GUARD_LOOPBACK": "1", "TOC_GUARD_TRUSTED_PENDING": "3",
               "TOC_GUARD_STRIKES": "50", "TOC_GUARD_BURST": "50"}
        with LiveMud(extra_env=env) as mud:
            make(mud, "Zcoretrust")              # the address is a player's now
            held = [mud.connect(timeout=30) for _ in range(3)]
            try:
                for c in held:
                    c.expect("by what name", "name:")
                with mud.connect(timeout=30) as fourth:
                    got = fourth.expect("by what name", "waiting to log in", timeout=20)
                    self.assertEqual(got, "waiting to log in")
                    self.assertTrue(fourth.wait_closed())
            finally:
                for c in held:
                    c.close()
            # Once those go, the address is let in again.
            time.sleep(2)
            with mud.connect(timeout=30) as again:
                got = again.expect("by what name", "name:", "waiting to log in", timeout=20)
                self.assertNotEqual(got, "waiting to log in")

    def test_only_so_many_mssp_polls_are_free(self) -> None:
        env = {"TOC_GUARD_LOOPBACK": "1", "TOC_GUARD_STRIKES": "3",
               "TOC_GUARD_MSSP_FREE": "2", "TOC_GUARD_BURST": "50"}
        with LiveMud(extra_env=env) as mud:
            # The harness's wait for the port is strike 1, two polls are
            # free, the next two are strikes 2 and 3: paused. A fifth probe
            # may be refused already -- a server serving input between
            # pulses (TOC_TEST_FAST_INPUT) has read the fourth one's close
            # before the fifth connects -- or greeted, by a slower one.
            greeted = 0
            for _ in range(5):
                with mud.connect(timeout=30) as probe:
                    try:
                        got = probe.expect("by what name", "name:", timeout=20)
                    except AssertionError as refused:
                        self.assertIn("hung up", str(refused))
                        break
                    greeted += 1
                    self.assertIn(got, ("by what name", "name:"))
                    probe.send_raw(bytes([IAC, DO, TELOPT_MSSP]))
                    probe.drain(1.0)
            self.assertGreaterEqual(greeted, 4, "every probe before the pause is greeted")
            self.assertTrue(wait_for_log(mud, "Connection guard: 127.0.0.1 paused"),
                            "past its free polls, an MSSP poll is a strike")
            log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1")
        self.assertIn("closed without a word (strike 1 of 3", log)


@unittest.skipIf(SKIP is not None, SKIP or "")
class GameplayLiveTests(unittest.TestCase):
    def test_a_wand_is_not_zapped_at_itself(self) -> None:
        with LiveMud(clock="freeze") as mud:
            make(mud, "Zcorewand", Levl=70)
            with mud.connect(timeout=120) as c:
                login(c, "Zcorewand", PW)
                c.must("load obj 3044", "You create")
                c.must("hold wand", "You hold")
                c.must("zap wand", "You cannot zap a wand with itself.")
                self.assertIn("wand", c.sync("equipment").lower())


if __name__ == "__main__":
    unittest.main()
