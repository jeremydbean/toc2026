"""Random dungeons: item sets and theme mastery (src/dungeon_sets.c,
src/dungeon_mastery.c; HELP SETS, HELP MASTERY).

Item sets: two sets a theme, twenty in all (area/dungeon/sets.dat), one for warriors,
thieves and monks and one for mages, clerics and necromancers. An epic or
legendary found in a run of a theme is now and then a set piece aimed at
the finder's class; worn, 2, 4 and all of a set's pieces give bonuses as
character affects of 'set bonus' that come and go with the pieces and are
never saved (the next login makes them again). A slot counts once. Each
set piece keeps back the full set's share of its own ceiling, so a whole
set with every socket filled stays within the legendary cap for every
class (DUNGEON SETS CHECK at levels 20, 40 and 55). Lists show a set piece
green, [Set] or (set); LOOK and COMPARE show the set and its steps.

Theme mastery: each completed run gives its members points in its theme
(Hard twice a Normal run); levels give more damage against the theme's
creatures and more finds in its runs, inside that theme only, and the top
level a title. Saved as DMastery rows; an old file loads as no mastery.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, \
    room_of, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
WEAR = ("You wear", "You wield", "You hold")
CLASSES = ("mage", "cleric", "thief", "warrior", "monk", "necromancer")
SLOTS = ("head", "body", "legs", "feet", "hands", "arms", "about", "waist", "wrist", "finger",
         "neck")
STATS = ("hitroll", "damroll", "hp", "mana", "armour", "saves", "str", "dex", "int", "wis",
         "con")
GREEN = "\x1b[38;5;71m"     # a set piece's soft green


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, start: str) -> str:
    at = text.index(start)
    return text[at:text.index("\n}\n", at)]


def read_sets(text: str) -> dict:
    """sets.dat as the game reads it (dungeon_sets.c dset_parse)."""
    out = {"sets": []}
    cur = None
    for line in text.splitlines():
        line = line.rstrip()
        if not line or (line.startswith("#") and not line.startswith("#SET")):
            continue
        w = line.split()
        if w[0] == "#SET":
            cur = {"id": int(w[1]), "key": w[2], "theme": w[3], "classes": [], "pieces": [],
                   "bonus": {}}
            out["sets"].append(cur)
        elif cur is None:
            out[w[0]] = w[1:]
        elif w[0] == "name":
            cur["name"] = line.split(None, 1)[1]
        elif w[0] == "classes":
            cur["classes"] = w[1:]
        elif w[0] == "piece":
            cur["pieces"].append((w[1], line.split(None, 2)[2]))
        elif w[0] == "bonus":
            cur["bonus"][w[1]] = w[2:]
    return out


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def worn(staff, who: str) -> tuple[int, int, float]:
    """DUNGEON SETS WORN: pieces counted, step and bonus score of the first set."""
    said = staff.must(f"dungeon sets worn {who}", "wears")
    m = re.search(r"#\d+ \w+: (\d+) of \d+, step (\d+), ceilings [\d.]+, score ([\d.]+)", said)
    if not m:
        return 0, 0, 0.0
    return int(m.group(1)), int(m.group(2)), float(m.group(3))


def raw_sync(client, line: str) -> str:
    """The raw reply, escapes kept (as test_dungeon_rarity_lists reads it)."""
    start = len(client.raw)
    client.sync(line)
    text = client.raw[start:].decode("latin-1").replace("\r", "")
    begin = text.index("\n", text.index("The system time is")) + 1
    end = text.rindex("It is ", begin, text.rindex("The system time is"))
    return text[begin:end]


def char_section(text: str) -> str:
    return text[:text.index("#O\n")] if "#O\n" in text else text


class SourceTests(unittest.TestCase):
    def setUp(self) -> None:
        self.sets = read_sets((ROOT / "area" / "dungeon" / "sets.dat").read_text())

    def test_every_theme_has_a_set_for_every_class(self) -> None:
        themes = sorted(p.stem for p in (ROOT / "area" / "dungeon" / "themes").glob("*.dat"))
        self.assertTrue(themes)
        for theme in themes:
            for cls in CLASSES:
                with self.subTest(theme=theme, cls=cls):
                    self.assertTrue([s for s in self.sets["sets"]
                                     if s["theme"] == theme and cls in s["classes"]])

    def test_the_sets_hold_together(self) -> None:
        sets = self.sets["sets"]
        self.assertEqual(len({s["id"] for s in sets}), len(sets))
        self.assertEqual(len({s["key"] for s in sets}), len(sets))
        const = src("const.c")
        for s in sets:
            with self.subTest(set=s["key"]):
                self.assertTrue(4 <= len(s["pieces"]) <= 6)
                slots = [p[0] for p in s["pieces"]]
                self.assertEqual(len(set(slots)), len(slots))
                self.assertTrue(set(slots) <= set(SLOTS))
                for _, name in s["pieces"]:
                    self.assertLessEqual(len(name.rstrip("*")), 36)
                self.assertEqual(set(s["bonus"]), {"2", "4", "full"} if len(slots) > 4
                                 else {"2", "full"})
                for step, words in s["bonus"].items():
                    shares, i = 0, 0
                    while i < len(words):
                        if words[i] == "power":
                            self.assertIn(words[i + 1], ("detect_invis", "detect_hidden",
                                                          "infravision", "fly"))
                        elif words[i] == "proc":
                            self.assertEqual(step, "full")
                            self.assertIn('"%s",' % words[i + 1].replace("_", " "), const)
                        else:
                            self.assertIn(words[i], STATS)
                            shares += int(words[i + 1])
                        i += 2
                    self.assertEqual(shares, 100, step)
        budget = self.sets["budget"]
        a, b, c = float(budget[1]), float(budget[3]), float(budget[5])
        self.assertTrue(0 < a <= b <= c <= 15)

    def test_hooks_are_one_call_each(self) -> None:
        loot = src("dungeon_loot.c")
        roll = body(loot, "OBJ_DATA *dungeon_roll_loot(")
        for call in ("dungeon_set_roll( receiver, aim, quality, dl_ctx_run,",
                     "dungeon_set_mark( obj, set, dl_ctx_run, receiver, source );",
                     "dungeon_mastery_loot_factor( receiver,"):
            self.assertEqual(roll.count(call), 1, call)
        self.assertIn("*pct += dungeon_set_reserve_pct( obj );",
                      body(loot, "bool dloot_socket_fits("))
        self.assertIn("dungeon_set_card( ch, obj, reader );", body(loot, "bool dloot_card("))
        # REFORGE (dungeon_renown.c) leaves a set piece's share alone too.
        self.assertIn("- dungeon_set_reserve_pct( obj ) ) / 100.0;",
                      body(src("dungeon_renown.c"), "static bool drn_reroll("))
        self.assertEqual(body(loot, "static OBJ_DATA *dl_make(").count("dl_set_pct"), 3)
        handler = src("handler.c")
        self.assertEqual(body(handler, "void equip_char(").count("dungeon_set_refresh( ch, false );"), 1)
        self.assertEqual(body(handler, "void unequip_char(").count("dungeon_set_refresh( ch, false );"), 1)
        fight = src("fight.c")
        self.assertEqual(fight.count("dungeon_set_round( ch );"), 1)
        self.assertEqual(fight.count("dam = dungeon_mastery_damage( ch, victim, dam );"), 1)
        dungeon = src("dungeon.c")
        self.assertIn("dungeon_mastery_complete( ch, dungeon_run_theme( run )->key, run->hard,",
                      body(dungeon, "static void dungeon_complete("))
        self.assertIn("dungeon_sets_tick();", body(dungeon, "void dungeon_update("))
        self.assertIn("dungeon_set_refresh( ch, true );", body(dungeon, "void dungeon_login("))
        self.assertIn("dungeon_sets_staff( ch, arg, argument )", dungeon)
        save = src("save.c")
        # A set's bonus is never written: affect_is_unsaved (handler.c), the
        # one rule for it and the round effects (review, Dec 4, 2026).
        self.assertIn("if ( affect_is_unsaved( paf ) )", save)
        self.assertIn("paf->type == gsn_dungeon_set", body(src("handler.c"), "bool affect_is_unsaved("))
        self.assertIn("dungeon_mastery_write( ch, fp );", save)
        self.assertIn('if ( !str_cmp( word, "DMastery" ) )', save)
        self.assertIn("dungeon_set_saved_pools( ch, &s_hit, &s_max_hit, &s_carry_hit,",
                      save)
        compare = src("dungeon_compare.c")
        self.assertIn("dungeon_set_worn_score( ch )", body(compare, "double dungeon_gear_score("))
        self.assertIn("dungeon_set_card( ch, obj1,", body(compare, "bool dungeon_compare_show("))
        self.assertIn("dungeon_set_piece( obj )",
                      body(compare, "const char *dungeon_item_list_name("))
        cmake = (ROOT / "CMakeLists.txt").read_text()
        for name in ("src/dungeon_sets.c", "src/dungeon_mastery.c"):
            self.assertIn(name, cmake)
        interp = src("interp.c")
        self.assertIn('{ "mastery",        do_mastery,', interp)
        self.assertLess(interp.index('{ "add",            do_add,'),
                        interp.index('{ "mastery",'))

    def test_the_tier_factor(self) -> None:
        mastery = src("dungeon_mastery.c")
        factor = body(mastery, "double dungeon_mastery_tier_factor( int run_id )")
        self.assertIn("dungeon_run_tier( run_id )", factor)
        self.assertIn("1.0 + URANGE( 0, tier, 100 ) * dm_tab.tier", factor)
        self.assertNotIn("weak", mastery)
        self.assertIn("dungeon_mastery_tier_factor( run_id )",
                      body(mastery, "void dungeon_mastery_complete("))

    def test_helps_and_achievements(self) -> None:
        area = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        self.assertIn("\n0 SETS 'ITEM SETS' 'SET PIECES' 'DUNGEON SETS'~\n", area)
        self.assertIn("\n0 MASTERY 'DUNGEON MASTERY' 'THEME MASTERY'~\n", area)
        dungeon_help = area[area.index("0 DUNGEON DUNGEONS~"):area.index("\n~\n", area.index("0 DUNGEON DUNGEONS~"))]
        self.assertIn("HELP SETS", dungeon_help)
        self.assertIn("HELP MASTERY", dungeon_help)
        skills = (ROOT / "area" / "skills.are").read_text(encoding="latin-1")
        self.assertNotIn("'WEAPON MASTERY' MASTERY ", skills)
        ach = src("achievements.c")
        self.assertIn('{ "set-complete", "All of a Piece",', ach)
        self.assertIn('{ "mastery-max", "Master of the Deep",', ach)
        self.assertIn("ACHIEVEMENT_EVENT_DUNGEON_SET_COMPLETE", src("dungeon_sets.c"))
        self.assertIn("ACHIEVEMENT_EVENT_DUNGEON_MASTERY_MAX", src("dungeon_mastery.c"))

    def test_mastery_dat(self) -> None:
        rows = {}
        titles = {}
        for line in (ROOT / "area" / "dungeon" / "mastery.dat").read_text().splitlines():
            if not line.strip() or line.startswith("#"):
                continue
            w = line.split()
            if w[0] == "title":
                titles[w[1]] = line.split(None, 2)[2]
            else:
                rows[w[0]] = w[1:]
        levels = [int(x) for x in rows["levels"]]
        self.assertEqual(levels, sorted(set(levels)))
        self.assertEqual(rows["points"], ["normal", "1", "hard", "2"])
        self.assertEqual(rows["tier"], ["0.25"])
        self.assertLessEqual(float(rows["damage"][0]), 5)
        self.assertLessEqual(float(rows["loot"][0]), 25)
        themes = {p.stem for p in (ROOT / "area" / "dungeon" / "themes").glob("*.dat")}
        self.assertEqual(set(titles), themes)
        self.assertTrue(all(len(t) <= 30 for t in titles.values()))


@unittest.skipIf(SKIP is not None, SKIP or "")
class SetDropTests(unittest.TestCase):
    """A guardian's personal drops in a crypt run, every one a set piece:
    a warrior's of the warriors' set, a mage's of the casters', each bound."""

    def test_set_pieces_drop_aimed_at_class(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zsdstaff", Levl=70, Room=HALL)
            make(mud, "Zsdwar", Levl=30, Room=HALL, Cla=3)
            make(mud, "Zsdmage", Levl=30, Room=HALL, Cla=0)
            path = mud.root / "area" / "dungeon" / "sets.dat"
            path.write_text(path.read_text().replace("chance   epic 30 legendary 40",
                                                     "chance   epic 100 legendary 100"))
            with mud.connect() as staff, mud.connect() as war, mud.connect() as mage:
                login(staff, "Zsdstaff", PW)
                login(war, "Zsdwar", PW)
                login(mage, "Zsdmage", PW)
                staff.must("dungeon sets reload", "Sets read again: 20 sets")
                staff.must("dungeon on", "OPEN")
                for quality in ("junk", "common", "magic", "rare", "epic"):
                    staff.must(f"dungeon tune set tier.mini {quality} 0", "Tuning now")
                staff.must("dungeon tune set tier.mini legendary 100", "Tuning now")
                staff.must("dungeon tune set tier.mini gem 0", "Tuning now")
                staff.must("dungeon theme crypt", "next run")
                mage.must("follow zsdwar", "")
                war.must("group zsdmage", "")
                war.must("dungeon start", "Mind the stairs")
                run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
                stat = staff.must("dungeon stat " + run, "Run #")
                entry, stairs = re.search(r"Floor 1: level \d+, \d+ rooms \(entry (\d+), "
                                          r"stairs (\d+)\)", stat).groups()
                staff.sync(f"goto {entry}")
                staff.must("dungeon clear all", "slain")
                staff.sync(f"goto {HALL}")
                staff.sync(f"transfer zsdwar {stairs}")
                staff.sync(f"transfer zsdmage {stairs}")
                self.assertIn("binds itself to you.", war.sync("get all corpse"))
                self.assertIn("binds itself to you.", mage.sync("get all corpse"))
                for who, key, cls in ((war, "gravewarden", "warrior"), (mage, "ossuary", "mage")):
                    said = who.must("look " + key, "Set")
                    self.assertIn("Quality: legendary; made for a %s." % cls, said)
                    self.assertRegex(said, r"Set\s+(The Gravewarden's Vigil|Raiment of the "
                                           r"Ossuary), a crypt set for")
                    self.assertIn("One of ", said)
                staff.sync(f"transfer zsdwar {HALL}")
                staff.sync(f"transfer zsdmage {HALL}")
                for who, name in ((war, "Zsdwar"), (mage, "Zsdmage")):
                    who.must("save", "Saving")
                    text = (mud.player_dir / name).read_text(encoding="latin-1")
                    self.assertRegex(text, r"AffD 'set bonus' +(1|2) ")
                # The run's detail log has a set row for each.
                logs = list((mud.root / "log" / "dungeons").glob("*-%s.tsv" % run))
                self.assertTrue(logs, "no detail log for run %s" % run)
                rows = [r for r in logs[0].read_text(encoding="latin-1").splitlines()
                        if "\tset\t" in r]
                # (A vault rolls as a guardian does: one more each when it is opened.)
                self.assertGreaterEqual(len(rows), 2, rows)
                self.assertTrue(any("key=gravewarden" in r for r in rows))
                self.assertTrue(any("key=ossuary" in r for r in rows))
                for r in rows:
                    self.assertTrue(("class=warrior" in r and "key=gravewarden" in r)
                                    or ("class=mage" in r and "key=ossuary" in r), r)
                    self.assertIn("quality=5", r)


@unittest.skipIf(SKIP is not None, SKIP or "")
class SetBonusTests(unittest.TestCase):
    """Wearing and removing pieces steps the bonuses up and down, a copy of
    a piece counts once, the card and lists read in all three modes, and a
    reboot keeps the pieces and makes the bonuses again."""

    def test_bonuses_steps_duplicates_display_and_reload(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zsbstaff", Levl=70, Room=HALL)
            make(mud, "Zsbwar", Levl=40, Room=HALL, Cla=3)
            make(mud, "Zsbmage", Levl=40, Room=HALL, Cla=0)
            with mud.connect() as staff, mud.connect() as me, mud.connect() as mage:
                login(staff, "Zsbstaff", PW)
                login(me, "Zsbwar", PW)
                login(mage, "Zsbmage", PW)
                nouns = {"head": "visor", "body": "hauberk", "legs": "greaves",
                         "hands": "grips", "feet": "sabatons", "arms": "vambraces"}
                for slot in nouns:
                    staff.must(f"dungeon sets make gravewarden {slot} 40 legendary warrior",
                               "You make")
                    staff.must("give gravewarden zsbwar", "You give")
                me.must("color on", "")
                steps = []
                for i, (slot, noun) in enumerate(nouns.items(), 1):
                    said = me.must("wear " + noun, *WEAR)
                    count, step, score = worn(staff, "zsbwar")
                    steps.append((count, step, score))
                    self.assertEqual(count, i)
                    if i in (2, 4, 6):
                        self.assertIn("The Gravewarden's Vigil awakens: %d of its 6" % i, said)
                self.assertEqual([s[1] for s in steps], [0, 1, 1, 2, 2, 3])
                self.assertEqual(steps[0][2], 0.0)
                self.assertTrue(steps[1][2] > 0 and steps[5][2] > steps[3][2] > steps[1][2])
                affects = me.must("affects", "affected")
                self.assertGreaterEqual(affects.count("'set bonus'"), 3)
                self.assertIn("All of a Piece", me.heard(0))
                # The card, colour on: the steps lit in the better colour.
                card = raw_sync(me, "look visor")
                self.assertIn("The Gravewarden's Vigil, a crypt set for", card)
                self.assertIn("6 of 6", card)
                self.assertRegex(card, r"6 pieces\s+.*cause critical")
                self.assertNotIn("[active]", card)
                inv = raw_sync(me, "equipment")
                self.assertIn(GREEN + "the Gravewarden's visor", inv)
                # Off, a step; the copy of the visor beside it counts once.
                said = me.must("remove grips", "You stop using")
                self.assertIn("weakens: 5 of its 6", said)
                self.assertEqual(worn(staff, "zsbwar")[:2], (5, 2))
                staff.must("dungeon sets make gravewarden head 30 epic warrior", "You make")
                staff.must("give gravewarden zsbwar", "You give")
                me.must("remove visor", "You stop using")
                self.assertEqual(worn(staff, "zsbwar")[:2], (4, 2))
                me.must("wear visor", *WEAR)
                self.assertEqual(worn(staff, "zsbwar")[:2], (5, 2))
                # Two signets on a mage's two fingers are one piece of the set.
                for slot in ("finger", "finger", "head"):
                    staff.must(f"dungeon sets make hoarfrost {slot} 40 legendary mage", "You make")
                    staff.must("give hoarfrost zsbmage", "You give")
                mage.must("wear signet", *WEAR)
                mage.must("wear signet", *WEAR)
                self.assertEqual(worn(staff, "zsbmage")[:2], (1, 0))
                mage.must("wear circlet", *WEAR)
                self.assertEqual(worn(staff, "zsbmage")[:2], (2, 1))
                # Colour off: [Set] in lists, [active] on the lit steps.
                me.must("color off", "")
                inv = raw_sync(me, "inventory")
                self.assertIn("[Set] the Gravewarden's grips", inv)
                self.assertNotIn("\x1b[", inv)
                card = raw_sync(me, "look grips")
                self.assertRegex(card, r"2 pieces\s+.*\[active\]")
                self.assertRegex(card, r"6 pieces\s+.*\(about\)")
                self.assertIn("5 of 6; missing: hands", card)
                # A screen reader: words.
                me.must("screenreader", "")
                inv = raw_sync(me, "inventory")
                self.assertIn("the Gravewarden's grips (set)", inv)
                card = raw_sync(me, "look grips")
                self.assertIn("With 2 pieces: active, ", card)
                self.assertIn("With 6 pieces: not yet, ", card)
                compare = me.must("compare grips", "Set")
                self.assertIn("The Gravewarden's Vigil", compare)
                me.must("screenreader", "")
                me.must("wear grips", *WEAR)
                before = worn(staff, "zsbwar")
                self.assertEqual(before[:2], (6, 3))
                # Saved: the pieces, never the bonuses; a reboot makes them again.
                me.must("save", "Saving")
                text = (mud.player_dir / "Zsbwar").read_text(encoding="latin-1")
                self.assertNotIn("'set bonus'", char_section(text))
                self.assertEqual(len(re.findall(r"AffD 'set bonus' +1 ", text)), 7)
                hmv = int(re.search(r"^HMV +\d+ (\d+)", text, re.M).group(1))
                hp_bonus = sum(int(m) for m in re.findall(
                    r"13:(\d+):0", staff.must("dungeon sets worn zsbwar", "wears")))
                self.assertGreater(hp_bonus, 0)
                live_max = int(re.search(r"Hp: \d+/(\d+)", staff.must("stat char zsbwar",
                                                                     "Hp:")).group(1))
                self.assertEqual(hmv, live_max - hp_bonus)
            mud.restart()
            with mud.connect() as staff, mud.connect() as me:
                login(staff, "Zsbstaff", PW)
                login(me, "Zsbwar", PW)
                self.assertEqual(worn(staff, "zsbwar"), before)
                live_max = int(re.search(r"Hp: \d+/(\d+)", staff.must("stat char zsbwar",
                                                                     "Hp:")).group(1))
                self.assertEqual(hmv + hp_bonus, live_max)
                # A death takes every affect; the next tick puts the set back
                # on whatever is still worn.
                staff.sync("slay zsbwar")
                advance(staff, ticks=1)
                count, step, _ = worn(staff, "zsbwar")
                if step > 0:
                    self.assertGreaterEqual(me.must("affects", "affected").count("'set bonus'"),
                                            1)


@unittest.skipIf(SKIP is not None, SKIP or "")
class CeilingTests(unittest.TestCase):
    """A full set of every class at levels 20, 40 and 55, epic and
    legendary, every socket filled with the best stone, and its whole
    bonus: never past the legendary cap of its slots."""

    def test_full_sets_stay_within_the_cap(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zscstaff", Levl=70, Room=HALL)
            with mud.connect() as staff:
                login(staff, "Zscstaff", PW)
                said = staff.must("dungeon sets check 3", "Set check:", timeout=600)
                self.assertRegex(said, r"Set check: \d+ sets of \d+ pieces, 0 over the cap\.")
                for cls in CLASSES:
                    for level in (20, 40, 55):
                        m = re.search(r"%s\s+level %d: (\d+) full sets, the worst at ([\d.]+)%%"
                                      % (cls, level), said)
                        self.assertIsNotNone(m, (cls, level))
                        self.assertGreater(int(m.group(1)), 0)
                        self.assertLessEqual(float(m.group(2)), 100.0, (cls, level))


@unittest.skipIf(SKIP is not None, SKIP or "")
class TuningTests(unittest.TestCase):
    """A bad sets.dat or mastery.dat is refused whole, the old table kept,
    at RELOAD; at boot a bad one leaves no sets and nothing breaks."""

    BAD_SETS = (
        ("budget   2 3 4 6 full 10", "budget   2 6 4 3 full 10", "budget 2"),
        ("budget   2 3 4 6 full 10", "budget   2 3 4 6 full inf", "budget 2"),
        ("chance   epic 30 legendary 40", "chance   epic 300 legendary 40", "chance epic"),
        ("bonus    2     hitroll 40 hp 60", "bonus    2     hitroll 40 hp 50", "add up to 90"),
        ("#SET 2 ossuary crypt", "#SET 2 ossuary nowhere", "no theme nowhere"),
        ("#SET 2 ossuary crypt", "#SET 1 ossuary crypt", "set 1 or ossuary twice"),
        ("proc cause_critical", "proc no_such_spell", "no spell cast"),
        ("piece    legs  the Gravewarden's greaves*", "piece    head  the Gravewarden's greaves*",
         "two pieces for the head"),
        ("power detect_hidden", "power x-ray", "power x-ray"),
    )

    def test_bad_files_are_refused(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zstustaff", Levl=70, Room=HALL)
            make(mud, "Zstumort", Levl=20, Room=HALL)
            path = mud.root / "area" / "dungeon" / "sets.dat"
            good = path.read_text()
            mpath = mud.root / "area" / "dungeon" / "mastery.dat"
            mgood = mpath.read_text()
            with mud.connect() as staff:
                login(staff, "Zstustaff", PW)
                staff.must("dungeon sets", "Sets (version 1)", "#20")
                for old, new, why in self.BAD_SETS:
                    with self.subTest(change=new):
                        self.assertIn(old, good)
                        path.write_text(good.replace(old, new, 1))
                        said = staff.must("dungeon sets reload", "Refused, and the old sets kept")
                        self.assertIn(why, said)
                        self.assertIn("#20", staff.must("dungeon sets", "Sets (version 1)"))
                path.write_text(good)
                staff.must("dungeon sets reload", "Sets read again: 20 sets")
                for old, new, why in (("levels   1 3 5", "levels   1 5 3", "rising"),
                                      ("damage   0.5", "damage   9", "damage <0-5>"),
                                      ("loot     2", "loot     nan", "loot <0-25>"),
                                      ("points   normal 1 hard 2", "points   normal 1",
                                       "points normal"),
                                      ("tier     0.25", "tier     3", "tier <0-2>")):
                    with self.subTest(change=new):
                        mpath.write_text(mgood.replace(old, new, 1))
                        said = staff.must("dungeon mastery reload", "Refused, and the old table")
                        self.assertIn(why, said)
                mpath.write_text(mgood)
                staff.must("dungeon mastery reload", "Mastery read again: 10 levels, 10 titles")
            # A bad file at boot: no sets, the game goes on.
            mud._stop()
            path.write_text(good.replace("budget   2 3 4 6 full 10", "budget nonsense", 1))
            mud.restart()
            with mud.connect() as staff:
                login(staff, "Zstustaff", PW)
                said = staff.must("dungeon sets", "Sets (version 0)")
                self.assertNotIn("#1 ", said)
                self.assertIn("sets.dat refused", mud.server_output())


@unittest.skipIf(SKIP is not None, SKIP or "")
class MasteryTests(unittest.TestCase):
    """A completed run gives its theme's points, Hard twice; the top level
    gives the title and the achievement; the damage and finds bonuses only
    against that theme's creatures; the record saves; old files load."""

    def test_mastery_accrues_levels_and_stays_in_its_theme(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zsmstaff", Levl=70, Room=HALL)
            make(mud, "Zsmwin", Levl=20, Room=HALL, Wimpy=0)
            make(mud, "Zsmold", Levl=20, Room=HALL)
            # An old file, and one with a hand-broken row: both load.
            old = mud.player_dir / "Zsmold"
            text = old.read_text(encoding="latin-1")
            self.assertNotIn("DMastery", text)
            end = text.index("\nEnd\n")
            old.write_text(text[:end] + "\nDMastery cave 12\nDMastery Bad!Key 5\n"
                           + text[end + 1:], encoding="latin-1")
            with mud.connect() as staff, mud.connect() as me, mud.connect() as oldie:
                login(staff, "Zsmstaff", PW)
                login(me, "Zsmwin", PW)
                login(oldie, "Zsmold", PW)
                said = oldie.must("mastery", "Your dungeon mastery")
                self.assertRegex(said, r"Cave\s+level  5 of 10\s+12 points")
                self.assertRegex(said, r"Crypt\s+level  0 of 10\s+0 points")
                self.assertRegex(me.must("mastery", "Your dungeon mastery"),
                                 r"Crypt\s+level  0 of 10\s+0 points")
                staff.must("dungeon on", "OPEN")
                for line in ("timers start_cooldown 0", "floors normal 1", "floors hard 1",
                             "boss.affixes count 0 0 0"):
                    staff.must("dungeon tune set " + line, "Tuning now")
                staff.must("set char zsmwin hp 30000", "Hit Points")
                staff.must("set char zsmwin hitroll 100", "")
                staff.must("set char zsmwin damroll 50", "")

                def clear(theme: str, hard: bool) -> tuple[str, str]:
                    staff.must(f"dungeon theme {theme}", "next run")
                    staff.must("restore zsmwin", "restored.")
                    me.must("dungeon start" + (" hard" if hard else ""), "Mind the stairs")
                    run = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"),
                                     re.M)[-1]
                    stairs = int(re.search(r"stairs (\d+)\)",
                                           staff.must(f"dungeon stat {run}", "Run #")).group(1))
                    staff.sync(f"goto {stairs}")
                    staff.must("set char boss hp 1", "Hit Points")
                    staff.must("restore boss", "restored.")
                    staff.must("set char boss ac 2000", "armour set to 2000")
                    staff.must(f"transfer zsmwin {stairs}", "")
                    mark = len(me.transcript)
                    me.sync("kill boss")
                    for _ in range(20):
                        if "mastery of the" in me.heard(mark):
                            break
                        advance(staff, rounds=1)
                    heard = me.heard(mark)
                    staff.sync(f"goto {HALL}")
                    return run, heard

                run, heard = clear("crypt", False)
                self.assertIn("Your mastery of the crypt grows to level 1", heard)
                me.must("dungeon leave", "")
                self.assertRegex(me.must("mastery", "Your dungeon mastery"),
                                 r"Crypt\s+level  1 of 10\s+1 point ")
                # 33 points, and a Hard run's two: 35, the top.
                staff.must("dungeon mastery zsmwin crypt 33", "crypt 33 (level 9)")
                me.must("mastery title crypt", "You have not mastered the crypt yet")
                run, heard = clear("crypt", True)
                self.assertIn("grows to level 10", heard)
                self.assertIn("You have mastered the crypt.", heard)
                self.assertIn("Master of the Deep", heard)
                self.assertIn("crypt 35 (level 10)",
                              staff.must("dungeon mastery zsmwin", "mastery:"))
                # The damage bonus, against this crypt run's creatures only.
                staff.sync("goto foe")
                said = staff.must("dungeon mastery zsmwin check 1000 " + run, "->")
                self.assertIn("(crypt): 1000 -> 1050.", said)
                self.assertIn("Finds in run %s: x1.20." % run, said)
                me.must("dungeon leave", "")
                staff.sync(f"goto {HALL}")
                said = staff.must("dungeon mastery zsmwin check 1000", "->")
                self.assertIn("(no dungeon): 1000 -> 1000.", said)
                staff.sync(f"dungeon close {run}")
                # Another theme's creatures: no bonus (staff's own test run).
                staff.must("dungeon theme cave", "next run")
                staff.must("dungeon start test", "Mind the stairs")
                cave = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
                staff.sync("goto foe")
                said = staff.must("dungeon mastery zsmwin check 1000 " + cave, "->")
                self.assertIn("(cave): 1000 -> 1000.", said)
                self.assertIn("Finds in run %s: x1.00." % cave, said)
                staff.sync(f"goto {HALL}")
                self.assertIn("Mastery points in run %s: x1.00." % cave, said)
                staff.sync(f"dungeon close {cave}")
                # A Nightmare tier gives more: x1.75 at tier 3 (tier 0.25).
                staff.must("dungeon start test nightmare 3 20", "Nightmare 3:")
                deep = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)[-1]
                said = staff.must("dungeon mastery zsmwin check 1000 " + deep, "Mastery points")
                self.assertIn("Mastery points in run %s: x1.75." % deep, said)
                staff.sync(f"goto {HALL}")
                staff.sync(f"dungeon close {deep}")
                # The title.
                me.must("mastery title cave", "You have not mastered the cave yet")
                me.must("mastery title crypt", "Your title is now: the Cryptwarden")
                said = me.must("mastery", "Your dungeon mastery")
                self.assertIn("title (MASTERY TITLE crypt): the Cryptwarden", said)
                me.must("save", "Saving")
                text = (mud.player_dir / "Zsmwin").read_text(encoding="latin-1")
                self.assertIn("\nDMastery crypt 35\n", text)
                self.assertNotIn("DMastery cave", text)
                oldie.must("save", "Saving")
                text = old.read_text(encoding="latin-1")
                self.assertIn("\nDMastery cave 12\n", text)
                self.assertNotIn("Bad!Key", text)
            mud.restart()
            with mud.connect() as me:
                login(me, "Zsmwin", PW)
                self.assertRegex(me.must("mastery", "Your dungeon mastery"),
                                 r"Crypt\s+level 10 of 10\s+35 points\s+mastered")


if __name__ == "__main__":
    unittest.main()
