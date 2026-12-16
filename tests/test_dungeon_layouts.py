"""Random dungeons, Dec 2026: layout variety, secret rooms, the hidden vault
level and floor modifiers (wiki/dungeon-design.md section 2; the agent
notes, "Dungeons: layouts, secrets, floor modifiers").

- Six shapes (classic, winding, caverns, halls, wings, ring) drawn per floor
  from the seed by layout.weight; every floor of every shape is checked over
  1,000 seeds in both modes by tests/test_dungeon_layouts.c (with the
  secret rooms, the vault levels, the modifier rolls and the new tuning
  rows' validation).
- Secret rooms behind a hidden way only SEARCH opens; mapped only once found
  (the tattered map shows them at once, the way still hidden).
- The vault level below a side passage: reachable, optional, freed with its
  floor and in a collapse.
- Each modifier applied through the game's own mechanics and announced; a
  test world rolls none (TOC_NO_DUNGEON_MODIFIERS, set by LiveMud), and
  DUNGEON MODIFIER sets one.
- SIMULATE equals STAT, modifiers included; a run journalled before the
  deploy still closes.

The live tests boot disposable worlds with synthetic Z characters on a
frozen clock and read each client to a barrier before taking a mark.
"""
from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from live_mud import (IAC, DO, SB, SE, TELOPT_GMCP, LiveMud, advance, create_character, login,
                      patch_player_file, room_of, skip_reason)

ROOT = Path(__file__).resolve().parents[1]
CC = os.environ.get("CC", "cc").split()[-1]
SKIP = skip_reason()
PW = "Zlayouts12"
HALL = 39800
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
SUPPORTS = ('["Char 1","Room 1","Room.Info 1","Comm 1","Comm.Channel 1",'
            '"Dungeon 1","Hyrule 1","Map 1"]')
MODS = {"darkness": "Darkness", "bountiful": "Bountiful", "cursed": "Cursed",
        "frenzied": "Frenzied", "haunted": "Haunted", "treasure": "Treasure-laden",
        "echoing": "Echoing"}
SHAPES = ("classic", "winding", "caverns", "halls", "wings", "ring")
DETECT_HIDDEN = 32      # AFF_DETECT_HIDDEN (F)
GUIDE_TITLE = "Dungeons: secret rooms (SEARCH), hidden vault levels and floor modifiers"


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def gmcp_send(client, package: str, payload: str = "") -> None:
    body = (package + (" " + payload if payload else "")).encode("latin-1")
    client.send_raw(bytes([IAC, SB, TELOPT_GMCP]) + body + bytes([IAC, SE]))


def gmcp_on(client) -> None:
    client.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
    gmcp_send(client, "Core.Hello", '{"client":"Mudlet","version":"4.19.1"}')
    gmcp_send(client, "Core.Supports.Set", SUPPORTS)


def messages(client) -> list[tuple[str, dict]]:
    out = []
    for raw in client.subnegotiations(TELOPT_GMCP):
        package, _, payload = raw.decode("latin-1").partition(" ")
        try:
            data = json.loads(payload) if payload else {}
        except ValueError:
            data = {"_raw": payload}
        out.append((package, data))
    return out


def since(client, mark: int, *packages: str) -> list[tuple[str, dict]]:
    return [(p, d) for p, d in messages(client)[mark:] if not packages or p in packages]


def run_of(staff) -> str:
    found = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)
    assert found
    return found[-1]


def stat(staff, run: str) -> str:
    return staff.must(f"dungeon stat {run}", "Run #")


def floor_of(text: str, n: int) -> dict:
    m = re.search(r"Floor %d: level (\d+), (\d+) rooms \(entry (\d+), stairs (\d+)\), "
                  r"layout ([0-9a-f]{8}), trash (\d+)/(\d+)" % n, text)
    assert m, text
    return {"level": int(m.group(1)), "rooms": int(m.group(2)), "entry": int(m.group(3)),
            "stairs": int(m.group(4)), "layout": m.group(5), "dead": int(m.group(6)),
            "trash": int(m.group(7))}


def shape_of(text: str) -> dict:
    """The first floor's line of STAT's shape, modifier and secret rooms."""
    m = re.search(r"Shape (\w+) \([^)]*\); modifier ([\w-]+); (\d+) secret room", text)
    assert m, text
    return {"shape": m.group(1), "modifier": m.group(2), "secrets": int(m.group(3))}


def simulated(staff, seed: int, level: int = 20) -> list[dict]:
    """SIMULATE's floors: layout, shape, secret rooms, modifier, passage."""
    sim = staff.must(f"dungeon simulate {seed} {level}", "floor 1:")
    floors = []
    for m in re.finditer(r"floor (\d+): (\d+) rooms .*?layout ([0-9a-f]{8}).*\n\r?\s+shape (\w+), "
                         r"(\d+) secret rooms?, modifier (\w+)(, a side passage)?", sim):
        floors.append({"floor": int(m.group(1)), "rooms": int(m.group(2)), "layout": m.group(3),
                       "shape": m.group(4), "secrets": int(m.group(5)), "modifier": m.group(6),
                       "passage": m.group(7) is not None})
    assert floors, sim
    return floors


def seed_where(staff, wanted, level: int = 20, limit: int = 400) -> int:
    for seed in range(1, limit + 1):
        if wanted(simulated(staff, seed, level)[0]):
            return seed
    raise AssertionError("no seed in 1..%d gives that first floor" % limit)


def detail_rows(mud, run: str, kind: str) -> list[str]:
    rows = []
    for path in list((mud.root / "log" / "dungeons").glob(f"*-{run}.tsv")) + \
            list((mud.root / "log" / "dungeons" / "test").glob(f"*-{run}.tsv")):
        rows += [line for line in path.read_text(encoding="latin-1").splitlines()
                 if line.split("\t")[1:2] == [kind]]
    return rows


def summary_rows(mud, kind: str) -> list[str]:
    path = mud.root / "log" / "dungeons.tsv"
    if not path.exists():
        return []
    return [line for line in path.read_text(encoding="latin-1").splitlines()
            if line.split("\t")[1:2] == [kind]]


def flat(text: str) -> str:
    """Words as one line: a room's description is wrapped."""
    return " ".join(text.split())


def exits_of(look: str) -> list[str]:
    m = re.search(r"\[Exits: ([^\]]*)\]", look)
    assert m, look
    return m.group(1).split()


def foes_where(staff) -> list[tuple[int, int, int]]:
    """MWHERE FOE as (ordinal, template vnum, room): the ordinal is N.FOE's."""
    out = []
    for n, m in enumerate(re.finditer(r"\[\s*(\d+)\] .*?\[\s*(\d+)\]",
                                      staff.must("mwhere foe", "["))):
        out.append((n + 1, int(m.group(1)), int(m.group(2))))
    return out


# ------------------------------------------------------------- the rules

@unittest.skipIf(shutil.which(CC) is None, "no C compiler")
class HarnessTests(unittest.TestCase):
    def test_the_harness_passes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_dungeon_layouts"
            build = subprocess.run(
                [CC, "-std=c17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "src"),
                 "-o", str(binary), str(ROOT / "tests" / "test_dungeon_layouts.c"),
                 str(ROOT / "src" / "dungeon_rules.c"),
                 str(ROOT / "src" / "dungeon_tiers_rules.c"), "-lm"],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(binary), str(ROOT / "area" / "dungeon" / "tuning.dat")],
                                 capture_output=True, text=True, timeout=300)
        failed = [line for line in run.stdout.splitlines() if line.startswith("FAIL")]
        self.assertEqual(failed, [], run.stdout)
        self.assertEqual(run.returncode, 0, run.stdout)
        for shape in SHAPES:
            for mode in ("Normal", "Hard"):
                self.assertIn(f"ok {shape} floors sound across 1000 seeds, {mode} mode", run.stdout)
            self.assertIn(f"ok {shape} floors have their own character", run.stdout)
        for name in ("every shape is drawn about by its weight",
                     "no shape weights and no secret chance: the classic floor as before",
                     "vault levels are small, plain and reachable across 1000 seeds",
                     "the side passage is never on the boss's floor",
                     "every modifier comes, by name, reproduced",
                     "more modifiers on Hard, each mode about its chance",
                     "the new rows' bad numbers are refused",
                     "the new rows' numbers in range are kept",
                     "every shape weighted 0 is refused",
                     "an older overrides file still lays over",
                     "the built-in fallback is the shipped file"):
            self.assertIn("ok " + name, run.stdout)


class SourceTests(unittest.TestCase):
    def test_the_hooks_are_small_and_marked(self) -> None:
        dungeon = src("dungeon.c")
        block = "Dec 2026: layouts, secret rooms, vault level, modifiers"
        self.assertIn(block, dungeon)
        before = dungeon[:dungeon.index("/* ============ " + block)]
        marked = [line for line in before.splitlines() if "Dec 2026" in line]
        self.assertGreaterEqual(len(marked), 15, marked)
        self.assertNotIn("merc.h", src("dungeon_rules.c"))
        search = src("act_move.c").split("void do_search( CHAR_DATA *ch, char *argument)", 1)[1]
        self.assertLess(search.index("dungeon_search( ch, arg )"),
                        search.index("Search for traps where?"))
        # The vault level is the slot's last ten vnums.
        self.assertIn("#define DUNGEON_BONUS_FLOOR     DUNGEON_MAX_FLOORS", src("dungeon.h"))
        self.assertLessEqual(5 * 30 + 10, 160)
        self.assertIn("#define DLAYOUT_BONUS_ROOMS 10", src("dungeon_rules.h"))

    def test_the_tuning_rows(self) -> None:
        shipped = (ROOT / "area" / "dungeon" / "tuning.dat").read_text(encoding="latin-1")
        # 14 brought these rows; later rows raise it (15: Nightmare tiers).
        self.assertGreaterEqual(int(re.search(r"\nversion (\d+)\n", shipped).group(1)), 14)
        for row in ("layout.weight", "secret", "bonus", "modifier", "modifier.weight",
                    "mod.bountiful", "mod.cursed", "mod.haunted", "mod.treasure", "mod.echoing"):
            self.assertRegex(shipped, r"\n%s\s+\S" % re.escape(row))
        weights = re.search(r"^modifier\.weight\s+(.*)$", shipped, re.M).group(1).split()
        self.assertEqual(weights[0::2], list(MODS))

    def test_only_a_test_world_rolls_no_modifier(self) -> None:
        self.assertIn('env.setdefault("TOC_NO_DUNGEON_MODIFIERS", "1")',
                      (ROOT / "tests" / "live_mud.py").read_text())
        starters = [ROOT / "scripts" / "docker-entrypoint.sh", ROOT / "docker-entrypoint.sh",
                    ROOT / "Dockerfile"] + list((ROOT / "deploy").rglob("*"))
        for path in starters:
            if path.is_file():
                self.assertNotIn("TOC_NO_DUNGEON_MODIFIERS",
                                 path.read_text(encoding="latin-1", errors="replace"), path)

    def test_help_and_guide_say_so(self) -> None:
        area = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        public = area.split("0 DUNGEON DUNGEONS~", 1)[1].split("\n~\n", 1)[0]
        for words in ("six shapes", "SEARCH", "faint", "detect hidden", "vault level",
                      "tattered map") + tuple(MODS.values()):
            self.assertIn(words, public)
        staff = area.split("60 'DUNGEON STAFF' DUNGEONADMIN~", 1)[1].split("\n~\n", 1)[0]
        for words in ("dungeon modifier", "layout.weight", "modifier.weight", "secret",
                      "TOC_NO_DUNGEON_MODIFIERS"):
            self.assertIn(words, staff)
        skills = (ROOT / "area" / "skills.are").read_text(encoding="latin-1")
        self.assertIn("random dungeon", skills.split("0 SEARCH~", 1)[1].split("\n~\n", 1)[0])
        guide = (ROOT / "wiki" / "oracle-update-dec-2026.md").read_text(encoding="utf-8")
        section = guide.split("## " + GUIDE_TITLE, 1)[1].split("\n## ", 1)[0]
        self.assertLess(len(section), 2400)
        for words in ("SEARCH", "faint draught", "vault level") + tuple(MODS.values()):
            self.assertIn(words, section)

    def test_the_oracle_line_names_the_modifier(self) -> None:
        sys.path.insert(0, str(ROOT / "webadmin"))
        try:
            import server  # noqa: E402  (webadmin, like test_oracle)
            import oracle
        except Exception as exc:  # pragma: no cover - the web side not installed
            self.skipTest("webadmin not importable: %s" % exc)
        state = oracle.parse_state("dungeon=open:1|run:1|mode:normal|theme:crypt|name:x|"
                                   "floor:2|floors:4|level:20|cleared:1/20|left:60|inside:1|"
                                   "party:1|levels:1.0|cap:5|xp:1|qp:1|complete:0|"
                                   "modifier:Darkness|portal:0|cooldown:20|hard_open:0|best:0;")
        line = server._oracle_dungeon_lines(state)[0]
        self.assertIn("their floor's modifier is Darkness", line)
        state = oracle.parse_state("dungeon=open:1|run:1|vault_level:1|cooldown:0;")
        self.assertIn("hidden vault level", server._oracle_dungeon_lines(state)[0])


# ---------------------------------------------------------------- live

@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveSecretTests(unittest.TestCase):
    def test_a_secret_room_is_hidden_until_searched_and_mapped_after(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zlsstaff", Levl=70, Room=HALL)
            make(mud, "Zlsmort", Levl=20, Room=HALL, AfBy=DETECT_HIDDEN, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                gmcp_on(mort)
                login(staff, "Zlsstaff", PW)
                login(mort, "Zlsmort", PW)
                staff.must("dungeon on", "OPEN")
                # Outside a dungeon SEARCH is the trap search it always was.
                mort.must("search", "Search for traps where?")

                seed = seed_where(staff, lambda f: f["secrets"] > 0)
                staff.must(f"dungeon seed {seed}", "uses seed")
                mort.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                text = stat(staff, run)
                f1 = floor_of(text, 1)
                self.assertGreater(shape_of(text)["secrets"], 0)
                m = re.search(r"Secret (\d+) \((cache|shrine)\), (\w+) of room (\d+), hidden", text)
                self.assertTrue(m, text)
                secret, kind, way, host = int(m.group(1)), m.group(2), m.group(3), int(m.group(4))
                self.assertGreaterEqual(f1["rooms"], 20)
                staff.sync(f"goto {f1['entry']}")
                staff.must("dungeon clear", "slain")
                staff.sync(f"goto {HALL}")

                # Hidden: the host's words give it away, nothing else does.
                mark = len(messages(mort))
                staff.sync(f"transfer zlsmort {host}")
                look = mort.sync("look")
                self.assertIn("A faint draught stirs along one wall.", flat(look))
                self.assertNotIn(way, exits_of(look))
                info = [d for p, d in since(mort, mark, "Room.Info") if d.get("num") == host]
                self.assertTrue(info)
                self.assertNotIn(secret, info[-1].get("exits", {}).values())
                shown = [r["num"] for _, d in since(mort, mark, "Dungeon.Map", "Dungeon.Room")
                         for r in d.get("rooms", [])]
                self.assertIn(host, shown)
                self.assertNotIn(secret, shown)
                mort.sync(way)
                self.assertEqual(room_of(staff, "Zlsmort"), host, "no way through a hidden wall")
                mark = len(messages(mort))
                gmcp_send(mort, "Core.Supports.Add", '["Dungeon 1"]')
                mort.sync("look")
                whole = since(mort, mark, "Dungeon.Map")[-1][1]
                self.assertNotIn(secret, [r["num"] for r in whole["rooms"]])

                # The tattered map shows it at once, its way still hidden.
                staff.sync(f"goto {host}")
                staff.must("load obj 39804", "tattered")
                staff.must(f"set obj map v1 {run}", "")
                staff.must("give map zlsmort", "You give")
                staff.sync(f"goto {HALL}")
                mark = len(messages(mort))
                mort.must("hold map", "tattered dungeon map")
                mort.sync("look")
                held = since(mort, mark, "Dungeon.Map")[-1][1]
                self.assertTrue(held["whole"])
                room = next(r for r in held["rooms"] if r["num"] == secret)
                self.assertEqual(room["kind"], "vault" if kind == "cache" else "shrine")
                hosted = next(r for r in held["rooms"] if r["num"] == host)
                self.assertNotIn(secret, hosted["exits"].values())
                sketch = mort.sync("look map")
                self.assertIn("[?]", sketch)
                self.assertIn("? a hidden room (SEARCH)", sketch)
                mark = len(messages(mort))
                mort.must("remove map", "stop using")
                mort.sync("look")
                walked = since(mort, mark, "Dungeon.Map")[-1][1]
                self.assertFalse(walked["whole"])
                self.assertNotIn(secret, [r["num"] for r in walked["rooms"]])

                # SEARCH (detect hidden: always found) opens it on both sides.
                mark = len(messages(mort))
                said = mort.must("search", "You find a hidden way")
                self.assertIn(f"You find a hidden way {way}!", said)
                look = mort.sync("look")
                self.assertIn(way, exits_of(look))
                found = [r for _, d in since(mort, mark, "Dungeon.Room") for r in d["rooms"]
                         if r["num"] == secret]
                self.assertTrue(found, since(mort, mark))
                self.assertEqual(found[-1]["kind"], "vault" if kind == "cache" else "shrine")
                self.assertFalse(found[-1]["visited"])
                self.assertIn(f"Secret {secret} ({kind}), {way} of room {host}, found",
                              stat(staff, run))
                mark = len(messages(mort))
                inside = mort.sync(way)
                self.assertEqual(room_of(staff, "Zlsmort"), secret)
                self.assertIn("chest" if kind == "cache" else "shrine", inside.lower())
                step = since(mort, mark, "Dungeon.Room")[-1][1]
                self.assertEqual((step["here"], step["rooms"][0]["visited"]), (secret, True))
                self.assertIn(host, step["rooms"][0]["exits"].values())
                mort.must("search", "find nothing hidden here")
                staff.must(f"dungeon close {run}", "closed")
                self.assertNotIn("tattered", mort.sync("inventory"))
                rows = detail_rows(mud, run, "secret")     # written out at the end row
                self.assertEqual(len(rows), 1, rows)
                self.assertIn(f"floor=1\troom={secret}\tkind={kind}\tfinder=",
                              rows[0].replace(" ", "\t"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveVaultLevelTests(unittest.TestCase):
    def test_the_vault_level_is_reachable_optional_and_goes_with_its_floor(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zlvstaff", Levl=70, Room=HALL)
            make(mud, "Zlvmort", Levl=20, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                gmcp_on(mort)
                login(staff, "Zlvstaff", PW)
                login(mort, "Zlvmort", PW)
                staff.must("dungeon on", "OPEN")
                seed = seed_where(staff, lambda f: f["passage"])
                for again in (False, True):
                    staff.must(f"dungeon seed {seed}", "uses seed")
                    mort.must("dungeon start", "Mind the stairs")
                    run = run_of(staff)
                    text = stat(staff, run)
                    f1 = floor_of(text, 1)
                    self.assertIn("a side passage to the vault level", text)
                    self.assertIn("Vault level below floor 1: not made yet.", text)
                    m = re.search(r"Side passage in room (\d+), (north|east|south|west)", text)
                    passage, way = int(m.group(1)), m.group(2)
                    back = {"north": "south", "south": "north", "east": "west",
                            "west": "east"}[way]
                    self.assertNotIn(passage, (f1["entry"], f1["stairs"]))
                    staff.sync(f"goto {f1['entry']}")
                    staff.must("dungeon clear", "slain")
                    staff.sync(f"goto {HALL}")
                    staff.sync(f"transfer zlvmort {passage}")
                    look = mort.sync("look")
                    self.assertIn(f"crawlway leads {way} into the dark", flat(look))
                    self.assertIn(way, exits_of(look))
                    self.assertNotIn("down", exits_of(look), "no DOWN but the stair")

                    # Down: the vault level is made, its own map area.
                    mark = len(messages(mort))
                    mort.must(way, "You squeeze along the crawlway into a hidden vault level")
                    text = stat(staff, run)
                    m = re.search(r"Vault level below floor 1: level 20, (\d+) rooms \(entry (\d+), "
                                  r"hoard (\d+)\), shape (\w+), layout [0-9a-f]{8}, trash 0/(\d+)",
                                  text)
                    self.assertTrue(m, text)
                    rooms, entry, hoard = int(m.group(1)), int(m.group(2)), int(m.group(3))
                    self.assertTrue(5 <= rooms <= 10, rooms)
                    self.assertIn(m.group(4), SHAPES)
                    self.assertEqual(room_of(staff, "Zlvmort"), entry)
                    self.assertEqual((entry - 40000) % 160 // 10, 15, "the slot's last ten vnums")
                    sent = since(mort, mark, "Dungeon.Map", "Dungeon.Room", "Dungeon.End")
                    self.assertEqual([p for p, _ in sent], ["Dungeon.End", "Dungeon.Map"], sent)
                    self.assertEqual(sent[0][1]["reason"], "floor")
                    self.assertEqual(sent[1][1]["area"], f"Dungeon {run}-6")
                    self.assertEqual([r["num"] for r in sent[1][1]["rooms"] if r["visited"]], [entry])
                    self.assertIn(f"hidden vault level off floor 1: {back} from",
                                  mort.must("dungeon status", "floor 1"))

                    # Back along the crawlway: floor 1 again, with what was
                    # walked of it. No UP: a compass way.
                    self.assertNotIn("up", exits_of(mort.sync("look")))
                    mark = len(messages(mort))
                    mort.sync(back)
                    self.assertEqual(room_of(staff, "Zlvmort"), passage)
                    back = since(mort, mark, "Dungeon.Map")[-1][1]
                    self.assertEqual(back["area"], f"Dungeon {run}-1")
                    self.assertTrue({f1["entry"], passage} <=
                                    {r["num"] for r in back["rooms"] if r["visited"]})
                    said = mort.sync(way)
                    self.assertNotIn("You squeeze", said, "told once")
                    self.assertEqual(room_of(staff, "Zlvmort"), entry)

                    # The hoard: coin and a roll for the member.
                    staff.sync(f"goto {entry}")
                    staff.must("dungeon clear", "slain")
                    staff.sync(f"goto {HALL}")
                    staff.sync(f"transfer zlvmort {hoard}")
                    self.assertIn("An iron-bound chest", mort.sync("look"))
                    self.assertIn("closed", mort.sync("look in chest").lower())
                    self.assertIn("locked", mort.sync("open chest").lower())
                    staff.sync(f"at {hoard} set obj chest value1 0")
                    self.assertRegex(mort.sync("look in chest"), r"(silver|gold|platinum) coins")
                    if again:
                        break

                    # Never in the way: the stair opens as ever, and once
                    # nobody stands on floor 1 or below it, both are freed.
                    staff.sync(f"goto {f1['entry']}")
                    staff.must("dungeon clear all", "slain")
                    staff.sync(f"goto {HALL}")
                    staff.sync(f"transfer zlvmort {f1['stairs']}")
                    mort.sync("down")
                    f2 = floor_of(stat(staff, run), 2)
                    self.assertEqual(room_of(staff, "Zlvmort"), f2["entry"])
                    advance(staff, ticks=1)
                    text = stat(staff, run)
                    self.assertRegex(text, r"Floor 1: .*, freed")
                    self.assertRegex(text, r"Vault level below floor 1: .*, freed")
                    self.assertIn("No such location", staff.sync(f"stat room {entry}"))
                    staff.must(f"dungeon close {run}", "closed")
                    self.assertTrue(detail_rows(mud, run, "vault-level"))

                # A collapse with somebody in the vault level: out to the hall.
                staff.must(f"dungeon close {run}", "closed")
                self.assertEqual(room_of(staff, "Zlvmort"), HALL)
                self.assertIn("No such location", staff.sync(f"stat room {entry}"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveModifierTests(unittest.TestCase):
    def test_each_modifier_applies_and_is_announced(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zlmstaff", Levl=70, Room=HALL)
            make(mud, "Zlmmort", Levl=20, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                gmcp_on(mort)
                login(staff, "Zlmstaff", PW)
                login(mort, "Zlmmort", PW)
                staff.sync("scroll 0")      # MWHERE's whole list, unpaged
                staff.must("dungeon on", "OPEN")
                listing = staff.must("dungeon modifier", "the next run's: rolled")
                for key in MODS:
                    self.assertIn(key, listing)
                self.assertIn("No such modifier", staff.must("dungeon modifier gloomy", "No such"))
                seed = 4242

                def test_run(key: str) -> tuple[str, str, str]:
                    staff.must(f"dungeon seed {seed}", "uses seed")
                    staff.must(f"dungeon modifier {key}", "next run started")
                    said = staff.must("dungeon start test 20", "Mind the stairs")
                    run = run_of(staff)
                    return said, run, stat(staff, run)

                said, run, text = test_run("none")
                base = floor_of(text, 1)["trash"]
                self.assertNotIn("Floor 1 is", said)
                self.assertEqual(shape_of(text)["modifier"], "None")
                staff.must("dungeon close", "closed")
                # One run only, and a test world rolls none of its own.
                staff.must(f"dungeon seed {seed}", "uses seed")
                staff.must("dungeon start test 20", "Mind the stairs")
                self.assertEqual(shape_of(stat(staff, run_of(staff)))["modifier"], "None")
                staff.must("dungeon close", "closed")

                for key in ("bountiful", "haunted"):
                    said, run, text = test_run(key)
                    self.assertIn(f"Floor 1 is {MODS[key]}.", said)
                    extra = max(1, min(15, int(base * 0.3 + 0.5)))
                    self.assertEqual(floor_of(text, 1)["trash"], base + extra, key)
                    self.assertEqual(shape_of(text)["modifier"], MODS[key])
                    self.assertIn(f"Floor 1 is {MODS[key]}:", staff.must("dungeon status", "floor 1"))
                    staff.must("dungeon close", "closed")
                    rows = detail_rows(mud, run, "modifier")
                    self.assertEqual(len(rows), 1, rows)
                    self.assertIn(f"modifier={key}", rows[0])
                    self.assertIn(f"extra={extra}", rows[0])

                said, run, text = test_run("treasure")
                self.assertIn("Floor 1 is Treasure-laden.", said)
                advance(staff, ticks=1)     # the tick writes the run's rows out
                chests = re.search(r"chests=([\d,]+)", detail_rows(mud, run, "modifier")[0]).group(1)
                chests = [int(v) for v in chests.split(",")]
                self.assertTrue(2 <= len(chests) <= 3, chests)
                for vnum in chests:
                    staff.sync(f"goto {vnum}")
                    self.assertIn("An iron-bound chest", staff.sync("look"))
                staff.must("dungeon close", "closed")

                for key, flag in (("cursed", "regeneration"), ("frenzied", "haste")):
                    said, run, text = test_run(key)
                    self.assertIn(f"Floor 1 is {MODS[key]}.", said)
                    staff.sync(f"goto {floor_of(text, 1)['stairs']}")
                    affects = re.search(r"Affect 1: (.*)", staff.must("stat mob guardian", "Hp:"))
                    self.assertTrue(affects and flag in affects.group(1), affects)
                    staff.must("dungeon close", "closed")
                    row = detail_rows(mud, run, "modifier")[0]
                    self.assertRegex(row, r"changed=(\d+)")
                    self.assertGreater(int(re.search(r"changed=(\d+)", row).group(1)), base)

                # Darkness, in a mortal's own run: pitch black without a light.
                staff.must("dungeon modifier darkness", "Darkness")
                said = mort.must("dungeon start", "Mind the stairs")
                self.assertIn("Floor 1 is Darkness.", said)
                run = run_of(staff)
                entry = floor_of(stat(staff, run), 1)["entry"]
                # A new character's light shows the room; without it, pitch black.
                lit = mort.sync("look")
                self.assertNotIn("It is pitch black", lit)
                mort.sync("remove all")
                self.assertIn("It is pitch black", mort.sync("look"))
                mort.sync("wear all")
                self.assertNotIn("It is pitch black", mort.sync("look"))
                self.assertIn("Floor 1 is Darkness:", mort.must("dungeon status", "floor 1"))
                staff.sync(f"goto {entry}")
                flags = int(re.search(r"Room flags: (\d+)", staff.must("stat room", "Room flags")).group(1))
                self.assertTrue(flags & 1, "ROOM_DARK")
                staff.sync(f"goto {HALL}")
                staff.must(f"dungeon close {run}", "closed")

                # Echoing: a death cry draws idle creatures from next door.
                staff.must("dungeon modifier echoing", "Echoing")
                mort.must("dungeon start", "Floor 1 is Echoing.")
                run = run_of(staff)
                entry = floor_of(stat(staff, run), 1)["entry"]
                staff.sync(f"goto {entry}")
                nextdoor = [int(v) for v in re.findall(r"\[\s*(\d+)\]", staff.must("exits", "Obvious"))]
                self.assertTrue(nextdoor)
                # From a room with no creature in it: N.FOE counts the world.
                staff.sync(f"goto {HALL}")
                trash = [n for n, vnum, _ in foes_where(staff) if vnum == 39810]
                self.assertGreaterEqual(len(trash), 3)
                victim = trash[0]
                staff.sync(f"transfer {victim}.foe {entry}")
                for n in trash[1:3]:
                    staff.sync(f"transfer {n}.foe {nextdoor[0]}")
                staff.must(f"set char {victim}.foe hp 1", "Hit Points")
                staff.must(f"restore {victim}.foe", "restored.")
                staff.must(f"set char {victim}.foe ac 2000", "armour set to 2000")
                staff.must("set char zlmmort hp 30000", "Hit Points on")
                staff.must("restore zlmmort", "restored.")
                staff.must("set char zlmmort hitroll 100", "hitroll set to 100")
                staff.must("set char zlmmort damroll 50", "damroll set to 50")
                mark = len(mort.transcript)
                mort.heard(mark)
                mark = len(mort.transcript)
                mort.sync("kill foe")
                said = ""
                for _ in range(20):
                    said = mort.heard(mark)
                    if "is DEAD" in said:
                        break
                    advance(staff, rounds=1)
                self.assertIn("is DEAD", said)
                self.assertIn("rushes in, drawn by the death cry!", said)
                drawn = said.count("rushes in, drawn by the death cry!")
                self.assertTrue(1 <= drawn <= 2, said)
                here = [room for _, vnum, room in foes_where(staff) if vnum == 39810]
                self.assertGreaterEqual(here.count(entry), drawn)

                # The Oracle hears the party's floor's modifier.
                staff.sync(f"transfer zlmmort {HALL}")
                mort.must("pray", "The Oracle's Sanctum")
                mort.must("ask what does this floor do zlmecho", "considering your question")
                lines = [line for line in (mud.root / "area" / "oracle.ask").read_text(
                    encoding="latin-1").splitlines() if "zlmecho" in line]
                self.assertEqual(len(lines), 1, lines)
                self.assertIn("|modifier:Echoing", lines[0])
                staff.must(f"dungeon close {run}", "closed")
                rows = detail_rows(mud, run, "echo")
                self.assertEqual(len(rows), 1, rows)
                self.assertIn(f"room={entry}", rows[0])
                self.assertIn(f"drawn={drawn}", rows[0])


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveSeedTests(unittest.TestCase):
    def test_simulate_is_stat_and_an_older_run_still_closes(self) -> None:
        env = dict(ENV, TOC_NO_DUNGEON_MODIFIERS=None)     # modifiers rolled, as live
        with LiveMud(clock="freeze", extra_env=env) as mud:
            make(mud, "Zlrstaff", Levl=70, Room=HALL)
            with mud.connect(timeout=120) as staff:
                login(staff, "Zlrstaff", PW)
                staff.must("dungeon on", "OPEN")
                seen = set()
                # A normal run's first floor never rolls a modifier (Dec 4,
                # 2026); its later floors still do, and SIMULATE says so.
                sims = [simulated(staff, s) for s in range(1, 41)]
                self.assertEqual({f[0]["modifier"] for f in sims}, {"none"})
                self.assertTrue(any(f[1]["modifier"] != "none" for f in sims if len(f) > 1))
                for wanted in (lambda f: f["modifier"] == "none",
                               lambda f: f["shape"] not in seen):
                    seed = seed_where(staff, wanted)
                    sim = simulated(staff, seed)[0]
                    seen.add(sim["shape"])
                    staff.must(f"dungeon seed {seed}", "uses seed")
                    staff.must("dungeon start test 20", "Mind the stairs")
                    text = stat(staff, run_of(staff))
                    self.assertEqual(floor_of(text, 1)["layout"], sim["layout"])
                    self.assertEqual(floor_of(text, 1)["rooms"], sim["rooms"])
                    got = shape_of(text)
                    self.assertEqual((got["shape"], got["secrets"]), (sim["shape"], sim["secrets"]))
                    self.assertEqual(got["modifier"],
                                     MODS.get(sim["modifier"], "None"), (seed, sim, got))
                    staff.must("dungeon close", "closed")
            mud._stop()
            # A run journalled by the binary before this deploy closes cleanly.
            (mud.root / "area" / "dungeon_runs.txt").write_text(
                "next 60\nopen 51 1700000000 4321 0 20 4 111\nmode 51 normal crypt\n")
            mud.restart()
            ends = [r for r in summary_rows(mud, "end") if "\trun=51\t" in r]
            self.assertEqual(len(ends), 1, summary_rows(mud, "end"))
            self.assertIn("reason=crash mode=normal theme=crypt seed=4321", ends[0])
            journal = (mud.root / "area" / "dungeon_runs.txt").read_text()
            self.assertIn("crashed 51 ", journal)
            self.assertNotIn("open ", journal)


if __name__ == "__main__":
    unittest.main()
