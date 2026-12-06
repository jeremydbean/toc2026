"""The Armory: one linked character's page, built from its save file.

parse_player_file() (server.py) supplies the stats, worn gear, pack and
stash; this adds what it leaves out (time played, achievements, bestiary,
lifetime counts), describes items from the world's prototypes, and folds in
the Gear Finder's and Leveling guide's answers for the character's class
and level.
"""
from __future__ import annotations

import re
from pathlib import Path
from typing import Any, Dict, List, Optional, Set, Tuple

# Wear location (src/merc.h WEAR_*) -> the Gear Finder's slot label.
WEAR_LABELS: Dict[int, str] = {
    0: "Light", 1: "Left Finger", 2: "Right Finger", 3: "Neck (1st)", 4: "Neck (2nd)",
    5: "Body", 6: "Head", 7: "Legs", 8: "Feet", 9: "Hands", 10: "Arms", 11: "Shield",
    12: "About Body", 13: "Waist", 14: "Left Wrist", 15: "Right Wrist", 16: "Wielded", 17: "Held",
}
APPLY_SHORT = {1: "STR", 2: "DEX", 3: "INT", 4: "WIS", 5: "CON", 12: "MN", 13: "HP",
               14: "MV", 17: "AC", 18: "HR", 19: "DR", 26: "LCK"}
_COLOUR = re.compile(r"\{[0-9A-Za-z]{1,2}")
LEVEL_IMMORTAL = 60


def clean(text: str) -> str:
    return _COLOUR.sub("", text or "").strip()


def _vnum_runs(tokens: List[str]) -> Set[int]:
    """An AchSet's vnums: '4453' or a run '4468-4471'."""
    out: Set[int] = set()
    for raw in tokens:
        tok = raw.rstrip("~").strip()
        lo_s, dash, hi_s = tok.partition("-")
        try:
            lo = int(lo_s)
            hi = int(hi_s) if dash else lo
        except ValueError:
            continue
        if 0 <= lo <= hi and hi - lo <= 5000:
            out.update(range(lo, hi + 1))
    return out


def read_extras(player_file: Path) -> Dict[str, Any]:
    """The #PLAYER lines parse_player_file() does not keep."""
    extras: Dict[str, Any] = {
        "played_secs": 0, "room_vnum": 0, "mob_kills": 0, "quests_completed": 0,
        "deaths": 0, "quest_streak": 0, "dungeon_tier_best": 0, "pkills_given": 0,
        "pkills_received": 0, "last_session_kills": 0, "last_session_deaths": 0,
        "achievements": [], "ach_counts": {}, "slain": set(), "seen": set(),
    }
    ints = {"Plyd": "played_secs", "Played": "played_secs", "Room": "room_vnum",
            "AchKills": "mob_kills", "AchQuests": "quests_completed", "AchDeaths": "deaths",
            "QuestStrk": "quest_streak", "DungeonTier": "dungeon_tier_best",
            "PkGiv": "pkills_given", "PkRec": "pkills_received",
            "SesKill": "last_session_kills", "SesDead": "last_session_deaths"}
    try:
        text = player_file.read_text(encoding="latin-1")
    except OSError:
        return extras
    in_player = False
    for raw in text.splitlines():
        line = raw.strip()
        if line == "#PLAYER":
            in_player = True
            continue
        if not in_player:
            continue
        if line == "End" or line.startswith("#"):
            break
        parts = line.split()
        if not parts:
            continue
        key = parts[0]
        try:
            if key in ints and len(parts) >= 2:
                extras[ints[key]] = max(0, int(parts[1]))
            elif key == "AchCount" and len(parts) >= 3:
                extras["ach_counts"][parts[1]] = int(parts[2])
            elif key == "Achv" and len(parts) >= 3:
                extras["achievements"].append({
                    "key": parts[1],
                    "name": parts[1].replace("_", " ").replace("-", " ").title(),
                    "earned_at": int(parts[2]),
                })
            elif key == "AchSet" and len(parts) >= 3:
                which = parts[1].rstrip("~").lower()
                if which in ("bestiary-slain", "bestiary-holiday"):
                    extras["slain"].update(_vnum_runs(parts[2:]))
                elif which in ("bestiary-seen", "bestiary-holiday-seen"):
                    extras["seen"].update(_vnum_runs(parts[2:]))
        except ValueError:
            continue
    extras["achievements"].sort(key=lambda a: a["earned_at"], reverse=True)
    return extras


def load_bestiary(area_path: Path) -> List[Dict[str, Any]]:
    """area/bestiary.dat: the areas and the mobiles each one tracks."""
    path = area_path / "bestiary.dat"
    areas: List[Dict[str, Any]] = []
    current: Optional[Dict[str, Any]] = None
    try:
        lines = path.read_text(encoding="latin-1").splitlines()
    except OSError:
        return areas
    for raw in lines:
        if not raw.strip() or raw.startswith("#"):
            continue
        cols = raw.rstrip("\n").split("\t")
        if cols[0] == "area" and len(cols) >= 4:
            current = {"name": clean(cols[3]), "mobs": []}
            areas.append(current)
        elif cols[0] == "mob" and current is not None and len(cols) >= 4:
            try:
                current["mobs"].append({"vnum": int(cols[1]), "name": clean(cols[3])})
            except ValueError:
                pass
        elif cols[0] == "holiday":
            current = None
    return areas


def format_playtime(secs: int) -> str:
    secs = max(0, int(secs))
    hours, mins = secs // 3600, (secs % 3600) // 60
    return f"{hours}h {mins:02d}m" if hours else f"{mins}m"


def describe_item(vnum: int, parser: Any, level: int = 0) -> Dict[str, Any]:
    obj = getattr(parser, "objects", {}).get(vnum) if parser is not None else None
    if obj is None:
        return {"vnum": vnum, "name": f"Item #{vnum}", "level": level, "type": "item", "bonuses": ""}
    bonuses = []
    for aff in getattr(obj, "affects", None) or []:
        loc = aff.get("location") if isinstance(aff, dict) else getattr(aff, "location", None)
        mod = aff.get("modifier") if isinstance(aff, dict) else getattr(aff, "modifier", 0)
        if mod:
            bonuses.append(f"{'+' if mod > 0 else ''}{mod} {APPLY_SHORT.get(loc, 'Stat#%s' % loc)}")
    return {"vnum": vnum, "name": clean(getattr(obj, "short_desc", "")) or f"Item #{vnum}",
            "level": level or int(getattr(obj, "level", 0) or 0),
            "type": str(getattr(obj, "item_type", "item")), "bonuses": ", ".join(bonuses[:5])}


def _upgrades(equipped: List[Dict[str, Any]], best_gear: Optional[Dict[str, Any]]) -> List[Dict[str, Any]]:
    """The Gear Finder's top pick for each slot, where it beats what is worn."""
    if not isinstance(best_gear, dict):
        return []
    worn_vnums = {e["vnum"] for e in equipped}
    by_label = {e["slot_label"]: e for e in equipped}
    out = []
    for label in WEAR_LABELS.values():
        picks = best_gear.get(label) or []
        if not picks:
            continue
        top = picks[0]
        if top.get("vnum") in worn_vnums:
            continue
        current = by_label.get(label)
        cur_level = current["level"] if current else 0
        top_level = int(top.get("level") or 0)
        if current is not None and top_level < cur_level + 3:
            continue
        out.append({
            "slot_label": label,
            "current_item": current["name"] if current else "(Empty slot)",
            "current_level": cur_level,
            "recommended_item": clean(top.get("name", "")),
            "recommended_vnum": top.get("vnum"),
            "recommended_level": top_level,
            "score": top.get("score", 0),
            "source": clean(str(top.get("source") or top.get("area") or "World drop")),
            "area": clean(str(top.get("area") or "")),
            "reason": "Empty slot" if current is None else f"Lv {top_level} over Lv {cur_level}",
        })
    out.sort(key=lambda u: (u["current_item"] != "(Empty slot)",
                            -(u["recommended_level"] - u["current_level"]), -(u["score"] or 0)))
    return out[:8]


def _areas(leveling: Optional[Dict[str, Any]], level: int) -> List[Dict[str, Any]]:
    if not isinstance(leveling, dict):
        return []
    by_area: Dict[str, Dict[str, Any]] = {}
    for m in leveling.get("mobs") or []:
        name = clean(str(m.get("area") or "Unknown area"))
        mlv = int(m.get("level") or level)
        entry = by_area.setdefault(name, {"area": name, "min_level": mlv, "max_level": mlv,
                                          "targets": [], "best_xp": 0})
        entry["min_level"] = min(entry["min_level"], mlv)
        entry["max_level"] = max(entry["max_level"], mlv)
        entry["best_xp"] = max(entry["best_xp"], int(m.get("xp_per_hour") or m.get("xp_per_kill") or 0))
        if len(entry["targets"]) < 3:
            entry["targets"].append(clean(str(m.get("name", ""))))
    return sorted(by_area.values(), key=lambda a: a["best_xp"], reverse=True)[:6]


def build_armory(*, char_data: Dict[str, Any], player_file: Path, parser: Any, area_path: Path,
                 best_gear: Optional[Dict[str, Any]] = None,
                 leveling: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    extras = read_extras(player_file)
    level = int(char_data.get("level", 1))

    room = {"vnum": extras["room_vnum"], "name": "Unknown", "area": ""}
    rooms = getattr(parser, "rooms", {}) if parser is not None else {}
    if extras["room_vnum"] in rooms:
        rm = rooms[extras["room_vnum"]]
        room["name"] = clean(getattr(rm, "name", "")) or f"Room #{extras['room_vnum']}"
        room["area"] = clean(getattr(rm, "area_name", ""))

    equipped = []
    for obj in char_data.get("equipment", []):
        wear = int(obj.get("wear", -1))
        info = describe_item(int(obj.get("vnum", 0)), parser, int(obj.get("level", 0) or 0))
        equipped.append({"wear": wear, "slot_label": WEAR_LABELS.get(wear, f"Slot {wear}"), **info})
    equipped.sort(key=lambda e: e["wear"])

    def items(key: str, where: str) -> List[Dict[str, Any]]:
        return [{**describe_item(int(o.get("vnum", 0)), parser, int(o.get("level", 0) or 0)), "location": where}
                for o in (char_data.get(key) or [])[:200]]

    upgrades = _upgrades(equipped, best_gear)
    areas = _areas(leveling, level)

    steps = []
    empty = [u for u in upgrades if u["current_item"] == "(Empty slot)"]
    if empty:
        steps.append({"done": False,
                      "title": f"Fill {len(empty)} empty slot(s): " + ", ".join(u["slot_label"] for u in empty[:3]),
                      "detail": f"Start with {empty[0]['recommended_item']} ({empty[0]['source']})."})
    elif upgrades:
        u = upgrades[0]
        steps.append({"done": False, "title": f"Upgrade {u['slot_label']}: {u['recommended_item']}",
                      "detail": f"Replaces {u['current_item']}. From {u['source']}."})
    trains, pracs = int(char_data.get("trains", 0) or 0), int(char_data.get("practices", 0) or 0)
    if trains or pracs:
        steps.append({"done": False, "title": f"Spend {trains} train(s) and {pracs} practice(s)",
                      "detail": "GAIN and PRACTICE at a trainer or your guildmaster."})
    if level < 50:
        target = (level // 10 + 1) * 10
        steps.append({"done": False, "title": f"Push for level {target} ({target - level} to go)",
                      "detail": f"Best experience now: {areas[0]['area'] if areas else 'see the Leveling guide'}."})
    elif level < LEVEL_IMMORTAL:
        steps.append({"done": False, "title": f"Hero levels ({level}/{LEVEL_IMMORTAL - 1}) and dungeon tiers",
                      "detail": f"Best dungeon tier cleared: {extras['dungeon_tier_best']}."})
    else:
        steps.append({"done": True, "title": "Immortal", "detail": "Nothing left to level."})

    slain, seen = extras["slain"], extras["seen"] | extras["slain"]
    total = slain_count = 0
    best_areas, recent = [], []
    for area in load_bestiary(area_path):
        mobs = area["mobs"]
        if not mobs:
            continue
        a_slain = sum(1 for m in mobs if m["vnum"] in slain)
        a_seen = sum(1 for m in mobs if m["vnum"] in seen)
        for m in mobs:
            if m["vnum"] in slain and len(recent) < 25:
                recent.append({"vnum": m["vnum"], "name": m["name"], "area": area["name"]})
        total += len(mobs)
        slain_count += a_slain
        if a_slain or a_seen:
            best_areas.append({"area": area["name"], "slain": a_slain, "seen": a_seen, "total": len(mobs),
                               "pct": round(100 * a_slain / len(mobs))})
    best_areas.sort(key=lambda a: (a["pct"], a["slain"]), reverse=True)

    cd = char_data
    return {
        "name": cd["name"], "title": clean(cd.get("title", "")), "level": level,
        "race": cd.get("race", "human"), "class_name": cd.get("class_name", ""),
        "guild_name": cd.get("guild_name", "none"), "alignment": int(cd.get("alignment", 0) or 0),
        "num_remorts": int(cd.get("num_remorts", 0) or 0), "room": room,
        "vitals": {k: cd.get(k, 0) for k in ("hp_cur", "hp_max", "mana_cur", "mana_max", "mv_cur", "mv_max")},
        "combat": {"ac_pierce": cd.get("ac_pierce", 0), "ac_slash": cd.get("ac_slash", 0),
                   "ac_bash": cd.get("ac_bash", 0), "ac_exotic": cd.get("ac_exotic", 0),
                   "hitroll": cd.get("hitroll", 0), "damroll": cd.get("damroll", 0),
                   "luck": int(cd.get("lck_base", 10) or 0) + int(cd.get("lck_mod", 0) or 0)},
        "attributes": {s: [cd.get(f"{s}_base", 13), cd.get(f"{s}_mod", 0)]
                       for s in ("str", "int", "wis", "dex", "con", "lck")},
        "currency": {k: cd.get(k, 0) for k in ("gold", "platinum", "quest_points", "practices", "trains", "exp")},
        "stats": {
            "played_secs": extras["played_secs"], "played_formatted": format_playtime(extras["played_secs"]),
            **{k: extras[k] for k in ("mob_kills", "quests_completed", "quest_streak", "deaths",
                                      "dungeon_tier_best", "pkills_given", "pkills_received",
                                      "last_session_kills", "last_session_deaths")},
        },
        "equipment": equipped, "upgrades": upgrades, "next_steps": steps, "recommended_areas": areas,
        "inventory": items("inventory", "Pack"), "stash": items("stash", "Stash"),
        "achievements": {"earned_count": len(extras["achievements"]),
                         "earned": extras["achievements"][:30], "counters": extras["ach_counts"]},
        "bestiary": {"slain_count": slain_count, "seen_count": len(seen), "total_tracked": total,
                     "areas": best_areas[:20], "recent_slain": recent},
    }
