"""Dungeons phase 3b: the town portal, dungeon items in GMCP, and the
Oracle's live dungeon context (wiki/dungeon-design.md sections 10 and 12;
the agent notes, "Dungeons phase 3b"). The web admin's dungeon page is
tested in test_webadmin_api, the Oracle's side of the context in
test_oracle.

The town portal (rules filled in by this phase; the design named it only):
DUNGEON PORTAL inside a run takes a member, not fighting, to the warden's
hall, once a floor; it waits DPORTAL_MINUTES ticks, holding the run open,
and DUNGEON PORTAL or RETURN in the hall takes them back to the very room
they left, once. Vault keys and the tattered map stay in that room.

Live tests boot disposable worlds with synthetic Z characters on a frozen
clock; each client is read to a barrier (sync/must/heard) before a mark is
taken on it.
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
LO = 40000
KEY, MAP = 39800, 39804
TEMPLATE_TRASH = 39810
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
SUPPORTS = ('["Char 1","Char.Items 1","Room 1","Room.Info 1","Dungeon 1","Hyrule 1",'
            '"Map 1"]')
BARE = '["Char 1","Char.Items 1","Room 1","Room.Info 1","Hyrule 1","Map 1"]'


def src(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def package_script() -> str:
    root = ElementTree.fromstring((ROOT / "mudlet" / "package" / "TimesOfChaos.xml").read_bytes())
    return "\n".join(node.text or "" for node in root.findall(".//Script/script"))


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def run_of(staff) -> str:
    found = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)
    assert found
    return found[-1]


def floor_one(staff, run: str) -> dict:
    said = staff.must(f"dungeon stat {run}", "Run #")
    m = re.search(r"Floor 1: level (\d+), (\d+) rooms \(entry (\d+), stairs (\d+)\)", said)
    assert m, said
    entry, rooms, stairs = int(m.group(3)), int(m.group(2)), int(m.group(4))
    lo = entry - (entry - LO) % 30
    return {"entry": entry, "stairs": stairs, "lo": lo, "rooms": rooms, "stat": said}


def collapse_of(staff, run: str) -> str:
    m = re.search(r"Collapse: (\S+?)[\s,]", staff.must(f"dungeon stat {run}", "Run #"))
    assert m
    return m.group(1)


def keys_where(staff, vnum: int) -> list[int]:
    said = staff.sync(f"owhere {vnum}")
    return [int(m.group(1)) for m in re.finditer(r"(?:Room|room) \[\s*(\d+)\]", said)]


def gmcp_send(client, package: str, payload: str = "") -> None:
    body = (package + (" " + payload if payload else "")).encode("latin-1")
    client.send_raw(bytes([IAC, SB, TELOPT_GMCP]) + body + bytes([IAC, SE]))


def items_sent(client) -> list[dict]:
    out = []
    for raw in client.subnegotiations(TELOPT_GMCP):
        package, _, payload = raw.decode("latin-1").partition(" ")
        if package == "Char.Items":
            out.append(json.loads(payload))
    return out


def entries(payload: dict) -> list[dict]:
    return list(payload.get("inventory", [])) + list(payload.get("equipment", []))


def ask_lines(mud, needle: str) -> list[str]:
    path = mud.root / "area" / "oracle.ask"
    try:
        text = path.read_text(encoding="latin-1")
    except OSError:
        return []
    return [line for line in text.splitlines() if needle in line]


# ------------------------------------------------------------------ source

class SourceTests(unittest.TestCase):
    def test_hooks_in_shared_files_are_small_and_marked(self) -> None:
        dungeon = src("dungeon.c")
        block = dungeon.index("phase 3b hooks: the town portal")
        before = dungeon[:block]
        # Outside its block, dungeon.c names the portal on five marked lines.
        lines = before.splitlines()
        calls = [i for i, line in enumerate(lines) if "dungeon_portal" in line
                 and "#include" not in line]
        self.assertEqual(len(calls), 5, [lines[i] for i in calls])
        # Each marked on its own line, the line after or the line before.
        for i in calls:
            self.assertIn("phase 3b", " ".join(lines[i - 2:i + 2]), lines[i])
        oracle_c = src("oracle.c")
        self.assertIn("dungeon_oracle_state( ch, dungeon, sizeof(dungeon) );", oracle_c)
        gmcp = src("gmcp.c")
        self.assertIn("dungeon_item_gmcp( obj, entry )", gmcp)
        self.assertIn("d->gmcp_dungeon", gmcp[gmcp.index("static uint32_t gmcp_items_signature("):])
        cmake = (ROOT / "CMakeLists.txt").read_text()
        for name in ("src/dungeon_portal.c", "src/dungeon_gmcp.c"):
            self.assertIn(name, cmake)
        # A portal keeps no room pointer: a freed floor's rooms are gone.
        portal = src("dungeon_portal.c")
        self.assertNotIn("ROOM_INDEX_DATA *room;", portal.split("typedef struct dportal")[1]
                         .split("} DPORTAL;")[0])
        self.assertIn("The boss is slain and the light home is open", portal)

    def test_help_guide_and_package_say_so(self) -> None:
        are = (ROOT / "area" / "dungeon.are").read_text(encoding="latin-1")
        self.assertIn("dungeon portal          a portal to the hall and back (once a floor)", are)
        self.assertIn("DUNGEON PORTAL, inside a run", are)
        guide = (ROOT / "wiki" / "oracle-update-dec-2026.md").read_text()
        for title in ("## Dungeons: the town portal (DUNGEON PORTAL)", "## Dungeons: Hard mode",
                      "## Dungeons: themes and boss affixes", "## The dungeon herald",
                      "## Dungeon maps: Mudlet floor maps and the tattered dungeon map"):
            self.assertIn(title, guide)
        self.assertNotIn("Hard mode is not\nopen yet", guide)
        self.assertNotIn("Not in the game yet", guide)
        # 1.5.22 brought the quality colours; later versions keep them.
        for path, pattern in (("mudlet/package/config.lua", r'version = "1\.5\.(\d+)"'),
                              ("mudlet/package/TimesOfChaos.xml",
                               r'tocMudlet\.version = "1\.5\.(\d+)"'),
                              ("src/gmcp.c", r'#define TOC_MUDLET_PACKAGE_VERSION "1\.5\.(\d+)"')):
            m = re.search(pattern, (ROOT / path).read_text(encoding="latin-1"))
            self.assertTrue(m and int(m.group(1)) >= 22, path)
        client = (ROOT / "wiki" / "game-client-guide.md").read_text()
        self.assertIn("adds a `dungeon` field to each dungeon\nitem in `Char.Items`", client)

    def test_the_items_pane_colours_by_quality(self) -> None:
        lua = shutil.which("lua") or shutil.which("lua5.4")
        if lua is None:
            self.skipTest("no lua")
        script = package_script()
        start = script.index("local QUALITY_COLOUR = {")
        end = script.index("function tocMudlet.onItems()")
        spec = ('tocMudlet = {}\nlocal P = { text = "#e7e9f2" }\n' + script[start:end] + '''
local function check(item, colour, note)
  assert(tocMudlet.itemColour(item) == colour, tostring(tocMudlet.itemColour(item)))
  assert(tocMudlet.itemNote(item) == note, "[" .. tocMudlet.itemNote(item) .. "]")
end
check({ name = "a dagger" }, "#e7e9f2", "")
check({ name = "x", dungeon = { quality = "legendary", rank = 5, bound = true,
        sockets = { "perfect emerald", "" }, power = "detect_hidden" } },
      "#ff8c1a", " (1/2 gems, bound, detect_hidden)")
check({ name = "x", dungeon = { quality = "rare", sockets = {} } }, "#ffd23f", "")
check({ name = "x", dungeon = { quality = "junk" } }, "#9d9d9d", "")
check({ name = "x", dungeon = { gem = "flawed ruby", grade = "flawed" } }, "#e7e9f2", "")
check({ name = "x", dungeon = "nonsense" }, "#e7e9f2", "")
print("ok")
''')
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "items_spec.lua"
            path.write_text(spec)
            done = subprocess.run([lua, str(path)], capture_output=True, text=True, timeout=30)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout.strip(), "ok")


# ---------------------------------------------------------------- the portal

@unittest.skipIf(SKIP is not None, SKIP or "")
class PortalLiveTests(unittest.TestCase):
    def test_the_town_portal(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpstaff", Levl=70, Room=HALL)
            make(mud, "Zpalpha", Levl=12, Room=HALL)
            make(mud, "Zpbeta", Levl=12, Room=HALL)
            make(mud, "Zpgamma", Levl=12, Room=HALL)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as alpha, \
                    mud.connect(timeout=120) as beta:
                login(staff, "Zpstaff", PW)
                login(alpha, "Zpalpha", PW)
                login(beta, "Zpbeta", PW)
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon portal", "You are not in a dungeon.")

                # Alpha's run; alpha stands in a room of floor 1 that is
                # neither its entry nor the guardian's, with a vault key and
                # a tattered map.
                alpha.must("dungeon start", "Mind the stairs")
                run_a = run_of(staff)
                f1 = floor_one(staff, run_a)
                room = next(v for v in range(f1["lo"], f1["lo"] + f1["rooms"])
                            if v not in (f1["entry"], f1["stairs"]))
                # The floor's creatures slain before alpha arrives: a fresh
                # level-12 file had a level-1 character's 20 hit points (it
                # has a level's now: live_mud.default_pools), and
                # an aggressive creature (or a champion pack, since the
                # dungeon events) standing in the room struck the moment
                # staff's TRANSFER landed -- twice in 18 runs to below zero,
                # and DUNGEON PORTAL then said "hurt far too bad".
                staff.sync(f"goto {room}")
                staff.must("dungeon clear", "slain")
                staff.sync(f"transfer zpalpha {room}")
                self.assertEqual(room_of(staff, "Zpalpha"), room)
                staff.must(f"load obj {KEY}", "You create")
                staff.must(f"load obj {MAP}", "You create")
                staff.must("give key zpalpha", "You give")
                staff.must("give map zpalpha", "You give")

                # Refused in a fight, with the template: the room's own
                # creatures are slain, and nothing else on a floor answers
                # to "dungeon" (the template's own word: "dungeon creature").
                staff.must(f"load mob {TEMPLATE_TRASH}", "You create")
                self.assertIn("Vnum: %d" % TEMPLATE_TRASH,
                              staff.must("stat mob dungeon", "Vnum:"))
                staff.sync("set char dungeon hp 30000")
                staff.sync("restore dungeon")
                alpha.sync("kill dungeon")
                alpha.must("dungeon portal", "Not while you are fighting.")
                self.assertEqual(room_of(staff, "Zpalpha"), room)
                staff.sync("purge dungeon")
                staff.sync(f"goto {HALL}")

                # Through: to the hall; key and map left where alpha stood.
                said = alpha.must("dungeon portal", "step through")
                self.assertIn("A tarnished vault key stays behind", said)
                self.assertIn("A tattered dungeon map stays behind", said)
                self.assertIn("Your portal waits here for 10 minutes", said)
                self.assertEqual(room_of(staff, "Zpalpha"), HALL)
                self.assertIn(room, keys_where(staff, KEY))
                self.assertIn(room, keys_where(staff, MAP))
                inv = alpha.sync("inventory")
                self.assertNotIn("vault key", inv)
                self.assertNotIn("tattered", inv)
                self.assertIn("for 10 more minutes", alpha.must("dungeon status", "floor 1"))

                # The run waits with it: nobody inside, yet no collapse set.
                advance(staff, ticks=2)
                self.assertEqual(collapse_of(staff, run_a), "not")
                self.assertIn("for 8 more minutes", alpha.must("dungeon status", "floor 1"))

                # The Oracle is told: the run, out of it, the portal, the wait.
                alpha.must("pray", "The Oracle's Sanctum")
                alpha.must("ask how far am i in my dungeon zqportal", "considering your question")
                state = ask_lines(mud, "zqportal")
                self.assertEqual(len(state), 1, state)
                m = re.search(r"\tSTATE:(.*)$", state[0])
                self.assertTrue(m, state[0])
                fields = dict(p.split(":", 1) for p in
                              re.search(r"dungeon=([^;]*);", m.group(1)).group(1).split("|"))
                self.assertEqual((fields["open"], fields["run"], fields["mode"], fields["floor"],
                                  fields["floors"], fields["inside"], fields["party"],
                                  fields["portal"], fields["hard_open"], fields["complete"]),
                                 ("1", "1", "normal", "1", "4", "0", "1", "8", "0", "0"))
                self.assertIn(fields["cooldown"], ("19", "20"))
                self.assertNotIn("boss", fields, "the boss is not known on floor 1")
                staff.sync(f"transfer zpalpha {HALL}")

                # Back through it: the very room, once; then one a floor.
                said = alpha.must("dungeon return", "You step back through your portal.")
                self.assertEqual(room_of(staff, "Zpalpha"), room)
                alpha.must("get key", "You get")
                alpha.must("get map", "You get")
                alpha.must("dungeon portal", "one a floor")
                self.assertEqual(room_of(staff, "Zpalpha"), room)

                # Beta's portal goes unused: it runs out, the run's collapse
                # clock starts, and RETURN takes beta to the floor's start.
                beta.must("dungeon start", "Mind the stairs")
                run_b = run_of(staff)
                self.assertNotEqual(run_a, run_b)
                entry_b = floor_one(staff, run_b)["entry"]
                beta.must("dungeon portal", "step through")
                advance(staff, ticks=9)
                self.assertIn("for 1 more minute:", beta.must("dungeon status", "floor 1"))
                self.assertEqual(collapse_of(staff, run_b), "not")
                mark = len(beta.transcript)
                beta.heard(mark)
                mark = len(beta.transcript)
                advance(staff, ticks=1)
                self.assertIn("Your portal flickers out.", beta.heard(mark))
                self.assertEqual(collapse_of(staff, run_b), "empty")
                beta.must("dungeon portal", "You have no portal open.")
                beta.must("dungeon return", "You make your way back down")
                self.assertEqual(room_of(staff, "Zpbeta"), entry_b)

                # The run's detail log: open, back and expired, by serial.
                advance(staff, ticks=1)         # flushed at the tick
                rows = []
                for path in (mud.root / "log" / "dungeons").glob("*.tsv"):
                    rows += [line for line in path.read_text(encoding="latin-1").splitlines()
                             if "\tportal\t" in line]
                actions = sorted(re.search(r"action=(\S+)", r).group(1) for r in rows)
                self.assertEqual(actions, ["back", "expired", "open", "open"], rows)
                self.assertTrue(any("left=2" in r for r in rows), rows)
                self.assertFalse([r for r in rows if "Zp" in r], "players by serial only")

            # Somebody who never ran: no dungeon in their question's state.
            with mud.connect(timeout=120) as gamma:
                login(gamma, "Zpgamma", PW)
                gamma.must("pray", "The Oracle's Sanctum")
                gamma.must("ask how far am i in my dungeon zqnever", "considering your question")
                line = ask_lines(mud, "zqnever")
                self.assertEqual(len(line), 1)
                self.assertIn("\tSTATE:room=", line[0])
                self.assertNotIn("dungeon=", line[0])


# ------------------------------------------------------------- GMCP items

@unittest.skipIf(SKIP is not None, SKIP or "")
class GmcpItemLiveTests(unittest.TestCase):
    def test_dungeon_items_carry_their_quality_only_for_dungeon_clients(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zpgstaff", Levl=70, Room=HALL)
            make(mud, "Zpgthief", Levl=30, Room=HALL, Cla=2)
            make(mud, "Zpgbare", Levl=30, Room=HALL, Cla=2)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as thief, \
                    mud.connect(timeout=120) as bare:
                thief.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
                gmcp_send(thief, "Core.Supports.Set", SUPPORTS)
                bare.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
                gmcp_send(bare, "Core.Supports.Set", BARE)
                login(staff, "Zpgstaff", PW)
                login(thief, "Zpgthief", PW)
                login(bare, "Zpgbare", PW)

                for _ in range(20):
                    made = staff.must("dungeon loot 30 legendary weapon thief", "You make")
                    if re.search(r"\(legendary, level 30, for a thief, [23] sockets\)", made):
                        break
                    staff.sync("drop legendary")
                    staff.sync("purge")
                n = int(re.search(r"for a thief, (\d) sockets", made).group(1))
                self.assertGreaterEqual(n, 2, made)
                staff.must("dungeon gem emerald perfect", "You make a perfect emerald")
                staff.must("dungeon gem ruby flawed", "You make a flawed ruby")
                for what in ("legendary", "perfect", "flawed"):
                    staff.must(f"give {what} zpgthief", "You give")
                staff.must("dungeon loot 30 rare", "You make")
                staff.must("give rare zpgbare", "You give")

                thief.sync("look")
                listing = entries(items_sent(thief)[-1])
                legend = [e for e in listing if e.get("dungeon", {}).get("quality") == "legendary"]
                self.assertEqual(len(legend), 1, listing)
                d = legend[0]["dungeon"]
                self.assertEqual((d["rank"], d["bound"], d["binds"], d["sockets"]),
                                 (5, False, True, [""] * n))
                self.assertTrue(isinstance(d.get("power"), str) and d["power"], d)
                gems = {e["dungeon"]["gem"]: e["dungeon"] for e in listing
                        if "gem" in e.get("dungeon", {})}
                self.assertEqual(gems["perfect emerald"],
                                 {"gem": "perfect emerald", "type": "emerald",
                                  "grade": "perfect", "level": 30})
                self.assertEqual(gems["flawed ruby"]["level"], 6)
                plain = [e for e in listing if "dungeon" not in e]
                self.assertTrue(plain, "a new character's own kit carries no dungeon field")

                # A stone set: the list is sent again, the socket filled.
                count = len(items_sent(thief))
                thief.must("socket perfect legendary", "sets a perfect emerald")
                thief.sync("look")
                self.assertGreater(len(items_sent(thief)), count)
                listing = entries(items_sent(thief)[-1])
                d = next(e["dungeon"] for e in listing
                         if e.get("dungeon", {}).get("quality") == "legendary")
                self.assertEqual(d["sockets"], ["perfect emerald"] + [""] * (n - 1))
                self.assertNotIn("perfect emerald",
                                 [e["dungeon"].get("gem") for e in listing if "dungeon" in e])
                # Worn, the equipment entry carries it too.
                if "You wield" in thief.sync("wield legendary"):
                    thief.sync("look")
                    worn = items_sent(thief)[-1]["equipment"]
                    self.assertTrue([e for e in worn
                                     if e.get("dungeon", {}).get("quality") == "legendary"],
                                    worn)

                # A client that never said "Dungeon 1": its list is as ever.
                bare.sync("look")
                sent = items_sent(bare)
                self.assertTrue(sent)
                self.assertFalse([e for p in sent for e in entries(p) if "dungeon" in e])
                self.assertIn("Char.Items", {raw.decode("latin-1").partition(" ")[0]
                                             for raw in bare.subnegotiations(TELOPT_GMCP)})
                # Taking it up sends the list again, with the field.
                count = len(sent)
                gmcp_send(bare, "Core.Supports.Add", '["Dungeon 1"]')
                bare.sync("look")
                self.assertGreater(len(items_sent(bare)), count)
                rare = [e for e in entries(items_sent(bare)[-1])
                        if e.get("dungeon", {}).get("quality") == "rare"]
                self.assertEqual(len(rare), 1)
                self.assertEqual(rare[0]["dungeon"]["rank"], 3)
                self.assertFalse(rare[0]["dungeon"]["binds"])


if __name__ == "__main__":
    unittest.main()
