"""Dungeons phase 3a: a random dungeon's floor on the Mudlet map, revealed
as it is explored (wiki/dungeon-design.md sections 10 and 12; the agent
notes, "Dungeons phase 3a: Mudlet maps").

Owner's decisions (2026-12-02): only the rooms the character has entered on
the floor, with their exits; the stair down once seen open; a vault or the
boss's chamber once entered or seen; a map area of its own a run and floor,
deleted by the package when the floor is left or the run ends, so the saved
map never keeps one; nothing new for a screen reader (GMCP only) and nothing
at all for a client that did not ask ("Dungeon 1" in Core.Supports).

The live test boots a disposable world with synthetic Z characters on a
frozen clock, reads each client up to a barrier (sync/must) before taking
its count of GMCP messages, and walks a solo run: arrival, steps, the stair
before and after it is found, down, out to the hall, RETURN and a staff
CLOSE. tests/mudlet_dungeon_spec.lua plays the package's side against a
fake mapper.
"""
from __future__ import annotations

import json
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from xml.etree import ElementTree

from live_mud import (IAC, DO, SB, SE, TELOPT_GMCP, LiveMud, advance, create_character, login,
                      patch_player_file, room_of, skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
LO, HI = 40000, 59999
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
SUPPORTS = ('["Char 1","Room 1","Room.Info 1","Comm 1","Comm.Channel 1",'
            '"Dungeon 1","Hyrule 1","Map 1"]')
BARE = '["Char 1","Room 1","Room.Info 1","Hyrule 1","Map 1"]'
COMPASS = ("n", "e", "s", "w")
SPECIAL = {"vault", "boss"}


def src(name: str) -> str:
    return (ROOT / src_path(name)).read_text(encoding="latin-1")


def src_path(name: str) -> Path:
    return Path("src") / name


def package_script() -> str:
    root = ElementTree.fromstring((ROOT / "mudlet" / "package" / "TimesOfChaos.xml").read_bytes())
    return "\n".join(node.text or "" for node in root.findall(".//Script/script"))


def gmcp_send(client, package: str, payload: str = "") -> None:
    body = (package + (" " + payload if payload else "")).encode("latin-1")
    client.send_raw(bytes([IAC, SB, TELOPT_GMCP]) + body + bytes([IAC, SE]))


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


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def floor_of(text: str, n: int) -> dict:
    m = re.search(r"Floor %d: level (\d+), (\d+) rooms \(entry (\d+), stairs (\d+)\)" % n, text)
    assert m, text
    return {"rooms": int(m.group(2)), "entry": int(m.group(3)), "stairs": int(m.group(4))}


def next_step(room: dict, walked: set[int], stairs: int) -> tuple[str, int]:
    """A way out of an entered room through no door, not into the
    guardian's: to a room not walked yet if there is one."""
    ways = [(d, v) for d, v in sorted(room["exits"].items())
            if d in COMPASS and d not in room.get("doors", {}) and v != stairs]
    assert ways, room
    fresh = [w for w in ways if w[1] not in walked]
    return (fresh or ways)[0]


def run_of(staff) -> str:
    found = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)
    assert found
    return found[-1]


class SourceTests(unittest.TestCase):
    def test_the_hooks_are_small_and_marked(self) -> None:
        dungeon = src("dungeon.c")
        hook = dungeon.split("phase 3a hook: Mudlet floor maps", 1)
        self.assertEqual(len(hook), 2, "dungeon.c's hook block is marked")
        self.assertIn("bool dungeon_map_floor(", hook[1])
        self.assertNotIn("Dungeon.Map", dungeon, "the messages are dungeon_map.c's")
        gmcp = src("gmcp.c")
        room = gmcp.split("void gmcp_send_room(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("dungeon_map_room_sent( d, room )", room)
        self.assertIn("dungeon_map_place( d, room", room)
        self.assertLess(room.index('telnet_send_gmcp( d, "Room.Info"'),
                        room.index("dungeon_map_room_sent( d, room )"))
        self.assertIn('gmcp_list_has( payload, "Dungeon" )', gmcp)
        self.assertIn("src/dungeon_map.c", (ROOT / "CMakeLists.txt").read_text())

    def test_no_text_reaches_the_player(self) -> None:
        """Screen readers unaffected: the floor maps are GMCP only (the
        tattered map's own lines -- found, crumbled, LOOK MAP -- come after)."""
        text = src("dungeon_map.c").split("/* ============================================ the tattered", 1)[0]
        for call in ("send_to_char", "act(", "page_to_char", "write_to_buffer", "printf_to_char"):
            self.assertNotIn(call, text)

    def test_the_package_takes_the_maps(self) -> None:
        script = package_script()
        self.assertIn('"Dungeon 1","Hyrule 1","Map 1"]', script)
        install = script.split("function tocMudlet.install()")[1].split("\nend\n")[0]
        for name in ("Map", "Room", "End"):
            self.assertIn(f'register("gmcp.Dungeon.{name}"', install)
        self.assertIn("dungeonSweep", install)
        fog = script.split("function tocMudlet.applyFog()")[1].split("\nend\n")[0]
        self.assertIn("isDungeonRoom(id)", fog)
        mark = script.split("function tocMudlet.onDungeonMap()")[1]
        self.assertNotIn("cecho", script.split("local DUNGEON_LO")[1].split(
            "function tocMudlet.onDungeonEnd()")[0])
        self.assertTrue(mark)

    def test_the_package_behaves_against_a_fake_mapper(self) -> None:
        lua = next((shutil.which(c) for c in ("lua5.4", "lua5.3", "lua", "luajit")
                    if shutil.which(c)), None)
        if lua is None:
            self.skipTest("no lua interpreter on PATH")
        with tempfile.TemporaryDirectory() as tmp:
            script = Path(tmp) / "package.lua"
            script.write_text(package_script(), encoding="utf-8")
            result = subprocess.run([lua, str(ROOT / "tests" / "mudlet_dungeon_spec.lua"),
                                     str(script)], capture_output=True, text=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("ALL PASS", result.stdout)

    def test_help_and_guide_say_so(self) -> None:
        commands = (ROOT / "area" / "commands.are").read_text(encoding="latin-1")
        mapper = commands.split("0 MAP MAPPER AUTOMAP AUTOMAPPER MAPPING~", 1)[1].split("\n~\n", 1)[0]
        self.assertIn("random dungeon", mapper)
        guide = (ROOT / "wiki" / "game-client-guide.md").read_text(encoding="utf-8")
        self.assertIn("Dungeon.Map", guide)


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_a_floor_revealed_as_it_is_walked(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdmstaff", Levl=70, Room=HALL)
            make(mud, "Zdmbare", Levl=70, Room=HALL)
            # Hit points to walk through the floor's trapped corridors:
            # a fresh file's 20 came down to 5 in three steps (a sweep of
            # 240 seeds), and a stunned mortal takes no step.
            make(mud, "Zdmmort", Levl=12, Room=HALL,
                 HMV="200 200 100 100 100 100", HMVP="200 100 100")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as bare, \
                    mud.connect(timeout=120) as mort:
                # The mortal's client asks for the maps; the second staff's
                # speaks GMCP but does not; the first speaks none.
                mort.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
                gmcp_send(mort, "Core.Hello", '{"client":"Mudlet","version":"4.19.1"}')
                gmcp_send(mort, "Core.Supports.Set", SUPPORTS)
                bare.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
                gmcp_send(bare, "Core.Supports.Set", BARE)
                login(staff, "Zdmstaff", PW)
                login(bare, "Zdmbare", PW)
                login(mort, "Zdmmort", PW)
                staff.must("dungeon on", "OPEN")
                mort.sync("look")
                self.assertEqual(since(mort, 0, "Dungeon.Map", "Dungeon.Room", "Dungeon.End"), [],
                                 "nothing outside a dungeon")
                # Dungeon.Status (Dec 7, 2026): out of a run, the cooldown.
                status = since(mort, 0, "Dungeon.Status")
                self.assertEqual(status[-1][1], {"run": 0, "cooldown": 0}, status)

                # Arrival: the entry alone (and a vault or the boss's door it
                # shows, never another room).
                mark = len(messages(mort))
                mort.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                f1 = floor_of(staff.must(f"dungeon stat {run}", "Run #"), 1)
                self.assertEqual(room_of(staff, "Zdmmort"), f1["entry"])
                sent = since(mort, mark, "Dungeon.Map", "Dungeon.Room", "Dungeon.End")
                self.assertEqual([p for p, _ in sent], ["Dungeon.Map"], sent)
                floor = sent[0][1]
                area = f"Dungeon {run}-1"
                self.assertEqual((floor["run"], floor["floor"], floor["floors"], floor["area"],
                                  floor["here"]), (int(run), 1, 4, area, f1["entry"]))
                self.assertTrue(floor["name"])
                visited = [r for r in floor["rooms"] if r["visited"]]
                self.assertEqual([r["num"] for r in visited], [f1["entry"]])
                self.assertEqual(visited[0]["kind"], "entry")
                for r in floor["rooms"]:
                    if not r["visited"]:
                        self.assertIn(r["kind"], SPECIAL, r)
                        # Seen, not entered: only its ways back to rooms
                        # entered, so the line runs both ways (Dec 3).
                        self.assertLessEqual(set(r.get("exits", {}).values()),
                                             {v["num"] for v in visited}, r)
                entry = visited[0]
                self.assertTrue(set(entry["exits"]) <= set(COMPASS), entry)
                # Room.Info places the room stood in on the same square.
                info = [d for p, d in since(mort, mark, "Room.Info") if d.get("num") == f1["entry"]]
                self.assertEqual(info[-1]["map"], {"area": area, "x": entry["x"],
                                                  "y": entry["y"], "z": 0})
                self.assertEqual(info[-1]["area"], area, "each floor its own area (Dec 3)")

                # Staff clear the trash (the guardian stays) so the walk is quiet.
                # CLEAR leaves a floor's named unique standing, and it is
                # aggressive: aggr_update ran on the wall clock even with the
                # test clock frozen, so a mortal standing in its room was
                # jumped about half the time before the next step ("No way!
                # You are still fighting!"; CI 47038494405, and seed 81's
                # Weeping Bride on room 40002 every time with a pause). A
                # frozen clock now holds aggression too (Dec 3, 2026); staff
                # still slay it, so the walk does not lean on that alone.
                staff.sync(f"goto {f1['entry']}")
                staff.must("dungeon clear", "slain")
                # Dungeon.Status follows the floor: what DUNGEON says, as numbers.
                mort.sync("look")
                status = since(mort, mark, "Dungeon.Status")
                first, last = status[0][1], status[-1][1]
                self.assertEqual((first["run"], first["floor"], first["floors"], first["cleared"],
                                  first["inside"], first["complete"]),
                                 (int(run), 1, 4, 0, True, False), first)
                self.assertGreater(last["cleared"], 0, last)
                self.assertGreater(last["left"], 0, last)
                self.assertEqual(since(bare, 0, "Dungeon.Status"), [], "only to a client that asks")
                unique = re.search(r"Unique: .* in room (\d+)",
                                   staff.must(f"dungeon stat {run}", "Run #"))
                if unique:
                    staff.sync(f"goto {unique.group(1)}")
                    staff.sync("slay unique")
                    self.assertIn("slain or gone", staff.must(f"dungeon stat {run}", "Run #"))
                staff.sync(f"goto {HALL}")

                # Each step reveals the room entered, with its exits.
                walked = {f1["entry"]}
                here = entry
                for _ in range(3):
                    way, to = next_step(here, walked, f1["stairs"])
                    mark = len(messages(mort))
                    mort.sync({"n": "north", "e": "east", "s": "south", "w": "west"}[way])
                    self.assertEqual(room_of(staff, "Zdmmort"), to)
                    sent = since(mort, mark, "Dungeon.Map", "Dungeon.Room", "Dungeon.End")
                    self.assertEqual([p for p, _ in sent], ["Dungeon.Room"], sent)
                    step = sent[0][1]
                    self.assertEqual((step["area"], step["here"]), (area, to))
                    self.assertEqual(step["rooms"][0]["num"], to)
                    self.assertTrue(step["rooms"][0]["visited"])
                    for r in step["rooms"][1:]:
                        self.assertIn(r["kind"], SPECIAL, r)
                        self.assertFalse(r["visited"])
                    walked.add(to)
                    here = step["rooms"][0]

                # The whole floor again (a package reload): exactly the rooms
                # walked, and a vault or boss door seen -- nothing else.
                mark = len(messages(mort))
                gmcp_send(mort, "Core.Supports.Add", '["Dungeon 1"]')
                mort.sync("look")
                again = since(mort, mark, "Dungeon.Map")
                self.assertTrue(again)
                rooms = again[-1][1]["rooms"]
                self.assertEqual({r["num"] for r in rooms if r["visited"]}, walked)
                self.assertTrue(all(r["kind"] in SPECIAL for r in rooms if not r["visited"]))

                # The stair: the guardian's room entered while it lives is a
                # plain room with no way down.
                mark = len(messages(mort))
                staff.must(f"transfer zdmmort {f1['stairs']}", "")
                mort.sync("look")
                step = since(mort, mark, "Dungeon.Room")[-1][1]
                self.assertEqual(step["rooms"][0]["num"], f1["stairs"])
                self.assertEqual(step["rooms"][0]["kind"], "room")
                self.assertNotIn("d", step["rooms"][0]["exits"])
                # Back to the entry; the stair opens while nobody sees it.
                staff.must(f"transfer zdmmort {f1['entry']}", "")
                mort.sync("look")
                staff.sync(f"goto {f1['entry']}")
                staff.must("dungeon clear all", "slain")
                staff.sync(f"goto {HALL}")
                self.assertIn("guardian dead", staff.must(f"dungeon stat {run}", "Run #"))
                mark = len(messages(mort))
                gmcp_send(mort, "Core.Supports.Add", '["Dungeon 1"]')
                mort.sync("look")
                whole = since(mort, mark, "Dungeon.Map")[-1][1]
                stair = next(r for r in whole["rooms"] if r["num"] == f1["stairs"])
                self.assertEqual(stair["kind"], "room", "not found yet: no stair on the map")
                self.assertNotIn("d", stair["exits"])
                # Found: standing in it, the stair and the way down appear.
                mark = len(messages(mort))
                staff.must(f"transfer zdmmort {f1['stairs']}", "")
                mort.sync("look")
                step = since(mort, mark, "Dungeon.Room")[-1][1]
                self.assertEqual(step["rooms"][0]["kind"], "stairs")
                self.assertIn("d", step["rooms"][0]["exits"])

                # Down: floor 1's map ends, floor 2's begins with its entry.
                mark = len(messages(mort))
                mort.sync("down")
                f2 = floor_of(staff.must(f"dungeon stat {run}", "Run #"), 2)
                self.assertEqual(room_of(staff, "Zdmmort"), f2["entry"])
                sent = since(mort, mark, "Dungeon.Map", "Dungeon.Room", "Dungeon.End")
                self.assertEqual([p for p, _ in sent], ["Dungeon.End", "Dungeon.Map"], sent)
                self.assertEqual(sent[0][1], {"run": int(run), "floor": 1, "area": area,
                                              "reason": "floor"})
                area2 = f"Dungeon {run}-2"
                self.assertEqual(sent[1][1]["area"], area2)
                self.assertEqual([r["num"] for r in sent[1][1]["rooms"] if r["visited"]],
                                 [f2["entry"]])

                # Out to the hall: the floor's map ends ("left"); RETURN
                # brings back the same floor and what was revealed on it.
                mark = len(messages(mort))
                staff.must(f"transfer zdmmort {HALL}", "")
                mort.sync("look")
                ends = since(mort, mark, "Dungeon.End")
                self.assertEqual([d["reason"] for _, d in ends], ["left"])
                self.assertEqual(ends[0][1]["area"], area2)
                mark = len(messages(mort))
                mort.must("dungeon return", "back down")
                back = since(mort, mark, "Dungeon.Map")
                self.assertEqual(back[-1][1]["area"], area2)

                # The run closed by staff: "ended".
                mark = len(messages(mort))
                staff.must(f"dungeon close {run}", "closed")
                mort.sync("look")
                self.assertEqual(room_of(staff, "Zdmmort"), HALL)
                ends = since(mort, mark, "Dungeon.End")
                self.assertEqual([(d["area"], d["reason"]) for _, d in ends], [(area2, "ended")])

                # A client that never asked: GMCP but no Dungeon messages; one
                # without GMCP: no GMCP at all.
                staff.must("dungeon start test 12", "Mind the stairs")
                test_run = run_of(staff)
                entry = floor_of(staff.must(f"dungeon stat {test_run}", "Run #"), 1)["entry"]
                mark = len(messages(bare))
                bare.sync(f"goto {entry}")
                bare.sync("look")
                self.assertEqual(room_of(staff, "Zdmbare"), entry)
                got = since(bare, mark)
                self.assertTrue(any(p == "Room.Info" and d.get("num") == entry for p, d in got))
                self.assertFalse([p for p, _ in got if p.startswith("Dungeon.")], got)
                # Its place on the map, though, and its floor's own area: another
                # mapper stacked each run on the last (map audit, Dec 3).
                placed = [d for p, d in got if p == "Room.Info" and d.get("num") == entry]
                self.assertEqual(placed[-1]["area"], f"Dungeon {test_run}-1", placed)
                self.assertEqual(placed[-1]["map"]["area"], f"Dungeon {test_run}-1", placed)
                self.assertEqual(staff.subnegotiations(TELOPT_GMCP), [],
                                 "no GMCP to a client that never negotiated it")
                staff.must("dungeon close", "closed")



MAP = 39804
CARRIED = re.compile(r"a tattered dungeon map\s+\[\s*%d\] carried by (.+?)\. Room \[\s*(\d+)\]" % MAP)


def maps_where(staff) -> list[str]:
    said = staff.sync(f"owhere {MAP}")
    return [line for line in said.splitlines() if "tattered dungeon map" in line]


class MapItemSourceTests(unittest.TestCase):
    def test_the_template_and_hooks(self) -> None:
        are = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        block = are.split("#%d\n" % MAP, 1)[1].split("\n#", 1)[0]
        self.assertIn("a tattered dungeon map~", block)
        self.assertIn("\n28 0 AO\n", block, "an ITEM_MAP one takes and holds")
        self.assertIn("\n0 0 0 0 0\n", block, "value[0] 0: save.c never writes it")
        dungeon = src("dungeon.c")
        strip = dungeon.split("static void dungeon_strip_keys(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("dungeon_map_item_strip( obj )", strip)
        self.assertIn("dungeon_map_item_place( run->id, run->seed", dungeon)
        death = dungeon.split("void dungeon_death(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("dungeon_map_item_strip_char( victim )", death)
        self.assertIn("dungeon_map_item_found( victim, receiver )", death)
        self.assertIn("dungeon_map_item_is( obj )", src("dungeon_loot.c"))
        look = src("hyrule.c").split("bool hyrule_look_tool(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("dungeon_map_item_look( ch, argument )", look)
        help_text = are.split("0 DUNGEON DUNGEONS~", 1)[1].split("\n~\n", 1)[0]
        self.assertIn("tattered dungeon map", help_text)


@unittest.skipIf(SKIP is not None, SKIP or "")
class MapItemLiveTests(unittest.TestCase):
    """The tattered dungeon map: one carrier on floor 1 by the seed, found
    for its killer, the floor whole while held (GMCP and LOOK MAP), as
    walked when put away, each new floor whole, and crumbling on LEAVE, a
    collapse and QUIT, gone at login."""

    def test_the_tattered_map(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdtstaff", Levl=70, Room=HALL)
            make(mud, "Zdtmort", Levl=12, Room=HALL, Wimpy=0)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                mort.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
                gmcp_send(mort, "Core.Supports.Set", SUPPORTS)
                login(staff, "Zdtstaff", PW)
                login(mort, "Zdtmort", PW)
                staff.must("dungeon on", "OPEN")

                # The seed chooses the carrier: one, on floor 1, the same twice.
                carriers = []
                for _ in range(2):
                    staff.must("dungeon seed 777", "seed 777")
                    staff.must("dungeon start test 12", "Mind the stairs")
                    found = maps_where(staff)
                    self.assertEqual(len(found), 1, found)
                    m = CARRIED.search(found[0])
                    self.assertTrue(m, found)
                    carriers.append(int(m.group(2)))
                    staff.must("dungeon close", "closed")
                self.assertEqual(carriers[0], carriers[1])
                self.assertEqual(maps_where(staff), [], "a closed run takes its map")

                # The mortal's run; the carrier's killer finds it.
                staff.must("dungeon seed 778", "seed 778")
                mort.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                f1 = floor_of(staff.must(f"dungeon stat {run}", "Run #"), 1)
                lo = f1["entry"] - (f1["entry"] - LO) % 30
                floor1 = set(range(lo, lo + f1["rooms"]))
                m = CARRIED.search(maps_where(staff)[0])
                self.assertTrue(m)
                there = int(m.group(2))
                self.assertIn(there, floor1)
                staff.must("set char zdtmort hp 30000", "Hit Points on")
                staff.must("restore zdtmort", "restored.")
                staff.must("set char zdtmort hitroll 100", "hitroll set to 100")
                staff.must("set char zdtmort damroll 50", "damroll set to 50")
                staff.must("set skill zdtmort 'hand to hand' 100", "100")
                staff.sync(f"goto {there}")
                for n in range(1, 7):
                    staff.sync(f"set char {n}.foe hp 1")
                    staff.sync(f"restore {n}.foe")
                staff.must(f"transfer zdtmort {there}", "")
                staff.sync(f"goto {HALL}")
                mark = len(mort.transcript)
                mort.heard(mark)
                for _ in range(8):
                    left = maps_where(staff)
                    if left and "carried by" in left[0]:
                        mark = len(mort.transcript)
                        mort.sync("kill foe")
                        for _ in range(20):
                            if "is DEAD" in mort.heard(mark):
                                break
                            advance(staff, rounds=1)
                    else:
                        break
                said = mort.heard(0)
                self.assertIn("Found for you: a tattered dungeon map.", said)
                # Autoloot may have taken it already; else GET it from its corpse.
                for n in range(1, 8):
                    if "carried by Zdtmort" in "".join(maps_where(staff)):
                        break
                    mort.sync(f"get map {n}.corpse")
                self.assertIn("carried by Zdtmort", "".join(maps_where(staff)))

                # Held: the floor whole, over GMCP and in LOOK MAP.
                mark = len(messages(mort))
                mort.must("hold map", "tattered dungeon map")
                mort.sync("look")
                whole = since(mort, mark, "Dungeon.Map")
                self.assertTrue(whole, since(mort, mark))
                floor = whole[-1][1]
                self.assertTrue(floor["whole"])
                self.assertEqual({r["num"] for r in floor["rooms"]}, floor1)
                stair = next(r for r in floor["rooms"] if r["num"] == f1["stairs"])
                self.assertEqual(stair["kind"], "stairs")
                self.assertTrue(all("exits" in r for r in floor["rooms"]))
                sketch = mort.sync("look map")
                self.assertIn("A tattered map of floor 1 of 4", sketch)
                self.assertIn("[@]", sketch)
                self.assertIn("[v]", sketch)
                self.assertIn("[E]", sketch)
                self.assertTrue(all(len(line) <= 80 for line in sketch.splitlines()), sketch)
                self.assertIn("A tattered map of floor 1", mort.sync("read map"))
                mort.must("screenreader on", "")
                spoken = mort.sync("look map")
                self.assertIn("The stair down:", spoken)
                self.assertNotIn("[@]", spoken)
                mort.must("screenreader off", "")

                # Put away: the floor as walked again.
                mark = len(messages(mort))
                mort.must("remove map", "tattered dungeon map")
                mort.sync("look")
                walked = since(mort, mark, "Dungeon.Map")[-1][1]
                self.assertFalse(walked["whole"])
                self.assertEqual({r["num"] for r in walked["rooms"] if r["visited"]},
                                 {f1["entry"], there})
                self.assertTrue(all(r["kind"] in SPECIAL for r in walked["rooms"]
                                    if not r["visited"]))

                # Held down the stair: floor 2 whole on arrival.
                mort.must("hold map", "tattered dungeon map")
                staff.sync(f"goto {f1['entry']}")
                staff.must("dungeon clear all", "slain")
                staff.sync(f"goto {HALL}")
                staff.must(f"transfer zdtmort {f1['stairs']}", "")
                mort.sync("look")
                mark = len(messages(mort))
                mort.sync("down")
                f2 = floor_of(staff.must(f"dungeon stat {run}", "Run #"), 2)
                arrival = since(mort, mark, "Dungeon.Map")[-1][1]
                self.assertEqual(arrival["floor"], 2)
                self.assertTrue(arrival["whole"])
                self.assertEqual(len(arrival["rooms"]), f2["rooms"])

                # LEAVE: it crumbles; nothing of it is left anywhere.
                said = mort.must("dungeon leave", "warden's hall")
                self.assertIn("crumbles to dust", said)
                self.assertNotIn("tattered", mort.sync("inventory"))
                self.assertEqual(maps_where(staff), [])

                # A collapse: a map in hand crumbles with the run (staff's own
                # test run: the mortal's wait is not refunded after a LEAVE).
                staff.must("dungeon start test 12", "Mind the stairs")
                staff.must("load obj %d" % MAP, "tattered dungeon map")
                staff.must("hold map", "tattered dungeon map")
                said = staff.must("dungeon close", "closed")
                self.assertIn("crumbles to dust", said)
                self.assertNotIn("tattered", staff.sync("inventory"))
                self.assertEqual(maps_where(staff), [])

                # QUIT with one: it is never saved, so gone at the next login.
                staff.must("load obj %d" % MAP, "tattered dungeon map")
                staff.must("give map zdtmort", "tattered dungeon map")
                self.assertIn("tattered", mort.sync("inventory"))
                mort.sync("save")
                mort.send("quit")
                self.assertTrue(mort.wait_closed(30))
            with mud.connect(timeout=120) as mort:
                login(mort, "Zdtmort", PW)
                self.assertNotIn("tattered", mort.sync("inventory"))


if __name__ == "__main__":
    unittest.main()
