"""Room positions for the website's area maps (no fastapi here, so it can be
tested wherever Python runs).

Most areas are laid out by walking their exits from a first room. Hyrule is
not: its overworld, nine dungeons and caves share one area file and the
walk piled them on each other and scattered the rest (owner, Dec 4, 2026).
Hyrule's plan is known (data/hyrule_first_quest.json, the same manifest the
game and its tests use): the overworld's 16 x 8 screens and each dungeon's
grid. Those rooms take their plan square, every dungeon in a block of its
own under the overworld with a label, and any room the plan does not list
(a cave, a shop, a stairway) is walked out from the planned room it
connects to. An exit between two blocks (a dungeon's door on the
overworld) is marked "far", so the map does not draw it across the sheet.
"""

from __future__ import annotations

import json
import re
from collections import deque
from pathlib import Path
from typing import Any, Dict, Iterable, List, Optional, Tuple

HYRULE_MANIFEST = Path(__file__).resolve().parents[1] / "data" / "hyrule_first_quest.json"
HYRULE_AREA_FILE = "hyrule.are"

# Direction numbers as the area files give them: north, east, south, west,
# up, down.
DIR_OFFSETS = {0: (0, -1), 1: (1, 0), 2: (0, 1), 3: (-1, 0), 4: (0, 0), 5: (0, 0)}
NEAR = [(1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1), (1, -1), (-1, 1)]
# A planned square is two map squares apart, so a cave or stairway the plan
# leaves out has a free square beside the room it opens from.
PLAN_STEP = 2
SECTION_GAP = 4          # map squares between blocks
ROW_WIDTH = 36           # map squares before the dungeon blocks wrap

Position = Tuple[int, int]


def _coordinate(text: str) -> Optional[Position]:
    """"H5" as (column, row) from 0: letter A for the first column."""
    found = re.fullmatch(r"([A-Za-z])(\d+)", text or "")
    if not found:
        return None
    return ord(found.group(1).upper()) - ord("A"), int(found.group(2)) - 1


def _walk(rooms: Dict[int, Any], positions: Dict[int, Position],
          sections: Dict[int, str], seeds: Iterable[int]) -> None:
    """Place every room reachable from seeds, each beside the room it was
    reached from: its exit's direction if that square is free, else the
    nearest free square, else a spiral out from it."""
    occupied = set(positions.values())
    queue = deque(seeds)
    while queue:
        vnum = queue.popleft()
        room = rooms.get(vnum)
        if room is None:
            continue
        here = positions[vnum]
        for ex in room.exits:
            if ex.to_room not in rooms or ex.to_room in positions:
                continue
            dx, dy = DIR_OFFSETS.get(ex.direction, (0, 0))
            spot = (here[0] + dx, here[1] + dy)
            if (dx, dy) == (0, 0) or spot in occupied:
                spot = next(((here[0] + nx, here[1] + ny) for nx, ny in NEAR
                             if (here[0] + nx, here[1] + ny) not in occupied), None)
            ring = 2
            while spot is None or spot in occupied:
                spot = next(((here[0] + nx, here[1] + ny)
                             for nx in range(-ring, ring + 1) for ny in range(-ring, ring + 1)
                             if (here[0] + nx, here[1] + ny) not in occupied), None)
                ring += 1
            positions[ex.to_room] = spot
            occupied.add(spot)
            sections[ex.to_room] = sections.get(vnum, "")
            queue.append(ex.to_room)


def _place_leftovers(area_rooms: List[Any], positions: Dict[int, Position],
                     sections: Dict[int, str]) -> None:
    """Rooms nothing reached: a row under everything else."""
    occupied = set(positions.values())
    row = (max(p[1] for p in positions.values()) + 2) if positions else 0
    x = min((p[0] for p in positions.values()), default=0)
    for room in area_rooms:
        if room.vnum in positions:
            continue
        while (x, row) in occupied:
            x += 1
        positions[room.vnum] = (x, row)
        occupied.add((x, row))
        sections[room.vnum] = "unplaced"
        x += 1


def _hyrule_plan(manifest: Dict[str, Any]) -> Tuple[Dict[int, Position], Dict[int, str],
                                                     List[Dict[str, Any]]]:
    """The planned rooms' squares, their blocks, and a label for each block."""
    positions: Dict[int, Position] = {}
    sections: Dict[int, str] = {}
    labels: List[Dict[str, Any]] = []

    overworld = manifest.get("overworld", {})
    for room in overworld.get("rooms", []):
        at = _coordinate(room.get("coordinate", ""))
        if at is not None:
            positions[room["vnum"]] = (at[0] * PLAN_STEP, at[1] * PLAN_STEP)
            sections[room["vnum"]] = "overworld"
    columns = int(overworld.get("columns", 16))
    rows = int(overworld.get("rows", 8))
    labels.append({"x": 0, "y": -1.2, "text": "Overworld"})

    left, top = 0, rows * PLAN_STEP + SECTION_GAP
    tallest = 0
    for dungeon in manifest.get("dungeons", []):
        squares = [(room["vnum"], _coordinate(room.get("coordinate", "")))
                   for room in dungeon.get("rooms", [])]
        squares = [(vnum, at) for vnum, at in squares if at is not None]
        if not squares:
            continue
        min_c = min(at[0] for _, at in squares)
        min_r = min(at[1] for _, at in squares)
        width = (max(at[0] for _, at in squares) - min_c) * PLAN_STEP + 1
        height = (max(at[1] for _, at in squares) - min_r) * PLAN_STEP + 1
        if left and left + width > max(ROW_WIDTH, columns * PLAN_STEP):
            left, top = 0, top + tallest + SECTION_GAP
            tallest = 0
        name = f"level-{dungeon.get('level')}"
        for vnum, at in squares:
            positions[vnum] = (left + (at[0] - min_c) * PLAN_STEP,
                               top + (at[1] - min_r) * PLAN_STEP)
            sections[vnum] = name
        title = f"Level {dungeon.get('level')}: {dungeon.get('title', '')}".rstrip(": ")
        if dungeon.get("overworld_coordinate"):
            title += f" (entrance at {dungeon['overworld_coordinate']})"
        labels.append({"x": left, "y": top - 1.2, "text": title})
        left += width + SECTION_GAP
        tallest = max(tallest, height)
    return positions, sections, labels


def load_hyrule_manifest(path: Path = HYRULE_MANIFEST) -> Optional[Dict[str, Any]]:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def layout_area(filename: str, area_rooms: List[Any],
                manifest: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    """{"positions": {vnum: (x, y)}, "sections": {vnum: block}, "labels": [...]}
    for an area's rooms. area_rooms are the parser's rooms (vnum, exits with
    direction and to_room), in area-file order."""
    rooms = {room.vnum: room for room in area_rooms}
    positions: Dict[int, Position] = {}
    sections: Dict[int, str] = {}
    labels: List[Dict[str, Any]] = []

    if filename == HYRULE_AREA_FILE:
        plan = manifest if manifest is not None else load_hyrule_manifest()
        if plan:
            planned, planned_sections, labels = _hyrule_plan(plan)
            for vnum, at in planned.items():
                if vnum in rooms:
                    positions[vnum] = at
                    sections[vnum] = planned_sections[vnum]
            if not positions:
                labels = []

    if positions:
        _walk(rooms, positions, sections, sorted(positions))
    elif area_rooms:
        first = area_rooms[0].vnum
        positions[first] = (0, 0)
        sections[first] = ""
        _walk(rooms, positions, sections, [first])
    _place_leftovers(area_rooms, positions, sections)
    return {"positions": positions, "sections": sections, "labels": labels,
            "planned": bool(labels)}


def far_exit(layout: Dict[str, Any], from_vnum: int, to_vnum: int) -> bool:
    """Whether the map leaves an exit undrawn: one between two blocks of a
    plan, or, on a planned map, one longer than two plan squares (Hyrule's
    looping woods and the overworld's edge warps), which would cross the
    sheet."""
    sections, positions = layout["sections"], layout["positions"]
    if to_vnum not in positions or from_vnum not in positions:
        return False
    if sections.get(from_vnum) != sections.get(to_vnum):
        return True
    if not layout.get("planned"):
        return False
    (x1, y1), (x2, y2) = positions[from_vnum], positions[to_vnum]
    return abs(x1 - x2) + abs(y1 - y2) > 2 * PLAN_STEP
