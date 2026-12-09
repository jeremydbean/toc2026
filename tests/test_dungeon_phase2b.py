"""Random dungeons, phase 2b: the jeweler's trade and the loot achievements
(wiki/dungeon-design.md, sections 5 and 8; the agent notes, "Dungeons phase
2b").

Mirabel Ashgrove, beside SOCKET and UNSOCKET, now COMBINEs three gems of a
grade into one of the next for a fee a grade (tuning.dat's jeweler
combine, kills' worth at the new stone's level; ALL climbs as far as the
stones and coin go; nothing is finer than Devotan), lists and sells
chipped and flawed stones (gem.shop), SALVAGEs dungeon pieces (salvage:
the stones set in them back first, then gems and coin by quality; epic
and legendary only with CONFIRM; ALL up to rare; never what is worn) and
cuts one more socket (ADD SOCKET, jeweler add_socket, up to the quality's
most). GEMS lists the stones carried and what three would make. Fourteen
achievements come with them. Everything saves; bad tuning is refused.
"""
from __future__ import annotations

import re
import subprocess
import sys
import unittest
from pathlib import Path

from live_mud import LiveMud, carried_copper, create_character, login, patch_player_file, \
    room_of, skip_reason, dungeon_bounties_paid

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.build_dungeon_gems import kill_value as kv  # noqa: E402

SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
WEAR = ("You wear", "You wield", "You hold")


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, start: str) -> str:
    at = text.index(start)
    return text[at:text.index("\n}\n", at)]


def make(mud, name: str, achcount: dict | None = None, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)
    if achcount:
        path = mud.player_dir / name
        lines = path.read_text(encoding="latin-1").split("\n")
        end = next(i for i, line in enumerate(lines) if line.strip() == "End")
        for key, value in achcount.items():
            lines.insert(end, "AchCount %s %d" % (key, value))
        path.write_text("\n".join(lines), encoding="latin-1", newline="")


def bounties_done() -> str:
    """A DRenown line whose bounties (dungeon_renown.c) are all paid for
    today and this week: a salvage bounty's cache would add a gem the
    counts here do not expect (live_mud.dungeon_bounties_paid)."""
    return dungeon_bounties_paid()


def gem_total(client) -> int:
    said = client.must("gems", "gem")
    m = re.search(r"You carry (\d+) gems?:", said)
    return int(m.group(1)) if m else 0


def piece(staff, args: str, want=None, tries: int = 30) -> str:
    """DUNGEON LOOT <args> until `want` (a regex on the made line) matches;
    the piece is left in staff's inventory."""
    for _ in range(tries):
        made = staff.must("dungeon loot " + args, "You make")
        if want is None or re.search(want, made):
            return made
        staff.sync("drop all")
        staff.sync("purge")
    raise AssertionError("no piece like %r from %r" % (want, args))


def sockets_of(made: str) -> int:
    return int(re.search(r"(\d) sockets?\)", made).group(1))


def give_gems(staff, mort: str, kind: str, grade: str, n: int) -> None:
    for _ in range(n):
        staff.must("dungeon gem %s %s" % (kind, grade), "You make")
        staff.must("give %s %s" % (grade, mort), "You give")


PHASE2B = {"loot-magic", "loot-rare", "loot-epic", "loot-legendary", "epic-5", "epic-25",
           "legendary-5", "matched-set", "early-fortune", "gem-first", "gem-perfect",
           "gem-devotan", "full-sockets", "combine-50"}


def earned(mud, name: str) -> set[str]:
    """The achievement keys a saved file holds (Achv <key> <time>)."""
    text = (mud.player_dir / name).read_text(encoding="latin-1")
    return set(re.findall(r"^Achv (\S+) \d+", text, re.M))


def log_rows(mud) -> list[str]:
    path = mud.root / "log" / "dungeons.tsv"
    if not path.exists():
        return []
    return [r for r in path.read_text(encoding="latin-1").splitlines() if "\tjeweler\t" in r]


class SourceTests(unittest.TestCase):
    def test_tuning_rows_and_defaults(self) -> None:
        tuning = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        self.assertIn("jeweler           unsocket 5 combine 2 4 7 10 15 20 30 45 60 "
                      "add_socket 60\n", tuning)
        self.assertIn("salvage           junk 0 1 common 0 1 magic 0 2 rare 1 3 epic 2 5 "
                      "legendary 3 8 legendary_up 1\n", tuning)
        self.assertIn("gem.shop          chipped 5 flawed 3\n", tuning)
        rules = src("dungeon_rules.c")
        for field in ('DT_QUALITIES( "salvage", 2,', '{ "salvage", "legendary_up",',
                      '{ "gem.shop", "chipped",', '{ "gem.shop", "flawed",'):
            self.assertIn(field, rules)
        self.assertIn("return dtune_validate_2b( t, err, errsz );", rules)

    def test_hooks_are_one_call_each(self) -> None:
        self.assertIn("if ( jeweler_combine( ch, argument ) )",
                      body(src("act_info.c"), "void do_combine(CHAR_DATA *ch"))
        act_obj = src("act_obj.c")
        self.assertIn("if ( jeweler_shop_list( ch, argument ) )",
                      body(act_obj, "void do_list( CHAR_DATA *ch"))
        self.assertIn("if ( jeweler_shop_buy( ch, argument, count ) )",
                      body(act_obj, "void do_buy( CHAR_DATA *ch"))
        self.assertIn("dungeon_worn_check( ch );",
                      body(src("handler.c"), "void equip_char( CHAR_DATA *ch"))
        interp = src("interp.c")
        for row in ('{ "gems",           do_gems,', '{ "salvage",        do_salvage,',
                    '{ "add",            do_add,'):
            self.assertIn(row, interp)
        # Last in the table, so no shorter word moves.
        self.assertLess(interp.index('{ "unsocket",'), interp.index('{ "gems",'))

    def test_helps_and_achievements(self) -> None:
        area = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        self.assertIn("\n0 SALVAGE~\n", area)
        self.assertIn("0 JEWELER JEWELLER MIRABEL SOCKET UNSOCKET 'ADD SOCKET'~", area)
        self.assertIn("combine all <type>", area)
        commands = (ROOT / "area" / "commands.are").read_text(encoding="latin-1")
        self.assertIn("Syntax: combine <gem> [count]", commands)
        ach = src("achievements.c")
        for key in ("loot-magic", "loot-rare", "loot-epic", "loot-legendary", "epic-5",
                    "epic-25", "legendary-5", "matched-set", "early-fortune", "gem-first",
                    "gem-perfect", "gem-devotan", "full-sockets", "combine-50"):
            self.assertIn('{ "%s", ' % key, ach)
        self.assertIn('"dungeon-epics", "dungeon-legendaries", "gems-combined"', ach)
        changes = (ROOT / "area" / "changes.dat").read_text(encoding="latin-1")
        self.assertIn("@ 20261202jeweler 2026-12-02", changes)

    def test_ids_are_staffs(self) -> None:
        # LOOK at a piece's history goes through dungeon_history_shown; the
        # creatures' words carry no run number or serial at all.
        look = body(src("act_move.c"), "void do_look( CHAR_DATA *ch")
        self.assertEqual(look.count("dungeon_history_shown( ch, obj, pdesc, hist,"), 2)
        shown = body(src("dungeon_loot.c"), "const char *dungeon_history_shown(")
        self.assertIn("is_staff( ch )", shown)
        dungeon = src("dungeon.c")
        dress = dungeon[dungeon.index("mob->race = look->race;") - 400:]
        dress = dress[:dress.index("mob->description = str_dup( look->description );")]
        self.assertNotRegex(dress, r"run->id|serial|DTAG")

    def test_rules_harness_refuses_bad_phase2b_rows(self) -> None:
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_dungeon_rules"
            build = subprocess.run(
                ["cc", "-std=c17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "src"),
                 "-o", str(binary), str(ROOT / "tests" / "test_dungeon_rules.c"),
                 str(ROOT / "src" / "dungeon_rules.c"),
                 str(ROOT / "src" / "dungeon_tiers_rules.c"), "-lm"], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(binary), str(ROOT / "area" / "dungeon" / "tuning.dat")],
                                 capture_output=True, text=True, timeout=300)
        self.assertEqual(run.returncode, 0, run.stdout)
        self.assertIn("ok a missing phase 2b row is refused", run.stdout)
        self.assertIn("ok wave B's malformed, negative, oversized and inf/nan numbers are "
                      "refused", run.stdout)


@unittest.skipIf(SKIP is not None, SKIP or "")
class TradeTests(unittest.TestCase):
    """The shop, GEMS, COMBINE one and ALL, the top grade, the log, a reboot,
    and tuning refused live."""

    def test_shop_gems_combine_and_save(self) -> None:
        with LiveMud(clock="freeze") as mud:
            make(mud, "Zjwstaff", Levl=70, Room=HALL)
            make(mud, "Zjwmort", Levl=30, Room=HALL, Cla=2, NewPlat=2000)
            with mud.connect() as staff, mud.connect() as mort:
                login(staff, "Zjwstaff", PW)
                login(mort, "Zjwmort", PW)
                mort.must("gems", "You carry no gems")

                # The tray: chipped and flawed of all seven types.
                listed = mort.must("list", "[Lv Price] Item", "Finer stones are made")
                items = re.findall(r"^\[\s*(\d+)\s+.+?\] an? (chipped|flawed) (\w+)\.\s*$",
                                   listed, re.M)
                self.assertEqual(len(items), 14, listed)
                self.assertEqual({t for _, _, t in items},
                                 {"ruby", "emerald", "amethyst", "topaz", "sapphire",
                                  "gloomstone", "diamond"})
                self.assertEqual({(lv, g) for lv, g, _ in items}, {("1", "chipped"),
                                                                   ("6", "flawed")})
                # BUY: gem.shop's kills' worth at the stone's level.
                had = carried_copper(mort)
                said = mort.must("buy 4 chipped ruby", "You buy 4 chipped rubies from Mirabel")
                self.assertIn("First Facet", said)
                self.assertEqual(had - carried_copper(mort), 4 * 5 * kv(1))
                had = carried_copper(mort)
                mort.must("buy flawed emerald", "You buy a flawed emerald")
                self.assertEqual(had - carried_copper(mort), 3 * kv(6))
                mort.must("buy exalted ruby", "I sell chipped and flawed stones")
                # Live tuning moves the price.
                staff.must("dungeon tune set gem.shop chipped 9", "Tuning now")
                had = carried_copper(mort)
                mort.must("buy chipped diamond", "You buy a chipped diamond")
                self.assertEqual(had - carried_copper(mort), 9 * kv(1))
                staff.must("dungeon tune reset gem.shop", "")

                # GEMS: by type and grade, and what three would make.
                said = mort.must("gems", "You carry 6 gems:")
                self.assertRegex(said, r"4 chipped rubies: three make a flawed ruby, for .+; "
                                       r"enough for 1\.")
                self.assertRegex(said, r"A flawed emerald: two more would make a cut emerald\.")
                self.assertRegex(said, r"A chipped diamond: two more would make a flawed "
                                       r"diamond\.")

                # COMBINE one: three chipped into a flawed, 2 kills at level 6.
                had = carried_copper(mort)
                mort.must("combine chipped ruby",
                          "she fuses three chipped rubies into a flawed ruby")
                self.assertEqual(had - carried_copper(mort), 2 * kv(6))
                mort.must("combine chipped ruby 2", "for 2 of them I want 6, and you carry 1")
                said = mort.must("gems", "You carry 4 gems:")
                self.assertIn("A chipped ruby:", said)
                self.assertIn("A flawed ruby:", said)
                # COMBINE alone and TRIFORCE are untouched.
                mort.must("combine triforce", "you are carrying 0 of them")

                # COMBINE ALL: 9 chipped + 1 flawed emerald -> 3 flawed (+1) ->
                # a cut, one flawed left over.
                give_gems(staff, "zjwmort", "emerald", "chipped", 9)
                had = carried_copper(mort)
                said = mort.must("combine all emerald", "works down the tray")
                self.assertIn("9 chipped emeralds into 3 flawed emeralds", said)
                self.assertIn("3 flawed emeralds into a cut emerald", said)
                self.assertEqual(had - carried_copper(mort), 3 * 2 * kv(6) + 4 * kv(12))
                said = mort.must("gems", "gems:")
                self.assertIn("A flawed emerald: two more would make a cut emerald.", said)
                self.assertIn("A cut emerald: two more would make a clear emerald.", said)
                self.assertNotIn("chipped emerald", said)
                mort.must("combine all emerald", "no three emeralds of a grade")

                # The top two grades: exalted and Devotan are made only so.
                give_gems(staff, "zjwmort", "sapphire", "brilliant", 3)
                had = carried_copper(mort)
                said = mort.must("combine brilliant sapphire", "into an exalted sapphire")
                self.assertEqual(had - carried_copper(mort), 45 * kv(48))
                self.assertIn("Flawless Taste", said)
                give_gems(staff, "zjwmort", "sapphire", "exalted", 2)
                had = carried_copper(mort)
                said = mort.must("combine exalted sapphire", "into a Devotan sapphire")
                self.assertEqual(had - carried_copper(mort), 60 * kv(54))
                self.assertIn("Devota's Own", said)
                give_gems(staff, "zjwmort", "sapphire", "Devotan", 2)
                mort.must("combine devotan sapphire", "Nothing is finer than a Devotan stone")
                said = mort.must("gems", "gems:")
                self.assertIn("3 Devotan sapphires: the finest grade; nothing is finer.", said)
                # Away from Mirabel: GEMS still works, COMBINE does not.
                staff.sync("transfer zjwmort 4649")
                self.assertEqual(room_of(staff, "Zjwmort"), 4649)
                mort.must("combine chipped ruby", "Only a jeweler joins stones")
                mort.must("gems", "3 Devotan sapphires")
                staff.sync("transfer zjwmort %d" % HALL)

                # The log: public rows by serial, never by name.
                rows = log_rows(mud)
                self.assertTrue(any("action=buy" in r for r in rows), rows)
                self.assertTrue(any("action=combine" in r for r in rows), rows)
                self.assertTrue(all("serial=" in r and "Zjwmort" not in r for r in rows), rows)

                # Tuning: a falling fee ladder, a shop price under a stone's
                # worth and a legendary_up beyond its gems are refused.
                for line in ("jeweler combine 2 4 7 10 15 20 30 45 1", "gem.shop chipped 0.5",
                             "gem.shop flawed 1", "salvage legendary_up 4", "salvage rare 1.5 3",
                             "salvage epic 2 inf"):
                    with self.subTest(line=line):
                        said = staff.must("dungeon tune set " + line, "Refused", "Tuning now")
                        self.assertIn("Refused", said)
                overrides = mud.root / "area" / "dungeon" / "tuning.live.dat"
                overrides.write_text("version 11\nsalvage junk 0 1 common 0 1 magic 0 2 rare 1 3 "
                                     "epic 2 5 legendary 3 8 legendary_up 9\n",
                                     encoding="latin-1")
                staff.must("dungeon reload", "Refused, and the old table kept")
                overrides.unlink()
                staff.must("dungeon reload", "Tuning reloaded")
                before = mort.must("gems", "gems:")
                mort.must("save", "Saving")

            mud.restart()
            with mud.connect() as mort:
                login(mort, "Zjwmort", PW)
                self.assertEqual(mort.must("gems", "gems:").strip(), before.strip())
                mort.must("save", "Saving")
                self.assertEqual(earned(mud, "Zjwmort") & PHASE2B,
                                 {"gem-first", "gem-perfect", "gem-devotan"})


@unittest.skipIf(SKIP is not None, SKIP or "")
class SalvageSocketTests(unittest.TestCase):
    def test_salvage_each_quality_all_and_add_socket(self) -> None:
        kill = kv(30)
        with LiveMud(clock="freeze") as mud:
            make(mud, "Zjwsstaff", Levl=70, Room=HALL)
            make(mud, "Zjwsalv", Levl=30, Room=HALL, Cla=2, NewPlat=2000,
                 DRenown=bounties_done())
            with mud.connect() as staff, mud.connect() as mort:
                login(staff, "Zjwsstaff", PW)
                login(mort, "Zjwsalv", PW)

                # Junk, common and magic: coin only, the shop's worth.
                for quality, kills in (("junk", 1), ("common", 1), ("magic", 2)):
                    with self.subTest(quality=quality):
                        piece(staff, "30 %s head thief" % quality)
                        staff.must("give %s zjwsalv" % quality, "You give")
                        gems = gem_total(mort)
                        had = carried_copper(mort)
                        mort.must("salvage " + quality, "breaks", "1 piece:")
                        self.assertEqual(carried_copper(mort) - had, kills * kill)
                        self.assertEqual(gem_total(mort), gems)
                # Rare: a gem and 3 kills.
                piece(staff, "30 rare body thief")
                staff.must("give rare zjwsalv", "You give")
                had = carried_copper(mort)
                said = mort.must("salvage rare", "1 piece:")
                self.assertRegex(said, r"1 piece: .+ and 1 gem \(an? \w+ \w+\)\.")
                self.assertEqual(carried_copper(mort) - had, 3 * kill)
                self.assertEqual(gem_total(mort), 1)
                # Epic, bound by taking it: CONFIRM first, then 2 gems, 5 kills.
                piece(staff, "30 epic legs thief")
                staff.must("drop epic", "You drop")
                mort.must("get epic", "binds itself to you")
                said = mort.must("salvage epic", "CONFIRM if you mean it")
                self.assertIn("2 gems", said)
                mort.must("look epic", "Quality: epic")
                had = carried_copper(mort)
                said = mort.must("salvage epic confirm", "1 piece:")
                self.assertIn("2 gems", said)
                self.assertEqual(carried_copper(mort) - had, 5 * kill)
                self.assertEqual(gem_total(mort), 3)
                # Legendary, bound, a stone set in it: the stone first, whole,
                # then 3 gems of its type (one a grade finer), 8 kills.
                piece(staff, "30 legendary finger thief")
                staff.must("drop legendary", "You drop")
                mort.must("get legendary", "binds itself to you")
                mort.must("buy chipped topaz", "You buy a chipped topaz")
                mort.must("socket chipped legendary", "sets a chipped topaz")
                had = carried_copper(mort)
                said = mort.must("salvage legendary confirm", "1 piece:")
                self.assertIn("First the stones set in it, back whole: a chipped topaz.", said)
                got = re.search(r"1 piece: .+ and 3 gems \((.+)\)\.", said).group(1)
                self.assertNotRegex(got, r"exalted|Devotan")
                self.assertEqual(set(re.findall(r"(ruby|emerald|amethyst|topaz|sapphire|"
                                                r"gloomstone|diamond)", got)), {"topaz"}, got)
                self.assertEqual(carried_copper(mort) - had, 8 * kill)
                self.assertEqual(gem_total(mort), 3 + 1 + 3)
                self.assertTrue(any("action=salvage" in r and "bound=1" in r and "returned=1" in r
                                    for r in log_rows(mud)))

                # Worn pieces are never salvaged; a gem is no piece.
                piece(staff, "30 rare head thief")
                staff.must("give rare zjwsalv", "You give")
                mort.must("wear rare", *WEAR)
                mort.must("salvage rare", "off first; I never break down what you wear")
                mort.must("salvage chipped", "Only what the dungeons give")
                mort.must("salvage all epic", "one at a time")
                mort.must("salvage all", "SALVAGE ALL <junk|common|magic|rare>")

                # SALVAGE ALL rare: junk to rare carried, never the worn rare,
                # never the epic.
                for quality in ("junk", "common", "magic", "rare"):
                    piece(staff, "30 %s feet thief" % quality)
                    staff.must("give %s zjwsalv" % quality, "You give")
                piece(staff, "30 epic waist thief")
                staff.must("give epic zjwsalv", "You give")
                had, gems = carried_copper(mort), gem_total(mort)
                said = mort.must("salvage all rare", "4 pieces:")
                self.assertIn("and 1 gem", said)
                self.assertEqual(carried_copper(mort) - had, (1 + 1 + 2 + 3) * kill)
                self.assertEqual(gem_total(mort), gems + 1)
                mort.must("look rare", "Quality: rare")     # the worn one
                mort.must("look epic", "Quality: epic")
                mort.must("salvage all junk", "You carry no junk piece to break down")

                # Bulk shorthands: SALVAGE <quality> and SALVAGE ALL.<quality>
                # take every carried piece of that exact quality; SALVAGE <q> ALL
                # takes that quality and lower; epic/legendary still refuse bulk.
                for _ in range(2):
                    piece(staff, "30 junk feet thief")
                    staff.must("give junk zjwsalv", "You give")
                for _ in range(2):
                    piece(staff, "30 common feet thief")
                    staff.must("give common zjwsalv", "You give")
                had = carried_copper(mort)
                mort.must("salvage junk", "2 pieces:")
                self.assertEqual(carried_copper(mort) - had, 2 * kill)
                mort.must("look common", "Quality: common")   # common untouched
                had = carried_copper(mort)
                mort.must("salvage all.common", "2 pieces:")
                self.assertEqual(carried_copper(mort) - had, 2 * kill)
                piece(staff, "30 junk feet thief")
                staff.must("give junk zjwsalv", "You give")
                piece(staff, "30 magic feet thief")
                staff.must("give magic zjwsalv", "You give")
                had = carried_copper(mort)
                mort.must("salvage magic all", "2 pieces:")
                self.assertEqual(carried_copper(mort) - had, (1 + 2) * kill)
                mort.must("salvage epic all", "one at a time")
                mort.must("salvage all.epic", "one at a time")

                # ADD SOCKET: 60 kills at the piece's level, up to the most.
                made = piece(staff, "30 rare weapon thief", r"for a thief, [01] sockets?\)")
                n = sockets_of(made)
                staff.must("give rare zjwsalv", "You give")
                while n < 2:
                    had = carried_copper(mort)
                    mort.must("add socket rare", "cuts a new socket into")
                    self.assertEqual(had - carried_copper(mort), 60 * kill)
                    n += 1
                mort.must("add socket rare", "has 2 sockets, all a rare piece of its kind may have")
                piece(staff, "30 common weapon thief")
                staff.must("give common zjwsalv", "You give")
                mort.must("add socket common", "no sockets in junk or common")
                mort.must("add sock", "ADD SOCKET <item>")
                mort.must("add", "ADD SOCKET <item>")
                # A legendary weapon may have three.
                made = piece(staff, "30 legendary weapon thief", r"for a thief, [12] sockets?\)")
                n = sockets_of(made)
                staff.must("give legendary zjwsalv", "You give")
                while n < 3:
                    mort.must("add socket legendary", "cuts a new socket into")
                    n += 1
                mort.must("add socket legendary", "has 3 sockets, all a legendary piece")
                mort.must("wear legendary", *WEAR)
                mort.must("add socket legendary", "Take")
                mort.must("remove legendary", "You stop")
                self.assertTrue(any("action=add-socket" in r for r in log_rows(mud)))
                # Ids are staff's (owner, 2026-12-02): a mortal's LOOK shows
                # no serial, staff's does.
                look = mort.must("look legendary", "made for a thief")
                self.assertIn("Made in the warden's hall, ", look)
                self.assertNotRegex(look, r"serial|\(run ")
                mort.send("quit")
                self.assertTrue(mort.wait_closed())

            # A piece saved before this, its history with the run number
            # and the serial in it, still reads cleanly to a mortal.
            path = mud.player_dir / "Zjwsalv"
            text = path.read_text(encoding="latin-1")
            text, n = re.subn(r"Made in the warden's hall, (\d{4}-\d\d-\d\d); serial (\d+)\.",
                              r"Found by Zjwsalv on floor 2 of the Sunken Crypt (run 7), \1; "
                              r"serial \2.", text)
            self.assertGreaterEqual(n, 1)
            path.write_text(text, encoding="latin-1", newline="")
            mud.restart()
            with mud.connect() as mort, mud.connect() as staff:
                login(mort, "Zjwsalv", PW)
                login(staff, "Zjwsstaff", PW)
                look = mort.must("look legendary", "made for a thief")
                self.assertRegex(look, r"Found by Zjwsalv on floor 2 of the Sunken Crypt, "
                                       r"\d{4}-\d\d-\d\d\.")
                self.assertNotRegex(look, r"serial|\(run |run 7")
                staff.sync("transfer zjwsalv %d" % HALL)
                staff.sync("goto zjwsalv")
                mort.must("drop rare", "You drop")
                seen = staff.must("look rare", "made for a thief")
                self.assertRegex(seen, r"; serial \d+\.")
                mort.must("get rare", "You get")
                self.assertEqual(len(re.findall(r"^\s+\d\) empty", mort.must(
                    "socket legendary", "socket"), re.M)), 3)
                said = mort.must("socket rare", "socket")
                self.assertEqual(len(re.findall(r"^\s+\d\) ", said, re.M)), 2, said)


@unittest.skipIf(SKIP is not None, SKIP or "")
class AchievementTests(unittest.TestCase):
    def test_loot_gem_and_jeweler_achievements(self) -> None:
        with LiveMud(clock="freeze") as mud:
            make(mud, "Zjwastaff", Levl=70, Room=HALL)
            make(mud, "Zjwach", Levl=30, Room=HALL, Cla=2, NewPlat=500,
                 achcount={"dungeon-epics": 4, "dungeon-legendaries": 4, "gems-combined": 49})
            make(mud, "Zjwyoung", Levl=15, Room=HALL, Cla=2, NewPlat=50)
            make(mud, "Zjwset", Levl=30, Room=HALL, Cla=2, NewPlat=50)
            with mud.connect() as staff, mud.connect() as mort, mud.connect() as young, \
                    mud.connect() as dressed:
                login(staff, "Zjwastaff", PW)
                login(mort, "Zjwach", PW)
                login(young, "Zjwyoung", PW)
                login(dressed, "Zjwset", PW)
                for quality, title in (("magic", "Something Blue"), ("rare", "Golden Find")):
                    piece(staff, "30 %s neck thief" % quality)
                    staff.must("drop " + quality, "You drop")
                    self.assertIn(title, mort.must("get " + quality, "You get"))
                piece(staff, "30 epic neck thief")
                staff.must("drop epic", "You drop")
                said = mort.must("get epic", "binds itself to you")
                self.assertIn("Purple Patch", said)
                self.assertIn("Epic Collector", said)
                # Taken again from a bag: already bound, never counted twice.
                piece(staff, "30 legendary neck thief")
                staff.must("drop legendary", "You drop")
                said = mort.must("get legendary", "binds itself to you")
                self.assertIn("The Real Thing", said)
                self.assertIn("Living Legend", said)
                self.assertNotIn("Early Fortune", said)
                piece(staff, "15 legendary neck thief")
                staff.must("drop legendary", "You drop")
                self.assertIn("Early Fortune", young.must("get legendary", "binds itself to you"))
                # Combining the fiftieth time.
                mort.must("buy 3 chipped ruby", "You buy 3 chipped rubies")
                self.assertIn("Patient Hands", mort.must("combine chipped ruby", "fuses"))

                # A rare or better piece on head, body, legs, feet, hands,
                # arms, about and waist at once.
                for slot in ("head", "body", "legs", "feet", "hands", "arms", "about"):
                    piece(staff, "30 rare %s thief" % slot)
                    staff.must("give rare zjwset", "You give")
                    dressed.must("wear rare", *WEAR)
                piece(staff, "30 rare waist thief")
                staff.must("give rare zjwset", "You give")
                self.assertIn("Matched Set", dressed.must("wear rare", *WEAR))
                # An epic or better with every socket filled, worn.
                made = piece(staff, "30 legendary finger thief")
                n = sockets_of(made)
                staff.must("give legendary zjwset", "You give")
                dressed.must("buy %d chipped diamond" % n, "You buy")
                for _ in range(n):
                    dressed.must("socket chipped legendary", "sets a chipped diamond")
                self.assertIn("Set in Stone", dressed.must("wear legendary", *WEAR))
                for client in (mort, young, dressed):
                    client.must("save", "Saving")

            mud.restart()
            with mud.connect() as mort, mud.connect() as dressed:
                login(mort, "Zjwach", PW)
                login(dressed, "Zjwset", PW)
                mort.must("save", "Saving")
                dressed.must("save", "Saving")
                self.assertEqual(earned(mud, "Zjwach") & PHASE2B,
                                 {"loot-magic", "loot-rare", "loot-epic", "loot-legendary",
                                  "epic-5", "legendary-5", "gem-first", "combine-50"})
                self.assertEqual(earned(mud, "Zjwyoung") & PHASE2B,
                                 {"loot-legendary", "early-fortune"})
                self.assertTrue({"matched-set", "full-sockets", "gem-first"}
                                <= earned(mud, "Zjwset"))
                text = (mud.player_dir / "Zjwach").read_text(encoding="latin-1")
                self.assertIn("AchCount dungeon-epics 5", text)
                self.assertIn("AchCount dungeon-legendaries 5", text)
                self.assertIn("AchCount gems-combined 50", text)


if __name__ == "__main__":
    unittest.main()
