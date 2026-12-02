#!/usr/bin/env python3
"""Writes the dungeons' 70 gem prototypes into area/dungeon.are from
area/dungeon/gems.dat (wiki/dungeon-design.md, section 5; AGENTS.md,
"Dungeons: wave B loot and gems").

One prototype a type and grade: vnum 39900 + 10 x (type - 1) + grade, the
types in gems.dat's order (ruby 1 ... diamond 7), the grades chipped 0 to
Devotan 9. The game reads gems.dat for what a gem gives; this writes what
LOOK says about it, from the same file, so the two cannot drift
(tests/test_dungeon_gems.py runs this with --check).

    python3 scripts/build_dungeon_gems.py          rewrite the gem block
    python3 scripts/build_dungeon_gems.py --check  exit 1 if it is stale
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GEMS = ROOT / "area" / "dungeon" / "gems.dat"
AREA = ROOT / "area" / "dungeon.are"
GEM_LO = 39900

APPLY_WORDS = {
    "damroll": "damroll", "hitroll": "hitroll", "hp": "hit points",
    "str": "strength", "dex": "dexterity", "wis": "wisdom", "int": "intelligence",
    "con": "constitution", "mana": "mana", "armour": "armour", "saves": "saves",
}
OWNER = {"warrior": "the warrior's stone", "thief": "the thief's stone",
         "monk": "the monk's stone", "cleric": "the cleric's stone",
         "mage": "the mage's stone", "necromancer": "the necromancer's stone",
         "everyone": "everyone's backup stone"}
TERM = re.compile(r"^(-?)(\d?)([kh])(?:/2(\+?))?(?:\+(\d?)h)?$")


def amount(expr: str, k: int, h: int) -> int:
    """gems.dat's amounts: [-][n](k|h)[/2[+]][+[n]h]."""
    m = TERM.match(expr)
    if m is None:
        raise ValueError("gems.dat: bad amount %r" % expr)
    sign = -1 if m.group(1) else 1
    n = int(m.group(2) or 1)
    base = n * (k if m.group(3) == "k" else h)
    if m.group(4) is not None:
        base = (base + 1) // 2 if m.group(4) == "+" else base // 2
    if m.group(5) is not None:
        base += int(m.group(5) or 1) * h
    return sign * base


def parse(text: str) -> tuple[list, list]:
    grades, types = [], []
    for line in text.splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        words = line.split()
        if words[0] == "grade":
            grades.append({"name": words[1], "min": int(words[2]), "k": int(words[3]),
                           "h": int(words[4])})
        elif words[0] == "type":
            parts = line.split("|")
            head = parts[0].split()
            places = {"weapon": [], "fist": None, "armour": [], "jewel": []}
            flag = None
            row = places["weapon"]
            words = parts[1].split()
            i = 0
            while i < len(words):
                if words[i] == "fist":
                    places["fist"] = row = []
                    i += 1
                elif words[i] == "flag":
                    flag = (words[i + 1], words[i + 2])
                    i += 3
                else:
                    row.append((words[i], words[i + 1]))
                    i += 2
            for name, part in (("armour", parts[2]), ("jewel", parts[3])):
                w = part.split()
                places[name] = [(w[j], w[j + 1]) for j in range(0, len(w), 2)]
            types.append({"name": head[1], "owner": head[2], "places": places, "flag": flag})
    if len(grades) != 10 or len(types) != 7:
        raise ValueError("gems.dat: want 10 grades and 7 types")
    return grades, types


def bonuses(row: list, k: int, h: int) -> list[tuple[str, int]]:
    out = []
    for apply_, expr in row:
        n = amount(expr, k, h)
        if n:
            out.append((apply_, n))
    return out


def said(pairs: list[tuple[str, int]]) -> str:
    if not pairs:
        return "nothing"
    text = ["%s %+d" % (APPLY_WORDS[a], n) for a, n in pairs]
    return text[0] if len(text) == 1 else ", ".join(text[:-1]) + " and " + text[-1]


def wrap(text: str, width: int = 72) -> str:
    lines, line = [], ""
    for word in text.split():
        if line and len(line) + 1 + len(word) > width:
            lines.append(line)
            line = word
        else:
            line = (line + " " + word) if line else word
    if line:
        lines.append(line)
    return "\n".join(lines)


def kill_value(level: int) -> int:
    """blackmarket.c's bm_kill_value: copper a mobile of this level carries."""
    level = max(1, min(level, 60))
    if level < 5:
        return level
    if level < 10:
        return 102 * level
    if level < 20:
        return 5104 * level
    if level < 30:
        return 10208 * level
    if level < 50:
        return 15306 * level
    return 270402 * level


def blocks(grades: list, types: list) -> str:
    out = []
    for t, gem in enumerate(types, 1):
        for g, grade in enumerate(grades):
            vnum = GEM_LO + 10 * (t - 1) + g
            k, h = grade["k"], grade["h"]
            article = "an" if grade["name"][0].lower() in "aeiou" else "a"
            short = "%s %s %s" % (article, grade["name"], gem["name"])
            keys = "gem %s %s" % (gem["name"], grade["name"].lower())
            places = gem["places"]
            weapon = said(bonuses(places["weapon"], k, h))
            if gem["flag"] is not None:
                flag, from_grade = gem["flag"]
                names = [x["name"].lower() for x in grades]
                if g >= names.index(from_grade.lower()):
                    weapon += ", and makes the weapon %s" % flag
            text = "%s, %s.  Set in a weapon it gives %s" % (
                short[0].upper() + short[1:], OWNER[gem["owner"]], weapon)
            if places["fist"] is not None:
                text += " (in fist wraps, %s)" % said(bonuses(places["fist"], k, h))
            text += "; in armour, %s; in a ring, amulet or bracer, %s." % (
                said(bonuses(places["armour"], k, h)), said(bonuses(places["jewel"], k, h)))
            text += ("  It fits an item of level %d or more.  Mirabel Ashgrove, "
                     "jewel-wright, sets stones: HELP JEWELER." % grade["min"])
            cost = (g + 1) * kill_value(grade["min"])
            out.append("#%d\n%s~\n%s~\n%s glints here.~\nstone~\n8 0 A\n0 0 0 0 0\n"
                       "%d 1 %d P\nE\n%s~\n%s\n~\n" % (
                           vnum, keys, short, short[0].upper() + short[1:],
                           grade["min"], cost, keys, wrap(text)))
    return "".join(out)


def rewrite(area: str, gem_text: str) -> str:
    start = area.index("#OBJECTS\n")
    end = area.index("#0\n", start)
    objects = area[start + len("#OBJECTS\n"):end]
    kept = re.split(r"(?m)^(?=#\d+\n)", objects)
    kept = [b for b in kept if b and not (GEM_LO <= int(b[1:b.index("\n")]) <= GEM_LO + 69)]
    return area[:start] + "#OBJECTS\n" + "".join(kept) + gem_text + area[end:]


def main() -> int:
    grades, types = parse(GEMS.read_text(encoding="latin-1"))
    area = AREA.read_text(encoding="latin-1")
    new = rewrite(area, blocks(grades, types))
    if "--check" in sys.argv:
        if new != area:
            print("area/dungeon.are's gems are stale: run scripts/build_dungeon_gems.py")
            return 1
        return 0
    AREA.write_text(new, encoding="latin-1")
    return 0


if __name__ == "__main__":
    sys.exit(main())
