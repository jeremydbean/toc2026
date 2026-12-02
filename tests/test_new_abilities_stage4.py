"""The new abilities, stage 4 (owner, 2026-12-01): Legacy of Past Lives, the
mastery psionics and Ascendance.

LEGACY lets each past life keep one ability of its class that the present
class cannot learn; the three new psionics are given by the third, fourth and
fifth remorts; Ascendance is the fifth remort's capstone. The release is
version 4 of the launch grant (the agents' notes, "Stage 4: Legacy Of Past
Lives, New Psionics, Ascendance"). Synthetic Z characters in disposable
worlds.
"""
from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

from live_mud import LiveMud, advance_until, login, patch_player_file, skip_reason
from test_new_abilities_phase1 import body, drop_key, make, skill_rows, src, until, PW

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "webadmin"))
import help_index  # noqa: E402

SKIP = skip_reason()
GALLERY = 32701         # fixture world: exit south to the sparring floor
ARENA = 32711           # fixture world: the duelling ring (ROOM_ARENA)
HEDGE_MAGE = 32702      # a level 2 spec_cast_mage
TROLL = 32704           # an aggressive level-55 cave troll (stage 3a's)
MOBLIN = 30226          # a Hyrule native
GOBLIN = 29941          # the treasure goblin
MAGIC_SHOP = 2474       # the wizard's shop on Magic Street (sells potions of fly)
VILLAGER = 32706        # fixture world: a plain mobile (no sentinel, special or shop)
CLERIC_GM = 53          # David, the cleric guildmaster in Dresden
MAGE, CLERIC, THIEF, WARRIOR, MONK, NECRO = range(6)

NEW = {
    "psychic scream": [40] * 6,
    "dominate mind": [48] * 6,
    "psionic storm": [49] * 6,
    "ascendance": [3] * 6,
}
COMMANDS = {
    "psychic scream": "do_psychicscream", "dominate mind": "do_dominate",
    "psionic storm": "do_psionicstorm", "ascendance": "do_ascendance",
}
# A snapshot of a mage's first life, taken before its remort (save.c's
# milestone copies: PLAYER_VER_DIR/<Name>/<Name>.<stamp>.remort).
SNAPSHOT = ("#PLAYER\nName {name}~\nCla  0\nGui  0\nAbilVer 0\nNumRemorts 0\n"
            "Sk 55 'fireball'\nSk 77 'magic missile'\nEnd\n\n#END\n")


def mind() -> str:
    return src("abilities_mind.c")


def legacy() -> str:
    return src("legacy.c")


class SourceTests(unittest.TestCase):
    def test_the_four_rows_their_levels_delays_and_teacher(self) -> None:
        rows = skill_rows()
        for name, levels in NEW.items():
            with self.subTest(name=name):
                self.assertEqual(rows[name]["levels"], levels)
                self.assertEqual(rows[name]["fun"], "spell_null")
                self.assertGreater(rows[name]["beats"], 0)      # normal lag
                self.assertTrue(all(r > 0 for r in rows[name]["ratings"]))
        merc = src("merc.h")
        self.assertGreaterEqual(int(re.search(r"#define MAX_SKILL\s+(\d+)", merc).group(1)),
                                len(rows) + 1)
        # Salir (mob 57) teaches them; nobody sells them.
        const = src("const.c")
        salir = const[const.index("/* 39 Psionicist trainer"):]
        salir = salir[:salir.index("    },")]
        for name in NEW:
            self.assertIn('"%s"' % name, salir)
        from test_class_skill_coverage import tables
        _, _, _, trainers = tables()
        for t in trainers:
            for name in NEW:
                self.assertNotIn(name, t[3])

    def test_the_psionics_come_by_remort_in_their_order(self) -> None:
        stubs = src("stubs.c")
        names = re.search(r"psionic_skill_names\[\] =\s*\{(.*?)\};", stubs, re.S).group(1)
        for name in ("psychic scream", "dominate mind", "psionic storm"):
            self.assertIn('"%s"' % name, names)
        mastery = re.search(r"psionic_mastery_names\[\] =\s*\{(.*?)\};", stubs, re.S).group(1)
        self.assertEqual(re.findall(r'"([^"]+)"', mastery),
                         ["psychic scream", "dominate mind", "psionic storm"])
        self.assertIn("return URANGE( 0, remorts - 2, PSI_MASTERY_COUNT );",
                      body(stubs, "static int psionic_mastery_due("))
        self.assertIn("psionic_mastery_grant( ch, is_final, spec_only, granted, sizeof(granted),",
                      body(stubs, "int grant_psionics("))
        self.assertIn("psionic_mastery_due( ch->pcdata->num_remorts )",
                      body(stubs, "bool psionic_owed_by_remorts("))

    def test_the_grant_rows_and_the_release(self) -> None:
        abilities = src("abilities.c")
        table = abilities[abilities.index("new_ability_table[] ="):]
        table = table[:table.index("};")]
        self.assertEqual(sorted(re.findall(r'\{ "([^"]+)",\s+4 \}', table)), sorted(NEW))
        self.assertIn("#define NEW_ABILITIES_VERSION   4", src("merc.h"))
        qualifies = body(abilities, "static bool new_ability_qualifies(")
        self.assertIn("num_remorts >= REMORTS_FOR_ASCENDANCE", qualifies)
        self.assertIn("is_psionic_sn( sn )", qualifies)
        self.assertIn("!new_ability_qualifies( ch, sn, src )", body(abilities, "void abilities_launch_login("))

    def test_every_command_refuses_mobiles_and_lags(self) -> None:
        text = mind()
        interp = src("interp.c").replace(" ", "")
        for name, fn in COMMANDS.items():
            with self.subTest(fn=fn):
                code = body(text, "void %s(" % fn)
                self.assertIn("ability_ready( ch, gsn_", code)
                self.assertLess(code.index("WAIT_STATE"), code.index("ability_roll"))
                self.assertIn('%s,' % fn, interp)
        self.assertIn("cooldown_refuses( ch, gsn_ascendance )", body(text, "void do_ascendance("))
        self.assertRegex(body(src("abilities_round.c"), "} ability_cooldowns[] ="),
                         r"&gsn_ascendance,\s+1800 \}")

    def test_hyrule_the_goblin_and_players(self) -> None:
        text = mind()
        refused = body(text, "static bool dominate_refused(")
        for check in ("!IS_NPC(victim)", "hyrule_native( victim )", "is_treasure_goblin( victim )",
                      "victim->level > ch->level", "is_safe( ch, victim )"):
            self.assertIn(check, refused)
        self.assertIn("hyrule_native( vch ) || is_treasure_goblin( vch )",
                      body(text, "static bool scream_spared("))
        self.assertIn("IS_NPC(vch)", body(text, "static bool scream_reaches("))
        storm = body(text, "void do_psionicstorm(")
        self.assertIn("!is_safe_spell( ch, vch, true )", storm)
        self.assertIn("damage( ch, vch, dam, gsn_psionic_storm, DAM_MENTAL );", storm)
        self.assertNotIn("->hit -=", text)
        self.assertNotIn("raw_kill", text)

    def test_ascendance_through_damage_and_the_stun_sites(self) -> None:
        fight = src("fight.c")
        violence = body(fight, "void violence_update( void )")
        self.assertLess(violence.index("hero_round_strikes( ch );"),
                        violence.index("ascendance_round_strike( ch );"))
        self.assertIn("one_hit( ch, victim, TYPE_UNDEFINED );",
                      body(mind(), "void ascendance_round_strike("))
        self.assertIn("more += ascendance_damage_bonus( ch, dam );",
                      body(src("abilities_hero.c"), "int hero_damage_bonus("))
        dmg = body(fight, "bool damage(")
        self.assertLess(dmg.index("hero_damage_bonus( ch, dt, dam )"), dmg.index("ganon_round_share("))
        self.assertIn("if ( dam > 1 && !blow_ignores_armour( dt ) )", dmg)
        # Bash, trip, stunning blow and confuse ask bladestorm_shrugs, which
        # asks Ascendance; the stunning blow's lag asks it too.
        self.assertIn("return ascendance_shrugs( ch, victim, what );",
                      body(src("abilities_hero.c"), "bool bladestorm_shrugs("))
        self.assertEqual(body(fight, "void do_stunning_blow(").count(
            "if ( !bladestorm_holds( victim ) && !ascendance_holds( victim ) )"), 2)

    def test_legacy_gates_are_the_class_gates(self) -> None:
        self.assertIn("ch->level >= class_skill_level( ch, sn )",
                      body(src("handler.c"), "bool skill_level_reached("))
        improve = body(src("skills.c"), "void check_improve(")
        self.assertIn("class_skill_level( ch, sn )", improve)
        self.assertIn("class_skill_rating( ch, sn )", improve)
        self.assertNotIn("rating[ch->class]", improve)
        practice = body(src("act_info.c"), "void do_practice(")
        self.assertIn("legacy_sn = legacy_practice_sn( ch, argument );", practice)
        self.assertNotIn("skill_level[ch->class]", practice)
        remort = body(src("act_info.c"), "void do_remort(")
        self.assertLess(remort.index("legacy_remort_before( ch, kept_legacy );"),
                        remort.index("ch->class    = (int16_t)requested_class;"))
        self.assertLess(remort.index("legacy_remort_before( ch, kept_legacy );"),
                        remort.index("ch->pcdata->learned[i] = 0;"))
        self.assertLess(remort.index("psionic_remort_grant( ch );"),
                        remort.index("legacy_remort_after( ch, kept_legacy );"))
        self.assertIn("legacy_wizard_takes( ch, d->incomm )", src("comm.c"))
        self.assertIn("legacy_login( ch );", src("comm.c"))
        self.assertIn("legacy_write( ch, fp );", src("save.c"))
        self.assertIn("legacy_read( ch, word, fp )", src("save.c"))

    def test_no_hidden_libc_calls(self) -> None:
        # strtok_r crashed the live server (2026-12-01): nothing glibc hides
        # under strict C17 without its header.
        for text in (legacy(), mind()):
            for fn in ("strtok", "strsep", "strdup(", "strcasecmp", "strncasecmp", "index("):
                self.assertNotIn(fn, re.sub(r"/\*.*?\*/", "", text, flags=re.S).replace("str_dup", ""))

    def test_the_help_and_the_changes(self) -> None:
        entries = help_index.load_helps(ROOT / "area")
        for topic in list(NEW) + ["legacy", "dominate", "psychicscream", "psionicstorm"]:
            with self.subTest(topic=topic):
                self.assertIsNotNone(help_index.lookup(entries, topic, 1), topic)
        page = help_index.lookup(entries, "new abilities", 1).text.lower()
        for name in list(NEW) + ["legacy"]:
            self.assertIn(name, page)
        self.assertIn("all 20 psionic skills",
                      " ".join(help_index.lookup(entries, "psionics", 1).text.split()))
        self.assertRegex((ROOT / "area" / "changes.dat").read_text(encoding="latin-1"),
                         r"@ 20261201legacy 2026-12-01\n(?:.+\n)*.*Type LEGACY\.")


# ---------------------------------------------------------------------------

def file_text(mud, name: str) -> str:
    return (mud.player_dir / name).read_text(encoding="latin-1")


def skills_in_file(mud, name: str) -> dict:
    return {m.group(2): int(m.group(1))
            for m in re.finditer(r"^Sk (\d+) '(.+)'$", file_text(mud, name), re.M)}


def add_lines(mud, name: str, lines: list) -> None:
    """Lines into the player section of a saved file, before its End."""
    path = mud.player_dir / name
    text = path.read_text(encoding="latin-1")
    at = text.index("\nEnd\n")
    path.write_text(text[:at] + "\n" + "\n".join(lines) + text[at:], encoding="latin-1")


def snapshot(mud, name: str) -> None:
    vdir = mud.player_dir / "versions" / name
    vdir.mkdir(parents=True, exist_ok=True)
    (vdir / ("%s.20261101_120000.remort" % name)).write_text(SNAPSHOT.format(name=name),
                                                            encoding="latin-1")


def numbered(listing: str) -> dict:
    """The wizard's options: name -> (number, level, percent)."""
    return {m.group(2).strip().lower(): (int(m.group(1)), int(m.group(3)), int(m.group(4)))
            for m in re.finditer(r"^\s+(\d+)\) (.{20}) level\s+(\d+)\s+(\d+)%", listing, re.M)}


def quit_out(client) -> None:
    client.send("quit")
    assert client.wait_closed()


@unittest.skipIf(SKIP is not None, SKIP or "")
class LegacyWizardTests(unittest.TestCase):
    def test_two_lives_the_wizard_the_percent_reset_and_practice(self) -> None:
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zlgstaff", Levl=70, Room=GALLERY)
            # A warrior whose lives were a mage and a thief, each of its own
            # guild; the mage life's snapshot is kept, the thief's is not.
            make(mud, "Zlgwiz", Cla=WARRIOR, Gui=WARRIOR, Levl=30, NumRemorts=2,
                 ListRemorts="0 0  2 2 ~", Room=GALLERY, AbilVer=4, Prac=20)
            snapshot(mud, "Zlgwiz")

            with mud.connect(timeout=120) as c:
                login(c, "Zlgwiz", PW)
                said = c.transcript
                c.sync("scroll 0")      # a help page whole, never paged
                self.assertIn("YOUR PAST LIVES REMEMBER", said)
                self.assertIn("You have 2 Legacy picks waiting: one from your life as a mage, "
                              "one from your life as a thief.", " ".join(said.split()))

                first = c.sync("legacy")
                self.assertIn("Your first life: a mage of the mages' guild.", first)
                opts = numbered(first)
                self.assertEqual(opts["fireball"][1:], (22, 55))     # from the snapshot
                self.assertEqual(opts["magic missile"][2], 77)
                self.assertEqual(opts["frozen tomb"][2], 20)          # newer than the snapshot
                # Never learned in that life: 20%, the floor, never 1%.
                self.assertEqual({p for name, (_, _, p) in opts.items()
                                  if name not in ("fireball", "magic missile")}, {20})
                # Never what a warrior learns, a psionic power or a gift.
                for name in ("second attack", "kick", "sword", "parry", "mindblast",
                             "psychic scream", "shadowmeld", "recall"):
                    self.assertNotIn(name, opts)
                self.assertIn("FIREBALL", c.sync("info %d" % opts["fireball"][0]).upper())

                # Not trapped: a command is a command.
                self.assertIn("Sparring Gallery", c.sync("look"))

                other = min(opts.values())[0]
                asked = c.sync(str(other))
                self.assertRegex(asked, r"Keep .+ from your mage life\? CONFIRM \(or YES\) / "
                                        r"CHANGE \(or NO\)")
                self.assertIn("Choose again.", c.sync("change"))
                self.assertIn("Keep Fireball from your mage life? CONFIRM (or YES) / CHANGE (or NO)",
                              c.sync("fireball"))
                kept = c.sync("yes")
                self.assertIn("You keep Fireball from your mage life, at 55%.", kept)
                self.assertIn("Your second life: a thief of the thieves' guild.", kept)
                thief = numbered(kept)
                self.assertTrue(thief)
                self.assertEqual({pct for _, _, pct in thief.values()}, {20})  # no snapshot
                self.assertIn("That is every Legacy pick for now.", c.sync("skip"))

                listing = c.sync("legacy list")
                self.assertIn("kept Fireball (level 22, 55%)", listing)
                self.assertIn("pick open (LEGACY OPTIONS 2)", listing)
                self.assertIn("fireball", c.sync("spells").lower())

                # DONE closes it; then QUIT with a choice unconfirmed keeps nothing.
                c.sync("legacy")
                self.assertIn("Legacy closed.", c.sync("done"))
                c.sync("legacy")
                c.sync("1")
                c.send("quit")
                c.expect("unconfirmed Legacy choice is not kept")
                self.assertTrue(c.wait_closed())
            text = file_text(mud, "Zlgwiz")
            self.assertIn("\nLegacy 1 'fireball'\n", text)
            self.assertNotIn("\nLegacy 2 ", text)
            self.assertEqual(skills_in_file(mud, "Zlgwiz").get("fireball"), 55)

            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as c:
                login(st, "Zlgstaff", PW)
                login(c, "Zlgwiz", PW)
                # The box once; a line after.
                self.assertNotIn("YOUR PAST LIVES REMEMBER", c.transcript)
                self.assertIn("Legacy: 1 pick from your past lives still waits", c.transcript)

                # Any guildmaster teaches a kept ability: here the cleric's.
                st.must("load mob %d" % CLERIC_GM, "You create")
                self.assertRegex(c.sync("practice fireball"), r"You practice fireball")
                self.assertIn("wrong class", c.sync("practice kick"))
                c.sync("save")
                self.assertGreater(skills_in_file(mud, "Zlgwiz")["fireball"], 55)

                # RESET once: the pick and the ability go; it can be chosen again.
                self.assertIn("Your Legacy picks are open again.", c.sync("legacy reset"))
                self.assertNotIn("fireball", c.sync("spells").lower())
                self.assertIn("Keep Fireball from your mage life?", c.sync("legacy choose 1 fireball"))
                self.assertIn("You keep Fireball from your mage life, at 55%.", c.sync("confirm"))
                self.assertIn("one change of mind", c.sync("legacy reset"))
                # Staff can reset anybody's.
                self.assertIn("Zlgwiz's Legacy picks are open again.", st.sync("legacy reset zlgwiz"))
                quit_out(c)
            self.assertNotIn("\nLegacy 1 ", file_text(mud, "Zlgwiz"))
            self.assertIn("\nLegacyFlags 1 1\n", file_text(mud, "Zlgwiz"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LegacyRemortTests(unittest.TestCase):
    def test_a_remort_keeps_the_picks_adds_one_and_reopens_what_it_can_learn(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zlgrem", Cla=WARRIOR, Gui=WARRIOR, Levl=56, NumRemorts=2,
                 ListRemorts="0 0  2 2 ~", Room=4207, AbilVer=4)
            add_lines(mud, "Zlgrem", ["Legacy 1 'fireball'", "Sk 60 'fireball'"])
            make(mud, "Zlgreo", Cla=WARRIOR, Gui=WARRIOR, Levl=58, NumRemorts=4,
                 ListRemorts="0 0  1 1  2 2  4 ~", Room=4207, AbilVer=4)
            add_lines(mud, "Zlgreo", ["Legacy 1 'fireball'", "Sk 60 'fireball'"])

            with mud.connect(timeout=120) as c:
                login(c, "Zlgrem", PW)
                said = c.sync("remort %s cleric cleric human" % PW)
                self.assertIn("remorted to level 3", said)
                self.assertIn("The life you have left, a warrior of the warriors' guild, gives you "
                              "a Legacy pick", " ".join(said.split()))
                listing = c.sync("legacy list")
                self.assertIn("kept Fireball (level 22, 60%)", listing)
                self.assertIn("3. Your third life, a warrior of the warriors' guild: pick open",
                              listing)
                quit_out(c)
            text = file_text(mud, "Zlgrem")
            self.assertIn("\nLegacy 1 'fireball'\n", text)
            self.assertEqual(skills_in_file(mud, "Zlgrem").get("fireball"), 60)
            # The record's releases, a bit each: 1 to 4 (2 + 4 + 8 + 16).
            self.assertRegex(text, r"\nLegacyLife 3 1 30\n")
            self.assertIn("\nLegacyPct 3 80 'sword'\n", text)

            # The fifth remort, back to a mage: fireball is a mage's again.
            with mud.connect(timeout=120) as c:
                login(c, "Zlgreo", PW)
                said = " ".join(c.sync("remort %s mage mage human" % PW).split())
                self.assertIn("You can learn Fireball in this life, so your first life's Legacy "
                              "pick is open again.", said)
                self.assertIn("Ascendance is yours, at 20%", said)
                quit_out(c)
            text = file_text(mud, "Zlgreo")
            self.assertNotIn("\nLegacy 1 ", text)
            sk = skills_in_file(mud, "Zlgreo")
            self.assertNotIn("fireball", sk)        # the new life learns it as usual
            self.assertEqual(sk.get("ascendance"), 20)
            known = re.search(r"^PsiKnown (.*)~$", text, re.M).group(1)
            for name in ("psychic scream", "dominate mind", "psionic storm"):
                self.assertIn(name, known)


@unittest.skipIf(SKIP is not None, SKIP or "")
class GrantTests(unittest.TestCase):
    def test_release_four_by_remorts_and_level(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zlgfive", Cla=WARRIOR, Gui=WARRIOR, Levl=50, NumRemorts=5,
                 ListRemorts="0 0  2 2  1 1  4  5 ~", Room=4207, AbilVer=2)
            make(mud, "Zlgthree", Cla=WARRIOR, Gui=WARRIOR, Levl=45, NumRemorts=3,
                 ListRemorts="0 0  2 2  1 1 ~", Room=4207, AbilVer=2)
            make(mud, "Zlgnone", Cla=WARRIOR, Gui=WARRIOR, Levl=50, Room=4207, AbilVer=2)
            # Stage 3b went live first: a file at AbilVer 3 is given release
            # 4 alone, never release 3 again.
            make(mud, "Zlgafter", Cla=WARRIOR, Gui=WARRIOR, Levl=50, NumRemorts=5,
                 ListRemorts="0 0  2 2  1 1  4  5 ~", Room=4207, AbilVer=3)
            drop_key(mud, "Zlgafter", "AbilRel")
            for name in ("Zlgfive", "Zlgthree", "Zlgnone", "Zlgafter"):
                with mud.connect(timeout=120) as c:
                    login(c, name, PW)
                    c.sync("look")
                    if name != "Zlgnone":
                        self.assertIn("New abilities are yours, at 20%, free:", c.transcript)
                    quit_out(c)
            five = skills_in_file(mud, "Zlgfive")
            for name in NEW:
                self.assertEqual(five.get(name), 20, name)
            three = skills_in_file(mud, "Zlgthree")
            self.assertEqual(three.get("psychic scream"), 20)
            for name in ("dominate mind", "psionic storm", "ascendance"):
                self.assertNotIn(name, three)
            self.assertFalse(set(NEW) & set(skills_in_file(mud, "Zlgnone")))
            # AbilVer 2: release 3 (stage 3b's trickery) as well as 4.
            for sk in (five, three, skills_in_file(mud, "Zlgnone")):
                for name in ("lure", "disguise", "smoke cloud"):
                    self.assertEqual(sk.get(name), 20, name)
            after = skills_in_file(mud, "Zlgafter")
            for name in NEW:
                self.assertEqual(after.get(name), 20, name)
            for name in ("lure", "disguise", "smoke cloud"):
                self.assertNotIn(name, after)
            for name in ("Zlgfive", "Zlgthree", "Zlgnone", "Zlgafter"):
                self.assertRegex(file_text(mud, name), r"\nAbilVer 4\n")
                self.assertIn("\nAbilRel 30\n", file_text(mud, name))


@unittest.skipIf(SKIP is not None, SKIP or "")
class MindTests(unittest.TestCase):
    def test_scream_dominate_storm_and_their_refusals(self) -> None:
        with LiveMud(fixtures=True, clock=True) as mud:
            make(mud, "Zmdstaff", Levl=70, Room=GALLERY)
            make(mud, "Zmdpsi", Cla=WARRIOR, Gui=WARRIOR, Levl=50, NumRemorts=5,
                 ListRemorts="0 0  2 2  1 1  4  5 ~", Room=GALLERY, AbilVer=4, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as c:
                login(st, "Zmdstaff", PW)
                login(c, "Zmdpsi", PW)
                for name in NEW:
                    st.must("set skill zmdpsi '%s' 100" % name, "skill set to 100")
                st.sync("set char zmdpsi hp 8000")
                st.sync("set char zmdpsi mana 8000")
                st.sync("restore zmdpsi")

                # Psychic Scream: nothing to frighten, then Hyrule's own, then
                # two hedge mages that run.
                self.assertIn("Nothing here would be frightened", c.sync("psychic scream"))
                st.must("load mob %d" % MOBLIN, "You create")
                self.assertIn("answers to Hyrule; your scream will not shake it",
                              c.sync("psychic scream"))
                st.sync("slay moblin")
                # Two sentinel casters (a special): they panic where they
                # stand and stay; a plain villager runs.
                st.must("load mob %d" % HEDGE_MAGE, "You create")
                st.must("load mob %d" % HEDGE_MAGE, "You create")
                said = until(c, "psychic scream", ("You loose a psychic scream",))
                self.assertEqual(said.count("A hedge mage panics!"), 2)
                self.assertEqual(said.count("A hedge mage trembles in panic, but holds its "
                                            "ground."), 2)
                self.assertEqual(c.sync("look").count("hedge mage"), 2)
                st.sync("purge mage")
                st.sync("purge mage")
                st.must("load mob %d" % VILLAGER, "You create")
                said = until(c, "psychic scream", ("You loose a psychic scream",))
                self.assertIn("A nervous villager panics!", said)
                self.assertIn("A nervous villager flees in panic!", said)
                self.assertNotIn("villager", c.sync("look"))

                # Dominate Mind.
                st.must("load mob %d" % HEDGE_MAGE, "You create")
                self.assertIn("never a player's", c.sync("dominate zmdstaff"))
                st.must("load mob %d" % MOBLIN, "You create")
                self.assertIn("answers to Hyrule; its mind will not bend", c.sync("dominate moblin"))
                st.sync("slay moblin")
                st.must("load mob %d" % GOBLIN, "You create")
                self.assertIn("no room in its mind for you", c.sync("dominate goblin"))
                st.sync("purge goblin")
                st.must("load mob %d" % TROLL, "You create")
                self.assertIn("will is stronger than yours", c.sync("dominate troll"))
                st.sync("purge troll")
                mark = len(c.transcript)
                until(c, "dominate mage", ("You seize a hedge mage's mind",))
                self.assertIn("A hedge mage", c.sync("group"))
                st.must("load mob %d" % HEDGE_MAGE, "You create")
                tried = c.sync("dominate 1.mage") + c.sync("dominate 2.mage")
                self.assertIn("You already hold one mind", tried)
                self.assertIn("A hedge mage already follows another.", tried)
                # Four rounds of the test clock, never the wall clock's.
                advance_until(st, c, "shakes off your hold on", since=mark, limit=12)
                self.assertNotIn("A hedge mage", c.sync("group"))

                # Psionic Storm.
                st.sync("purge mage")
                st.sync("purge mage")
                self.assertIn("nobody here your storm could strike", c.sync("psionic storm"))
                st.must("load mob %d" % HEDGE_MAGE, "You create")
                said = until(c, "psionic storm", ("A psionic storm breaks from your mind!",))
                self.assertIn("Your psionic storm", said)
                st.sync("peace")

    def test_ascendance_its_cooldown_and_what_it_shrugs_off(self) -> None:
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zasstaff", Levl=70, Room=ARENA)
            make(mud, "Zasfive", Cla=WARRIOR, Gui=WARRIOR, Levl=50, NumRemorts=5,
                 ListRemorts="0 0  2 2  1 1  4  5 ~", Room=ARENA, AbilVer=4, Wimpy=0)
            make(mud, "Zastwo", Cla=WARRIOR, Gui=WARRIOR, Levl=50, NumRemorts=2,
                 ListRemorts="0 0  2 2 ~", Room=ARENA, AbilVer=4, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as a, \
                    mud.connect(timeout=120) as b:
                login(st, "Zasstaff", PW)
                login(a, "Zasfive", PW)
                login(b, "Zastwo", PW)
                st.must("set skill zasfive ascendance 100", "skill set to 100")
                st.must("set skill zastwo ascendance 100", "skill set to 100")
                st.must("set skill zastwo bash 100", "skill set to 100")
                for n in ("zasfive", "zastwo"):
                    st.sync("set char %s hp 8000" % n)
                    st.sync("restore %s" % n)
                self.assertIn("Only one who has lived five lives", b.sync("ascendance"))

                until(a, "ascendance", ("You ascend!",))
                self.assertRegex(a.sync("affects"), r"Ascendance: an extra attack each round, 25% "
                                                    r"more damage, no stun or lag, \d more rounds?\.")
                self.assertRegex(a.sync("cd"), r"Ascendance\s+ready in 29m \d\ds")
                self.assertIn("You can use ascendance again in", a.sync("ascendance"))
                # A bash finds nothing to hold.
                said = b.sync("bash zasfive")
                self.assertIn("Zasfive is ascendant; your bash finds nothing to hold.", said)
                st.sync("peace")


# ---------------------------------------------------------------------------
# Review fixes (2026-12-01)

class ReviewSourceTests(unittest.TestCase):
    def test_the_grant_goes_by_a_release_mask(self) -> None:
        abilities = src("abilities.c")
        grant = body(abilities, "void abilities_launch_login(")
        self.assertIn("missing = new_ability_releases( ) & ~was;", grant)
        self.assertIn("!( missing & new_ability_release_bit( new_ability_table[row].version ) )",
                      grant)
        self.assertNotIn("version <= was", grant)
        save = src("save.c")
        self.assertIn('KEY( "AbilRel", ch->pcdata->abilities_released, fread_number( fp ) );', save)
        self.assertIn('fprintf( fp, "AbilRel %d\\n", ch->pcdata->abilities_released );', save)
        self.assertIn("abilities_release_load( ch );", save)
        load = body(abilities, "void abilities_release_load(")
        self.assertIn("&= upto", load)

    def test_a_pick_at_no_level_counts_for_nothing(self) -> None:
        live = body(legacy(), "static bool legacy_pick_live(")
        self.assertIn("lv >= 0 && lv < LEVEL_IMMORTAL", live)
        skills = src("skills.c")
        for fn in ("void do_spells(", "void do_skills("):
            # Stage 3a's final form: the level read through class_skill_level
            # and anything outside 0..58 skipped before it indexes a column.
            # Since 2026-12-02 through skill_list_slot, which starts from
            # class_skill_level and adds the full kit's lists.
            code = body(skills, fn)
            self.assertIn("lev = skill_list_slot( ch, sn );", code)
            self.assertIn("if ( lev < 0 || lev >= SKILL_LIST_SLOTS )", code)
            self.assertIn("int lev = class_skill_level( ch, sn );",
                          body(skills, "static int skill_list_slot("))

    def test_a_kept_ability_never_starts_below_twenty(self) -> None:
        # legacy_percent looks the record up; legacy_percent_known floors it
        # (split so a record that cannot be read is never saved as missing).
        self.assertIn("return legacy_percent_known( ch, i, sn );",
                      body(legacy(), "static int legacy_percent("))
        pct = body(legacy(), "static int legacy_percent_known(")
        self.assertIn("return URANGE( LEGACY_DEFAULT_PCT, pct, 100 );", pct)
        self.assertNotIn("LEGACY_MIN_PCT", legacy())
        self.assertIn("never\n    below 20%",
                      (ROOT / "area" / "commands.are").read_text(encoding="latin-1"))

    def test_a_scream_never_moves_a_mobile_at_its_post(self) -> None:
        rooted = body(mind(), "bool panic_rooted(")
        for flag in ("ACT_SENTINEL", "ACT_TRAIN", "ACT_PRACTICE", "ACT_IS_HEALER", "ACT_GAIN",
                     "ACT_QUESTM", "vch->spec_fun != NULL", "pShop != NULL"):
            self.assertIn(flag, rooted)
        self.assertIn("if ( panic_rooted( vch ) )", body(mind(), "static void panic_flee("))
        self.assertIn("!panic_rooted( panic[i] )",
                      body(src("abilities_hero.c"), "void round_effects_pulse("))

    def test_order_dominate_and_practice(self) -> None:
        interp = src("interp.c")
        names = interp[interp.index("order_refused_names[] ="):]
        self.assertIn('"legacy",', names[:names.index("NULL")])
        refused = body(mind(), "static bool dominate_refused(")
        self.assertIn("IS_AFFECTED( ch, AFF_CHARM ) || ch->master == victim", refused)
        practice = body(src("act_info.c"), "void do_practice(")
        self.assertIn("gm_serves && (i < MAX_TEACH)", practice)
        self.assertIn("!str_cmp( what, skill_table[legacy_sn].name )", practice)
        self.assertIn("ability_held_by_right( ch, sn )", body(legacy(), "static void legacy_reopen("))
        self.assertIn("legacy_is_command( line )", body(legacy(), "bool legacy_wizard_takes("))


@unittest.skipIf(SKIP is not None, SKIP or "")
class ReviewLiveTests(unittest.TestCase):
    def test_releases_in_any_order_and_reopened_picks(self) -> None:
        with LiveMud() as mud:
            # Marked 4 but never given releases 2 and 3: given them now.
            make(mud, "Zrvmask", Cla=WARRIOR, Gui=WARRIOR, Levl=58, Room=4207, AbilVer=4,
                 AbilRel=18)
            # A file from before AbilRel, at 4: every release up to it had.
            make(mud, "Zrvold", Cla=WARRIOR, Gui=WARRIOR, Levl=58, Room=4207, AbilVer=4)
            drop_key(mud, "Zrvold", "AbilRel")
            # A thief life's pick a warrior can GAIN, held by the pick alone.
            make(mud, "Zrvreo", Cla=WARRIOR, Gui=WARRIOR, Levl=30, NumRemorts=2,
                 ListRemorts="0 0  2 2 ~", Room=4207, AbilVer=4)
            add_lines(mud, "Zrvreo", ["Legacy 2 'hamstring'", "Sk 50 'hamstring'"])
            for name in ("Zrvmask", "Zrvold", "Zrvreo"):
                with mud.connect(timeout=120) as c:
                    login(c, name, PW)
                    c.sync("look")
                    said = " ".join(c.transcript.split())
                    if name == "Zrvmask":
                        self.assertIn("New abilities are yours, at 20%, free:", said)
                    elif name == "Zrvold":
                        self.assertNotIn("New abilities", said)
                    else:
                        self.assertIn("You can learn Hamstring in this life, so your second "
                                      "life's Legacy pick is open again. GAIN it as your class "
                                      "does.", said)
                    quit_out(c)
            mask = skills_in_file(mud, "Zrvmask")
            for name in ("intimidating roar", "last stand", "bladestorm", "heroism"):
                self.assertEqual(mask.get(name), 20, name)
            # Releases 2 and 3 given now: 1 to 4 (stage 3b's rows are 3).
            self.assertIn("\nAbilRel 30\n", file_text(mud, "Zrvmask"))
            for name in ("lure", "disguise", "smoke cloud"):
                self.assertEqual(mask.get(name), 20, name)
            self.assertNotIn("heroism", skills_in_file(mud, "Zrvold"))
            reo = file_text(mud, "Zrvreo")
            self.assertNotIn("\nLegacy 2 ", reo)
            self.assertNotIn("hamstring", skills_in_file(mud, "Zrvreo"))

    def test_the_wizard_lets_commands_by_name_through(self) -> None:
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zrvwiz", Cla=WARRIOR, Gui=WARRIOR, Levl=30, NumRemorts=1,
                 ListRemorts="0 0 ~", Room=GALLERY, AbilVer=4)
            with mud.connect(timeout=120) as c:
                login(c, "Zrvwiz", PW)
                opts = numbered(c.sync("legacy"))
                self.assertIn("sleep", opts)
                self.assertIn("You go to sleep", c.sync("sleep"))
                c.sync("wake")
                self.assertIn("Keep Sleep from your mage life?", c.sync(str(opts["sleep"][0])))
                self.assertIn("Legacy closed.", c.sync("done"))
                quit_out(c)
            self.assertNotIn("\nLegacy 1 ", file_text(mud, "Zrvwiz"))

    def test_beside_a_shop_list_is_the_shops(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zrvshop", Cla=WARRIOR, Gui=WARRIOR, Levl=30, NumRemorts=1,
                 ListRemorts="0 0 ~", Room=MAGIC_SHOP, AbilVer=4)
            with mud.connect(timeout=120) as c:
                login(c, "Zrvshop", PW)
                page = c.sync("legacy")
                self.assertIn("beside a shop LIST is the shop's: type LEGACY", page)
                listed = c.sync("list")
                self.assertNotIn("Keep one of these", listed)
                self.assertIn("fly", listed.lower())
                self.assertIn("Keep one of these", c.sync("legacy"))
                self.assertIn("Legacy closed.", c.sync("done"))
                quit_out(c)

    def test_a_short_remort_list_records_where_the_life_is_written(self) -> None:
        with LiveMud() as mud:
            # Two remorts, one life written down (a file from before the list).
            make(mud, "Zrvshort", Cla=WARRIOR, Gui=WARRIOR, Levl=56, NumRemorts=2,
                 ListRemorts="0 0 ~", Room=4207, AbilVer=4)
            with mud.connect(timeout=120) as c:
                login(c, "Zrvshort", PW)
                said = " ".join(c.sync("remort %s cleric cleric human" % PW).split())
                self.assertIn("remorted to level 3", said)
                self.assertIn("The life you have left, a warrior of the warriors' guild, gives "
                              "you a Legacy pick", said)
                quit_out(c)
            text = file_text(mud, "Zrvshort")
            self.assertRegex(text, r"\nLegacyLife 2 1 \d+\n")
            self.assertIn("\nLegacyPct 2 80 'sword'\n", text)


if __name__ == "__main__":
    unittest.main()
