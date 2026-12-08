"""Hidden affixes on rare, epic and legendary dungeon loot
(wiki/dungeon-design.md, section 16; AGENTS.md, "Dungeon loot hidden
affixes").

Rare, epic and legendary pieces roll one hidden affix suited to their
aimed class (small on rare, medium on epic, large on legendary). While
hidden it rides in an 'socket' affect at level 300 + real_location with
location APPLY_NONE, so it survives save/load without touching the player
file format and adds nothing to character stats, COMPARE, dloot_score or
dloot_socket_fits. Casting identify, reciting an identify scroll, or
paying Mirabel Ashgrove (IDENTIFY <item>) awakens it permanently; LORE
senses it without revealing it.

Synthetic Z-named characters only.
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
                      patch_player_file, skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zhidden12"
HALL = 39800
SCROLL_IDENTIFY = 3040
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
SUPPORTS = ('["Char 1","Char.Items 1","Room 1","Room.Info 1","Dungeon 1","Hyrule 1",'
            '"Map 1"]')
DL_LEVELS = 59


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 2]


def package_script() -> str:
    root = ElementTree.fromstring((ROOT / "mudlet" / "package" / "TimesOfChaos.xml").read_bytes())
    return "\n".join(node.text or "" for node in root.findall(".//Script/script"))


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def gmcp_send(client, package: str, payload: str = "") -> None:
    body_bytes = (package + (" " + payload if payload else "")).encode("latin-1")
    client.send_raw(bytes([IAC, SB, TELOPT_GMCP]) + body_bytes + bytes([IAC, SE]))


def items_sent(client) -> list[dict]:
    out = []
    for raw in client.subnegotiations(TELOPT_GMCP):
        package, _, payload = raw.decode("latin-1").partition(" ")
        if package == "Char.Items":
            out.append(json.loads(payload))
    return out


def entries(payload: dict) -> list[dict]:
    return list(payload.get("inventory", [])) + list(payload.get("equipment", []))


def parse_mstat(text: str) -> dict[str, int]:
    """Extract effective stats, pools, AC, hit/dam/saves, and total copper from mstat."""
    out: dict[str, int] = {}
    m = re.search(
        r"Str: \d+\((\d+)\)\s+Int: \d+\((\d+)\)\s+Wis: \d+\((\d+)\)\s+"
        r"Dex: \d+\((\d+)\)\s+Con: \d+\((\d+)\)",
        text,
    )
    assert m, text
    out["strength"] = int(m.group(1))
    out["intelligence"] = int(m.group(2))
    out["wisdom"] = int(m.group(3))
    out["dexterity"] = int(m.group(4))
    out["constitution"] = int(m.group(5))

    m = re.search(r"Hp: -?\d+/(\d+)\s+Mana: -?\d+/(\d+)", text)
    assert m, text
    out["hp"] = int(m.group(1))
    out["mana"] = int(m.group(2))

    m = re.search(r"Armor: pierce: (-?\d+)", text)
    assert m, text
    out["armor class"] = int(m.group(1))

    m = re.search(r"Hit: (-?\d+)\s+Dam: (-?\d+)\s+Saves: (-?\d+)", text)
    assert m, text
    out["hit roll"] = int(m.group(1))
    out["damage roll"] = int(m.group(2))
    out["save vs spell"] = int(m.group(3))

    m = re.search(
        r"Money: (\d+) Platinum, (\d+) Gold, (\d+) Silver, (\d+) Copper",
        text,
    )
    assert m, text
    plat, gold, silv, cop = map(int, m.groups())
    out["copper"] = ((plat * 100 + gold) * 100 + silv) * 100 + cop
    return out


def dl_scaled(lo: int, hi: int, level: int, pct: float) -> int:
    v = (lo + (hi - lo) * (level - 1) / float(DL_LEVELS - 1)) * pct
    return max(1, int(v + 0.5))


class SourceAndTuningTests(unittest.TestCase):
    def test_tuning_constants_and_roll_ranges(self) -> None:
        header = src("dungeon_loot.h")
        base = int(re.search(r"#define DLOOT_HIDDEN_LEVEL_BASE\s+(\d+)", header).group(1))
        pct_rare = float(re.search(r"#define DLOOT_HIDDEN_PCT_RARE\s+([0-9.]+)", header).group(1))
        pct_epic = float(re.search(r"#define DLOOT_HIDDEN_PCT_EPIC\s+([0-9.]+)", header).group(1))
        pct_leg = float(re.search(r"#define DLOOT_HIDDEN_PCT_LEGENDARY\s+([0-9.]+)", header).group(1))
        fee_kills = int(re.search(r"#define DLOOT_IDENTIFY_FEE_KILLS\s+(\d+)", header).group(1))

        # Disjoint from socket levels (0 empty, 1..99 gem, 100+id extra, 200 flag).
        self.assertGreaterEqual(base, 300)
        self.assertGreater(pct_rare, 0.0)
        self.assertLess(pct_rare, pct_epic)
        self.assertLess(pct_epic, pct_leg)
        self.assertLessEqual(pct_leg, 1.0)
        self.assertGreater(fee_kills, 0)

        # Roll ranges scale monotonically: rare <= epic <= legendary for every apply & level,
        # and strictly rare < epic < legendary at high levels.
        standards = {
            "stat": (1, 3),
            "hit_dam_save": (1, 6),
            "ac": (2, 20),
            "hp_mana": (5, 60),
        }
        for kind, (lo, hi) in standards.items():
            for level in (1, 15, 30, 50, 59):
                r = dl_scaled(lo, hi, level, pct_rare)
                e = dl_scaled(lo, hi, level, pct_epic)
                g = dl_scaled(lo, hi, level, pct_leg)
                self.assertLessEqual(r, e, (kind, level))
                self.assertLessEqual(e, g, (kind, level))
                self.assertGreaterEqual(r, 1)
                self.assertLessEqual(g, hi)
            # At level 50, every category distinguishes small < medium < large.
            r50 = dl_scaled(lo, hi, 50, pct_rare)
            e50 = dl_scaled(lo, hi, 50, pct_epic)
            g50 = dl_scaled(lo, hi, 50, pct_leg)
            self.assertLess(r50, e50, kind)
            self.assertLess(e50, g50, kind)

    def test_class_pools_and_zero_impact_encoding(self) -> None:
        loot = src("dungeon_loot.c")
        pick = body(loot, "static sh_int dl_hidden_pick_apply(")
        for cls_name, forbidden in (
            ("mage", ("APPLY_HITROLL", "APPLY_DAMROLL", "APPLY_STR")),
            ("necro", ("APPLY_HITROLL", "APPLY_DAMROLL", "APPLY_STR")),
            ("warrior", ("APPLY_MANA", "APPLY_INT", "APPLY_WIS")),
            ("thief", ("APPLY_MANA", "APPLY_INT", "APPLY_WIS")),
        ):
            m = re.search(r"static const DL_HIDDEN_CHOICE %s\[\] = \{(.*?)\};" % cls_name,
                          pick, re.S)
            self.assertTrue(m, cls_name)
            for bad in forbidden:
                self.assertNotIn(bad, m.group(1), (cls_name, bad))

        # Hidden affix is stored with location APPLY_NONE and bitvector 0, so
        # affect_modify, COMPARE, dloot_score and dloot_socket_fits all count 0.
        add_fn = body(loot, "static void dl_add_hidden(")
        self.assertIn("DLOOT_HIDDEN_LEVEL_BASE + apply", add_fn)
        self.assertIn("APPLY_NONE", add_fn)
        # Only rolled for rare, epic, legendary.
        make_fn = body(loot, "static OBJ_DATA *dl_make(")
        self.assertIn("if ( quality >= DQUALITY_RARE )\n        dl_add_hidden(", make_fn)
        # Socket head check still strictly < 100 so hidden level >= 300 is never a socket.
        self.assertIn("paf->level >= 0 && paf->level < 100",
                      body(loot, "static bool dl_is_head("))

    def test_wiring_identify_lore_jeweler_and_package(self) -> None:
        magic = src("magic.c")
        self.assertIn("dloot_reveal_hidden( ch, obj );", body(magic, "void spell_identify("))
        magic2 = src("magic2.c")
        lore = body(magic2, "void do_lore(")
        self.assertNotIn("dloot_reveal_hidden", lore)
        self.assertIn("dloot_has_hidden( obj )", lore)
        self.assertIn("something more lies hidden in it", lore)

        # IDENTIFY command sits after IDEA so ID/IDE stay IDEA.
        interp = src("interp.c")
        table = interp[re.search(r"cmd_table\s*\[\]\s*=", interp).start():]
        self.assertGreater(table.index('{ "identify",'), table.index('{ "idea",'))

        # Version bump consistent across all three places.
        versions = []
        for path, pattern in (
            ("mudlet/package/config.lua", r'version = "(1\.5\.\d+)"'),
            ("mudlet/package/TimesOfChaos.xml", r'tocMudlet\.version = "(1\.5\.\d+)"'),
            ("src/gmcp.c", r'#define TOC_MUDLET_PACKAGE_VERSION "(1\.5\.\d+)"'),
        ):
            m = re.search(pattern, (ROOT / path).read_text(encoding="latin-1"))
            self.assertTrue(m, path)
            versions.append(m.group(1))
        self.assertEqual(len(set(versions)), 1, versions)
        self.assertGreaterEqual(int(versions[0].split(".")[-1]), 26)

    def test_mudlet_item_note_shows_hidden(self) -> None:
        lua = shutil.which("lua") or shutil.which("lua5.4")
        if lua is None:
            self.skipTest("no lua")
        script = package_script()
        start = script.index("local QUALITY_COLOUR = {")
        end = script.index("function tocMudlet.onItems()")
        spec = ('tocMudlet = {}\nlocal P = { text = "#e7e9f2" }\n' + script[start:end] + '''
assert(tocMudlet.itemNote({ name = "x", dungeon = { quality = "rare", hidden = true } })
  == " (hidden)")
assert(tocMudlet.itemNote({ name = "x", dungeon = { quality = "rare", hidden = false } })
  == "")
assert(tocMudlet.itemNote({ name = "x", dungeon = { quality = "legendary", bound = true,
  hidden = true, sockets = { "" }, power = "flying" } })
  == " (0/1 gems, bound, hidden, flying)")
print("ok")
''')
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "hidden_spec.lua"
            path.write_text(spec)
            done = subprocess.run([lua, str(path)], capture_output=True, text=True, timeout=30)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout.strip(), "ok")


@unittest.skipIf(SKIP is not None, SKIP or "")
class HiddenAffixLiveTests(unittest.TestCase):
    def test_rare_hidden_affix_lifecycle_and_persistence(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zhstaff", Levl=70, Room=HALL)
            make(mud, "Zhhero", Levl=50, Room=HALL, Cla=3)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as hero:
                hero.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
                gmcp_send(hero, "Core.Supports.Set", SUPPORTS)
                login(staff, "Zhstaff", PW)
                login(hero, "Zhhero", PW)

                # Give hero identify + lore + stats well below the 25 cap + gold + mana.
                staff.sync("set skill zhhero identify 100")
                staff.sync("set skill zhhero lore 100")
                for stat in ("str", "int", "wis", "dex", "con"):
                    staff.sync(f"set char zhhero {stat} 14")
                staff.sync("set char zhhero mana 500")
                staff.sync("set char zhhero gold 2000")
                staff.sync("restore zhhero")

                # Magic piece: NO hidden affix.
                staff.must("dungeon loot 50 magic body warrior", "You make")
                staff.must("give magic zhhero", "You give")
                magic_look = hero.sync("look magic")
                self.assertNotIn("A hidden power waits to be identified.", magic_look)
                magic_cmp = hero.sync("compare magic")
                self.assertNotIn("(+1 hidden)", magic_cmp)
                magic_gmcp = next(
                    e["dungeon"] for e in entries(items_sent(hero)[-1])
                    if e.get("dungeon", {}).get("quality") == "magic"
                )
                self.assertFalse(magic_gmcp["hidden"])
                hero.sync("drop magic")
                staff.sync("purge")

                # Rare piece: HAS a hidden affix.
                staff.must("dungeon loot 50 rare body warrior", "You make")
                score_before_line = staff.must("dungeon loot score rare", "score ")
                score_before = float(re.search(r"score ([0-9.]+)", score_before_line).group(1))
                staff.must("give rare zhhero", "You give")

                # LOOK shows hidden line; COMPARE shows (+1 hidden); GMCP hidden=true.
                look_before = hero.sync("look rare")
                self.assertIn("A hidden power waits to be identified.", look_before)
                cmp_before = hero.sync("compare rare")
                self.assertIn("(+1 hidden)", cmp_before)
                rare_gmcp = next(
                    e["dungeon"] for e in entries(items_sent(hero)[-1])
                    if e.get("dungeon", {}).get("quality") == "rare"
                )
                self.assertTrue(rare_gmcp["hidden"])

                # LORE senses it without revealing it.
                lore_out = hero.sync("lore rare")
                self.assertIn("something more lies hidden in it", lore_out.lower())
                self.assertNotIn("awakens a hidden power", lore_out)
                self.assertIn("A hidden power waits to be identified.", hero.sync("look rare"))

                # Wear it and record stats BEFORE identify (hidden affix must not apply yet).
                hero.must("wear rare", "You wear")
                stats_before = parse_mstat(staff.must("stat char zhhero", "Armor:"))

                # Cast identify (works on worn item too!) -> awakens hidden power & updates stats.
                id_out = hero.must("cast identify rare", "Identifying it awakens a hidden power:")
                m = re.search(
                    r"Identifying it awakens a hidden power: ([+-]\d+) ([^.]+)\.",
                    id_out,
                )
                self.assertTrue(m, id_out)
                mod = int(m.group(1))
                loc_name = m.group(2).strip()
                self.assertNotEqual(mod, 0)

                stats_after = parse_mstat(staff.must("stat char zhhero", "Armor:"))
                self.assertIn(loc_name, stats_after, (loc_name, stats_after))
                self.assertEqual(
                    stats_after[loc_name] - stats_before[loc_name],
                    mod,
                    f"expected {loc_name} delta {mod}: before={stats_before} after={stats_after}",
                )

                # Once revealed: LOOK, COMPARE, GMCP, and a second identify reflect it cleanly.
                self.assertNotIn("A hidden power waits to be identified.", hero.sync("look rare"))
                hero.sync("remove rare")
                self.assertNotIn("(+1 hidden)", hero.sync("compare rare"))
                rare_gmcp_after = next(
                    e["dungeon"] for e in entries(items_sent(hero)[-1])
                    if e.get("dungeon", {}).get("quality") == "rare"
                )
                self.assertFalse(rare_gmcp_after["hidden"])

                # Check dloot_score strictly increased once revealed (was 0 while hidden).
                hero.must("give rare zhstaff", "You give")
                score_after_line = staff.must("dungeon loot score rare", "score ")
                score_after = float(re.search(r"score ([0-9.]+)", score_after_line).group(1))
                self.assertGreater(score_after, score_before, (score_before_line, score_after_line))
                staff.must("give rare zhhero", "You give")

                # Second cast identify lists it as a normal affect, never re-awakens.
                # (Dec 8, 2026: the card sums each stat a line, as COMPARE's tooltip.)
                id_again = hero.must("cast identify rare", "Item level")
                self.assertNotIn("awakens a hidden power", id_again)
                # The card names stats as COMPARE does (ic_order, dungeon_compare.c).
                card_label = {
                    "hp": "Hit points", "hit roll": "Hitroll", "damage roll": "Damroll",
                    "armor class": "Armour", "save vs spell": "Saves vs spells",
                    "save vs breath": "Saves vs breath", "save vs rod": "Saves vs rods",
                    "save vs petrification": "Saves vs petrification",
                    "save vs paralysis": "Saves vs paralysis",
                }.get(loc_name.lower(), loc_name)
                self.assertIn(f" {card_label.lower()}", id_again.lower())

                # Save, quit, reload: still revealed, stats still include it.
                hero.must("wear rare", "You wear")
                hero.sync("save")
                hero.send("quit")
                self.assertTrue(hero.wait_closed())

            with mud.connect(timeout=120) as hero:
                hero.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
                gmcp_send(hero, "Core.Supports.Set", SUPPORTS)
                login(hero, "Zhhero", PW)
                self.assertNotIn("A hidden power waits to be identified.", hero.sync("look rare"))
                rare_reloaded = next(
                    e["dungeon"] for e in entries(items_sent(hero)[-1])
                    if e.get("dungeon", {}).get("quality") == "rare"
                )
                self.assertFalse(rare_reloaded["hidden"])

    def test_mirabel_identify_fee_and_scroll_reveal(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zhmstaff", Levl=70, Room=HALL)
            make(mud, "Zhmir", Levl=30, Room=HALL, Cla=3)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as buyer:
                login(staff, "Zhmstaff", PW)
                login(buyer, "Zhmir", PW)
                staff.sync("set skill zhmir scrolls 100")

                # Epic piece at Mirabel with no coin -> refused, stays hidden.
                staff.must("dungeon loot 30 epic body warrior", "You make")
                staff.must("give epic zhmir", "You give")
                self.assertIn("A hidden power waits to be identified.", buyer.sync("look epic"))
                poor = buyer.sync("identify epic")
                self.assertIn("which you do not have", poor)
                self.assertIn("A hidden power waits to be identified.", buyer.sync("look epic"))

                # Give coin -> Mirabel charges scaled fee and reveals.
                staff.sync("set char zhmir gold 1000")
                coin_before = parse_mstat(staff.must("stat char zhmir", "Money:"))["copper"]
                paid = buyer.must("identify epic", "Identifying it awakens a hidden power:")
                self.assertIn("You pay Mirabel", paid)
                coin_after = parse_mstat(staff.must("stat char zhmir", "Money:"))["copper"]
                self.assertLess(coin_after, coin_before)
                self.assertNotIn("A hidden power waits to be identified.", buyer.sync("look epic"))

                # Repeating IDENTIFY at Mirabel charges nothing and refuses politely.
                again = buyer.sync("identify epic")
                self.assertIn("no hidden power", again)
                self.assertEqual(
                    parse_mstat(staff.must("stat char zhmir", "Money:"))["copper"],
                    coin_after,
                )

                # Scroll of identify reveals a legendary piece too.
                staff.must("dungeon loot 30 legendary body warrior", "You make")
                staff.must("give legendary zhmir", "You give")
                staff.must(f"load obj {SCROLL_IDENTIFY}", "You create")
                staff.must("give scroll zhmir", "You give")
                self.assertIn("A hidden power waits to be identified.",
                              buyer.sync("look legendary"))
                recited = buyer.must("recite scroll legendary",
                                     "Identifying it awakens a hidden power:")
                self.assertIn("Identifying it awakens a hidden power:", recited)
                self.assertNotIn("A hidden power waits to be identified.",
                                 buyer.sync("look legendary"))


if __name__ == "__main__":
    unittest.main()
