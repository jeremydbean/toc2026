"""Random dungeons, wave A: the adversarial review's fixes (2026-12-02).

- A smoke cloud thrown on a dungeon floor kept its room in the smoke table
  after the floor was freed (a tick clearing the floor above, a collapse,
  a pocket that expired): the pulse read the freed room. extract_room now
  empties its slot (smoke_room_forget).
- DUNGEON RETURN went back in from anywhere, and LEAVE then came out in
  Dresden: a recall from rooms that hold against one. Refused where a
  recall is.
- A member who LEFT and JOINed again got a fresh member record: a fresh
  five-level cap and fresh quest point counting. Their own record is
  taken up again.
- A vault key left its run in a corpse, a dropped bag or a QUIT, and
  opened every vault after. Carried-out things lose their keys, and a
  login outside the key's run strips them.
- TOC_DUNGEON_ANY_ADDRESS (tests only) is set by nothing that starts the
  real game, and a server that has it says so loudly at boot.
- ANEW and the builders' free-vnum search never hand out the dungeons'
  runtime vnums 40000-59999, and nobody edits a dungeon room.
- The crypt's enemies look like crypt creatures: #KINDS in its theme file
  ("a tall tree" and "the undead riding beetle" were undead and
  centipede by race).

Synthetic Z characters in disposable worlds.
"""
from __future__ import annotations

import re
import subprocess
import sys
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, room_of, \
    skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
LO, HI = 40000, 59999
NO_RECALL_ROOM = 2551          # limbo.are, the Mayor's Office: ROOM_NO_RECALL
# Freed memory scribbled, so a read of a freed room fails at once.
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1", "TOC_SMOKE_ROUNDS": "40",
       "MallocScribble": "1", "MALLOC_PERTURB_": "85"}


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 2]


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def run_of(staff) -> str:
    listing = staff.must("dungeon list", "Dungeons are")
    found = re.findall(r"^#(\d+)", listing, re.M)
    assert found, listing
    return found[-1]


def entry_of(staff, run: str) -> int:
    m = re.search(r"Floor 1: level \d+, \d+ rooms \(entry (\d+)",
                  staff.must(f"dungeon stat {run}", "Run #"))
    assert m
    return int(m.group(1))


def crypt_kinds_and_races() -> tuple[set[str], set[str]]:
    text = (ROOT / "area" / "dungeon" / "themes" / "crypt.dat").read_text(encoding="latin-1")
    lists: dict[str, list[str]] = {}
    into = None
    for line in text.splitlines():
        line = line.rstrip()
        if not line or line.startswith("# "):
            continue
        if line.startswith("#"):
            into = line
            lists.setdefault(into, [])
            continue
        if into is not None:
            lists[into].extend(line.lower().split())
    return set(lists.get("#KINDS", [])), set(lists.get("#RACES", []))


def world_mobs() -> dict[int, tuple[str, str, str]]:
    """vnum -> (file, short description, race), from every area file."""
    mobs: dict[int, tuple[str, str, str]] = {}
    for path in (ROOT / "area").glob("*.are"):
        text = path.read_text(encoding="latin-1")
        start = text.find("#MOBILES")
        if start < 0:
            continue
        section = text[start + 8:text.find("\n#0", start)]
        for block in re.split(r"\n#(?=\d)", section)[1:]:
            m = re.match(r"(\d+)\n", block)
            if not m:
                continue
            parts = block[m.end():].split("~")
            if len(parts) >= 5:
                mobs[int(m.group(1))] = (path.name, parts[1].strip(), parts[4].strip().lower())
    return mobs


def crypt_looks() -> list[tuple[int, str]]:
    """dungeon_pool_build's choice, in Python: bestiary creatures of the
    crypt's races and kinds, no Hyrule, holidays, seasonal or archived
    copies, no one in particular."""
    kinds, races = crypt_kinds_and_races()
    mobs = world_mobs()
    looks, skip = [], True
    for line in (ROOT / "area" / "bestiary.dat").read_text(encoding="latin-1").splitlines():
        f = line.split("\t")
        if f[0] == "area":
            name = f[1]
            skip = (name.startswith("hyrule") or "_halloween" in name or "_xmas" in name
                    or "old.are" in name or name == "savedTrinidad.are")
            continue
        if f[0] == "holiday":
            skip = True
            continue
        if skip or f[0] != "mob" or int(f[1]) not in mobs:
            continue
        _, short, race = mobs[int(f[1])]
        if not re.match(r"(a|an|the|some) ", short, re.I) or race not in races:
            continue
        if " of " in short:
            continue
        if {w.lower() for w in re.findall(r"[A-Za-z]+", short)} & kinds:
            looks.append((int(f[1]), short))
    return looks


class NeverInProductionTests(unittest.TestCase):
    # Where the variable may be named: the code that reads it, the tests
    # that start servers with it, and writing about it.
    ALLOWED = ("src/dungeon.c", "tests/")

    def test_nothing_that_starts_the_game_sets_it(self) -> None:
        files = subprocess.run(["git", "ls-files"], cwd=ROOT, capture_output=True,
                               text=True, check=True).stdout.split()
        self.assertIn("deploy/windows-vm/toc-game.service", files)
        offenders = []
        for name in files:
            if name.startswith(self.ALLOWED) or name.endswith(".md"):
                continue
            path = ROOT / name
            if not path.is_file() or path.is_symlink():
                continue
            try:
                text = path.read_bytes().decode("latin-1")
            except OSError:
                continue
            if "TOC_DUNGEON_ANY_ADDRESS" in text:
                offenders.append(name)
        self.assertEqual(offenders, [], "only tests may lift one character a connection")

    def test_the_start_paths_named(self) -> None:
        for name in ("scripts/docker-entrypoint.sh", "scripts/toc_run_game.sh",
                     "deploy/windows-vm/toc-game.service", "deploy/windows-vm/toc-deploy",
                     "deploy/windows-vm/toc-auto-deploy", "deploy/windows-vm/oracle.env.example",
                     "startup.sh", "toc.sh"):
            path = ROOT / name
            self.assertTrue(path.is_file(), name)
            self.assertNotIn("TOC_DUNGEON_ANY_ADDRESS", path.read_text(encoding="latin-1"), name)

    def test_the_boot_says_so(self) -> None:
        boot = body(src("dungeon.c"), "void dungeon_boot( void )")
        self.assertIn('getenv( "TOC_DUNGEON_ANY_ADDRESS" )', boot)
        self.assertIn("NOT enforced", boot)


class SourceTests(unittest.TestCase):
    def test_a_freed_room_leaves_the_smoke_table(self) -> None:
        extract = body(src("handler.c"), "void extract_room( ROOM_INDEX_DATA *pRoom )")
        # One hook, smoke_room_forget (the pocket-room fix on main,
        # 2026-12-02), serves dungeon floors too.
        self.assertLess(extract.index("smoke_room_forget( pRoom );"),
                        extract.index("free_mem( pRoom, sizeof(*pRoom) );"))
        self.assertNotIn("smoke_room_freed", src("handler.c") + src("abilities_trick.c"))
        self.assertNotIn("rooms are never freed", src("abilities_trick.c"))

    def test_return_is_refused_where_a_recall_is(self) -> None:
        ret = body(src("dungeon.c"), "static void dungeon_return( CHAR_DATA *ch )")
        for check in ("ROOM_NO_RECALL", "IS_HYRULE_ROOM_VNUM", "PLR_STASIS", "battleticks",
                      "is_jailed( ch )"):
            self.assertIn(check, ret)

    def test_a_rejoin_takes_up_its_own_place(self) -> None:
        add = body(src("dungeon.c"), "static void dungeon_add_member( DUNGEON_RUN *run, CHAR_DATA *ch )")
        self.assertLess(add.index("!run->member[i].active"), add.index("run->nmembers++"))
        self.assertIn("dungeon_was_member( run, ch )",
                      body(src("dungeon.c"), "static void dungeon_join( CHAR_DATA *ch, char *argument )"))

    def test_keys_stay_in_their_run(self) -> None:
        text = src("dungeon.c")
        free = body(text, "static void dungeon_free_floor(")
        # Three carried-out things, and (2026-12-02) anybody carried out
        # of the run altogether; and (Dec 4, 2026) a player's thing taken
        # out of a corpse, chest or spilled bag the floor destroys, at any
        # depth, which dungeon_free_rescue strips on its way out.
        self.assertEqual(free.count("dungeon_strip_keys("), 3)
        self.assertIn("dungeon_free_rescue( obj, dest );", free)
        rescue = body(text, "static void dungeon_free_rescue(")
        self.assertIn("dungeon_strip_keys( in->contains );", rescue)
        self.assertLess(rescue.index("dungeon_strip_keys( in->contains );"),
                        rescue.index("obj_to_room( in, dest );"))
        login_fn = body(text, "void dungeon_login( CHAR_DATA *ch )")
        # The character and whatever follows them (test_dungeon_vaults).
        self.assertLess(login_fn.index("dungeon_strip_party_keys( ch );"),
                        login_fn.index("if ( ch->pcdata->dungeon_run == 0 )"))

    def test_builders_never_get_the_runtime_vnums(self) -> None:
        build = src("build.c")
        self.assertIn("used[vnum] = true;", body(build, "static int wiz_free_block( int size )")
                      .split("From 1000 up")[0].split("DUNGEON_ROOM_LO")[1])
        self.assertIn("!dungeon_vnum( vnum )", body(build, "static int wiz_dig_vnum("))
        wiz = src("act_wiz.c")
        self.assertIn("DUNGEON_ROOM_LO", body(wiz, "void do_anew( CHAR_DATA *ch, char *argument )"))
        self.assertIn("dungeon_room( room )", body(wiz, "bool may_edit_room("))


class CryptLookTests(unittest.TestCase):
    def test_kinds_keep_the_oddballs_out(self) -> None:
        kinds, races = crypt_kinds_and_races()
        self.assertTrue({"skeleton", "zombie", "wraith", "ghoul", "bat", "spider"} <= kinds)
        self.assertIn("undead", races)
        # Each race is one race_table has: a mobile whose race the table
        # lacks ("ghost", "spider") is read as another, so such a word
        # never matched anything.
        table = src("const.c").split("race_table	[]		=", 1)[1].split("pc_race_table", 1)[0]
        known = set(re.findall(r'^\s*"([a-z ]+)",\s*(?:true|false)', table, re.M))
        self.assertIn("undead", known)
        self.assertEqual(races - known, set())
        looks = crypt_looks()
        shorts = " | ".join(short.lower() for _, short in looks)
        self.assertGreaterEqual(len(looks), 30, shorts)
        for odd in ("tree", "car alarm", "beetle", "crab", "witch", "tentacle", "barnacle",
                    "forest spirit", "necromancer", "graverobber", "guard", " of "):
            self.assertNotIn(odd, shorts)
        self.assertIn("#KINDS", (ROOT / "area" / "dungeon" / "themes" / "crypt.dat")
                      .read_text(encoding="latin-1"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveReviewTests(unittest.TestCase):
    def test_the_review_fixes(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdvstaff", Levl=70, Room=HALL)
            make(mud, "Zdvthief", Cla=2, Gui=2, Levl=30, Room=HALL, Wimpy=0)
            make(mud, "Zdvpal", Levl=30, Room=HALL, Wimpy=0)
            boot = (mud.root / "server-output.log").read_text(encoding="latin-1")
            self.assertIn("TOC_DUNGEON_ANY_ADDRESS is set", boot)
            # The crypt's own looks (phase 2a: every theme has a pool).
            looks = re.search(r"dungeon_boot: \d+ themes: .*\bcrypt (\d+)", boot)
            self.assertTrue(looks, boot[-2000:])
            self.assertEqual(int(looks.group(1)), len(crypt_looks()))
            with mud.connect() as staff, mud.connect() as thief, mud.connect() as pal:
                login(staff, "Zdvstaff", PW)
                login(thief, "Zdvthief", PW)
                login(pal, "Zdvpal", PW)
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                staff.must("set skill zdvthief all 100", "skills set to 100")
                staff.sync("set char zdvthief mana 3000")
                staff.sync("restore zdvthief")

                # Builders never get the runtime vnums.
                staff.must("anew 40100 40200 Zdvarea", "are the dungeons'")

                pal.must("follow zdvthief", "")
                thief.must("group zdvpal", "")
                thief.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                entry = entry_of(staff, run)

                # LEAVE, then JOIN again: the same place, once in STAT.
                pal.must("dungeon leave", "warden's hall")
                pal.must("dungeon join zdvthief", "lets you through")
                shown = staff.must(f"dungeon stat {run}", "Run #")
                self.assertEqual(shown.count("Zdvpal "), 1, shown)
                self.assertNotIn(", left", shown)

                # RETURN is refused where a recall is.
                staff.must(f"transfer zdvpal {NO_RECALL_ROOM}", "")
                pal.must("dungeon return", "too far from here")
                self.assertEqual(room_of(staff, "Zdvpal"), NO_RECALL_ROOM)
                staff.must(f"transfer zdvpal {HALL}", "")
                pal.must("dungeon return", "back down")
                self.assertTrue(LO <= room_of(staff, "Zdvpal") <= HI)

                # Smoke on a floor, then the floor freed: the pulse must
                # never read the freed room.
                for _ in range(20):
                    said = thief.sync("cast 'smoke cloud'")
                    if "thick grey smoke billows out" in said:
                        break
                    staff.sync("restore zdvthief")
                else:
                    self.fail(said)
                staff.must(f"dungeon close {run}", "closed")
                self.assertEqual(room_of(staff, "Zdvthief"), HALL)
                advance(staff, rounds=45)
                self.assertIn("Dungeons are", staff.sync("dungeon list"))

                # Keys stay in their run: one in a corpse, one QUIT with.
                thief.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                entry = entry_of(staff, run)
                self.assertEqual(room_of(staff, "Zdvpal"), entry)
                staff.sync(f"goto {entry}")
                for who in ("zdvthief", "zdvpal"):
                    staff.must("load obj 39800", "You create")
                    staff.must(f"give key {who}", "You give")
                self.assertIn("vault key", thief.sync("inventory"))
                staff.sync("slay zdvpal")
                thief.send("quit")
                self.assertTrue(thief.wait_closed())
                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")
                self.assertIn("corpse of Zdvpal", staff.sync("look"))
                self.assertNotIn("vault key", staff.sync("look in corpse"))
            with mud.connect() as staff, mud.connect() as thief:
                login(staff, "Zdvstaff", PW)
                login(thief, "Zdvthief", PW)
                self.assertEqual(room_of(staff, "Zdvthief"), HALL)
                self.assertNotIn("vault key", thief.sync("inventory"))


if __name__ == "__main__":
    unittest.main()
