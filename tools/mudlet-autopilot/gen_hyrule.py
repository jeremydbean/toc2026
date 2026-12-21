#!/usr/bin/env python3
"""Generate hyrule_data.lua from data/hyrule_first_quest.json, area/hyrule.are,
and webadmin/hyrule_oracle.py so ToCAutopilot's `ap hyrule` mode can walk and
play through the entire Hyrule Level 1..9 campaign with zero hardcoded paths."""
from __future__ import annotations

import json
import sys
from collections import deque
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "webadmin"))

import build_hyrule_area as gen  # noqa: E402
import hyrule_oracle as ho  # noqa: E402
from area_parser import AreaParser  # noqa: E402

SMALL_KEY_VNUM = 30227

BOSS_MECHANIC = {
    1: "normal",
    2: "dodongo",     # BOMB DODONGO x4
    3: "normal",
    4: "normal",
    5: "digdogger",   # PLAY RECORDER to shrink, then melee/cast
    6: "gohma",       # fight to 1 HP, then WIELD SHORT BOW + SHOOT GOHMA
    7: "normal",
    8: "normal",
    9: "ganon",       # fight to 1 HP collapse, then WIELD SILVER ARROW + SHOOT GANON
}

GEAR_QUALITY = {
    1: "magic",
    2: "magic",
    3: "rare",
    4: "rare",
    5: "rare",
    6: "rare",
    7: "epic",
    8: "epic",
    9: "epic",
}

TARGET_LEVEL = {
    1: 6,    # band 2-8
    2: 11,   # band 8-14
    3: 17,   # band 14-20
    4: 24,   # band 20-27
    5: 30,   # band 27-33
    6: 37,   # band 33-40
    7: 43,   # band 40-46
    8: 49,   # band 46-52
    9: 56,   # band 53-59 (>= 54 for Silver Arrow)
}


def lua_q(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def solve_dungeon_plan(level: int, dg: dict, parser: AreaParser) -> list[dict]:
    """Compute an ordered list of waypoint stops inside dungeon `level` such that:
    1. Every progression tool & cellar in this dungeon is collected before the boss
       (crucial for L5 Recorder -> Digdogger and L9 Silver Arrow -> Ganon).
    2. Whenever a locked door lies along the path, enough small-key rooms reachable
       without those keys are visited first (unless Magical Key from L8 is held).
    3. Ends with boss_vnum and goal_vnum."""
    rooms_by_coord = {r["coordinate"]: r for r in dg["rooms"]}
    coord_by_vnum = {r["vnum"]: r["coordinate"] for r in dg["rooms"]}

    stair_routes: dict[str, list[tuple[str, int]]] = {}
    for link in dg.get("stair_links", []):
        c1, c2 = link["from"], link["to"]
        stair_routes.setdefault(c1, []).append((c2, rooms_by_coord[c2]["vnum"]))
        stair_routes.setdefault(c2, []).append((c1, rooms_by_coord[c1]["vnum"]))

    # Map tool targets in this dungeon: list of (coord_to_reach, cellar_vnum_or_None, obj_vnum, clear_needed)
    must_tools: list[tuple[str, int | None, int, bool]] = []
    # Check TOOL_SOURCES + L9 cellars (Silver Arrow 30218, Red Ring 30579) + L6 Magical Rod
    for cellar in dg.get("cellars", []):
        must_tools.append((cellar["source_coordinate"], cellar["vnum"], cellar["item_vnum"], False))
    for tool_vnum, (tlv, where) in sorted(gen.TOOL_SOURCES.items()):
        if tlv == level and not where.startswith("cellar:"):
            must_tools.append((where, None, tool_vnum, True))

    key_coords = [
        r["coordinate"]
        for r in dg["rooms"]
        if SMALL_KEY_VNUM in r.get("items", [])
        or ((level, r["coordinate"]) in gen.CLEAR_REWARDS
            and SMALL_KEY_VNUM in gen.CLEAR_REWARDS[(level, r["coordinate"])])
    ]
    clear_key_set = {
        r["coordinate"]
        for r in dg["rooms"]
        if (level, r["coordinate"]) in gen.CLEAR_REWARDS
        and SMALL_KEY_VNUM in gen.CLEAR_REWARDS[(level, r["coordinate"])]
    }

    has_magical_key = level > 8  # L8 cellars give Magical Key (30416)

    def unlocked_reachable(start_coord: str, unlocked_edges: set[tuple[str, str]]) -> dict[str, list[str]]:
        """BFS over currently-unlocked edges + stair_links (excluding boss->goal guardian door)."""
        dist: dict[str, list[str]] = {start_coord: [start_coord]}
        q = deque([start_coord])
        while q:
            cur = q.popleft()
            rm = rooms_by_coord[cur]
            for dname, ex in rm["exits"].items():
                nxt = ex["to"]
                if cur == dg["boss_coordinate"] and nxt == dg["goal_coordinate"]:
                    continue
                locked = (
                    (ex["type"] == "locked" and not has_magical_key)
                    or ex["type"] == "bomb"
                ) and (cur, nxt) not in unlocked_edges
                if locked:
                    continue
                if nxt not in dist:
                    dist[nxt] = dist[cur] + [nxt]
                    q.append(nxt)
            for nxt, _ in stair_routes.get(cur, []):
                if nxt not in dist:
                    dist[nxt] = dist[cur] + [nxt]
                    q.append(nxt)
        return dist

    def shortest_path_spending_keys(start_coord: str, goal_coord: str, unlocked_edges: set[tuple[str, str]]) -> list[tuple[str, str]]:
        """Find path from start_coord to goal_coord minimizing locked doors crossed; returns list of locked (u,v) crossed."""
        # 0-1 BFS
        dq = deque([(start_coord, [])])
        best: dict[str, int] = {start_coord: 0}
        while dq:
            cur, locks = dq.popleft()
            if cur == goal_coord:
                return locks
            rm = rooms_by_coord[cur]
            for ex in rm["exits"].values():
                nxt = ex["to"]
                if cur == dg["boss_coordinate"] and nxt == dg["goal_coordinate"]:
                    continue
                need_lock = ex["type"] == "locked" and not has_magical_key and (cur, nxt) not in unlocked_edges
                need_bomb = ex["type"] == "bomb" and (cur, nxt) not in unlocked_edges
                nlocks = locks + ([(cur, nxt, "lock")] if need_lock else [(cur, nxt, "bomb")] if need_bomb else [])
                if len(nlocks) < best.get(nxt, 999):
                    best[nxt] = len(nlocks)
                    if need_lock or need_bomb:
                        dq.append((nxt, nlocks))
                    else:
                        dq.appendleft((nxt, nlocks))
            for nxt, _ in stair_routes.get(cur, []):
                if len(locks) < best.get(nxt, 999):
                    best[nxt] = len(locks)
                    dq.appendleft((nxt, locks))
        raise RuntimeError(f"L{level}: cannot reach {goal_coord} from {start_coord}")

    cur = dg["entrance_coordinate"]
    keys_held = 0
    collected_keys: set[str] = set()
    unlocked_edges: set[tuple[str, str]] = set()
    plan: list[dict] = []

    def collect_here(c: str) -> None:
        nonlocal keys_held
        if c in key_coords and c not in collected_keys:
            collected_keys.add(c)
            cnt = max(1, rooms_by_coord[c].get("items", []).count(SMALL_KEY_VNUM))
            keys_held += cnt
            plan.append({
                "room": rooms_by_coord[c]["vnum"],
                "kind": "key",
                "item": "key",
                "clear": c in clear_key_set or bool(rooms_by_coord[c].get("entities")),
            })

    collect_here(cur)

    # Order targets: all tools/cellars first (if Magical Key is in L8 cellar E7, put it early!), then boss_coordinate
    ordered_tools = sorted(must_tools, key=lambda t: (0 if t[2] == 30416 else 1, t[0]))
    targets: list[tuple[str, str, int | None, int | None, bool]] = []
    for coord, cellar_vnum, obj_vnum, clear_req in ordered_tools:
        targets.append(("tool", coord, cellar_vnum, obj_vnum, clear_req))
    targets.append(("boss", dg["boss_coordinate"], None, None, True))

    for tkind, tcoord, cellar_vnum, obj_vnum, clear_req in targets:
        while True:
            reach = unlocked_reachable(cur, unlocked_edges)
            # Harvest any uncollected free keys in our currently unlocked component if we might need keys!
            if tcoord in reach:
                cur = tcoord
                collect_here(cur)
                break
            # Need to unlock at least one door toward tcoord; first harvest ALL reachable keys in current component!
            harvested = False
            for kc in key_coords:
                if kc not in collected_keys and kc in reach:
                    cur = kc
                    collect_here(kc)
                    harvested = True
                    break
            if harvested:
                continue
            locks = shortest_path_spending_keys(cur, tcoord, unlocked_edges)
            if not locks:
                cur = tcoord
                break
            u, v, gkind = locks[0]
            if gkind == "lock":
                if keys_held <= 0 and not has_magical_key:
                    raise RuntimeError(f"L{level}: out of keys trying to reach {tcoord} (lock {u}->{v})")
                if not has_magical_key:
                    keys_held -= 1
            unlocked_edges.add((u, v))
            unlocked_edges.add((v, u))
            cur = v
            collect_here(cur)

        if tkind == "tool":
            obj = parser.objects[obj_vnum]
            kw = obj.keywords.split()[0]
            if cellar_vnum:
                plan.append({
                    "room": cellar_vnum,
                    "kind": "tool",
                    "item": kw,
                    "clear": True,
                })
                if obj_vnum == 30416:
                    has_magical_key = True
            else:
                plan.append({
                    "room": rooms_by_coord[tcoord]["vnum"],
                    "kind": "tool",
                    "item": kw,
                    "clear": True,
                })
        elif tkind == "boss":
            plan.append({
                "room": dg["boss_vnum"],
                "kind": "boss",
                "item": "key",
                "clear": True,
            })
            plan.append({
                "room": dg["goal_vnum"],
                "kind": "goal",
                "item": "triforce",
                "clear": False,
            })

    return plan


def main() -> int:
    parser = AreaParser(ROOT / "area")
    parser.parse_all()
    directions = json.loads((ROOT / "webadmin" / "directions.json").read_text(encoding="utf-8"))
    graph = ho.build_graph(parser.rooms, directions.get("links") or [])
    manifest = json.loads((ROOT / "data" / "hyrule_first_quest.json").read_text(encoding="utf-8"))

    # Collect all Hyrule rooms + the Dresden->Cabinet route rooms so BFS works from hall/altar too.
    keep_rooms: set[int] = {v for v in graph if ho.HYRULE_FIRST <= v <= ho.HYRULE_LAST}
    keep_rooms.add(ho.CABINET_ROOM)
    for start in (39800, 4207, 2401):
        steps = ho.route(graph, start, ho.CABINET_ROOM, [], with_rooms=True)
        if not steps:
            raise RuntimeError(f"No route from {start} to {ho.CABINET_ROOM}")
        cur = start
        keep_rooms.add(cur)
        for _cmd, _act, _need, nxt in steps:
            keep_rooms.add(nxt)
            cur = nxt

    # Build Lua output
    out: list[str] = [
        "-- Generated by tools/mudlet-autopilot/gen_hyrule.py from hyrule_first_quest.json & hyrule_oracle.py.",
        "AP_HYRULE = {",
        f"  cabinet_room = {ho.CABINET_ROOM},",
        f"  entry_room = {ho.ENTRY_ROOM},",
        f"  zelda_room = {manifest['post_ganon']['vnum']},",
        "  shops = { bomb_arrow = 30686, candle = 30682, bait = 30688 },",
        "  dungeons = {",
    ]

    for dg in manifest["dungeons"]:
        lv = dg["level"]
        info = ho.DUNGEONS[lv]
        boss_mob = parser.mobiles[gen.BOSS_MOBS[lv]]
        boss_kw = boss_mob.keywords.split()[0]
        boss_room = dg["boss_vnum"]
        goal_room = dg["goal_vnum"]
        goal_dir = next(
            ho.DIRS[x.direction]
            for x in parser.rooms[boss_room].exits
            if x.to_room == goal_room
        )
        piece_short = parser.objects[gen.PIECE_VNUMS[lv]].short_desc
        seal_act = (
            "play recorder" if lv == 7
            else "burn bush" if lv == 8
            else "bomb cracked" if lv == 9
            else ""
        )
        enter_cmd = "enter raft" if lv == 4 else "down"
        plan = solve_dungeon_plan(lv, dg, parser)

        out.append(f"    [{lv}] = {{")
        out.append(f"      level = {lv}, title = {lua_q(dg['title'])},")
        out.append(f"      target_lv = {TARGET_LEVEL[lv]}, gear_quality = {lua_q(GEAR_QUALITY[lv])},")
        out.append(f"      screen = {info['screen']}, seal_act = {lua_q(seal_act)}, enter_cmd = {lua_q(enter_cmd)},")
        out.append(f"      entrance = {dg['entrance_vnum']}, first_vnum = {dg['first_room_vnum']}, last_vnum = {dg['last_room_vnum']},")
        out.append(f"      boss_room = {boss_room}, boss_kw = {lua_q(boss_kw)}, boss_mechanic = {lua_q(BOSS_MECHANIC[lv])},")
        out.append(f"      goal_room = {goal_room}, goal_dir = {lua_q(goal_dir)}, piece_short = {lua_q(piece_short)},")
        out.append("      plan = {")
        for st in plan:
            out.append(
                f"        {{ room = {st['room']}, kind = {lua_q(st['kind'])}, item = {lua_q(st['item'] or '')}, clear = {'true' if st['clear'] else 'false'} }},"
            )
        out.append("      },")
        out.append("    },")

    out.append("  },")
    out.append("  graph = {")
    for v in sorted(keep_rooms):
        edges = [e for e in graph.get(v, []) if e[0] in keep_rooms]
        if not edges:
            continue
        parts = []
        for dst, cmd, act, need, _cost in edges:
            parts.append(f"{{{dst},{lua_q(cmd)},{lua_q(act)},{lua_q(need)}}}")
        out.append(f"    [{v}] = {{{','.join(parts)}}},")
    out.append("  },")
    out.append("}")
    out.append("return AP_HYRULE")
    out.append("")

    dest = HERE / "hyrule_data.lua"
    dest.write_text("\n".join(out), encoding="utf-8")
    print(f"Wrote {dest} ({dest.stat().st_size} bytes, {len(keep_rooms)} rooms)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
