"""The new abilities, stage 3b (owner, 2026-12-01): Vesper, trickery, pranks.

Vesper the illusionist (mob 2410, the Dark Alley) sells the TRICKERY group
to any guild -- ventriloquate, and now lure, disguise and smoke cloud --
practises its spells and keeps a prank shop. Ventriloquate gained its
safeguards. The release is version 3 of the launch grant (the agents'
notes, "Stage 3b: Vesper, Trickery, Pranks"). Synthetic Z characters in
disposable worlds.
"""
from __future__ import annotations

import re
import sys
import time
import unittest
from pathlib import Path

from live_mud import LiveMud, freeze_clock, login, patch_player_file, skip_reason
from test_new_abilities_phase1 import body, make, skill_rows, src, until, PW, GALLERY

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "webadmin"))
import help_index  # noqa: E402

SKIP = skip_reason()
VESPER = 2410
VESPER_ROOM = 2505      # the Dark Alley
FLOOR = 32700           # fixture world: south of the gallery
GUARD = 32700           # the sparring guard: never starts a fight
RAT = 32705             # fixture: an alley rat that can wander (3a has 32704)
MOBLIN = 30226          # a Hyrule native
GOBLIN = 29941          # the treasure goblin
PELLET, WHISTLE, MUSTACHE, WIG, GLASSES, CHICKEN, CUSHION, POWDER, BUZZER = range(2404, 2413)

NEW = {
    "lure": [10, 12, 8, 15, 62, 62],
    "disguise": [15, 18, 12, 20, 62, 62],
    "smoke cloud": [20, 22, 16, 25, 62, 62],
}
DISGUISES = ("a hooded stranger", "a man in a fake mustache", "a man in thick glasses",
             "a stooped old man", "a man in a tall feathered hat", "a woman in a crooked wig",
             "a woman in a wide-brimmed hat", "a veiled lady", "a stooped old woman",
             "a masked figure", "a figure in a grey cloak")
HIDDEN_LIBC = ("strtok_r", "strsep", "strdup", "strndup", "strcasecmp", "strncasecmp",
               "strtok(", "index(", "bzero", "snprintf_s")


def trick() -> str:
    return src("abilities_trick.c")


def guildmaster_rows() -> dict:
    """vnum -> (teach list, gain list) from guildmaster_table."""
    const = re.sub(r"/\*.*?\*/", " ", src("const.c"), flags=re.S)
    start = const.index("guildmaster_table")
    rows = {}
    for m in re.finditer(r"\{\s*(\d+),\s*(CLASS_\w+),\s*(GUILD_\w+),\s*\{([^}]*)\},\s*\{([^}]*)\}",
                         const[start:]):
        rows[int(m.group(1))] = (re.findall(r'"([^"]+)"', m.group(4)),
                                 re.findall(r'"([^"]+)"', m.group(5)))
    return rows


def groups() -> dict:
    const = re.sub(r"/\*.*?\*/", " ", src("const.c"), flags=re.S)
    start = const.index("group_table     [MAX_GROUP]")
    table = const[start:const.index("\n};", start)]
    return {m.group(1): ([int(x) for x in m.group(2).split(",")], re.findall(r'"([^"]+)"', m.group(3)))
            for m in re.finditer(r'\{\s*"([^"]+)",\s*\{([^}]*)\},\s*\{([^}]*)\}', table)}


class SourceTests(unittest.TestCase):
    def test_the_spells_their_levels_slots_and_lag(self) -> None:
        rows = skill_rows()
        for name, levels in NEW.items():
            with self.subTest(name=name):
                self.assertEqual(rows[name]["levels"], levels)
                self.assertEqual(rows[name]["fun"], "spell_" + name.replace(" ", "_"))
                self.assertEqual(rows[name]["beats"], 12)       # normal lag
                for c, lv in enumerate(levels):
                    self.assertEqual(rows[name]["ratings"][c] > 0, lv < 62, (name, c))
        self.assertEqual(sorted(rows[n]["slot"] for n in NEW), [608, 609, 610])
        for name in ("sneezing", "pranks"):
            self.assertEqual(rows[name]["levels"], [72] * 6)
        self.assertIn("&gsn_ventriloquate,     SLOT(41)", src("const.c"))
        merc = src("merc.h")
        self.assertGreaterEqual(int(re.search(r"#define MAX_SKILL\s+(\d+)", merc).group(1)),
                                len(rows) + 1)
        self.assertGreaterEqual(int(re.search(r"#define MAX_GROUP\s+(\d+)", merc).group(1)),
                                len(groups()) + 1)

    def test_vesper_sells_trickery_and_dawn_no_longer_does(self) -> None:
        g = groups()
        self.assertEqual(g["trickery"][1], ["ventriloquate", "lure", "disguise", "smoke cloud"])
        self.assertEqual(g["smokecraft"], ([-1, -1, 1, -1, -1, -1], ["smoke cloud"]))
        gms = guildmaster_rows()
        self.assertEqual(gms[VESPER], (["ventriloquate", "lure", "disguise", "smoke cloud"], ["trickery"]))
        self.assertIn("2410,          CLASS_ANY,      GUILD_ANY,", src("const.c"))
        self.assertNotIn("trickery", gms[40][1])
        self.assertNotIn("ventriloquate", gms[40][0])
        self.assertIn("smokecraft", gms[52][1])
        self.assertIn("smoke cloud", gms[52][0])
        self.assertEqual([vnum for vnum, (_, gains) in gms.items() if "trickery" in gains], [VESPER])

    def test_vesper_in_the_dark_alley_with_a_prank_shop(self) -> None:
        for name in ("dresden.are", "dresden_halloween.are", "dresden_xmas.are"):
            with self.subTest(area=name):
                text = (ROOT / "area" / name).read_text(encoding="latin-1")
                self.assertIn("\n#2410\nvesper illusionist masked trainer~\n", text)
                self.assertRegex(text, r"\nABJKV DF 0 S\n36 0")
                self.assertIn("M 0 2410  1  2505 ", text)
                for vnum in range(PELLET, BUZZER + 1):
                    self.assertIn("G 1 %d -1" % vnum, text)
                self.assertRegex(text, r"\n 2410\s+0\s+0\s+0\s+0\s+0\s+110 100")
        walkto = (ROOT / "area" / "walkto.dat").read_text(encoding="latin-1")
        line = [l for l in walkto.splitlines() if l.startswith("trainer\t2505\tVesper")]
        self.assertEqual(len(line), 1)
        self.assertIn("vesper illusionist", line[0])
        self.assertIn('"Vesper the illusionist (City of Dresden)"',
                      (ROOT / "webadmin" / "directions.json").read_text(encoding="utf-8"))

    def test_the_hooks(self) -> None:
        self.assertIn("trick_spell_refuses( ch, sn )", body(src("abilities_round.c"), "bool ability_spell_refuses("))
        table = body(src("abilities_round.c"), "} ability_cooldowns[] =")
        self.assertRegex(table, r"&gsn_lure,\s+15 \}")
        self.assertRegex(table, r"&gsn_disguise,\s+300 \}")
        self.assertRegex(table, r"&gsn_prank,\s+30 \}")
        handler = src("handler.c")
        self.assertIn("trick_left_room( ch );", body(handler, "void char_from_room("))
        self.assertIn("trick_entered_room( ch );", body(handler, "void char_to_room("))
        fight = src("fight.c")
        setf = body(fight, "void set_fighting(")
        self.assertIn("trick_fight_started( ch );", setf)
        self.assertIn("trick_fight_started( victim );", setf)
        # Smoke picks the flee door (a dungeon room does too since d9a21d0f6):
        # the condition may grow, the choice may not change.
        self.assertRegex(body(fight, "void do_flee("),
                         r"smoke_fills\( was_in \)[^;?]*\?\s*smoke_flee_door\( ch, was_in \)"
                         r"\s*:\s*number_door\( \)")
        violence = body(fight, "void violence_update( void )")
        self.assertLess(violence.index("round_effects_pulse( );"), violence.index("smoke_rooms_pulse( );"))
        self.assertIn("lure_whistle_zap( ch, wand, argument )", body(src("act_obj.c"), "void do_zap("))
        move = src("act_move.c")
        self.assertIn("whoopee_sat( ch );", body(move, "void do_sit ("))
        self.assertIn("whoopee_sat( ch );", body(move, "void do_rest("))
        self.assertIn("&gsn_smoke_cloud,       &gsn_sneezing,", src("abilities_hero.c"))
        info = src("act_info.c")
        self.assertIn("disguise_seen( victim, ch )", body(info, "void show_char_to_char_0("))
        self.assertIn("disguise_seen( victim, ch )", body(info, "void show_char_to_char_1("))
        self.assertNotIn("spell_ventriloquate", src("magic.c").replace(
            "/* spell_ventriloquate is in abilities_trick.c", ""))
        self.assertIn('"squeak",       DAM_BASH', src("const.c"))

    def test_the_safeguards(self) -> None:
        text = trick()
        vent = body(text, "static CHAR_DATA *ventriloquate_speaker(")
        self.assertIn("get_char_room( ch, who )", vent)
        self.assertIn("staff_body( speaker )", vent)
        self.assertIn("IS_SET(ch->comm, COMM_MUTE)", vent)
        self.assertIn("lure_scorned( rch )", body(text, "static bool lure_may_come("))
        self.assertIn("hyrule_named_or_boss( rch )", body(text, "static bool lure_scorned("))
        self.assertIn("is_treasure_goblin( rch )", body(text, "static bool lure_scorned("))
        self.assertIn("!IS_SET(rch->act, ACT_SENTINEL)", body(text, "static bool lure_may_come("))
        seen = body(text, "const char *disguise_seen(")
        self.assertIn("staff_body( looker )", seen)
        self.assertIn("looker->fighting == victim || victim->fighting == looker", seen)
        place = body(text, "static bool prank_place_refuses_said(")
        self.assertIn("IS_HYRULE_ROOM_VNUM( ch->in_room->vnum )", place)
        self.assertIn("jail_room( ch->in_room ) || is_jailed( ch )", place)
        self.assertIn("room->vnum == ROOM_VNUM_JAIL", body(text, "static bool jail_room("))
        self.assertIn("staff_body( victim )", body(text, "static bool prank_target_refuses("))
        for fn in ("void do_throw(", "void do_handshake("):
            code = body(text, fn)
            self.assertLess(code.index("prank_target_refuses( ch, victim )"), code.index("WAIT_STATE"))
            self.assertIn("cooldown_refuses( ch, gsn_prank )", code)
        self.assertIn("staff_body( ch )", body(text, "void whoopee_sat("))
        self.assertIn("smoke_refuses( ch )", body(text, "void spell_smoke_cloud("))
        self.assertNotIn("damage(", text)
        self.assertNotIn("raw_kill", text)
        for name in HIDDEN_LIBC:
            self.assertNotIn(name, re.sub(r"/\*.*?\*/", "", text, flags=re.S), name)

    def test_the_grant_rows_and_the_release(self) -> None:
        abilities = src("abilities.c")
        table = abilities[abilities.index("new_ability_table[] ="):]
        table = table[:table.index("};")]
        self.assertEqual(sorted(re.findall(r'\{ "([^"]+)",\s+3 \}', table)), sorted(NEW))
        # Stage 4 raised it to 4 (tests/test_new_abilities_stage4.py).
        self.assertGreaterEqual(int(re.search(r"#define NEW_ABILITIES_VERSION\s+(\d+)",
                                              src("merc.h")).group(1)), 3)

    def test_the_help_and_the_changes(self) -> None:
        entries = help_index.load_helps(ROOT / "area")
        for topic in list(NEW) + ["ventriloquate", "trickery", "smokecraft", "vesper", "illusionist",
                                  "pranks", "throw", "handshake", "joy buzzer", "whoopee cushion"]:
            with self.subTest(topic=topic):
                self.assertIsNotNone(help_index.lookup(entries, topic, 1), topic)
        page = help_index.lookup(entries, "new abilities", 1).text.lower()
        for name in NEW:
            self.assertIn(name, page)
        self.assertIn("vesper the illusionist", page)
        self.assertNotIn("dawn", help_index.lookup(entries, "ventriloquate", 1).text.lower())
        self.assertRegex((ROOT / "area" / "changes.dat").read_text(encoding="latin-1"),
                         r"@ 20261201vespertricks 2026-12-01\n(?:.+\n)*.*HELP PRANKS\.\n")


def reset_gives(text: str, mob: int) -> list:
    """The G resets that follow `M 0 <mob>` up to the next M: what it carries."""
    lines = text.splitlines()
    start = next(i for i, l in enumerate(lines) if re.match(r"M 0 %d\s" % mob, l))
    gives = []
    for line in lines[start + 1:]:
        if line.startswith("M "):
            break
        found = re.match(r"G 1 (\d+)", line)
        if found:
            gives.append(int(found.group(1)))
    return gives


class ReviewFixTests(unittest.TestCase):
    """The adversarial review of stage 3b (2026-12-01)."""

    def test_dawn_keeps_her_wands_and_vesper_sells_only_pranks(self) -> None:
        # Vesper's M reset had gone in between Dawn's M and her G lines, so
        # Dawn's wands and potion went to Vesper and Dawn's stall was bare.
        for name in ("dresden.are", "dresden_halloween.are", "dresden_xmas.are"):
            with self.subTest(area=name):
                text = (ROOT / "area" / name).read_text(encoding="latin-1")
                self.assertEqual(reset_gives(text, 40), [9582, 9581, 9579, 3044, 3091])
                self.assertEqual(reset_gives(text, VESPER), list(range(PELLET, BUZZER + 1)))

    def test_the_fixture_rat_does_not_take_stage_3a_vnum(self) -> None:
        # Stage 3a (merged first) has mob 32704, a cave troll.
        text = (ROOT / "tests" / "fixtures" / "area" / "ztestfix.are").read_text(encoding="latin-1")
        mobiles = text[text.index("#MOBILES"):text.index("#OBJECTS")]
        self.assertIn("#32705\nalley rat fixture~", mobiles)
        self.assertIn("#32704\ncave troll fixture~", mobiles)
        # Stage 4's villager came after both.
        self.assertIn("#32706\nvillager fixture~", mobiles)
        vnums = re.findall(r"^#(\d+)$", mobiles, re.M)
        self.assertEqual(len(vnums), len(set(vnums)))
        self.assertEqual(RAT, 32705)

    def test_lure_keeps_room_rules_and_does_not_grief(self) -> None:
        text = trick()
        closed = body(text, "static bool lure_room_closed(")
        for flag in ("ROOM_NO_MOB", "ROOM_SAFE", "ROOM_PRIVATE", "ROOM_SOLITARY", "ROOM_IMP_ONLY",
                     "ROOM_GODS_ONLY", "ROOM_NEWBIES_ONLY", "ROOM_VNUM_TEMPLE", "ROOM_VNUM_ALTAR",
                     "jail_room( here )", "class_table[iClass].guild[iGuild]"):
            self.assertIn(flag, closed, flag)
        come = body(text, "static bool lure_may_come(")
        self.assertIn("rch->in_room->area == here->area", come)
        self.assertNotIn("ACT_STAY_AREA", come)
        danger = body(text, "static bool lure_endangers(")
        self.assertIn("ACT_AGGRESSIVE", danger)
        self.assertIn("!is_same_group( ch, vch )", danger)
        pick = body(text, "static CHAR_DATA *lure_pick(")
        self.assertLess(pick.index("jail_room( here )"), pick.index("there->people"))
        self.assertLess(pick.index("lure_room_closed( here )"), pick.index("there->people"))
        self.assertIn("lure_endangers( ch, rch, here )", pick)

    def test_ventriloquate_borrows_no_hyrule_or_jailed_voice(self) -> None:
        vent = body(trick(), "static CHAR_DATA *ventriloquate_speaker(")
        self.assertIn("prank_place_refuses_said( ch, tell )", vent)
        self.assertIn("hyrule_native( speaker ) || is_jailed( speaker )", vent)
        spell = body(trick(), "void spell_ventriloquate(")
        self.assertNotIn("PERS( speaker", spell)        # a disguise is not unmasked
        self.assertEqual(spell.count("{00\\n\\r"), 6)    # a typed colour never bleeds

    def test_pranks_wait_for_an_awake_present_target(self) -> None:
        target = body(trick(), "static bool prank_target_refuses(")
        for check in ("victim->desc == NULL", "PLR_AFK", "victim->position < POS_RESTING",
                      "victim->fighting != NULL"):
            self.assertIn(check, target, check)
        self.assertIn("ROOM_JAIL", body(trick(), "static bool jail_room("))

    def test_smoke_keeps_the_pk_window(self) -> None:
        text = trick()
        may = body(text, "static bool smoke_may_touch(")
        self.assertIn("!is_safe_spell( caster, rch, true )", may)
        self.assertIn("staff_body( rch )", may)
        self.assertIn("ROOM_ARENA", may)
        self.assertIn("!smoke_may_touch( rch, slot )", body(text, "static void smoke_touch("))
        self.assertIn("smoke[slot].caster", body(text, "void spell_smoke_cloud("))

    def test_the_web_admin_knows_squeak(self) -> None:
        self.assertIn("33: 'squeak',", (ROOT / "webadmin" / "area_parser.py").read_text(encoding="utf-8"))


# ---------------------------------------------------------------------------

def skills_in_file(mud, name: str) -> dict:
    text = (mud.player_dir / name).read_text(encoding="latin-1")
    return {m.group(2): int(m.group(1)) for m in re.finditer(r"^Sk (\d+) '(.+)'$", text, re.M)}


def mana(st, name: str) -> int:
    found = re.search(r"Mana: (-?\d+)/", st.sync(f"stat char {name}"))
    assert found, name
    return int(found.group(1))


def hitroll(st, name: str) -> int:
    found = re.search(r"Hit: (-?\d+)", st.sync(f"stat char {name}"))
    assert found, name
    return int(found.group(1))


def heard(client, text: str, mark: int, timeout: float = 30) -> str:
    deadline = time.monotonic() + timeout
    while text not in client.transcript[mark:]:
        if time.monotonic() > deadline:
            raise AssertionError("never heard %r:\n%s" % (text, client.transcript[-1500:]))
        client.drain(0.3)
    return client.transcript[mark:]


def give(st, vnum: int, keyword: str, who: str) -> None:
    st.must(f"load obj {vnum}", "You create")
    st.sync(f"give {keyword} {who}")


@unittest.skipIf(SKIP is not None, SKIP or "")
class VesperAndGrantTests(unittest.TestCase):
    def test_vesper_trains_and_sells_and_release_three(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zvsbuyer", Cla=3, Gui=3, Levl=25, Room=VESPER_ROOM, Trai=20, Prac=20,
                 NewGold=50)
            make(mud, "Zvswar", Cla=3, Gui=3, Levl=30, Room=4207)
            make(mud, "Zvsthief", Cla=2, Gui=2, Levl=10, Room=4207)
            make(mud, "Zvsnew", Cla=0, Gui=0, Room=4207)
            self.assertRegex((mud.player_dir / "Zvsnew").read_text(encoding="latin-1"), r"\nAbilVer \d+\n")
            for name in ("Zvswar", "Zvsthief"):
                patch_player_file(mud, name, AbilVer=2)

            with mud.connect(timeout=120) as c:
                login(c, "Zvsbuyer", PW)
                c.sync("scroll 0")
                self.assertIn("Vesper the illusionist leans in a doorway", c.sync("look"))
                listed = c.sync("gain list")
                self.assertIn("trickery", listed)
                self.assertNotIn("only train members", listed)
                self.assertNotIn("can't", c.sync("gain trickery").lower())
                self.assertRegex(c.sync("practice lure"), r"You (practice|are now learned)")
                shelf = c.sync("list")
                for item in ("smoke pellet", "lure whistle", "fake mustache", "crooked wig",
                             "thick glasses", "rubber chicken", "whoopee cushion",
                             "sneezing powder", "joy buzzer"):
                    self.assertIn(item, shelf)
                for item in ("pink wand", "wand of oak", "potion of flying"):
                    self.assertNotIn(item, shelf)       # Dawn's stock stays Dawn's
                self.assertIn("You buy", c.sync("buy whistle"))
                self.assertIn("You buy", c.sync("buy buzzer"))
                self.assertIn("lure whistle", c.sync("inventory"))
                c.send("quit")
                self.assertTrue(c.wait_closed())
            sk = skills_in_file(mud, "Zvsbuyer")
            for name in ("ventriloquate", "lure", "disguise", "smoke cloud"):
                self.assertIn(name, sk)
            self.assertGreater(sk["lure"], 1)

            # Release 3: only these, at 20%, where the level allows.
            with mud.connect(timeout=120) as c:
                login(c, "Zvswar", PW)
                c.sync("look")
                self.assertIn("New abilities are yours, at 20%, free:", c.transcript)
                self.assertNotIn("NEW ABILITIES HAVE ARRIVED", c.transcript)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            sk = skills_in_file(mud, "Zvswar")
            for name in NEW:
                self.assertEqual(sk.get(name), 20, name)
            for name in ("provoke", "hamstring", "heroism", "ventriloquate"):
                self.assertNotIn(name, sk)
            self.assertRegex((mud.player_dir / "Zvswar").read_text(encoding="latin-1"), r"\nAbilVer [3-9]\n")

            with mud.connect(timeout=120) as c:
                login(c, "Zvsthief", PW)
                c.sync("look")
                self.assertIn("2 more new abilities are yours to GAIN as you level", c.transcript)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            sk = skills_in_file(mud, "Zvsthief")
            self.assertEqual(sk.get("lure"), 20)
            self.assertNotIn("disguise", sk)
            self.assertNotIn("smoke cloud", sk)


@unittest.skipIf(SKIP is not None, SKIP or "")
class TrickeryTests(unittest.TestCase):
    def test_ventriloquate_lure_and_disguise(self) -> None:
        # The test clock, frozen while refusals are weighed: "refused before
        # the mana" compares exact mana, and a tick's regeneration in the
        # wait (15.5 s for the cooldown) raised 2975 to 2993 in CI run
        # 46932653134.
        with LiveMud(fixtures=True, clock=True) as mud:
            make(mud, "Zvtstaff", Levl=70, Room=GALLERY)
            make(mud, "Zvtmage", Cla=0, Gui=0, Levl=30, Room=GALLERY, Sex=1)
            make(mud, "Zvtspeak", Cla=3, Gui=3, Levl=30, Room=GALLERY)
            make(mud, "Zvtwatch", Cla=3, Gui=3, Levl=30, Room=GALLERY)
            make(mud, "Zvtthief", Cla=2, Gui=2, Levl=30, Room=GALLERY, Sex=2)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as m, \
                    mud.connect(timeout=120) as sp, mud.connect(timeout=120) as w, \
                    mud.connect(timeout=120) as t:
                login(st, "Zvtstaff", PW)
                login(m, "Zvtmage", PW)
                login(sp, "Zvtspeak", PW)
                login(w, "Zvtwatch", PW)
                login(t, "Zvtthief", PW)
                for n in ("zvtmage", "zvtthief"):
                    st.must(f"set skill {n} all 100", "skills set to 100")
                    st.sync(f"set char {n} mana 3000")
                    st.sync(f"restore {n}")

                # Ventriloquate: refused before the mana for staff and for
                # anyone not in the room. No ticks until the refusals are
                # done, so the mana moves only by what a cast costs.
                freeze_clock(st)
                before = mana(st, "zvtmage")
                self.assertIn("staff member's mouth", m.sync("cast ventriloquate zvtstaff hello"))
                self.assertIn("must be someone in this room", m.sync("cast ventriloquate nobody hello"))
                self.assertIn("own voice", m.sync("cast ventriloquate zvtmage hello"))
                self.assertEqual(mana(st, "zvtmage"), before)
                marks = {c: len(c.transcript) for c in (sp, w, st)}
                until(m, "cast ventriloquate zvtspeak the moon is cheese",
                      ("You make Zvtspeak say 'the moon is cheese'",))
                said = heard(sp, "in your voice.", marks[sp])
                self.assertRegex(said, r"(Someone|Zvtmage) says 'the moon is cheese' in your voice\.")
                said = heard(w, "the moon is cheese", marks[w])
                self.assertRegex(said, r"(Zvtspeak says|Someone makes Zvtspeak say) 'the moon is cheese'")
                said = heard(st, "the moon is cheese", marks[st])
                self.assertIn("(Zvtmage) Zvtspeak says 'the moon is cheese'", said)

                # Lure: the rat to the south comes to look.
                st.sync(f"goto {FLOOR}")
                st.must(f"load mob {RAT}", "You create")
                st.sync(f"goto {GALLERY}")
                said = until(m, "cast lure south", ("wanders in, looking for the source of a noise",
                                                    "Nothing to the south"))
                self.assertIn("An alley rat wanders in", said)
                self.assertIn("An alley rat", m.sync("look"))
                self.assertRegex(m.sync("cast lure south"), r"You can use lure again in \d+s\.")
                st.sync("purge rat")
                # Never into a safe room (nor no-mobile, private, newbie,
                # guild, Temple, Hyrule, jail): refused before the mana.
                time.sleep(15.5)
                st.sync(f"goto {FLOOR}")
                st.must(f"load mob {RAT}", "You create")
                st.sync(f"goto {GALLERY}")
                st.sync(f"set room {GALLERY} flags +safe")
                before = mana(st, "zvtmage")
                self.assertIn("Nothing would follow a noise into a room like this one",
                              m.sync("cast lure south"))
                self.assertEqual(mana(st, "zvtmage"), before)
                self.assertNotIn("An alley rat", m.sync("look"))
                st.sync(f"set room {GALLERY} flags -safe")
                st.sync(f"goto {FLOOR}")
                st.sync("purge")
                st.sync(f"goto {GALLERY}")
                # Hyrule's bosses and the goblin pay it no heed, before the mana
                # (the refused lure above started no cooldown).
                st.sync(f"goto {FLOOR}")
                st.must("load mob 30222", "You create")
                st.sync(f"goto {GALLERY}")
                before = mana(st, "zvtmage")
                self.assertIn("answers to Hyrule and pays your noise no heed", m.sync("cast lure south"))
                self.assertEqual(mana(st, "zvtmage"), before)
                st.sync(f"goto {FLOOR}")
                st.sync("purge")
                st.must(f"load mob {GOBLIN}", "You create")
                st.sync(f"goto {GALLERY}")
                self.assertIn("nothing draws a goblin away from gold", m.sync("cast lure south"))
                self.assertEqual(mana(st, "zvtmage"), before)
                freeze_clock(st, False)
                st.sync(f"goto {FLOOR}")
                st.sync("purge")
                # The lure whistle: the same lure, with ZAP <direction>.
                st.must(f"load mob {RAT}", "You create")
                st.sync(f"goto {GALLERY}")
                give(st, WHISTLE, "whistle", "zvtthief")
                t.sync("hold whistle")
                said = t.sync("zap south")
                self.assertIn("You blow a shrill note", said)
                self.assertIn("An alley rat wanders in", said)
                st.sync("purge rat")

                # Disguise: the name hidden in LOOK, not in WHO; staff see
                # through it; it falls off on leaving the room.
                until(m, "cast disguise", ("You slip into a disguise",))
                look = w.sync("look")
                self.assertNotIn("Zvtmage", look)
                self.assertTrue(any(d.capitalize() + " is here" in look for d in DISGUISES), look)
                self.assertIn("A disguise hides whoever", w.sync("look zvtmage"))
                self.assertIn("Zvtmage", w.sync("who"))
                self.assertIn("Zvtmage", st.sync("look"))
                self.assertIn("Disguise: you pass for", m.sync("affects"))
                self.assertRegex(m.sync("cd"), r"Disguise\s+ready in \d+m \d\ds")
                mark = len(w.transcript)
                m.sync("south")
                heard(w, "pulls off their disguise.", mark)
                m.sync("north")
                self.assertIn("Zvtmage", w.sync("look"))

                # ...and on a fight.
                until(t, "cast disguise", ("You slip into a disguise",))
                self.assertNotIn("Zvtthief", w.sync("look"))
                st.must(f"load mob {GUARD}", "You create")
                mark = len(w.transcript)
                t.sync("kill guard")
                heard(w, "pulls off their disguise.", mark)
                self.assertIn("Zvtthief", w.sync("look"))
                st.sync("peace")


@unittest.skipIf(SKIP is not None, SKIP or "")
class SmokeAndPrankTests(unittest.TestCase):
    def test_smoke_cloud_and_the_pranks(self) -> None:
        with LiveMud(fixtures=True, extra_env={"TOC_SMOKE_ROUNDS": "40"}) as mud:
            make(mud, "Zsmstaff", Levl=70, Room=GALLERY)
            make(mud, "Zsmthief", Cla=2, Gui=2, Levl=30, Room=GALLERY, Wimpy=0)
            make(mud, "Zsmpal", Cla=3, Gui=3, Levl=30, Room=GALLERY)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as t, \
                    mud.connect(timeout=120) as p:
                login(st, "Zsmstaff", PW)
                login(t, "Zsmthief", PW)
                login(p, "Zsmpal", PW)
                st.must("set skill zsmthief all 100", "skills set to 100")
                # Despair answers a flee with the foe's flight instead.
                st.must("set skill zsmthief despair 0", "skill set to 0")
                for n in ("zsmthief", "zsmpal"):
                    st.sync(f"set char {n} hp 8000")
                    st.sync(f"set char {n} mana 3000")
                    st.sync(f"restore {n}")

                # Smoke cloud: a lower hit roll, and every flee finds the
                # gallery's one way out (eight random tries at ten sides
                # find it about 57% of the time without the smoke).
                st.must(f"load mob {GUARD}", "You create")
                # It must outlive the flee loop: the clock runs, and a thief
                # with every skill at 100 killed it before a flee in CI
                # ("You aren't fighting anyone", Dec 3, 2026).
                st.must("set char guard hp 30000", "Hit Points")
                st.must("restore guard", "restored.")
                t.sync("kill guard")
                was = hitroll(st, "zsmthief")
                pal_was = hitroll(st, "zsmpal")
                until(t, "cast 'smoke cloud'", ("thick grey smoke billows out",))
                self.assertEqual(hitroll(st, "zsmthief"), was - 5)     # 2 + level/10
                # Zsmpal is outside the PK window (no PK): untouched.
                self.assertEqual(hitroll(st, "zsmpal"), pal_was)
                self.assertRegex(t.sync("affects"), r"Smoke Cloud: hit roll -5, fleeing always")
                self.assertIn("Smoke already fills the room", t.sync("cast 'smoke cloud'"))
                for _ in range(5):
                    self.assertIn("You flee from combat!", t.sync("flee"))
                    self.assertEqual(hitroll(st, "zsmthief"), was)     # left the smoke
                    t.sync("north")
                    self.assertEqual(hitroll(st, "zsmthief"), was - 5)  # walked back in
                    t.sync("kill guard")
                st.sync("peace")
                st.sync("purge guard")

                # Sneezing powder: never at staff; a few sneezes; a cooldown.
                give(st, POWDER, "powder", "zsmthief")
                give(st, POWDER, "powder", "zsmthief")
                self.assertIn("Staff are not for pranking", t.sync("throw powder zsmstaff"))
                p.sync("afk")
                self.assertIn("away from the keyboard", t.sync("throw powder zsmpal"))
                p.sync("afk")
                p.sync("sleep")
                self.assertIn("in no state to notice", t.sync("throw powder zsmpal"))
                self.assertIn("in no state to shake hands", t.sync("handshake zsmpal"))
                p.sync("wake")
                self.assertIn("powder", t.sync("inventory"))     # nothing spent
                mark = len(p.transcript)
                self.assertIn("sneezing powder in Zsmpal's face", t.sync("throw powder zsmpal"))
                heard(p, "AH-CHOO!  You sneeze loudly.", mark)
                self.assertRegex(t.sync("throw powder zsmpal"), r"You can use pranks again in \d+s\.")
                self.assertRegex(t.sync("cd"), r"Pranks\s+ready in \d+s")

                # Joy buzzer: a handshake with a jolt (Zsmpal has no wait).
                give(st, BUZZER, "buzzer", "zsmpal")
                p.sync("wear buzzer")
                self.assertIn("BZZZT", p.sync("handshake zsmthief"))
                self.assertIn("Staff are not for pranking", p.sync("handshake zsmstaff"))

                # Whoopee cushion: the next player to sit sets it off; not staff.
                st.must(f"load obj {CUSHION}", "You create")
                st.sync("drop cushion")
                st.sync("sit")
                self.assertIn("flat cushion", st.sync("look"))
                st.sync("stand")
                mark = len(st.transcript)
                self.assertIn("PFFFRRRBBBT", t.sync("sit"))
                heard(st, "sits down on a whoopee cushion", mark)
                self.assertNotIn("flat cushion", st.sync("look"))
                t.sync("stand")

                # Smoke pellet: a smoke cloud, eaten.
                st.sync("goto 32700")
                st.sync("transfer zsmthief")
                give(st, PELLET, "pellet", "zsmthief")
                self.assertIn("thick grey smoke billows out", t.sync("eat pellet"))

                # The cosmetics go on the head; the rubber chicken squeaks.
                give(st, MUSTACHE, "mustache", "zsmthief")
                self.assertIn("fake mustache", t.sync("wear mustache"))
                give(st, CHICKEN, "chicken", "zsmthief")
                t.sync("remove all")
                self.assertIn("rubber chicken", t.sync("wield chicken"))
                st.must(f"load mob {GUARD}", "You create")
                mark = len(t.transcript)
                t.sync("kill guard")
                heard(t, "squeak", mark)
                st.sync("peace")


if __name__ == "__main__":
    unittest.main()
