"""The new abilities, phase 1 (owner, 2026-12-01).

Fifteen skills and spells and what they stand on: round-length effects,
silence, cooldowns that survive logout and the launch grant for characters
older than the release (the agents' notes, "New Abilities: Round Effects,
Silence, Cooldowns, The Launch Grant"). Synthetic Z characters in
disposable worlds.
"""
from __future__ import annotations

import json
import re
import sys
import time
import unittest
from pathlib import Path

from live_mud import (IAC, DO, TELOPT_GMCP, LiveMud, advance, advance_until,
                      create_character, login, patch_player_file, skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
sys.path.insert(0, str(ROOT / "webadmin"))
import help_index  # noqa: E402

SKIP = skip_reason()
PW = "Zabilpw12"
GALLERY = 32701         # fixture world: the sparring gallery
ARENA = 32711           # fixture world: the duelling ring (ROOM_ARENA)
GUARD = 32700           # the sparring guard
HEDGE_MAGE = 32702      # a level 2 spec_cast_mage
MOBLIN = 30226          # a Hyrule native

# name: (levels by class mage..necro, 62 = none)
NEW = {
    "provoke": [62, 62, 62, 20, 26, 62],
    "hamstring": [62, 62, 24, 22, 62, 62],
    "sweeping strike": [62, 62, 62, 28, 62, 62],
    "bulwark": [62, 62, 62, 33, 62, 62],
    "headsman's blow": [62, 62, 62, 42, 62, 62],
    "war cry": [62, 62, 62, 52, 62, 62],
    "circle": [62, 62, 21, 62, 62, 62],
    "throat jab": [62, 62, 33, 36, 62, 62],
    "tumble": [62, 62, 44, 62, 62, 62],
    "renewal": [62, 18, 62, 62, 62, 62],
    "aegis": [62, 27, 62, 62, 62, 62],
    "guardian angel": [62, 52, 62, 62, 62, 62],
    "still mind": [62, 62, 62, 62, 40, 62],
    "mana ward": [48, 62, 62, 62, 62, 62],
    "corpse burst": [62, 62, 62, 62, 62, 53],
}


def src(name: str) -> str:
    return (SRC / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start)]


def skill_rows() -> dict:
    const = re.sub(r"/\*.*?\*/", " ", src("const.c"), flags=re.S)
    start = const.index("skill_table     [MAX_SKILL]")
    table = const[start:const.index("\n};", start)]
    rows = {}
    for m in re.finditer(r'\{\s*"([^"]+)",\s*\{([^}]*)\},\s*\{([^}]*)\},\s*(\w+),\s*(\w+),'
                         r'\s*(\w+),\s*([&\w]+),\s*SLOT\(\s*(\d+)\),\s*(\d+),\s*(\d+),', table):
        rows[m.group(1)] = {
            "levels": [int(x) for x in m.group(2).split(",")],
            "ratings": [int(x) for x in m.group(3).split(",")],
            "fun": m.group(4), "beats": int(m.group(10)), "slot": int(m.group(8)),
        }
    return rows


class SourceTests(unittest.TestCase):
    def test_the_fifteen_have_their_classes_levels_and_a_delay(self) -> None:
        rows = skill_rows()
        for name, levels in NEW.items():
            with self.subTest(name=name):
                self.assertIn(name, rows)
                self.assertEqual(rows[name]["levels"], levels)
                # Owner, 2026-12-01: nothing can be used without its delay.
                self.assertGreater(rows[name]["beats"], 0)
                for c, lv in enumerate(levels):
                    self.assertEqual(rows[name]["ratings"][c] > 0, lv < 62, (name, c))
        self.assertEqual(rows["silence"]["levels"], [72] * 6)
        slots = [r["slot"] for r in rows.values() if r["slot"]]
        self.assertEqual(len(slots), len(set(slots)), "a spell slot is used twice")
        merc = src("merc.h")
        # Stage 3a raised it (tests/test_new_abilities_stage3a.py).
        self.assertGreaterEqual(int(re.search(r"#define MAX_SKILL\s+(\d+)", merc).group(1)), 250)
        self.assertGreaterEqual(int(re.search(r"#define MAX_SKILL\s+(\d+)", merc).group(1)), len(rows))

    def test_every_one_is_sold_and_practised_by_a_trainer(self) -> None:
        from test_class_skill_coverage import tables, serves, GUILDS
        _, groups, order, trainers = tables()
        for name, levels in NEW.items():
            for cls, lv in enumerate(levels):
                if lv >= 62:
                    continue
                with self.subTest(name=name, cls=cls):
                    sold = taught = False
                    for t in trainers:
                        if not any(serves(t, cls, g) for g in GUILDS[cls]):
                            continue
                        taught |= name in t[2]
                        for g in t[3]:
                            sold |= g == name or (g in groups and name in groups[g][1]
                                                  and groups[g][0][cls] > 0)
                    self.assertTrue(sold and taught, (name, cls))

    def test_the_help_and_the_index(self) -> None:
        entries = help_index.load_helps(ROOT / "area")
        for topic in list(NEW) + ["new abilities", "cooldowns", "cd", "headsman", "sweep",
                                  "jab", "warcry", "stillmind"]:
            with self.subTest(topic=topic):
                self.assertIsNotNone(help_index.lookup(entries, topic, 1), topic)
        page = help_index.lookup(entries, "new abilities", 1).text
        for name in NEW:
            self.assertIn(name.title().replace("'S", "'s"), page)
        self.assertIn("NEW", (ROOT / "area" / "toc.are").read_text(encoding="latin-1")
                      .split("-1 NEWS~", 1)[1][:600])
        self.assertIn("@ 20261201newabilities 2026-12-01",
                      (ROOT / "area" / "changes.dat").read_text(encoding="latin-1"))

    def test_round_effects_count_in_rounds_and_are_never_copied_or_saved(self) -> None:
        handler = body(src("handler.c"), "void affect_to_char( CHAR_DATA *ch, AFFECT_DATA *paf )")
        self.assertNotIn("rounds", handler)
        rounds = src("abilities_round.c")
        self.assertIn("ch->affected->rounds = sh_int_clamp(", rounds)
        violence = body(src("fight.c"), "void violence_update( void )")
        self.assertLess(violence.index("( victim = ch->fighting ) == NULL"),
                        violence.index("round_effects_update( ch );"))
        update = src("update.c")
        self.assertIn("if ( round_affect_holds( ch, paf ) )\n\t\tcontinue;", update)
        save = src("save.c")
        # Round effects and a set's bonus: affect_is_unsaved, one rule for
        # the AffD writer and the AfBy bits (review, Dec 4, 2026).
        self.assertIn("if ( affect_is_unsaved( paf ) )", save)
        self.assertIn("paf->rounds > 0", body(src("handler.c"), "bool affect_is_unsaved("))

    def test_silence_stops_cast_and_every_mobile_caster(self) -> None:
        cast = body(src("magic.c"), "void do_cast(")
        self.assertLess(cast.index("is_silenced( ch )"), cast.index("ch->mana < mana"))
        special = src("special.c")
        names = re.findall(r"^bool (spec_(?:cast|breath)_\w+)\(", special, re.M)
        self.assertGreaterEqual(len(names), 13)
        for name in names:
            with self.subTest(spec=name):
                fn = body(special, "bool %s(" % name)
                self.assertIn("if ( is_silenced( mob ) )", fn.split("\n", 6)[3] + fn[:300])
        self.assertIn("if ( is_silenced( mob ) )", body(special, "static bool dragon("))

    def test_safeguards(self) -> None:
        rounds = src("abilities_round.c")
        for fn in ("void do_jab(", "void do_hamstring("):
            text = body(rounds, fn)
            # Between players the ordinary PK window, is_safe, and nothing
            # more (review, 2026-12-01): blindness's level gap is gone.
            self.assertIn("strike_refused( ch, victim )", text)
            self.assertNotIn("pvp_level_gap_refuses", text)
            self.assertIn("hyrule_native( victim )", text)
            self.assertLess(text.index("hyrule_native"), text.index("WAIT_STATE"))
        self.assertIn("is_safe( ch, victim )", body(rounds, "static bool strike_refused("))
        flee = body(src("fight.c"), "void do_flee(")
        self.assertLess(flee.index("is_held( ch )"), flee.index("move_char( ch, door"))
        ready = body(rounds, "bool ability_ready(")
        self.assertIn("if ( IS_NPC(ch) || ch->pcdata == NULL )\n        return false;", ready)
        # Every command goes through ability_ready, and through WAIT_STATE.
        for fn in re.findall(r"^void (do_\w+)\( CHAR_DATA", rounds, re.M):
            if fn == "do_cooldowns":
                continue
            text = body(rounds, "void %s(" % fn)
            with self.subTest(fn=fn):
                self.assertIn("ability_ready( ch,", text)
                self.assertIn("WAIT_STATE( ch, skill_table[", text)
        # Headsman's refund is only part of the lag.
        self.assertIn("skill_table[gsn_headsmans_blow].beats / 2", body(rounds, "void do_headsman("))
        interp = src("interp.c")
        self.assertIn("if ( bulwark_refuses( ch, cmd_table[cmd].do_fun ) )", interp)

    def test_the_wards_share_one_floor_and_the_angel_comes_before_death(self) -> None:
        fight = body(src("fight.c"), "bool damage(")
        self.assertLess(fight.index("hyrule_blow_turned_aside"), fight.index("ability_absorb("))
        self.assertLess(fight.index("ability_absorb("), fight.index("dam_message( ch, victim, dam, dt, immune )"))
        self.assertLess(fight.index("guardian_angel_save( victim )"),
                        fight.index("victim->level >= LEVEL_IMMORTAL || is_creator_in_person"))
        steps = body(src("fight.c"), "static int blow_before_armor(")
        self.assertLess(steps.index("blow_ward_cut("), steps.index("ability_bulwark_ward("))
        rules = src("combat_rules.h")
        self.assertIn("#define WARD_FLOOR_PCT    25", rules)

    def test_the_grant_table_marker_and_remort(self) -> None:
        abilities = src("abilities.c")
        table = abilities[abilities.index("new_ability_table[] ="):]
        table = table[:table.index("};")]
        self.assertEqual(sorted(re.findall(r'\{ "([^"]+)",\s+1 \}', table)), sorted(NEW))
        # Stage 3a's rows are release 2, stage 4's release 4
        # (tests/test_new_abilities_stage3a.py, _stage4.py).
        self.assertRegex(src("merc.h"), r"#define NEW_ABILITIES_VERSION   \d+\b")
        save = src("save.c")
        self.assertIn('fprintf( fp, "AbilVer %d\\n", ch->pcdata->abilities_version );', save)
        self.assertIn('KEY( "AbilVer", ch->pcdata->abilities_version, fread_number( fp ) );', save)
        self.assertIn("\"Cool %ld '%s'\\n\"", save)
        remort = body(src("act_info.c"), "void do_remort(")
        self.assertNotIn("abilities_version", remort)
        self.assertNotIn("cooldown", remort)

    def test_gmcp_and_the_mudlet_package_know_rounds_and_cooldowns(self) -> None:
        gmcp = body(src("gmcp.c"), "void gmcp_send_affects(")
        self.assertIn('",\\"rounds\\":"', gmcp)
        self.assertIn('",\\"cooldowns\\":["', gmcp)
        xml = (ROOT / "mudlet" / "package" / "TimesOfChaos.xml").read_text(encoding="utf-8")
        self.assertIn("tonumber(affect.rounds)", xml)
        self.assertIn("payload.cooldowns", xml)
        version = re.search(r'TOC_MUDLET_PACKAGE_VERSION "([\d.]+)"', src("gmcp.c")).group(1)
        # At least 1.5.20, which brought rounds and cooldowns; later
        # packages keep them (the dungeon maps made 1.5.21, 2026-12-02).
        self.assertGreaterEqual(tuple(map(int, version.split("."))), (1, 5, 20))
        self.assertIn('tocMudlet.version = "%s"' % version, xml)
        self.assertIn('version = "%s"' % version,
                      (ROOT / "mudlet" / "package" / "config.lua").read_text(encoding="utf-8"))

    def test_cooldowns_command(self) -> None:
        interp = src("interp.c")
        self.assertIn('{ "cooldowns",      do_cooldowns,   POS_DEAD,        1,', interp)
        self.assertIn('{ "cd",             do_cooldowns,   POS_DEAD,        1,', interp)


# ---------------------------------------------------------------------------

def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def drop_key(mud, name: str, key: str) -> None:
    path = mud.player_dir / name
    lines = [line for line in path.read_text(encoding="latin-1").split("\n")
             if line.split(" ")[0] != key]
    path.write_text("\n".join(lines), encoding="latin-1")


def skills_in_file(mud, name: str) -> dict:
    text = (mud.player_dir / name).read_text(encoding="latin-1")
    return {m.group(2): int(m.group(1)) for m in re.finditer(r"^Sk (\d+) '(.+)'$", text, re.M)}


def pools(text: str) -> tuple[int, int]:
    found = re.findall(r"<(\d+)hp (\d+)m", text)
    assert found, text[-300:]
    hp, mana = found[-1]
    return int(hp), int(mana)


def until(client, command: str, wanted: tuple, tries: int = 6) -> str:
    """Type a skill until it lands (a 100% skill still misses 1 in 100)."""
    said = ""
    for _ in range(tries):
        said = client.sync(command)
        if any(w in said for w in wanted):
            return said
    raise AssertionError("%r never answered %r:\n%s" % (command, wanted, said[-1500:]))


def gmcp_affects(client) -> dict:
    found = [b.decode("latin-1").split(" ", 1)[1] for b in client.subnegotiations(TELOPT_GMCP)
             if b.decode("latin-1").startswith("Char.Affects ")]
    assert found, "no Char.Affects was sent"
    return json.loads(found[-1])


@unittest.skipIf(SKIP is not None, SKIP or "")
class LaunchGrantTests(unittest.TestCase):
    def test_old_characters_get_what_their_level_allows_once(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zgrantwar", Cla=3, Gui=3, Levl=30, Room=4207)
            make(mud, "Zgrantclr", Cla=1, Gui=1, Levl=30, Room=4207)
            make(mud, "Zgrantnew", Cla=3, Gui=3, Room=4207)
            # A new character is marked at creation and given nothing.
            new_text = (mud.player_dir / "Zgrantnew").read_text(encoding="latin-1")
            self.assertRegex(new_text, r"\nAbilVer \d+\n")
            self.assertNotIn("'provoke'", new_text)
            # The two old ones: files from before the release.
            for name in ("Zgrantwar", "Zgrantclr"):
                drop_key(mud, name, "AbilVer")

            with mud.connect(timeout=120) as c:
                login(c, "Zgrantwar", PW)
                c.sync("look")
                said = c.transcript
                self.assertIn("NEW ABILITIES HAVE ARRIVED", said)
                self.assertRegex(said, r"provoke.*hamstring.*sweeping strike")
                self.assertRegex(said, r"bulwark\S* at level 33")
                self.assertIn("HELP NEW ABILITIES", said)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            sk = skills_in_file(mud, "Zgrantwar")
            for name in ("provoke", "hamstring", "sweeping strike"):
                self.assertEqual(sk.get(name), 20, name)
            for name in ("bulwark", "throat jab", "headsman's blow", "circle", "tumble"):
                self.assertNotIn(name, sk)
            self.assertRegex((mud.player_dir / "Zgrantwar").read_text(encoding="latin-1"), r"\nAbilVer \d+\n")

            # A second login grants nothing more and says nothing.
            with mud.connect(timeout=120) as c:
                login(c, "Zgrantwar", PW)
                c.sync("look")
                self.assertNotIn("NEW ABILITIES HAVE ARRIVED", c.transcript)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertEqual(skills_in_file(mud, "Zgrantwar"), sk)

            # A cleric's spells come with their one-spell groups known.
            with mud.connect(timeout=120) as c:
                login(c, "Zgrantclr", PW)
                c.sync("look")
                self.assertIn("NEW ABILITIES HAVE ARRIVED", c.transcript)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            text = (mud.player_dir / "Zgrantclr").read_text(encoding="latin-1")
            self.assertIn("Sk 20 'renewal'", text)
            self.assertIn("Sk 20 'aegis'", text)
            self.assertNotIn("'guardian angel'", text)
            self.assertIn("Gr 'mending'", text)
            self.assertIn("Gr 'warding'", text)

            # The new character's first real login: nothing.
            with mud.connect(timeout=120) as c:
                login(c, "Zgrantnew", PW)
                c.sync("look")
                self.assertNotIn("NEW ABILITIES HAVE ARRIVED", c.transcript)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertNotIn("'provoke'", (mud.player_dir / "Zgrantnew").read_text(encoding="latin-1"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class WarriorAndThiefTests(unittest.TestCase):
    def test_the_fighters_abilities(self) -> None:
        # A frozen test clock: rounds and ticks happen only when advance()
        # runs them, so every count below is exact (CI, 2026-12-01: a
        # loaded runner's late rounds failed the waits this test had).
        with LiveMud(fixtures=True, clock="freeze",
                     extra_env={"TOC_SILENCE_ROUNDS": "6", "TOC_HAMSTRING_ROUNDS": "20"}) as mud:
            make(mud, "Zabstaff", Levl=70, Room=GALLERY)
            make(mud, "Zabwar", Cla=3, Gui=3, Levl=55, Room=GALLERY, Wimpy=0)
            make(mud, "Zabthief", Cla=2, Gui=2, Levl=50, Room=GALLERY, Wimpy=0)
            make(mud, "Zabmage", Cla=0, Gui=0, Levl=40, Room=ARENA, Wimpy=0)
            make(mud, "Zabcaster", Cla=0, Gui=0, Levl=47, Room=ARENA, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as w, \
                    mud.connect(timeout=120) as t:
                w.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
                login(st, "Zabstaff", PW)
                login(w, "Zabwar", PW)
                login(t, "Zabthief", PW)
                for n in ("zabwar", "zabthief"):
                    st.must(f"set skill {n} all 100", "skills set to 100")
                    st.sync(f"set char {n} hp 4000")
                    st.sync(f"restore {n}")
                st.must("set skill zabwar 'war cry' 100", "skill set to 100")
                st.must("set skill zabwar headsman 100", "skill set to 100")
                for vnum in (3702, 3704, 3701):
                    st.must(f"load obj {vnum}", "You create")
                st.sync("give sword zabwar")
                st.sync("give shield zabwar")
                st.sync("give dagger zabthief")
                w.must("wield sword", "You wield")
                w.must("wear shield", "as a shield")
                t.must("wield dagger", "You wield")
                t.sync("follow zabwar")
                w.must("group zabthief", "joins your group")
                st.must(f"load mob {GUARD}", "You create")
                # A guard to outlast every ability below.
                st.sync("set mob sparring hp 60000")
                st.sync("restore sparring")

                # The thief starts it; Provoke turns the guard on the warrior.
                t.sync("kill guard")
                until(w, "provoke", ("turns on you",))
                self.assertIn("Fighting: Zabwar", st.sync("stat mob sparring"))

                # Bulwark: a round effect, a cooldown, no attacking skills.
                # Raised in the fight, where rounds count and a tick cannot
                # end it early.
                until(w, "bulwark", ("brace behind",))
                self.assertIn("braced behind your shield", w.sync("bash guard"))
                aff = w.sync("affects")
                self.assertIn("Bulwark: 40% less damage taken, no offensive skills, 4 more rounds.", aff)
                self.assertRegex(aff, r"Cooling down:\n\r?  Bulwark\s+ready in 1m \d\ds")
                self.assertRegex(w.sync("cd"), r"Bulwark\s+ready in \d+m \d\ds")
                payload = gmcp_affects(w)
                rounds = [a for a in payload["affects"] if a.get("rounds")]
                self.assertEqual(rounds[0]["name"], "bulwark", payload)
                self.assertEqual(payload["cooldowns"][0]["name"], "bulwark", payload)
                self.assertGreater(payload["cooldowns"][0]["seconds"], 30)
                # Bulwark's rounds run out in the fight: three rounds leave
                # one, the fourth ends it.
                advance(st, rounds=3)
                self.assertIn("no offensive skills, 1 more round.", w.sync("affects"))
                mark = len(w.transcript)
                advance(st, rounds=1)
                self.assertIn("You lower your guard from behind your shield.", w.heard(mark))
                self.assertNotIn("Bulwark:", w.sync("affects"))

                # Sweep, twice straight off: the second waits out the first's lag.
                mark = len(w.transcript)
                swept = re.compile(r"sweep your weapon round|your sweep goes wide|too tired")
                started = time.monotonic()
                w.send("sweep")
                w.send("sweep")
                while time.monotonic() - started < 30:
                    w.drain(0.5)
                    if len(swept.findall(w.transcript[mark:])) >= 2:
                        break
                elapsed = time.monotonic() - started
                self.assertEqual(len(swept.findall(w.transcript[mark:])), 2, w.transcript[mark:][-1500:])
                self.assertGreater(elapsed, 4.0)

                # Circle: the guard is fighting the warrior, not the thief.
                until(t, "circle guard", ("Your circle", "slip round behind"))
                # Hamstring and Throat Jab land on the guard.
                until(t, "hamstring guard", ("cut a sparring guard's hamstring",))
                stat = st.sync("stat mob sparring")
                self.assertRegex(stat, r"Affect 2:.*\bhold\b")
                self.assertIn("Spell: 'hamstring' modifies dexterity by -2", stat)
                until(t, "jab guard", ("gags and cannot speak",))
                self.assertIn("Spell: 'silence'", st.sync("stat mob sparring"))
                # Tumble.
                until(t, "tumble", ("rolling tumble",))
                self.assertIn("Tumble: far harder to hit, 3 more rounds.", t.sync("affects"))

                # War Cry stirs the group in the room.
                until(w, "warcry", ("terrible war cry",))
                self.assertIn("'war cry'", t.sync("affects"))
                self.assertRegex(w.sync("cooldowns"), r"War Cry\s+ready in \d+m \d\ds")

                # Headsman's Blow, only on a foe under a fifth of its health:
                # a fresh guard, with a maximum far above what it has.
                st.sync("peace")
                for _ in range(3):
                    if "aren't here" in st.sync("slay sparring"):
                        break
                st.must(f"load mob {GUARD}", "You create")
                self.assertIn("not weak enough yet", w.sync("headsman guard"))
                st.sync("set mob sparring hp 60000")
                said = until(w, "headsman guard", ("raise your weapon high",))
                self.assertRegex(w.drain(1.0) + said, r"headsman's blow|weapon high")
                st.sync("peace")

                # Hyrule's own are immune to Throat Jab and Hamstring.
                st.must(f"load mob {MOBLIN}", "You create")
                self.assertIn("no jab will silence it", t.sync("jab moblin"))
                self.assertIn("finds no tendon", t.sync("hamstring moblin"))
                st.sync("slay moblin")

                # Players: the ordinary PK window -- in an arena, anyone,
                # three levels apart included (blindness's gap refused it).
                st.sync(f"transfer zabthief {ARENA}")
                with mud.connect(timeout=120) as m, mud.connect(timeout=120) as m2:
                    login(m, "Zabmage", PW)
                    login(m2, "Zabcaster", PW)
                    for n in ("zabmage", "zabcaster"):
                        st.sync(f"set char {n} hp 4000")
                        st.sync(f"restore {n}")
                    st.sync("set skill zabmage 'magic missile' 100")
                    until(t, "jab zabcaster", ("gags and cannot speak",))
                    until(t, "hamstring zabcaster", ("cut Zabcaster's hamstring",))
                    st.sync(f"at {ARENA} peace")
                    until(t, "hamstring zabmage", ("cut Zabmage's hamstring",))
                    self.assertIn("hamstrung leg will not carry you away", m.sync("flee"))
                    self.assertIn("Hamstring: cannot flee, DEX -2, 20 more rounds.", m.sync("affects"))
                    until(t, "jab zabmage", ("gags and cannot speak",))
                    st.sync("peace")
                    said = m.sync("cast 'magic missile' zabthief")
                    self.assertIn("will not shape the words of a spell", said)
                    self.assertIn("Throat Jab: silenced, 6 more rounds.", m.sync("affects"))

                # The cooldown is kept over a quit.
                w.send("quit")
                self.assertTrue(w.wait_closed())
            # War Cry's ten minutes outlast the fight (Bulwark's may not).
            self.assertRegex((mud.player_dir / "Zabwar").read_text(encoding="latin-1"),
                             r"\nCool \d+ 'war cry'\n")
            with mud.connect(timeout=120) as w:
                login(w, "Zabwar", PW)
                self.assertRegex(w.sync("cooldowns"), r"War Cry\s+ready in \d+m \d\ds")
                self.assertIn("You can use war cry again in", w.sync("warcry"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class CasterAndMonkTests(unittest.TestCase):
    def test_the_spells_and_still_mind(self) -> None:
        # Frozen: a tick or a round comes only from advance().
        with LiveMud(fixtures=True, clock="freeze") as mud:
            make(mud, "Zcastaff", Levl=70, Room=GALLERY)
            for name, cls, level in (("Zcaswar", 3, 55), ("Zcascler", 1, 55), ("Zcasmonk", 4, 45),
                                     ("Zcasmage", 0, 50), ("Zcasnec", 5, 55), ("Zcasthief", 2, 50)):
                make(mud, name, Cla=cls, Gui=cls, Levl=level, Room=GALLERY, Wimpy=0)
            names = ("Zcaswar", "Zcascler", "Zcasmonk", "Zcasmage", "Zcasnec", "Zcasthief")
            clients = {}
            with mud.connect(timeout=120) as st:
                login(st, "Zcastaff", PW)
                for name in names:
                    clients[name] = mud.connect(timeout=120)
                    login(clients[name], name, PW)
                    n = name.lower()
                    st.must(f"set skill {n} all 100", "skills set to 100")
                    st.sync(f"set char {n} hp 4000")
                    st.sync(f"set char {n} mana 4000")
                    st.sync(f"restore {n}")
                st.must("set skill zcascler 'guardian angel' 100", "skill set to 100")
                st.must("set skill zcastaff blindness 100", "blindness skill is now 100")
                st.must("set skill zcasnec 'corpse burst' 100", "skill set to 100")
                w, cl, mo = clients["Zcaswar"], clients["Zcascler"], clients["Zcasmonk"]
                ma, ne, th = clients["Zcasmage"], clients["Zcasnec"], clients["Zcasthief"]
                try:
                    # A round effect raised out of a fight ends at the next
                    # tick, and rounds out of a fight do not count it down.
                    until(th, "tumble", ("rolling tumble",))
                    self.assertIn("Tumble: far harder to hit, 3 more rounds.", th.sync("affects"))
                    advance(st, rounds=4)
                    self.assertIn("Tumble: far harder to hit, 3 more rounds.", th.sync("affects"))
                    mark = len(th.transcript)
                    advance(st, ticks=1)
                    self.assertIn("You stop tumbling and find your feet.", th.heard(mark))
                    self.assertNotIn("Tumble:", th.sync("affects"))

                    # Blows must land for there to be something to mend. Out
                    # of a fight Renewal ends at the next tick, which under
                    # the frozen clock comes only when the test runs one.
                    for skill in ("parry", "dodge", "'shield block'"):
                        st.sync(f"set skill zcaswar {skill} 0")
                    st.sync("load obj 3702")
                    st.sync("give sword zcaswar")
                    w.sync("wield sword")
                    st.must(f"load mob {GUARD}", "You create")
                    # Renewal on the warrior, who then fights at once; Aegis
                    # in the fight.
                    until(cl, "cast renewal zcaswar", ("renewing warmth settles",))
                    self.assertIn("Renewal is already mending Zcaswar", cl.sync("cast renewal zcaswar"))
                    self.assertRegex(w.sync("affects"), r"Renewal: mending \d+\+d6 a round, 8 more rounds\.")
                    w.sync("kill guard")
                    # It mends only a hurt warrior: within its eight rounds.
                    advance_until(st, w, "Renewal mends your wounds", limit=8)
                    until(cl, "cast aegis zcaswar", ("shimmering aegis forms",))
                    self.assertIn("An aegis already shields Zcaswar", cl.sync("cast aegis zcaswar"))
                    self.assertRegex(w.sync("affects"), r"Spell: 'aegis' absorbs \d+ more damage")
                    advance_until(st, w, "Your aegis absorbs the blow", "Your aegis shatters",
                                  limit=20)
                    st.sync("peace")

                    # Mana Ward: blows come off the mana while it stands.
                    until(ma, "cast 'mana ward'", ("humming ward",))
                    self.assertIn("takes half of each blow from your mana", ma.sync("affects"))
                    for skill in ("parry", "dodge", "'shield block'"):
                        st.sync(f"set skill zcasmage {skill} 0")
                    # The guard made the mage's better for this bout: a level-27
                    # guard was turned aside by the level gap alone (parry,
                    # dodge and block at 0 still take the levels between),
                    # and on a loaded machine no blow landed in the time
                    # looked at (2026-12-01). Its own level again after.
                    st.sync("set mob guard level 60")
                    _, before = pools(ma.sync("look"))
                    mark = len(ma.transcript)
                    ma.sync("kill guard")
                    # Round by round until a blow has landed (at most twelve).
                    seen = []
                    for _ in range(12):
                        advance(st, rounds=1)
                        seen = [int(m) for m in re.findall(r"<\d+hp (\d+)m", ma.heard(mark))]
                        if seen and min(seen) < before - 5:
                            break
                    st.sync("peace")
                    st.sync("set mob guard level 27")
                    # A guard's blow of a dozen hit points takes a dozen mana.
                    self.assertLess(min(seen), before - 5, "no blow came off the mana")
                    until(ma, "cast 'mana ward'", ("let your mana ward fall",))

                    # Still Mind clears blindness and heals, then waits.
                    for _ in range(8):
                        st.sync("cast blindness zcasmonk")
                        if "Spell: 'blindness'" in mo.sync("affects"):
                            break
                    self.assertIn("Spell: 'blindness'", mo.sync("affects"))
                    st.sync("set char zcasmonk hp 4000")
                    mo_hp, mo_mana = pools(mo.sync("look"))
                    said = until(mo, "stillmind", ("Your mind goes still",))
                    self.assertIn("what ailed you falls away", said)
                    self.assertNotIn("'blindness'", mo.sync("affects"))
                    self.assertRegex(mo.sync("cd"), r"Still Mind\s+ready in 1m \d\ds")
                    self.assertIn("You can use still mind again in", mo.sync("stillmind"))

                    # Corpse Burst: a mobile's corpse goes up against every
                    # mobile fighting the necromancer or the group.
                    ne.sync("kill guard")
                    st.must(f"load mob {HEDGE_MAGE}", "You create")
                    st.sync("slay hedge")
                    self.assertIn("corpse of a hedge mage", ne.sync("look"))
                    said = until(ne, "cast 'corpse burst'", ("bursts in a spray",))
                    ne.drain(1.0)
                    self.assertIn("corpse burst", ne.transcript[-3000:])
                    self.assertNotIn("corpse of a hedge mage", ne.sync("look"))
                    self.assertIn("no corpse here to burst", ne.sync("cast 'corpse burst'"))
                    st.sync("peace")

                    # Guardian Angel turns a killing blow aside, once, and waits.
                    # The angel lasts a tick (twenty seconds here), so the
                    # fight is set up first and the angel cast just before
                    # it, and the guard is made the monk's better: a level-45
                    # monk parried, dodged and blocked a low guard four
                    # rounds in five with every defence at 0, and the angel
                    # went before the killing blow came (2026-12-01).
                    st.sync(f"goto {ARENA}")
                    st.must(f"load mob {GUARD}", "You create")
                    st.sync("set mob guard level 60")
                    for skill in ("parry", "dodge", "'shield block'", "'iron skin'"):
                        st.sync(f"set skill zcasmonk {skill} 0")
                    st.sync("set char zcasmonk hp 30")
                    st.sync("restore zcasmonk")
                    until(cl, "cast 'guardian angel' zcasmonk", ("guardian angel watches over",))
                    st.sync(f"transfer zcasmonk {ARENA}")
                    mark = len(mo.transcript)
                    mo.send("kill guard")
                    advance_until(st, mo, "the killing blow turns aside", limit=30, since=mark)
                    st.sync("peace")
                    self.assertNotIn("'guardian angel'", mo.sync("affects"))
                    self.assertIn("You can use guardian angel again in",
                                  cl.sync("cast 'guardian angel' zcaswar"))
                finally:
                    for c in clients.values():
                        c.close()


@unittest.skipIf(SKIP is not None, SKIP or "")
class SilencedCasterTests(unittest.TestCase):
    def test_a_silenced_mobile_casts_nothing_until_it_can_speak(self) -> None:
        caster = re.compile(r"hedge mage's magic missile|You are blinded")
        with LiveMud(fixtures=True, clock="freeze", extra_env={"TOC_SILENCE_ROUNDS": "20"}) as mud:
            make(mud, "Zsilstaff", Levl=70, Room=GALLERY)
            make(mud, "Zsilthief", Cla=2, Gui=2, Levl=50, Room=GALLERY, Wimpy=0)
            make(mud, "Zsilwar", Cla=3, Gui=3, Levl=50, Room=GALLERY, Wimpy=0)
            with mud.connect(timeout=120) as st, mud.connect(timeout=120) as t, \
                    mud.connect(timeout=120) as w:
                login(st, "Zsilstaff", PW)
                login(t, "Zsilthief", PW)
                login(w, "Zsilwar", PW)
                for n in ("zsilthief", "zsilwar"):
                    st.must(f"set skill {n} all 100", "skills set to 100")
                    st.sync(f"set char {n} hp 6000")
                    st.sync(f"restore {n}")
                t.sync("follow zsilwar")
                w.must("group zsilthief", "joins your group")
                st.must(f"load mob {HEDGE_MAGE}", "You create")
                st.sync("set mob hedge hp 200000")
                w.sync("kill hedge")
                t.sync("kill hedge")
                until(t, "jab hedge", ("gags and cannot speak",))
                # Mobile updates still run on the wall clock under a frozen
                # clock, so the mage may have cast during the jabs' lag,
                # before the silence. Zsilwar has typed nothing since KILL:
                # read each connection up to a barrier answered after the
                # jab, so what it was sent before the silence is behind the
                # mark and not taken for a cast inside it.
                t.heard(len(t.transcript))
                w.heard(len(w.transcript))
                mark_t, mark_w = len(t.transcript), len(w.transcript)
                # Twenty rounds of silence. Nineteen of them as whole
                # pulses, so the mobile updates that would have it cast
                # (spec_cast_*) run in them as they would in real time:
                # twelve pulses hold exactly one round.
                advance(st, pulses=12 * 19)
                quiet = t.heard(mark_t) + w.heard(mark_w)
                self.assertIn("Spell: 'silence'", st.sync("stat mob hedge"))
                self.assertIsNone(caster.search(quiet), quiet[-1500:])
                # The twentieth round ends it, and with its voice back it
                # casts again at a mobile update.
                mark_t, mark_w = len(t.transcript), len(w.transcript)
                heard = ""
                for _ in range(40):
                    advance(st, pulses=16)      # a mobile update in each
                    heard = t.heard(mark_t) + w.heard(mark_w)
                    if caster.search(heard):
                        break
                self.assertRegex(heard, caster)
                self.assertNotIn("Spell: 'silence'", st.sync("stat mob hedge"))
                st.sync("peace")



@unittest.skipIf(SKIP is not None, SKIP or "")
class TreasureGoblinTests(unittest.TestCase):
    """Owner, 2026-12-01: hamstring does not work on the treasure goblin --
    nothing holds him -- and he still bolts when struck."""

    def test_source(self) -> None:
        goblin = body(src("goblin.c"), "bool treasure_goblin_refuses_hold(")
        self.assertIn("is_treasure_goblin( victim )", goblin)
        rounds = src("abilities_round.c")
        ham = body(rounds, "void do_hamstring(")
        self.assertLess(ham.index("treasure_goblin_refuses_hold( ch, victim )"),
                        ham.index("WAIT_STATE"))
        # Both of Provoke's passes ask provokable(), which skips him.
        self.assertIn("!is_treasure_goblin( vch )", body(rounds, "static bool provokable("))
        provoke = body(rounds, "void do_provoke(")
        self.assertEqual(provoke.count("provokable( ch, vch )"), 2)

    def test_hamstring_is_refused_and_he_still_runs(self) -> None:
        start = 4202     # east of the Temple: not safe, and he can run from it
        with LiveMud(extra_env={"TOC_GOBLIN_STILL": "1"}) as mud:
            make(mud, "Zgobham", Cla=3, Gui=3, Levl=50, Room=4207)
            make(mud, "Zgobstaff", Levl=70, Room=start)
            with mud.connect(timeout=120) as w, mud.connect(timeout=120) as st:
                login(w, "Zgobham", PW)
                login(st, "Zgobstaff", PW)
                st.sync("scroll 0")
                w.sync("scroll 0")
                self.assertIn("in room %d" % start, st.sync("goblin here"))
                st.must("set skill zgobham hamstring 100", "skill set to 100")
                st.sync(f"transfer zgobham {start}")
                st.must("load obj 3702", "You create")
                st.sync("give sword zgobham")
                w.must("wield sword", "You wield")
                st.sync("set char zgobham move 30000")
                started = time.monotonic()
                said = w.sync("hamstring goblin")
                self.assertIn("nothing will hold a goblin", said)
                self.assertNotIn("hamstring", said.replace("hamstring goblin", ""), said)
                # Refused before it cost anything: no lag on the next command.
                w.sync("look")
                self.assertLess(time.monotonic() - started, 3.0)
                ran = False
                for _ in range(12):
                    status = st.sync("goblin")
                    room = int(re.search(r"is in room (\d+)", status).group(1))
                    st.sync(f"transfer zgobham {room}")
                    reply = w.sync("kill goblin")
                    w.drain(2.0)
                    reply += w.transcript[-2000:]
                    if re.search(r"scurries off|dives through it", reply):
                        ran = True
                        break
                self.assertTrue(ran, "he never ran from a blow")


if __name__ == "__main__":
    unittest.main()
