"""Fixes from the review of the new abilities, phase 1 (2026-12-01).

Each finding has a source check and, where a world can show it, a live
one: a save mid-hamstring left a hold nothing could take off; Guardian
Angel, Renewal and Aegis on any mobile, Ganon among them; Headsman's Blow
paid back its lag for a foe that only fled; a silenced dominion ward; a
dry mana ward that never fell; Provoke past the PK rules; Corpse Burst on
bystanders and outside the loot accounting; monks and necromancers in a
clerk's guild; cooldowns read from a file without a bound; a new
character's AbilVer mark not saved; Char.Affects re-sent every prompt
while a cooldown ran; and two help pages. Synthetic Z characters in
disposable worlds (the agents' notes, "New Abilities: Round Effects,
Silence, Cooldowns, The Launch Grant").
"""
from __future__ import annotations

import json
import re
import time
import unittest
from pathlib import Path

from live_mud import (IAC, DO, TELOPT_GMCP, LiveMud, advance_until, create_character,
                      login, patch_player_file, skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
SKIP = skip_reason()
PW = "Zrevfix12"
GALLERY = 32701         # fixture world: the sparring gallery (exit south)
ARENA = 32711           # fixture world: the duelling ring (ROOM_ARENA)
GUARD = 32700           # the sparring guard
HEDGE_MAGE = 32702      # a level 2 spec_cast_mage
MOBLIN = 30226          # a Hyrule native
CLERK_ROOM = 2498       # Mel, the guild secretary (spec_guild_clerk)
AFF2_HOLD = 4           # bit C


def src(name: str) -> str:
    return (SRC / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start)]


def area(name: str) -> str:
    return (ROOT / "area" / name).read_text(encoding="latin-1")


def help_entry(text: str, keyword: str) -> str:
    start = text.index("\n0 %s~\n" % keyword)
    return text[start:text.index("\n~\n", start + 4)]


class SourceTests(unittest.TestCase):
    def test_1_round_bits_are_not_saved_and_a_bare_hold_holds_nothing(self) -> None:
        rounds = src("abilities_round.c")
        self.assertIn("is_affected( ch, gsn_hamstring )", body(rounds, "bool is_held("))
        repair = body(rounds, "void hold_repair_at_load(")
        self.assertIn("REMOVE_BIT( ch->affected_by2, AFF2_HOLD )", repair)
        handler = body(src("handler.c"), "void affect_bits_for_save(")
        self.assertIn("affect_is_unsaved( paf )", handler)
        self.assertIn("paf->rounds > 0", body(src("handler.c"), "bool affect_is_unsaved("))
        self.assertIn("granted_affect_bits( ch, true,", handler)
        self.assertIn("ch->pIndexData->affected_by", handler)
        save = src("save.c")
        fwrite_char = body(save, "void fwrite_char(")
        self.assertIn("affect_bits_for_save( ch, &afby, &afby2 );", fwrite_char)
        self.assertNotIn('"AfBy2 %d\\n",    ch->affected_by2', fwrite_char)
        fwrite_pet = body(save, "void fwrite_pet(")
        self.assertIn("affect_bits_for_save( pet, &afby, &afby2 );", fwrite_pet)
        self.assertIn("amod[STAT_DEX] -= paf->modifier", fwrite_pet)
        load = body(save, "bool load_char_obj(")
        self.assertIn("hold_repair_at_load( ch );", load)
        self.assertIn("hold_repair_at_load( ch->pet );", load)

    def test_2_the_angel_renewal_and_aegis_refuse_hyrule_and_strange_mobiles(self) -> None:
        rounds = src("abilities_round.c")
        may = body(rounds, "static bool angel_may_watch(")
        self.assertIn("hyrule_native( victim )", may)
        self.assertIn("!IS_NPC(victim->master)", may)
        self.assertIn("angel_may_watch( victim )", body(rounds, "bool guardian_angel_save("))
        refused = body(rounds, "static bool ability_target_refused(")
        self.assertIn("hyrule_native( victim )", refused)
        self.assertIn("is_same_group( ch, victim )", refused)
        for sn in ("gsn_renewal", "gsn_aegis", "gsn_guardian_angel"):
            self.assertIn(sn, refused)
        self.assertIn("ability_target_refused( ch, sn, victim )",
                      body(rounds, "bool ability_spell_refuses("))
        for spell in ("void spell_renewal(", "void spell_aegis(", "void spell_guardian_angel("):
            self.assertIn("ability_target_refused( ch, sn, victim )", body(rounds, spell), spell)

    def test_3_headsman_pays_back_only_for_a_kill(self) -> None:
        rounds = src("abilities_round.c")
        head = body(rounds, "void do_headsman(")
        self.assertNotIn("gone_after_blow", head)
        self.assertIn("blow_killed( victim, deaths )", head)
        killed = body(rounds, "static bool blow_killed(")
        self.assertLess(killed.index("char_data_released( victim )"), killed.index("victim->position"))
        self.assertIn("POS_DEAD", killed)
        self.assertIn("session_deaths != deaths_before", killed)

    def test_4_a_silenced_dominion_ward_raises_nothing(self) -> None:
        ward = body(src("special.c"), "bool spec_dominion_ward(")
        self.assertLess(ward.index("is_silenced( mob )"), ward.index("spell_fun"))

    def test_5_a_dry_mana_ward_falls(self) -> None:
        rounds = src("abilities_round.c")
        absorb = body(rounds, "int ability_absorb(")
        self.assertLess(absorb.index("mana_ward_dry( victim );"), absorb.index("if ( dam <= 0 )"))
        dry = body(rounds, "static void mana_ward_dry(")
        self.assertIn("victim->mana < 2", dry)
        self.assertIn("Your mana ward collapses", dry)

    def test_6_provoke_keeps_the_pk_rules(self) -> None:
        rounds = src("abilities_round.c")
        provoke = body(rounds, "void do_provoke(")
        self.assertIn("owned_by_another( ch, vch ) && is_safe( ch, vch )", provoke)
        self.assertIn("check_killer( ch, vch );", provoke)
        owned = body(rounds, "static bool owned_by_another(")
        self.assertIn("!is_same_group( vch->master, ch )", owned)

    def test_7_corpse_burst_hits_foes_only_and_counts_the_loot(self) -> None:
        burst = body(src("abilities_round.c"), "void spell_corpse_burst(")
        self.assertNotIn("IS_NPC(vch) || vch->fighting == ch", burst)
        self.assertIn("is_same_group( vch->fighting, ch )", burst)
        self.assertIn("progress_loot_from( ch, corpse, obj );", burst)
        obj = src("act_obj.c")
        self.assertIn("progress_loot( ch, top, obj, copper );",
                      body(obj, "void progress_loot_from("))
        self.assertIn("progress_loot_from( ch, container, obj );", body(obj, "void get_obj("))

    def test_8_monks_and_necromancers_keep_their_own_guild(self) -> None:
        clerk = body(src("special.c"), "bool spec_guild_clerk(")
        # After JOIN SWITCH, which says its own rule; before any join.
        self.assertLess(clerk.index('"switch"'),
                        clerk.index("ch->class == CLASS_MONK || ch->class == CLASS_NECRO"))
        self.assertLess(clerk.index("ch->class == CLASS_MONK || ch->class == CLASS_NECRO"),
                        clerk.index("guild = guild_lookup(arg);"))
        own = body(src("abilities.c"), "void own_guild_login(")
        self.assertIn("ch->level < 6", own)
        self.assertIn("log_string( buf );", own)
        comm = src("comm.c")
        self.assertLess(comm.index("own_guild_login( ch );"),
                        comm.index("abilities_launch_login( ch, is_new_character );"))

    def test_9_cooldowns_are_held_to_their_length(self) -> None:
        rounds = src("abilities_round.c")
        clamp = body(rounds, "time_t cooldown_ready_clamped(")
        self.assertIn("ability_cooldown_seconds( sn )", clamp)
        self.assertIn("return current_time + length;", clamp)
        self.assertNotIn("(int) ( ch->pcdata->cooldown[i].ready - current_time )",
                         body(rounds, "int cooldown_left("))
        self.assertIn("cooldown_ready_clamped( sn, ready )", body(rounds, "void cooldown_set_ready("))
        save = src("save.c")
        cool = save[save.index('if ( !str_cmp( word, "Cool" ) )'):]
        self.assertIn("cooldown_ready_clamped( cool_sn,", cool[:900])

    def test_10_a_new_characters_mark_is_saved_at_once(self) -> None:
        launch = body(src("abilities.c"), "void abilities_launch_login(")
        marked = launch[launch.index("if ( new_character || ch->level >= LEVEL_IMMORTAL )"):]
        marked = marked[:marked.index("return;")]
        self.assertIn("save_char_obj( ch );", marked)
        self.assertNotIn("if ( !new_character )", marked)

    def test_11_char_affects_is_hashed_without_the_countdown(self) -> None:
        gmcp = body(src("gmcp.c"), "void gmcp_send_affects(")
        tail = gmcp[gmcp.index('",\\"cooldowns\\":["'):]
        self.assertIn('",\\"ready\\":%ld}"', tail)
        self.assertIn("hash = gmcp_room_hash( json );", tail)
        self.assertIn('telnet_send_gmcp( d, "Char.Affects", sent );', tail)
        # The seconds go only into what is sent, never into what is hashed.
        self.assertNotIn('toc_strlcat( json, number', tail[tail.index('\\"seconds\\"'):])
        xml = (ROOT / "mudlet" / "package" / "TimesOfChaos.xml").read_text(encoding="utf-8")
        self.assertNotIn("cooldownsAt", xml)
        pin = xml[xml.index("function tocMudlet.pinCooldowns("):]
        pin = pin[:pin.index("\nend\n")]
        self.assertIn("if not tocMudlet.cooldownDeadlines[key] then", pin)
        self.assertIn('register("gmcp.Char.Affects", function() tocMudlet.onAffects(true) end)', xml)
        refresh = xml[xml.index("function tocMudlet.refresh()"):]
        refresh = refresh[:refresh.index("\nend\n")]
        self.assertIn("tocMudlet.onAffects()", refresh)
        version = re.search(r'TOC_MUDLET_PACKAGE_VERSION "([\d.]+)"', src("gmcp.c")).group(1)
        # At least the package that brought this (1.5.20); later packages
        # keep it. The game and the package must agree on the number.
        self.assertGreaterEqual(tuple(map(int, version.split("."))), (1, 5, 20))
        self.assertIn('tocMudlet.version = "%s"' % version, xml)

    def test_12_the_help_says_what_the_angel_and_the_hamstring_do_not(self) -> None:
        angel = re.sub(r"\s+", " ", help_entry(area("spells.are"), "'GUARDIAN ANGEL'"))
        self.assertIn("first ordinary blow", angel)
        for word in ("death trap", "Farslayer", "death ray", "fatality"):
            self.assertIn(word, angel)
        ham = re.sub(r"\s+", " ", help_entry(area("skills.are"), "HAMSTRING"))
        self.assertIn("RECALL still works", ham)


# ---------------------------------------------------------------------------

def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def full_output(mud) -> str:
    return (mud.root / "server-output.log").read_bytes().decode("latin-1", "replace")


def file_text(mud, name: str) -> str:
    return (mud.player_dir / name).read_text(encoding="latin-1")


def afby2(mud, name: str) -> int:
    m = re.search(r"^AfBy2 (-?\d+)$", file_text(mud, name), re.M)
    return int(m.group(1)) if m else 0


def add_lines(mud, name: str, *lines: str) -> None:
    path = mud.player_dir / name
    text = path.read_text(encoding="latin-1")
    at = text.index("\nEnd\n")
    path.write_text(text[:at] + "".join("\n" + line for line in lines) + text[at:],
                    encoding="latin-1")


def pools(text: str) -> tuple[int, int]:
    found = re.findall(r"<(\d+)hp (\d+)m", text)
    assert found, text[-300:]
    hp, mana = found[-1]
    return int(hp), int(mana)


def until(client, command: str, wanted: tuple, tries: int = 8) -> str:
    said = ""
    for _ in range(tries):
        said = client.sync(command)
        if any(w in said for w in wanted):
            return said
    raise AssertionError("%r never answered %r:\n%s" % (command, wanted, said[-1500:]))


def affects_payloads(client) -> list:
    return [json.loads(b.decode("latin-1").split(" ", 1)[1])
            for b in client.subnegotiations(TELOPT_GMCP)
            if b.decode("latin-1").startswith("Char.Affects ")]


@unittest.skipIf(SKIP is not None, SKIP or "")
class CombatFixTests(unittest.TestCase):
    def test_hold_angel_mana_ward_and_corpse_burst(self) -> None:
        # A frozen test clock: no round or tick but the ones advance() runs,
        # so the hamstring outlasts the setup and a corpse cannot rot.
        with LiveMud(fixtures=True, clock="freeze") as mud:
            make(mud, "Zrfstaff", Levl=70, Room=ARENA)
            make(mud, "Zrfthief", Cla=2, Gui=2, Levl=50, Room=ARENA, Wimpy=0)
            make(mud, "Zrfmage", Cla=0, Gui=0, Levl=40, Room=ARENA, Wimpy=0)
            make(mud, "Zrfcler", Cla=1, Gui=1, Levl=55, Room=GALLERY, Wimpy=0)
            make(mud, "Zrfwiz", Cla=0, Gui=0, Levl=50, Room=GALLERY, Wimpy=0)
            make(mud, "Zrfnec", Cla=5, Gui=5, Levl=55, Room=GALLERY, Wimpy=0)
            with mud.connect(timeout=120) as st:
                login(st, "Zrfstaff", PW)
                with mud.connect(timeout=120) as t, mud.connect(timeout=120) as m:
                    login(t, "Zrfthief", PW)
                    login(m, "Zrfmage", PW)
                    for n in ("zrfthief", "zrfmage"):
                        st.must(f"set skill {n} all 100", "skills set to 100")
                        st.sync(f"set char {n} hp 4000")
                        st.sync(f"restore {n}")
                    st.must("load obj 3701", "You create")
                    st.must("give dagger zrfthief", "You give")
                    t.must("wield dagger", "You wield")

                    # (1) Saved mid-hamstring: the file keeps no hold.
                    until(t, "hamstring zrfmage", ("cut Zrfmage's hamstring",))
                    st.sync("peace")
                    self.assertRegex(m.sync("affects"), r"Hamstring: cannot flee")
                    m.sync("save")
                    self.assertEqual(afby2(mud, "Zrfmage") & AFF2_HOLD, 0,
                                     file_text(mud, "Zrfmage"))
                    m.send("quit")
                    self.assertTrue(m.wait_closed())
                    self.assertEqual(afby2(mud, "Zrfmage") & AFF2_HOLD, 0)
                    self.assertNotIn("AffD 'hamstring'", file_text(mud, "Zrfmage"))
                    t.send("quit")
                    self.assertTrue(t.wait_closed())

                # A file written before the fix: a stray hold, no hamstring.
                patch_player_file(mud, "Zrfmage", AfBy2=afby2(mud, "Zrfmage") | AFF2_HOLD,
                                  Room=GALLERY)
                st.sync(f"goto {GALLERY}")
                st.must(f"load mob {GUARD}", "You create")
                st.sync("set mob sparring hp 60000")
                st.sync("restore sparring")
                with mud.connect(timeout=120) as m:
                    login(m, "Zrfmage", PW)
                    m.sync("look")
                    self.assertIn("Zrfmage had a hold with no hamstring; cleared.",
                                  full_output(mud))
                    self.assertNotRegex(st.sync("stat char zrfmage"),
                                        r"Affected by2?:[^\n]*\bhold\b")
                    fled = ""
                    tries = []
                    # Every skill at 100 includes DESPAIR, which sends the
                    # guard running and leaves nothing to flee from (CI).
                    st.sync("set skill zrfmage despair 0")
                    for _ in range(12):
                        # Back in the guard's room and the guard there: a
                        # flee that worked leaves the mage next door, and on
                        # a loaded machine the next KILL found nobody (CI,
                        # 2026-12-01).
                        st.sync(f"transfer zrfmage {GALLERY}")
                        if "aren't here" in st.sync("stat mob sparring"):
                            st.sync(f"load mob {GUARD}")
                        attacked = m.sync("kill guard")
                        fled = m.sync("flee")
                        tries.append((attacked[-160:], fled[-160:]))
                        self.assertNotIn("hamstrung leg", fled)
                        # A flee that fails its roll (PANIC) was still a
                        # flee the hold no longer refuses -- the point here.
                        if "You flee from combat" in fled or "couldn't escape" in fled:
                            break
                    self.assertTrue("You flee from combat" in fled or "couldn't escape" in fled,
                                    tries)
                    st.sync("peace")
                    m.send("quit")
                    self.assertTrue(m.wait_closed())
                self.assertEqual(afby2(mud, "Zrfmage") & AFF2_HOLD, 0)

                with mud.connect(timeout=120) as cl, mud.connect(timeout=120) as wz, \
                        mud.connect(timeout=120) as ne:
                    login(cl, "Zrfcler", PW)
                    login(wz, "Zrfwiz", PW)
                    login(ne, "Zrfnec", PW)
                    for n in ("zrfcler", "zrfwiz", "zrfnec"):
                        st.must(f"set skill {n} all 100", "skills set to 100")
                        st.sync(f"set char {n} hp 4000")
                        st.sync(f"set char {n} mana 4000")
                        st.sync(f"restore {n}")
                    st.must("set skill zrfcler 'guardian angel' 100", "skill set to 100")
                    st.must("set skill zrfnec 'corpse burst' 100", "skill set to 100")

                    # (2) No angel over a stranger's mobile, nothing for Hyrule's own.
                    _, before = pools(cl.sync("look"))
                    said = cl.sync("cast 'guardian angel' guard")
                    self.assertIn("No angel will watch over", said)
                    self.assertEqual(pools(cl.sync("look"))[1], before, "the refusal cost mana")
                    st.must(f"load mob {MOBLIN}", "You create")
                    for spell in ("renewal", "aegis", "'guardian angel'"):
                        self.assertIn("answers to Hyrule; the spell will not take hold",
                                      cl.sync(f"cast {spell} moblin"), spell)
                    st.sync("slay moblin")
                    st.sync("peace")
                    # Refused, it started no cooldown: a player may still have one.
                    until(cl, "cast 'guardian angel' zrfwiz", ("guardian angel watches over",))

                    # (5) A mana ward with no mana behind it falls at the first blow.
                    until(wz, "cast 'mana ward'", ("humming ward",))
                    for skill in ("parry", "dodge", "'shield block'"):
                        st.sync(f"set skill zrfwiz {skill} 0")
                    st.sync("set char zrfwiz mana 1")
                    st.sync("restore zrfwiz")
                    self.assertLessEqual(pools(wz.sync("look"))[1], 1)
                    self.assertIn("takes half of each blow from your mana", wz.sync("affects"))
                    mark = len(wz.transcript)
                    wz.send("kill guard")
                    advance_until(st, wz, "Your mana ward collapses as your mana runs dry.",
                                  limit=30, since=mark)
                    st.sync("peace")
                    self.assertNotIn("mana ward", wz.sync("affects").lower())

                    # (7) Corpse Burst: the necromancer's foe, not a bystander;
                    # and what the corpse held is the kill's loot.
                    ne.sync("kill guard")
                    st.must(f"load mob {HEDGE_MAGE}", "You create")
                    st.must("load obj 3702", "You create")
                    st.sync("give sword hedge")
                    st.sync("slay hedge")
                    st.must(f"load mob {HEDGE_MAGE}", "You create")
                    stat = st.sync("stat mob hedge")
                    hp_before = re.search(r"Hp: (\d+)/(\d+)", stat).groups()
                    # A corpse is there to burst, fresh: no tick has run.
                    self.assertIn("corpse of a hedge mage", ne.sync("look"))
                    until(ne, "cast 'corpse burst'", ("bursts in a spray",))
                    ne.drain(1.0)
                    self.assertIn("corpse burst", ne.transcript[-3000:])
                    stat = st.sync("stat mob hedge")
                    self.assertEqual(re.search(r"Hp: (\d+)/(\d+)", stat).groups(), hp_before, stat)
                    self.assertRegex(stat, r"Fighting: \(?none\)?")
                    progress = mud.root / "log" / "progress.tsv"
                    rows = []
                    for _ in range(20):
                        if progress.exists():
                            rows = [line.split("\t") for line in
                                    progress.read_text(encoding="latin-1").splitlines()]
                            rows = [r for r in rows if len(r) > 13 and r[1] == "loot"
                                    and r[12] == "obj" and r[13] == "3702"]
                            if rows:
                                break
                        time.sleep(0.25)
                    self.assertTrue(rows, "the burst corpse's sword was no loot row")
                    st.sync("peace")


@unittest.skipIf(SKIP is not None, SKIP or "")
class LoginFixTests(unittest.TestCase):
    def test_guilds_cooldowns_the_mark_and_gmcp(self) -> None:
        with LiveMud() as mud:
            # (8) A level 4 monk at the clerk; a level 10 monk and a level 5
            # necromancer placed in the mages' guild before the fix.
            make(mud, "Zrfmonk", Cla=4, Gui=11, Levl=4, Room=CLERK_ROOM)
            make(mud, "Zrfmonkb", Cla=4, Gui=0, Levl=10, Room=4207)
            make(mud, "Zrfnecl", Cla=5, Gui=0, Levl=5, Room=4207)
            make(mud, "Zrfwar", Cla=3, Gui=3, Levl=55, Room=4207)
            now = int(time.time())
            add_lines(mud, "Zrfwar", f"Cool {now + 100000} 'bulwark'",
                      f"Cool {now + 100} 'provoke'", f"Cool {now + 500} 'war cry'")

            with mud.connect(timeout=120) as c:
                login(c, "Zrfmonk", PW)
                said = c.sync("join mage")
                self.assertIn("A monk joins no guild here", said)
                self.assertIn("A monk joins no guild here", c.sync("join"))
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertRegex(file_text(mud, "Zrfmonk"), r"\nGui  ?11\n")
            for name in ("Zrfmonkb", "Zrfnecl"):
                with mud.connect(timeout=120) as c:
                    login(c, name, PW)
                    c.sync("look")
                    c.send("quit")
                    self.assertTrue(c.wait_closed())
            self.assertRegex(file_text(mud, "Zrfmonkb"), r"\nGui  ?4\n")
            self.assertIn("Guild: Zrfmonkb, a level 10 monk, moved from the mage guild",
                          full_output(mud))
            # Below level 6 update.c gives the guild; nothing is touched.
            self.assertRegex(file_text(mud, "Zrfnecl"), r"\nGui  ?0\n")

            # (9) and (11): a cooldown from the file is held to its length,
            # one with no cooldown is dropped, and Char.Affects is not sent
            # again while the countdown runs.
            with mud.connect(timeout=120) as w:
                w.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
                login(w, "Zrfwar", PW)
                cd = w.sync("cooldowns")
                found = re.search(r"Bulwark\s+ready in (?:(\d+)m )?(\d+)s", cd)
                self.assertIsNotNone(found, cd)
                self.assertLessEqual(int(found.group(1) or 0) * 60 + int(found.group(2)), 90, cd)
                self.assertNotIn("Provoke", cd)
                self.assertRegex(cd, r"War Cry\s+ready in \d+m \d\ds")
                w.drain(1.0)
                payloads = affects_payloads(w)
                self.assertTrue(payloads, "no Char.Affects was sent")
                names = sorted(c["name"] for c in payloads[-1]["cooldowns"])
                self.assertEqual(names, ["bulwark", "war cry"], payloads[-1])
                for entry in payloads[-1]["cooldowns"]:
                    self.assertGreater(entry["ready"], now)
                    self.assertLessEqual(entry["ready"], int(time.time()) + 600)
                    self.assertGreater(entry["seconds"], 0)
                sent = len(payloads)
                for _ in range(4):
                    w.sync("look")
                    w.drain(1.2)
                self.assertEqual(len(affects_payloads(w)), sent,
                                 "Char.Affects went again with only the countdown changed")
                w.send("quit")
                self.assertTrue(w.wait_closed())
            text = file_text(mud, "Zrfwar")
            ready = int(re.search(r"^Cool (\d+) 'bulwark'$", text, re.M).group(1))
            self.assertLessEqual(ready, int(time.time()) + 90)
            self.assertNotIn("'provoke'", re.sub(r"^Sk .*$", "", text, flags=re.M))

            # (10) A new character's mark is on the disk before any quit.
            with mud.connect(timeout=120) as c:
                create_character(c, "Zrfnewbie", PW)
                c.sync("look")
                self.assertRegex(file_text(mud, "Zrfnewbie"), r"\nAbilVer \d+\n")
                c.send("quit")
                self.assertTrue(c.wait_closed())


if __name__ == "__main__":
    unittest.main()
