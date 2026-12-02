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

from live_mud import (IAC, DO, SB, SE, TELOPT_GMCP, LiveMud, create_character, login,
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
        """Screen readers unaffected: dungeon_map.c sends GMCP only."""
        text = src("dungeon_map.c")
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
            make(mud, "Zdmmort", Levl=12, Room=HALL)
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
                        self.assertNotIn("exits", r)
                entry = visited[0]
                self.assertTrue(set(entry["exits"]) <= set(COMPASS), entry)
                # Room.Info places the room stood in on the same square.
                info = [d for p, d in since(mort, mark, "Room.Info") if d.get("num") == f1["entry"]]
                self.assertEqual(info[-1]["map"], {"area": area, "x": entry["x"],
                                                  "y": entry["y"], "z": 0})
                self.assertNotEqual(info[-1]["area"], area, "Room.Info's area stays the game's")

                # Staff clear the trash (the guardian stays) so the walk is quiet.
                staff.sync(f"goto {f1['entry']}")
                staff.must("dungeon clear", "slain")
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

                # A client that never asked: GMCP but no Dungeon messages and
                # no map square in Room.Info; one without GMCP: no GMCP at all.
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
                self.assertFalse([d for p, d in got if p == "Room.Info" and "map" in d])
                self.assertEqual(staff.subnegotiations(TELOPT_GMCP), [],
                                 "no GMCP to a client that never negotiated it")
                staff.must("dungeon close", "closed")


if __name__ == "__main__":
    unittest.main()
