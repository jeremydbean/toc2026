"""The website's area maps (webadmin/area_layout.py).

Owner, Dec 4, 2026: Hyrule's map was "almost worthless, everything is
scattered all over" -- its overworld, nine dungeons and caves share one area
file, and walking the exits from one room piled them up. Hyrule now takes
its known plan (data/hyrule_first_quest.json): the overworld's 16 x 8
screens on their squares, each dungeon its own labelled block, and the
exits between blocks or across the sheet left undrawn. Every other area is
still walked from its first room; no area puts two rooms on one square.
Reads the repository's own area files only.
"""
from __future__ import annotations

import collections
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from webadmin import area_layout  # noqa: E402
from webadmin.area_parser import AreaParser  # noqa: E402

MANIFEST = json.loads((ROOT / "data" / "hyrule_first_quest.json").read_text(encoding="utf-8"))


def area_rooms() -> dict:
    parser = AreaParser(ROOT / "area")
    parser.parse_all(built=False)
    by_file = collections.defaultdict(list)
    for room in parser.rooms.values():
        by_file[room.area_file].append(room)
    return by_file


ROOMS = area_rooms()


class HyruleLayoutTests(unittest.TestCase):
    def setUp(self) -> None:
        self.rooms = ROOMS["hyrule.are"]
        self.layout = area_layout.layout_area("hyrule.are", self.rooms)
        self.at = self.layout["positions"]

    def test_the_overworld_is_its_grid(self) -> None:
        step = area_layout.PLAN_STEP
        for room in MANIFEST["overworld"]["rooms"]:
            column = ord(room["coordinate"][0]) - ord("A")
            row = int(room["coordinate"][1:]) - 1
            self.assertEqual(self.at[room["vnum"]], (column * step, row * step), room["coordinate"])

    def test_each_dungeon_is_a_labelled_block_of_its_own(self) -> None:
        sections = self.layout["sections"]
        texts = [label["text"] for label in self.layout["labels"]]
        self.assertEqual(texts[0], "Overworld")
        overworld_bottom = max(self.at[r["vnum"]][1] for r in MANIFEST["overworld"]["rooms"])
        for dungeon in MANIFEST["dungeons"]:
            with self.subTest(level=dungeon["level"]):
                vnums = [r["vnum"] for r in dungeon["rooms"]]
                self.assertEqual({sections[v] for v in vnums}, {f"level-{dungeon['level']}"})
                self.assertTrue(all(self.at[v][1] > overworld_bottom for v in vnums))
                self.assertTrue(any(t.startswith(f"Level {dungeon['level']}: ") for t in texts), texts)
        # Blocks never share a square, and their bounding boxes do not overlap.
        boxes = {}
        for vnum, section in sections.items():
            x, y = self.at[vnum]
            lo = boxes.get(section, (x, y, x, y))
            boxes[section] = (min(lo[0], x), min(lo[1], y), max(lo[2], x), max(lo[3], y))
        planned = [b for s, b in boxes.items() if s.startswith(("overworld", "level-"))]
        for i, a in enumerate(planned):
            for b in planned[i + 1:]:
                self.assertFalse(a[0] <= b[2] and b[0] <= a[2] and a[1] <= b[3] and b[1] <= a[3], (a, b))

    def test_a_dungeon_door_on_the_overworld_is_not_drawn_across_the_sheet(self) -> None:
        dungeon = MANIFEST["dungeons"][0]
        entrance = dungeon["entrance_vnum"]
        crossing = [(room.vnum, ex.to_room) for room in self.rooms for ex in room.exits
                    if self.layout["sections"].get(room.vnum) == "overworld"
                    and self.layout["sections"].get(ex.to_room) == "level-1"]
        self.assertTrue(crossing, "the overworld has a way into level 1")
        for here, there in crossing:
            self.assertTrue(area_layout.far_exit(self.layout, here, there))
        # A neighbouring screen is drawn.
        a1, b1 = MANIFEST["overworld"]["rooms"][0], MANIFEST["overworld"]["rooms"][1]
        self.assertFalse(area_layout.far_exit(self.layout, a1["vnum"], b1["vnum"]))
        self.assertIn(entrance, self.at)

    def test_every_room_is_placed_once(self) -> None:
        self.assertEqual(set(self.at), {room.vnum for room in self.rooms})
        self.assertEqual(len(set(self.at.values())), len(self.at))

    def test_without_the_plan_it_is_walked_like_any_area(self) -> None:
        layout = area_layout.layout_area("hyrule.are", self.rooms, manifest={})
        self.assertEqual(layout["labels"], [])
        self.assertFalse(layout["planned"])
        self.assertEqual(len(set(layout["positions"].values())), len(self.rooms))


class EveryAreaTests(unittest.TestCase):
    def test_no_area_puts_two_rooms_on_one_square(self) -> None:
        self.assertGreater(len(ROOMS), 50)
        for filename, rooms in sorted(ROOMS.items()):
            with self.subTest(area=filename):
                layout = area_layout.layout_area(filename, rooms)
                self.assertEqual(set(layout["positions"]), {r.vnum for r in rooms})
                self.assertEqual(len(set(layout["positions"].values())), len(rooms))
                if filename != "hyrule.are":
                    self.assertEqual(layout["positions"][rooms[0].vnum], (0, 0))
                    self.assertEqual(layout["labels"], [])


if __name__ == "__main__":
    unittest.main()
