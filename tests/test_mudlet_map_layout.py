"""The Mudlet atlas is laid out so each map reads cleanly.

Owner, 2026-11-12, from a Mudlet 5.1.1 screenshot: "the way the layers look
on the map in mudlet is disorienting", then "it's the map everywhere.
dresden is a mess" and "why do i see every box that seems to overlap with it
all". Three things made it so, each held here:

* The generator squeezed a room whose square was taken onto the nearest
  free one, which bent every exit around it, and packed cities into solid
  blocks where neighbouring squares were not neighbouring rooms. It now
  opens the level instead (scripts/build_mudlet_package.py, layout_area),
  so exits keep their direction; this module holds the share of exits drawn
  straight, world-wide and for Dresden.
* Mudlet 5 draws the rooms of the level above and below the one shown,
  faintly, in the same area. The package turns that off
  (setConfig "showUpperLowerLevels"), played in tests/mudlet_fog_spec.lua.
* Hyrule's dungeons were drawn in the overworld's area: a plan ten levels
  under it, and rooms walked into one step from the room walked from. Each
  dungeon is now a map area of its own, on its floor plan, from the game
  (hyrule_map_place in src/hyrule.c, Room.Info's "map").
"""
from __future__ import annotations

import collections
import importlib.util
import json
import re
import unittest
from pathlib import Path
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "build_mudlet_package", ROOT / "scripts" / "build_mudlet_package.py")
assert SPEC is not None and SPEC.loader is not None
BUILDER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(BUILDER)

DIRECTIONS = {name: index for index, name in enumerate(BUILDER.DIRECTION_NAMES)}
MANIFEST = json.loads((ROOT / "data" / "hyrule_first_quest.json").read_text(encoding="utf-8"))


def atlas():
    root = ElementTree.fromstring((ROOT / "mudlet" / "toc-world-map.xml").read_bytes())
    names = {area.attrib["id"]: area.attrib["name"] for area in root.find("areas")}
    rooms = {}
    for room in root.find("rooms"):
        coord = room.find("coord")
        rooms[int(room.attrib["id"])] = (
            room.attrib["area"],
            (int(coord.attrib["x"]), int(coord.attrib["y"]), int(coord.attrib["z"])),
            [(DIRECTIONS[e.attrib["direction"]], int(e.attrib["target"]))
             for e in room.findall("exit")])
    return names, rooms


def straight_share(rooms, area=None):
    drawn = straight = 0
    for _vnum, (where, at, exits) in rooms.items():
        if area is not None and where != area:
            continue
        for direction, target in exits:
            if rooms[target][0] != where:
                continue        # an area exit: Mudlet draws a stub arrow
            drawn += 1
            straight += BUILDER.exit_drawn_straight(at, rooms[target][1], direction)
    return straight / drawn, drawn


class AtlasLayoutTests(unittest.TestCase):
    def test_no_two_rooms_of_an_area_share_a_square(self) -> None:
        _names, rooms = atlas()
        squares = collections.defaultdict(list)
        for vnum, (area, at, _exits) in rooms.items():
            squares[(area, at)].append(vnum)
        stacked = {key: vnums for key, vnums in squares.items() if len(vnums) > 1}
        self.assertEqual(stacked, {})

    def test_exits_are_drawn_in_their_own_direction(self) -> None:
        """95% world-wide and 91% in Dresden on 2026-11-12, against
        89% and 73% before; the floor leaves room for new rooms."""
        names, rooms = atlas()
        share, drawn = straight_share(rooms)
        self.assertGreater(drawn, 15000)
        self.assertGreaterEqual(share, 0.94, f"{share:.3f} of {drawn} exits drawn straight")
        dresden = next(key for key, name in names.items() if "City of Dresden" in name)
        share, drawn = straight_share(rooms, dresden)
        self.assertGreaterEqual(share, 0.88, f"Dresden: {share:.3f} of {drawn}")

    def test_dresden_hub_and_mud_school_are_compact(self) -> None:
        """2026-12-09 (layout 4): Dresden splits its 8 enclosed complexes into
        sub-areas so City of Dresden is 100% straight with Oak Tree Square a
        1-step 3x3 hub; Mud School splits out the upstairs arena; Hyrule
        Overworld uses its canonical 16x8 Zelda grid with caves on floor -1."""
        names, rooms = atlas()
        oak = rooms[2401][1]
        for target in (2402, 2403, 2404, 2405):
            dest = rooms[target][1]
            self.assertEqual(dest[2], oak[2])
            dist = max(abs(dest[0] - oak[0]), abs(dest[1] - oak[1]))
            self.assertEqual(
                dist, 1, f"Dresden 2401 -> {target} stretched to {dist} squares")
        dresden_id = next(key for key, name in names.items() if "City of Dresden" in name)
        d_share, _ = straight_share(rooms, dresden_id)
        # Layout 11 (2026-12-11) trades a few bends for one square per step.
        self.assertGreaterEqual(d_share, 0.94, f"City of Dresden should be >=94% straight, got {d_share:.3f}")
        for sub in ("Dresden: Temple of Devota", "Dresden: University of Magic",
                    "Dresden: Citadel of War", "Dresden: Thieves' Guild",
                    "Dresden: Temple of Breas", "Dresden: Morgue",
                    "Dresden: Palm of the Creator", "Dresden: River of Wonders",
                    "Mud School: Upper Arena", "Hyrule: Lost Woods & Hills"):
            self.assertIn(sub, names.values())
        school_z0 = [at for area, at, _ in rooms.values() if area == "1" and at[2] == 0]
        width = max(p[0] for p in school_z0) - min(p[0] for p in school_z0) + 1
        self.assertLessEqual(width, 16, f"Mud School z=0 sprawled to width {width}")
        hyrule_id = next(key for key, name in names.items() if name == "Killum Hyrule")
        hy_z0 = [at for area, at, _ in rooms.values() if area == hyrule_id and at[2] == 0]
        self.assertEqual(len(hy_z0), 128, "Hyrule floor 0 should hold the 128 overworld screens")
        self.assertEqual(max(p[0] for p in hy_z0) - min(p[0] for p in hy_z0) + 1, 16)
        self.assertEqual(max(p[1] for p in hy_z0) - min(p[1] for p in hy_z0) + 1, 8)
        hy_bends = [
            (v, d, t)
            for v, (where, at, exits) in rooms.items()
            if where == hyrule_id
            for d, t in exits
            if t != v and rooms[t][0] == hyrule_id
            and not BUILDER.exit_drawn_straight(at, rooms[t][1], d)
        ]
        self.assertEqual(hy_bends, [], f"Hyrule Overworld should have 0 non-self-loop bends: {hy_bends}")
        self.assertEqual(rooms[30694][1][2], 1, "Simmering Herb Cellar (up from 30220) should sit on floor +1")

    def test_layout5_world_areas_are_clean_and_unbent(self) -> None:
        """2026-12-10 (layout 5): vertical-collision placement stays on the
        exact target floor, and the remaining tangled cities/dungeons split
        their enclosed halls, palaces, yards, mazes, and mob chutes into
        sub-areas."""
        names, rooms = atlas()
        share, drawn = straight_share(rooms)
        self.assertGreater(drawn, 15000)
        self.assertGreaterEqual(share, 0.955, f"World straight share {share:.4f} < 0.955")

        def area_id(substr: str) -> str:
            return next(key for key, name in names.items() if substr in name)

        def stretch_counts(aid: str):
            l3 = l5 = vb = 0
            for _v, (where, at, exits) in rooms.items():
                if where != aid:
                    continue
                for direction, target in exits:
                    if rooms[target][0] != where:
                        continue
                    dest = rooms[target][1]
                    if direction in BUILDER.UP_DOWN:
                        if not BUILDER.exit_drawn_straight(at, dest, direction):
                            vb += 1
                    elif BUILDER.exit_drawn_straight(at, dest, direction):
                        dist = max(abs(dest[0] - at[0]), abs(dest[1] - at[1]))
                        if dist >= 3:
                            l3 += 1
                        if dist >= 5:
                            l5 += 1
            return l3, l5, vb

        def non_self_bends(aid: str):
            return [
                (v, d, t)
                for v, (where, at, exits) in rooms.items()
                if where == aid
                for d, t in exits
                if t != v and rooms[t][0] == aid and not BUILDER.exit_drawn_straight(at, rooms[t][1], d)
            ]

        # New Thalos: city proper has 0 stretches >= 3; palace/river/underground 100% straight.
        nt_id = area_id("New Thalos")
        nt_l3, nt_l5, _ = stretch_counts(nt_id)
        self.assertEqual((nt_l3, nt_l5), (0, 0), "New Thalos city streets should have no stretched exits")
        for sub in ("New Thalos: Sultan's Palace", "New Thalos: Ishtar River & Sea", "New Thalos: Underground"):
            self.assertEqual(non_self_bends(area_id(sub)), [], f"{sub} should have 0 bends")

        # The Prison: 0 stretches >= 5 in main, Exercise Yard 100% straight & 0 stretches.
        prison_id = area_id("The Prison")
        _, p_l5, _ = stretch_counts(prison_id)
        self.assertEqual(p_l5, 0)
        yard_id = area_id("The Prison: Exercise Yard")
        self.assertEqual(non_self_bends(yard_id), [])
        self.assertEqual(stretch_counts(yard_id), (0, 0, 0))

        # Strange Campus & Kerofk: Mob Chutes isolated; city streets crisp.
        sc_id = area_id("Strange Campus")
        sc_share, _ = straight_share(rooms, sc_id)
        self.assertGreaterEqual(sc_share, 0.97)
        self.assertEqual(stretch_counts(sc_id)[:2], (0, 0))
        self.assertNotEqual(rooms[15190][0], sc_id)

        kf_id = area_id("Kerofk")
        kf_share, _ = straight_share(rooms, kf_id)
        self.assertGreaterEqual(kf_share, 0.92)
        self.assertNotEqual(rooms[8750][0], kf_id)
        self.assertNotEqual(rooms[8768][0], kf_id)

        # Moria: 0 vertical bends and 0 stretches >= 5 in both upper and deep levels.
        moria_id = area_id("Alfa    Moria")
        deep_id = area_id("Moria: Deep Caves")
        self.assertEqual(stretch_counts(moria_id)[1:], (0, 0))
        self.assertEqual(stretch_counts(deep_id)[1:], (0, 0))

        # Sea of Serenity, Werith's Wayhouse, Temple of Breas, and Midgaard wings: 0 bends.
        for label in (
            "Eclipse Sea of Serenity",
            "CAW/SC  Werith's Wayhouse",
            "Werith's Wayhouse: Interior",
            "Dresden: Temple of Breas",
            "Ruins of Midgaard: Outer Forest",
            "Ruins of Midgaard: South Concourse",
            "Ruins of Midgaard: Midgaard Park",
            "Ruins of Midgaard: Temple of Mota",
            "Ruins of Midgaard: Midgaard River",
        ):
            self.assertEqual(non_self_bends(area_id(label)), [], f"{label} should have 0 bends")

        # The Land of Oz: Haunted Forest split + loop straightening makes main Oz 0 bends, 0 L>=5.
        oz_id = area_id("The Land of Oz")
        self.assertEqual(non_self_bends(oz_id), [])
        self.assertEqual(stretch_counts(oz_id)[1:], (0, 0))
        self.assertIn("Land of Oz: Haunted Forest", names.values())

    def test_layout6_straightened_loops_and_subareas(self) -> None:
        """2026-12-10 (layout 6): transactional block-shift straightening
        (_straighten_bends) snaps unequal-length rectangular loops straight
        world-wide, and 11 more interior mansions/halls/mazes split cleanly."""
        names, rooms = atlas()
        share, drawn = straight_share(rooms)
        self.assertGreater(drawn, 15000)
        self.assertGreaterEqual(share, 0.96, f"World straight share {share:.4f} < 0.96")

        def area_id(substr: str) -> str:
            return next(key for key, name in names.items() if substr in name)

        def planar_bends(aid: str):
            return [
                (v, d, t)
                for v, (where, at, exits) in rooms.items()
                if where == aid
                for d, t in exits
                if t != v and d not in BUILDER.UP_DOWN and rooms[t][0] == aid
                and not BUILDER.exit_drawn_straight(at, rooms[t][1], d)
            ]

        def l5_stretches(aid: str) -> int:
            count = 0
            for v, (where, at, exits) in rooms.items():
                if where != aid:
                    continue
                for d, t in exits:
                    if t != v and d not in BUILDER.UP_DOWN and rooms[t][0] == aid:
                        dest = rooms[t][1]
                        if BUILDER.exit_drawn_straight(at, dest, d):
                            if max(abs(dest[0] - at[0]), abs(dest[1] - at[1])) >= 5:
                                count += 1
            return count

        for label in (
            "Copper  Plains of the North",
            "Drakk   Ruins of Midgaard",
            "Moria: Deep Caves",
            "Alfa    Ofcol",
            "Generic Old Marsh",
            "Dazed   The Dark Forest",
            "Alfa    Holy Grove",
            "Holy Grove: Mansion",
            "DAWS    Dylan's Area",
            "Dylan's Area: Mansion",
            "Dresden: Citadel of War",
            "Kahn    Old Thalos",
            "Drkside Thalos",
            "Haze    Battleground",
            "Battleground: Arena",
        ):
            aid = area_id(label)
            self.assertEqual(planar_bends(aid), [], f"{label} should have 0 planar bends")
            self.assertEqual(l5_stretches(aid), 0, f"{label} should have 0 stretches >= 5")

        for sub in (
            "Rome: The Aqueduct",
            "Dwarven Catacombs: Secret Bypass",
            "Dresden: University Library Stacks",
            "Dresden: Citadel Lost Passages",
            "Battleground: Path of Questions",
            "Old Thalos: City Hall",
            "Old Thalos: The Void",
            "Thalos: City Hall",
        ):
            self.assertIn(sub, names.values())
        self.assertLessEqual(len(planar_bends(area_id("Onivel  Rome"))), 4)  # layout 11 trades bends for compactness
        self.assertLessEqual(len(planar_bends(area_id("Dwarven Catacombs"))), 4)  # layout 11 trades bends for compactness
        self.assertLessEqual(len(planar_bends(area_id("Dresden: University of Magic"))), 3)

        # Layout 8: Hatchet Mud School and City of Dresden have no disconnected
        # floating train platforms or holding rooms tucked below the main map.
        self.assertIn("Mud School: Newbie Train Stops", names.values())
        self.assertIn("Dresden: Holding Rooms", names.values())
        for label, seed in (("Hatchet Mud School", 3700), ("City of Dresden", 2401)):
            aid = area_id(label)
            members = {v for v, (where, _at, _ex) in rooms.items() if where == aid}
            adj = collections.defaultdict(set)
            for v in members:
                for _d, t in rooms[v][2]:
                    if t in members:
                        adj[v].add(t)
                        adj[t].add(v)
            seen = {seed}
            stack = [seed]
            while stack:
                u = stack.pop()
                for w in adj[u]:
                    if w not in seen:
                        seen.add(w)
                        stack.append(w)
            self.assertEqual(seen, members, f"{label} still has disconnected islands: {sorted(members - seen)}")

        # Tiny disconnected builder/storage/secret satellites stay off floor 0.
        for satellite in (799, 5577, 5700, 5732, 8999, 9188, 20189):
            self.assertLess(
                rooms[satellite][1][2], 0,
                f"Disconnected satellite room {satellite} should sit below floor 0",
            )

        # Layout 9: The Void, The Jail, and Limbo are solitary on their own floors,
        # and the Dresden rooms stored in limbo.are live in Dresden proper.
        self.assertIn("The Void", names.values())
        self.assertIn("The Jail", names.values())
        self.assertIn("Dresden: Mayor's Office", names.values())
        void_id = next(key for key, name in names.items() if name == "The Void")
        void_rooms = [v for v, (where, _at, _ex) in rooms.items() if where == void_id]
        self.assertEqual(void_rooms, [1])
        self.assertEqual(rooms[1][1], (0, 0, 0))
        jail_id = area_id("The Jail")
        jail_zs = [rooms[v][1][2] for v in (3, 5, 6, 7)]
        self.assertEqual(len(set(jail_zs)), 4, "Each Jail cell should have its own solitary floor")
        self.assertTrue(all(rooms[v][0] == jail_id for v in (3, 5, 6, 7)))
        limbo_id = area_id("Diku    Limbo")
        self.assertEqual(rooms[2][0], limbo_id)
        self.assertNotEqual(rooms[2][1][2], rooms[9][1][2])
        dresden_id = area_id("City of Dresden")
        self.assertEqual(rooms[4][0], dresden_id, "First National Bank of Dresden should be in City of Dresden")
        self.assertEqual(rooms[2562][0], dresden_id, "Exotic Pet Shop should be in City of Dresden")
        self.assertEqual(rooms[8][0], area_id("Dresden: Temple of Devota"), "Oracle's Sanctum should be in Temple of Devota")

    def test_the_atlas_draws_rooms_where_the_marauders_map_does(self) -> None:
        """Layout 11 (owner, 2026-12-11: "fix the mudlet to look more like the
        map"): from any room, the rooms the Marauder's Map walk (N/E/S/W, three
        steps, first come first placed) draws mostly sit at the same offsets
        in the atlas. 0.875 world-wide and 0.72 in City of Dresden before."""
        names, rooms = atlas()
        step = {0: (0, 1), 1: (1, 0), 2: (0, -1), 3: (-1, 0)}

        def agreement(area=None):
            agree = total = 0
            for start, (where, at, _exits) in rooms.items():
                if area is not None and where != area:
                    continue
                offset = {start: (0, 0)}
                seen = {(0, 0)}
                queue = collections.deque([(start, 0)])
                while queue:
                    vnum, depth = queue.popleft()
                    if depth >= 3:
                        continue
                    for direction, target in rooms[vnum][2]:
                        if direction not in step or target in offset or rooms[target][0] != where:
                            continue
                        square = (offset[vnum][0] + step[direction][0],
                                  offset[vnum][1] + step[direction][1])
                        if square in seen:
                            continue
                        seen.add(square)
                        offset[target] = square
                        queue.append((target, depth + 1))
                for vnum, (x, y) in offset.items():
                    if vnum != start:
                        total += 1
                        there = rooms[vnum][1]
                        agree += (there[0] - at[0], there[1] - at[1], there[2] - at[2]) == (x, y, 0)
            return agree / total

        self.assertGreaterEqual(agreement(), 0.89)
        dresden = next(key for key, name in names.items() if "City of Dresden" in name)
        self.assertGreaterEqual(agreement(dresden), 0.80)

    def test_bridge_rooms_are_drawn_in_the_area_they_lead_into(self) -> None:
        """Layout 12 (owner, 2026-12-11): Continental Drift's connectors and
        the Newbie Train's platforms were 50-odd one-room islands. Each chain
        now sits in the area it leads into, beside the room it opens on."""
        names, rooms = atlas()
        school = next(key for key, name in names.items() if name.endswith("Mud School"))
        self.assertEqual(rooms[17][0], school, "room 17 leads east into Mud School 3700")
        self.assertEqual(rooms[17][1][:2], (rooms[3700][1][0] - 1, rooms[3700][1][1]))
        self.assertEqual(rooms[17][1][2], rooms[3700][1][2])
        mob_factory = next(key for key, name in names.items() if "Mob Factory" in name)
        self.assertEqual(rooms[3774][0], mob_factory)
        drift = next(key for key, name in names.items() if "Continental Drift" in name)
        self.assertLessEqual(sum(1 for area, _at, _e in rooms.values() if area == drift), 2)
        for vnum in (10, 11, 12, 13, 14):        # one chain, one area
            self.assertEqual(rooms[vnum][0], rooms[10][0])

    def test_the_straight_rule_is_mudlets(self) -> None:
        """A planar exit is a line to wherever its room is; up and down are
        a mark in the room and no line (TMapPainter.cpp)."""
        ok = BUILDER.exit_drawn_straight
        self.assertTrue(ok((0, 0, 0), (0, 1, 0), 0))
        self.assertTrue(ok((0, 0, 0), (0, 4, 0), 0), "a stretched exit is still straight")
        self.assertFalse(ok((0, 0, 0), (1, 1, 0), 0))
        self.assertFalse(ok((0, 0, 0), (0, 1, 1), 0), "a line to another level is not")
        self.assertTrue(ok((0, 0, 0), (2, 2, 0), 6))
        self.assertFalse(ok((0, 0, 0), (2, 1, 0), 6))
        self.assertTrue(ok((0, 0, 0), (5, -3, 1), 4), "up needs only the level above")
        self.assertFalse(ok((0, 0, 0), (0, 0, 2), 4))

    def test_the_build_refuses_a_stacked_square(self) -> None:
        source = (ROOT / "scripts" / "build_mudlet_package.py").read_text(encoding="utf-8")
        build = source.split("def build_map_bytes()", 1)[1]
        self.assertIn("share {laid[vnum]}", build)

    def test_the_layout_is_deterministic(self) -> None:
        rooms, areas = BUILDER.load_world_rooms()
        _area_id, _title, members = next(a for a in areas if "Dresden" in a[1])
        subset = {vnum: rooms[vnum] for vnum in members}
        self.assertEqual(BUILDER.layout_area(subset), BUILDER.layout_area(dict(subset)))


class HyruleDungeonAreaTests(unittest.TestCase):
    def test_every_dungeon_is_a_map_area_of_its_own(self) -> None:
        hyrule = (ROOT / "src" / "hyrule.c").read_text(encoding="latin-1")
        table = hyrule.split("hyrule_map_area_names[10] =", 1)[1].split("};", 1)[0]
        names = re.findall(r'"([^"]*)"', table)[1:]
        self.assertEqual(len(names), 9)
        self.assertEqual(len(set(names)), 9)
        overworld = {name for name in atlas()[0].values() if "Hyrule" in name}
        for level, (name, dungeon) in enumerate(zip(names, MANIFEST["dungeons"]), start=1):
            with self.subTest(level=level):
                self.assertEqual(name, f"Hyrule: Level {level} ({dungeon['title']})")
                self.assertNotIn(name, overworld)

    def test_room_info_and_the_plan_name_the_dungeon_area(self) -> None:
        gmcp = (ROOT / "src" / "gmcp.c").read_text(encoding="latin-1")
        room = gmcp.split("void gmcp_send_room(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("hyrule_map_place( room, &level, &x, &y, &z )", room)
        self.assertIn('",\\"map\\":{\\"area\\":"', room.replace(" ", ""))
        plan = gmcp.split("void gmcp_send_map_room(", 1)[1].split("\n}\n", 1)[0]
        self.assertIn("hyrule_map_area_name( level )", plan)

    def test_the_package_keeps_the_atlas_area_and_takes_the_dungeons(self) -> None:
        package = (ROOT / "mudlet" / "package" / "TimesOfChaos.xml").read_text(encoding="utf-8")
        ensure = package.split("local function ensureRoom(roomId, info)", 1)[1].split("\nend\n", 1)[0]
        self.assertIn("info.map", ensure)
        self.assertIn("roomAreaId(roomId) <= 0", ensure,
                      "Room.Info's area must not move a room the atlas placed")
        self.assertIn('setConfig, "showUpperLowerLevels"', package)

    def test_layout10_nes_hyrule_and_world_special_colours(self) -> None:
        """2026-12-10 (layout 10): NES First Quest Hyrule overworld biomes and
        world-wide special room colors (hubs, services, flags, thematic zones)
        are baked into toc-world-map.xml and declared in <environments>."""
        root = ElementTree.fromstring(BUILDER.build_map_bytes())
        envs = {int(e.attrib["id"]): e.attrib["name"]
                for e in root.find("environments").findall("environment")}
        for expected_id in range(21, 71):
            self.assertIn(expected_id, envs, f"missing environment {expected_id}")

        room_env = {int(r.attrib["id"]): int(r.attrib["environment"])
                    for r in root.find("rooms").findall("room")}
        # NES First Quest Hyrule Overworld landmarks
        self.assertEqual(room_env[30271], 40, "H5 Eagle's Gate is NES water blue")
        self.assertEqual(room_env[30253], 40, "F4 Isle of the Snake is NES water blue")
        self.assertEqual(room_env[30250], 40, "C4 Still Pond is NES water blue")
        self.assertEqual(room_env[30322], 40, "K8 White Sword Falls is NES water blue")
        self.assertEqual(room_env[30215], 41, "P1 Southeast Coast is NES shore blue")
        self.assertEqual(room_env[30255], 41, "H4 Lake Hylia South Shore is NES shore blue")
        self.assertEqual(room_env[30200], 42, "H1 Start screen is NES meadow green")
        self.assertEqual(room_env[30205], 43, "E1 Grove of the Manji is NES forest green")
        self.assertEqual(room_env[30217], 44, "B2 Lost Woods is deep Lost Woods green")
        self.assertEqual(room_env[30212], 45, "M1 Leever Dunes is NES sand/tan")
        self.assertEqual(room_env[30280], 46, "A6 Old Graveyard is NES graveyard grey")
        self.assertEqual(room_env[30307], 47, "L7 Lost Hills is NES brown foothills")
        self.assertEqual(room_env[30317], 48, "F8 Spectacle Rock is NES Death Mountain")
        self.assertEqual(room_env[30330], 49, "Overworld hint cave is NES cave charcoal")

        # World-wide hubs, town services, flags, and thematic zones
        self.assertEqual(room_env[2401], 21, "Center of Oak Tree Square is Recall Hub")
        self.assertEqual(room_env[3700], 21, "Mud School entrance is Recall Hub")
        self.assertEqual(room_env[4], 23, "Dresden Bank is Bank bronze")
        self.assertEqual(room_env[9621], 23, "New Thalos Bank is Bank bronze")
        self.assertEqual(room_env[2488], 22, "Dresden Bakery is Shop amber")
        self.assertEqual(room_env[2562], 22, "Exotic Pet Shop is Shop amber")
        self.assertEqual(room_env[3718], 22, "Mud School store is Shop amber")
        self.assertEqual(room_env[4208], 24, "Temple of Devota altar is Healer emerald")
        self.assertEqual(room_env[3758], 25, "Mud School Training Room is Trainer indigo")
        self.assertEqual(room_env[3759], 25, "Mud School Guild Room is Trainer indigo")
        self.assertEqual(room_env[2497], 26, "Questmaster's Globe is Quest cyan")
        self.assertEqual(room_env[3], 31, "The Jail cell is Jail rust")


if __name__ == "__main__":
    unittest.main()
