from __future__ import annotations

import importlib.util
import io
import re
import shutil
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path
from xml.etree import ElementTree


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "build_mudlet_package", ROOT / "scripts" / "build_mudlet_package.py"
)
assert SPEC is not None and SPEC.loader is not None
BUILDER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(BUILDER)


class MudletAssetTests(unittest.TestCase):
    @staticmethod
    def package_script() -> str:
        root = ElementTree.fromstring(
            (ROOT / "mudlet" / "package" / "TimesOfChaos.xml").read_bytes()
        )
        return "\n".join(
            node.text or "" for node in root.findall(".//Script/script")
        )

    def test_generated_assets_are_current(self) -> None:
        self.assertEqual(
            (ROOT / "mudlet" / "toc-world-map.xml").read_bytes(),
            BUILDER.build_map_bytes(),
        )
        self.assertEqual(
            (ROOT / "mudlet" / "TimesOfChaos.mpackage").read_bytes(),
            BUILDER.build_package_bytes(),
        )

    def test_the_interface_behaves_against_a_stubbed_mudlet(self) -> None:
        """Drive doSpeedWalk in real Lua, against a stubbed Mudlet.

        Checking the source for the right function names would not
        catch what actually matters: that one arrival sends exactly
        one step, that being pushed off the route stops the walk
        instead of marching the rest of it into a wall, and that a
        shut door is retried once and then given up on. The spec
        lives in tests/mudlet_ui_spec.lua.
        """
        lua = None
        for candidate in ("lua5.4", "lua5.3", "lua", "luajit"):
            lua = shutil.which(candidate)
            if lua is not None:
                break
        if lua is None:
            self.skipTest("no lua interpreter on PATH")

        with tempfile.TemporaryDirectory() as tmp:
            script = Path(tmp) / "package.lua"
            script.write_text(self.package_script(), encoding="utf-8")
            result = subprocess.run(
                [lua, str(ROOT / "tests" / "mudlet_ui_spec.lua"),
                 str(script)],
                capture_output=True, text=True, timeout=120,
            )

        self.assertEqual(result.returncode, 0,
                         result.stdout + result.stderr)
        self.assertIn("ALL PASS", result.stdout)

    def test_the_map_fog_behaves_against_a_fake_mapper(self) -> None:
        """Owner, 2026-11-12: the map shows only the rooms a character
        knows. Map.Known takes the rest off the map and keeps them aside;
        a step, a map learned or a Hyrule plan puts each back where the
        atlas had it, linked both ways. tests/mudlet_fog_spec.lua plays it
        against a fake mapper whose deleteRoom drops the exits into a room,
        as Mudlet's does."""
        lua = None
        for candidate in ("lua5.4", "lua5.3", "lua", "luajit"):
            lua = shutil.which(candidate)
            if lua is not None:
                break
        if lua is None:
            self.skipTest("no lua interpreter on PATH")
        with tempfile.TemporaryDirectory() as tmp:
            script = Path(tmp) / "package.lua"
            script.write_text(self.package_script(), encoding="utf-8")
            result = subprocess.run(
                [lua, str(ROOT / "tests" / "mudlet_fog_spec.lua"), str(script)],
                capture_output=True, text=True, timeout=120,
            )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("ALL PASS", result.stdout)

    def test_the_package_asks_for_and_handles_map_known(self) -> None:
        script = self.package_script()
        self.assertIn('"Hyrule 1","Map 1"]', script)
        install = script.split("function tocMudlet.install()")[1].split("\nend\n")[0]
        self.assertIn('register("gmcp.Map.Known"', install)
        self.assertIn("pcall(tocMudlet.loadFog)", install)
        room_info = script.split("function tocMudlet.onRoomInfo()")[1].split("\nend\n")[0]
        self.assertLess(room_info.index("tocMudlet.unfog(roomId)"),
                        room_info.index("ensureRoom(roomId, info)"))
        map_room = script.split("function tocMudlet.onMapRoom()")[1].split("\nend\n")[0]
        self.assertIn("tocMudlet.unfog(roomId)", map_room)
        download = script.split("function tocMudlet.onDownloadDone(file)")[1].split("\nend\n")[0]
        self.assertIn("tocMudlet.onMapReplaced()", download)

    def test_package_contains_valid_mudlet_xml(self) -> None:
        package = BUILDER.build_package_bytes()
        with zipfile.ZipFile(io.BytesIO(package)) as archive:
            self.assertEqual(
                set(archive.namelist()),
                {"config.lua", "TimesOfChaos.xml", ".mudlet/Icon/toc-icon.png"},
            )
            icon = archive.read(".mudlet/Icon/toc-icon.png")
            config = archive.read("config.lua").decode("utf-8")
            self.assertTrue(all(
                entry.compress_type == zipfile.ZIP_STORED
                for entry in archive.infolist()
            ))
            root = ElementTree.fromstring(archive.read("TimesOfChaos.xml"))
        self.assertEqual(root.tag, "MudletPackage")
        # A script's event list makes Mudlet call a global function named
        # after the script; none exists ("tocMudlet.core"), so every profile
        # load logged "attempt to call a nil value" (Mudlet's reviewers,
        # Dec 7, 2026, fixed in 1.5.24). The script runs install() itself.
        for script in root.iter("Script"):
            events = script.find("eventHandlerList")
            self.assertEqual(
                [e.text for e in events] if events is not None else [], [],
                script.findtext("name"),
            )
        # The package manager's picture: the file config.lua names, a PNG,
        # and the committed one byte for byte.
        self.assertRegex(config, r'(?m)^icon = "toc-icon\.png"$')
        self.assertTrue(icon.startswith(b"\x89PNG\r\n\x1a\n"))
        self.assertEqual(
            icon,
            (ROOT / "mudlet" / "package" / ".mudlet" / "Icon" / "toc-icon.png").read_bytes(),
        )

    def test_package_versions_match_server_advertisement(self) -> None:
        sources = (
            ROOT / "src" / "gmcp.c",
            ROOT / "mudlet" / "package" / "config.lua",
            ROOT / "mudlet" / "package" / "TimesOfChaos.xml",
        )
        patterns = (
            r'TOC_MUDLET_PACKAGE_VERSION\s+"([^"]+)"',
            r'version\s*=\s*"([^"]+)"',
            r'tocMudlet\.version\s*=\s*"([^"]+)"',
        )
        versions = []
        for source, pattern in zip(sources, patterns):
            match = re.search(pattern, source.read_text(encoding="utf-8"))
            self.assertIsNotNone(match, source)
            versions.append(match.group(1))
        self.assertEqual(versions, [versions[0]] * len(versions))

    def test_dynamic_mapper_reconciles_changed_exits(self) -> None:
        script = self.package_script()
        self.assertIn("getRoomExits", script)
        self.assertIn("mapped[LONG_DIRECTION[direction]]", script)
        self.assertIn("pcall(setExit, roomId, -1, direction)", script)
        self.assertIn("pcall(setExitStub, roomId, direction, false)", script)

    @unittest.skipUnless(shutil.which("lua"), "Lua interpreter is not installed")
    def test_mapper_refresh_restores_visibility_but_respects_off(self) -> None:
        script = self.package_script()
        start = script.index("function tocMudlet.nudgeMap()")
        end = script.index("function tocMudlet.refresh()", start)
        harness = r'''
local calls = {}
local function record(name) table.insert(calls, name) end
tocMudlet = {enabled = true, ui = {mapper = {
  show = function() record("show") end,
  reposition = function() record("position") end,
  resize = function() record("resize") end,
  raise = function() record("raise") end,
}}}
updateMap = function() record("update") end
'''
        checks = r'''
tocMudlet.nudgeMap()
assert(table.concat(calls, ",") == "show,position,resize,raise,update")
calls = {}
tocMudlet.enabled = false
tocMudlet.nudgeMap()
assert(#calls == 0, "refresh must not undo tocgui off")
tocMudlet.enabled = true
tocMudlet.ui = {}
tocMudlet.nudgeMap()
assert(#calls == 0, "teardown must be safe")
'''
        result = subprocess.run(["lua", "-"], input=harness + script[start:end] + checks,
                                text=True, capture_output=True, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_one_failing_part_cannot_take_the_interface_down(self) -> None:
        """Reported by the owner: only the top bars and Mudlet's own map
        showed. buildUI stopped at the first part that failed, and install()
        registered the GMCP handlers after it, so nothing past the failure
        was drawn or fed. Each part is guarded now, a failure is printed,
        and the handlers are registered whatever the build did."""
        script = self.package_script()
        build = script.split("function tocMudlet.buildUI()")[1].split(
            "function tocMudlet.teardownUI()")[0]
        for part in ("vitals bars", "sidebar strips", "map",
                     "chat panes and tabs", "exit buttons", "location bar"):
            self.assertIn('guard("%s", function()' % part, build)
        install = script.split("function tocMudlet.install()")[1].split(
            "\nend\n")[0]
        self.assertIn("pcall(tocMudlet.buildUI)", install)
        self.assertLess(install.index("pcall(tocMudlet.buildUI)"),
                        install.index('register("gmcp.Char.Vitals"'))
        # HP, mana, endurance and EXP sit across the top, in one row --
        # the owner's rule: vitals on top, never in the sidebar (x < 0).
        top = build.split('guard("vitals bars", function()')[1].split(
            "  end)\n")[0]
        for gauge in ("hp", "mana", "move", "exp"):
            self.assertIn('{name = "tocMudlet.%s"}, tocMudlet.ui.gauges' % gauge, top)
        self.assertIn('name = "tocMudlet.gauges", x = 8, y = 6', top)
        sidebar = build.split('guard("sidebar background", function()')[1]
        for gauge in ("hp", "mana", "move"):
            self.assertNotIn('"tocMudlet.%s"' % gauge, sidebar)

    def test_routes_load_by_default(self) -> None:
        """Owner, 2026-10-04: routes load by default. The last list
        downloaded is read from disk as the package starts, a fresh one is
        fetched a moment later and again on reconnect if missing, a failed
        download retries, and a WALK typed before the list arrives runs
        when it does."""
        script = self.package_script()
        install = script.split("function tocMudlet.install()")[1].split("\nend\n")[0]
        self.assertIn("pcall(tocMudlet.loadCachedRoutes)", install)
        self.assertLess(install.index("pcall(tocMudlet.loadCachedRoutes)"),
                        install.index("tempTimer(2, function() tocMudlet.fetchRoutes(true) end)"))
        self.assertIn("tocMudlet.walkWaiting = argument", script)
        self.assertIn("if waiting then tocMudlet.walkCommand(waiting) end", script)
        self.assertIn('file:match("toc%-directions%.json$")', script.split(
            "function tocMudlet.onDownloadError(file)", 1)[1][:400])

    @unittest.skipUnless(shutil.which("lua"), "Lua interpreter is not installed")
    def test_package_lua_compiles(self) -> None:
        result = subprocess.run(
            ["lua", "-e", 'assert(load(io.read("*a")))'],
            input=self.package_script(),
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_player_help_covers_mapper_and_clients(self) -> None:
        help_text = (ROOT / "area" / "commands.are").read_text(
            encoding="latin-1"
        )
        for heading in (
            "0 MAP MAPPER AUTOMAP AUTOMAPPER MAPPING~",
            "0 MUDLET TOCGUI~",
            "0 GMCP~",
            "0 WEBCLIENT BROWSERCLIENT BROWSER~",
        ):
            self.assertIn(heading, help_text)
        for detail in (
            "tocgui status",
            "tocgui atlas",
            "Room.Info",
            "Secret exits are not sent",
            "removed or points somewhere new",
            "browser client and plain Telnet do not currently show",
        ):
            self.assertIn(detail, help_text)

    def test_atlas_can_be_pulled_into_an_already_mapped_profile(self) -> None:
        """Mudlet only auto-downloads a map into a profile that has none.

        Every profile that connected before the atlas shipped therefore keeps
        its old partial map forever, which is most of the profiles that exist.
        The package has to offer a way to ask for it.
        """
        script = self.package_script()
        self.assertIn("function tocMudlet.loadAtlas()", script)
        self.assertIn("pcall(loadMap, file)", script)
        self.assertIn("downloadFile(tocMudlet.atlasPath(), url)", script)

        alias = (ROOT / "mudlet" / "package" / "TimesOfChaos.xml").read_text(
            encoding="utf-8"
        )
        regex = re.search(r"<regex>(\^tocgui[^<]*)</regex>", alias).group(1)
        self.assertEqual(
            regex, r"^tocgui(?:\s+(on|off|status|atlas|levels|floor|mapcheck|notes|note|reader)"
                   r"(?:\s+(.+?))?)?\s*$")
        # 1.5.18: TOCGUI NOTE took no sentence and NOTES and READER were
        # never matched, so all three went to the game as unknown words.
        alias_re = re.compile(regex)
        for line, groups in (("tocgui", (None, None)),
                             ("tocgui note the guard here hits hard",
                              ("note", "the guard here hits hard")),
                             ("tocgui notes", ("notes", None)),
                             ("tocgui reader on", ("reader", "on")),
                             ("tocgui floor up", ("floor", "up")),
                             ("tocgui floor down", ("floor", "down")),
                             ("tocgui floor here", ("floor", "here")),
                             ("tocgui floor -1", ("floor", "-1")),
                             ("tocgui atlas confirm", ("atlas", "confirm"))):
            match = alias_re.match(line)
            self.assertIsNotNone(match, line)
            self.assertEqual(match.groups(), groups, line)
        self.assertIsNone(alias_re.match("tocguix"))
        self.assertIn("tocMudlet.command(matches[2], matches[3])", alias)

    def test_the_atlas_is_never_loaded_on_one_word(self) -> None:
        """Owner, 2026-11-12: TOCGUI ATLAS replaces the profile's map, so it
        says so and offers a backup; only CONFIRM (after a backup that
        landed) or FORCE loads it. tests/mudlet_fog_spec.lua plays it."""
        script = self.package_script()
        command = script.split("function tocMudlet.atlasCommand(arg)")[1].split("\nend\n")[0]
        confirm = command.split('arg == "confirm"')[1].split("elseif")[0]
        self.assertLess(confirm.index("tocMudlet.backupMap()"),
                        confirm.index("tocMudlet.loadAtlas()"))
        self.assertIn("if not path then", confirm)
        default = command.rsplit("else", 1)[1]
        self.assertNotIn("loadAtlas", default)
        backup = script.split("function tocMudlet.backupMap()")[1].split("\nend\n")[0]
        self.assertIn("pcall(saveMap, path)", backup)
        self.assertIn("getMudletHomeDir()", backup)

    def test_world_map_covers_every_room_without_overlaps(self) -> None:
        """The shipped atlas is what makes the Mudlet map look deliberate.

        Placing rooms by walking gives overlapping squares wherever the world
        is not a grid, which is most of it. The generator lays each area out
        offline instead, so the contract is: every room present, and no two
        rooms in an area sharing a square.
        """
        root = ElementTree.fromstring(BUILDER.build_map_bytes())
        room_nodes = root.find("rooms").findall("room")
        room_ids = {int(room.attrib["id"]) for room in room_nodes}

        rooms, areas = BUILDER.load_world_rooms()
        self.assertEqual(room_ids, set(rooms), "atlas does not cover every room")
        self.assertGreater(len(room_ids), 7000)

        # ...except death traps, which a player finds for themselves, and
        # no exit on the map leads into one.
        from webadmin.area_parser import (  # noqa: E402
            ROOM_FLAGS, AreaParser, decode_flags)
        parser = AreaParser(ROOT / "area")
        parser.parse_all()
        traps = {vnum for vnum, room in parser.rooms.items()
                 if "deathtrap" in decode_flags(room.room_flags, ROOM_FLAGS)}
        self.assertTrue(traps, "expected the world to have death traps")
        self.assertFalse(traps & room_ids, "a death trap is on the starter map")
        targets = {int(e.attrib["target"]) for room in room_nodes
                   for e in room.findall("exit")}
        self.assertFalse(traps & targets, "an exit on the map leads into a death trap")

        # Mudlet gives each area its own coordinate space, so uniqueness is
        # per area, not global.
        seen = {}
        for room in room_nodes:
            coord = room.find("coord")
            key = (
                room.attrib["area"],
                coord.attrib["x"],
                coord.attrib["y"],
                coord.attrib["z"],
            )
            self.assertNotIn(
                key, seen, f"rooms {seen.get(key)} and {room.attrib['id']} overlap"
            )
            seen[key] = room.attrib["id"]

        for room in room_nodes:
            for room_exit in room.findall("exit"):
                self.assertIn(int(room_exit.attrib["target"]), room_ids)

        declared = {area.attrib["id"] for area in root.find("areas").findall("area")}
        self.assertEqual(declared, {str(area_id) for area_id, _, _ in areas})

    def test_world_map_shows_no_secret_exit(self) -> None:
        """A starter map that drew every hidden door would give them all away.

        302 secret exits were on it until 2026-11-12. Secret is read as the
        game reads it: a "secret..." keyword is lock 4 (load_rooms), and a
        lock-4 door or a 'D' reset in state 4 is what makes EX_SECRET.
        """
        from webadmin.area_parser import AreaParser  # noqa: E402
        parser = AreaParser(ROOT / "area")
        parser.parse_all(built=False)
        secret = BUILDER.secret_exits(parser)
        self.assertGreater(len(secret), 300, "expected the world's secret doors")

        directions = {name: index for index, name in enumerate(BUILDER.DIRECTION_NAMES)}
        root = ElementTree.fromstring(BUILDER.build_map_bytes())
        drawn = {(int(room.attrib["id"]), directions[e.attrib["direction"]])
                 for room in root.find("rooms").findall("room")
                 for e in room.findall("exit")}
        self.assertEqual(drawn & secret, set(), "a secret exit is on the starter map")

        # Both kinds are caught: a keyword the loader forces to lock 4, and
        # a door only its 'D' reset hides.
        by_keyword = {(vnum, e.direction) for vnum, room in parser.rooms.items()
                      for e in room.exits
                      if e.keyword.strip().lower().startswith("secret") and e.locks != 4}
        self.assertTrue(by_keyword and by_keyword <= secret)

    def test_world_map_reads_only_committed_areas(self) -> None:
        """Areas built in game (area/built/) change with every state sync;
        the committed map must never read them, or each sync leaves it
        stale and fails CI."""
        from webadmin import area_parser  # noqa: E402
        calls = []
        original = area_parser.AreaParser.parse_all

        def spy(parser_self, built=True):
            calls.append(built)
            return original(parser_self, built=built)

        area_parser.AreaParser.parse_all = spy
        try:
            BUILDER.load_world_rooms()
        finally:
            area_parser.AreaParser.parse_all = original
        self.assertEqual(calls, [False])

    def test_world_map_area_names_match_what_gmcp_sends(self) -> None:
        """A name mismatch would silently duplicate every area.

        The package looks areas up by name, so if the map says one thing and
        Room.Info says another, Mudlet creates a second area and the prebuilt
        layout is wasted.
        """
        gmcp_source = (ROOT / "src" / "gmcp.c").read_text(encoding="utf-8")
        self.assertIn("gmcp_area_name", gmcp_source)

        def as_gmcp_sends(raw: str) -> str:
            # Mirrors gmcp_area_name(): strip a leading {...} and whitespace.
            name = (raw or "").lstrip()
            if name.startswith("{"):
                brace = name.find("}")
                if brace != -1:
                    name = name[brace + 1:].lstrip()
            return name or "Unknown Area"

        rooms, _areas = BUILDER.load_world_rooms()
        expected = {as_gmcp_sends(room.area_name) for room in rooms.values()}

        root = ElementTree.fromstring(BUILDER.build_map_bytes())
        declared = {area.attrib["name"] for area in root.find("areas").findall("area")}
        self.assertEqual(expected - declared, set())

    def test_mud_school_remains_area_one_and_connected(self) -> None:
        """Mud School keeps area 1 so existing profiles are not reshuffled."""
        root = ElementTree.fromstring(BUILDER.build_map_bytes())
        areas = root.find("areas").findall("area")
        self.assertEqual(areas[0].attrib["id"], "1")
        self.assertIn("Mud School", areas[0].attrib["name"])

        school = {
            int(room.attrib["id"])
            for room in root.find("rooms").findall("room")
            if room.attrib["area"] == "1"
        }
        self.assertTrue(set(BUILDER.STARTER_ROOM_IDS) <= school)

        graph = {room_id: set() for room_id in school}
        for room in root.find("rooms").findall("room"):
            if room.attrib["area"] != "1":
                continue
            source = int(room.attrib["id"])
            for room_exit in room.findall("exit"):
                target = int(room_exit.attrib["target"])
                if target in school:
                    graph[source].add(target)
                    graph[target].add(source)

        visited, pending = set(), [min(BUILDER.STARTER_ROOM_IDS)]
        while pending:
            room_id = pending.pop()
            if room_id in visited:
                continue
            visited.add(room_id)
            pending.extend(graph[room_id] - visited)
        self.assertTrue(set(BUILDER.STARTER_ROOM_IDS) <= visited)


if __name__ == "__main__":
    unittest.main()
