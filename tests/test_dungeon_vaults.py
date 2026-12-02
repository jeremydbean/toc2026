"""Random dungeons: the open review findings of Dec 2, 2026 (the agent notes,
"Open work as of Dec 2, 2026", items 3, 13, 14, 15 and 16).

- 3: a member who QUIT before a floor was made lost their vault roll on
  it (dungeon_member_drops skipped every member without a loaded
  character). The roll is owed and made into the vault's chest when they
  come back (DUNGEON RETURN, or JOIN again). A guardian's or the boss's
  drop goes to the members inside the run at the kill: one offline, or
  out in the hall, gets none.
- 13: a vault's iron door was walked through by PASS DOOR and ghost form
  and shattered by DOORBASH. Only its key opens it, from either side;
  ordinary doors are as they were.
- 14: a vault key opened every run's vaults (has_key matched the vnum)
  and left a run on a pet or charmie, or in a bag one carried. A key is
  bound to the run that made it, and LEAVE, a collapse and a login strip
  keys from the character and everything that follows them, at any
  depth of containers.
- 15: toc-state-sync never saved area/dungeon_switch.txt or
  area/dungeon_runs.txt, so a disaster restore lost the switch and the
  crash journal. Both are backed up and never deployed over; a restore
  boots with the switch as it was and the open run closed as a crash.
- 16: DUNGEON TUNE RESET changed the live tuning before writing
  tuning.live.dat; a failed write kept the changes and dropped the count
  of unsaved ones. The file is written first; a failure changes nothing.

Synthetic Z characters in disposable worlds.
"""
from __future__ import annotations

import fnmatch
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from live_mud import LiveMud, advance, create_character, login, patch_player_file, room_of, \
    skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zdungeon12"
HALL = 39800
KEY = 39800
LO, HI = 40000, 59999
SLOT, FLOOR_ROOMS = 160, 30
ENV = {"TOC_DUNGEON_ANY_ADDRESS": "1"}
PASS_DOOR = 1 << 20            # AFF_PASS_DOOR (U)
GHOST = 1 << 10                # AFF2_GHOST (K)
SIGHT = 512                    # infravision
LOCK_ROOM, BEYOND_LOCK = 32709, 32710   # tests/fixtures/area/ztestfix.are
FIXTURE_SACK = 32710
PONY = 2436                    # dresden.are: the pet shop's pony
CHARM = 1 << 18                # AFF_CHARM (S): a pet obeys ORDER
REFUSED_PASS = "only its key opens it"
REFUSED_BASH = "wants its key, not your shoulder"


TOUGH = {"HMV": "900 900 500 500 500 500", "HMVP": "900 500 500"}


def make(mud, name: str, **fields) -> None:
    fields = {**TOUGH, **fields}
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def plant_pet(mud, owner: str, keyword: str) -> None:
    path = mud.player_dir / owner
    text = path.read_text(encoding="latin-1")
    pet = ("#PET\nVnum %d\nName %s pony~\nSex  0\nLevl 1\n"
           "AfBy %d\nHMV  20 20 100 100 100 100\nEnd\n\n" % (PONY, keyword, CHARM))
    path.write_text(text.replace("#END", pet + "#END", 1), encoding="latin-1", newline="")


def stat(staff, run: str = "") -> str:
    return staff.must(("dungeon stat " + run).strip(), "Run #")


def run_of(staff) -> str:
    found = re.findall(r"^#(\d+)", staff.must("dungeon list", "Dungeons are"), re.M)
    assert found
    return found[-1]


def floor_of(text: str, n: int) -> dict:
    m = re.search(r"Floor %d: level (\d+), (\d+) rooms \(entry (\d+), stairs (\d+)\)" % n, text)
    assert m, text
    slot = int(re.search(r"slot (\d+)", text).group(1))
    lo = LO + slot * SLOT + (n - 1) * FLOOR_ROOMS
    return {"level": int(m.group(1)), "rooms": int(m.group(2)), "entry": int(m.group(3)),
            "stairs": int(m.group(4)), "lo": lo, "hi": lo + FLOOR_ROOMS - 1}


def vaults_of(text: str, floor: dict) -> list[dict]:
    """STAT's vault lines for a floor: the vault, its door's way and room."""
    found = []
    for vault, way, room, locked in re.findall(
            r"Vault (\d+), the door (\w+) of room (\d+)(, locked)?", text):
        if floor["lo"] <= int(vault) <= floor["hi"]:
            found.append({"vault": int(vault), "way": way, "room": int(room),
                          "locked": bool(locked)})
    assert found, text
    return found


BACK = {"north": "south", "south": "north", "east": "west", "west": "east"}


def keys_where(staff) -> list[tuple[str, int]]:
    """Every vault key in the world: (where, room)."""
    said = staff.sync(f"owhere {KEY}")
    return [(m.group(1), int(m.group(2)))
            for m in re.finditer(r"\[%d\] (.*?)(?:Room|room) \[\s*(\d+)\]" % KEY, said)]


def fetch_key(staff, floor: dict) -> None:
    """The floor's own key, made with it, into the staff's hands: the
    guardian slain (it may carry it), then taken from wherever it lies."""
    staff.sync(f"goto {floor['entry']}")
    staff.must("dungeon clear all", "slain")
    here = [(w, r) for w, r in keys_where(staff) if floor["lo"] <= r <= floor["hi"]]
    assert here, keys_where(staff)
    where, room = here[0]
    staff.sync(f"goto {room}")
    if where.strip() == "in":           # "in room [n]": on the floor
        staff.must("get key", "You get")
        return
    for n in range(1, 30):
        said = staff.sync(f"get key {n}.corpse")
        if "You get" in said:
            return
    raise AssertionError(f"no corpse in {room} held the key: {where}")


def loot_rows(mud, run: str) -> list[str]:
    rows = []
    for path in (mud.root / "log" / "dungeons").glob(f"*-{run}.tsv"):
        rows += [line for line in path.read_text(encoding="latin-1").splitlines()
                 if line.split("\t")[1:2] == ["loot"]]
    return rows


def serial_of(text: str, name: str) -> str:
    m = re.search(r"%s\s+serial (\d+)" % name, text)
    assert m, text
    return m.group(1)


@unittest.skipIf(SKIP is not None, SKIP or "")
class VaultRollTests(unittest.TestCase):
    """3: QUIT, the floor with the vault made, RETURN: the vault holds
    their roll. The guardian's drop went only to the member inside."""

    def test_a_quit_member_keeps_their_vault_roll(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV) as mud:
            make(mud, "Zdvrstaff", Levl=70, Room=HALL)
            make(mud, "Zdvrthief", Cla=2, Gui=2, Levl=30, Room=HALL, Wimpy=0)
            make(mud, "Zdvrpal", Levl=30, Room=HALL, Wimpy=0)
            with mud.connect() as staff, mud.connect() as thief:
                login(staff, "Zdvrstaff", PW)
                login(thief, "Zdvrthief", PW)
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                with mud.connect() as pal:
                    login(pal, "Zdvrpal", PW)
                    pal.must("follow zdvrthief", "")
                    thief.must("group zdvrpal", "")
                    thief.must("dungeon start", "Mind the stairs")
                    run = run_of(staff)
                    shown = stat(staff, run)
                    f1 = floor_of(shown, 1)
                    first = vaults_of(shown, f1)
                    self.assertEqual(room_of(staff, "Zdvrpal"), f1["entry"])
                    pal.send("quit")
                    self.assertTrue(pal.wait_closed())
                shown = stat(staff, run)
                thief_serial = serial_of(shown, "Zdvrthief")
                pal_serial = serial_of(shown, "Zdvrpal")
                # The guardian falls with the pal offline; the thief, inside,
                # takes the stair down and floor 2 (with its vaults) is made.
                staff.sync(f"goto {f1['entry']}")
                staff.must("dungeon clear all", "slain")
                staff.must(f"transfer zdvrthief {f1['stairs']}", "")
                thief.sync("down")
                shown = stat(staff, run)
                f2 = floor_of(shown, 2)
                self.assertEqual(room_of(staff, "Zdvrthief"), f2["entry"])
                vaults = vaults_of(shown, f2)
                staff.sync(f"goto {vaults[0]['vault']}")
                before = staff.sync("look in chest")
                staff.sync(f"goto {HALL}")
                with mud.connect() as pal:
                    login(pal, "Zdvrpal", PW)
                    said = pal.must("dungeon return", "back down")
                    self.assertIn("Found for you:", said)
                    self.assertEqual(room_of(staff, "Zdvrpal"), f2["entry"])
                    staff.sync(f"goto {vaults[0]['vault']}")
                    after = staff.sync("look in chest")
                    self.assertGreater(len(after.splitlines()), len(before.splitlines()),
                                       (before, after))
                    staff.sync(f"goto {HALL}")
                    staff.must(f"dungeon close {run}", "closed")
            rows = loot_rows(mud, run)

            def count(source: str, serial: str) -> int:
                return sum(1 for r in rows if f"source={source} " in r
                           and f" owner={serial} " in r)

            # One vault roll a vault for each member, the absent one too.
            made = len(first) + len(vaults)
            self.assertEqual(count("vault", thief_serial), made, rows)
            self.assertEqual(count("vault", pal_serial), made, rows)
            # The guardian's drop: the member inside only.
            self.assertGreaterEqual(count("mini", thief_serial), 1, rows)
            self.assertEqual(count("mini", pal_serial), 0, rows)


@unittest.skipIf(SKIP is not None, SKIP or "")
class VaultDoorTests(unittest.TestCase):
    """13: PASS DOOR, ghost form, DOORBASH and PICK are refused at a vault,
    into it and out of it; its own key opens it; an ordinary door is as
    it was."""

    def test_only_the_key_opens_a_vault(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV, fixtures=True) as mud:
            make(mud, "Zdvdstaff", Levl=70, Room=HALL)
            make(mud, "Zdvdpasser", Levl=30, Room=HALL, Wimpy=0, AfBy=SIGHT | PASS_DOOR,
                 Sk="100 'door bash'")
            make(mud, "Zdvdspirit", Levl=30, Room=HALL, Wimpy=0, AfBy=SIGHT, AfBy2=GHOST)
            make(mud, "Zdvdpicker", Cla=2, Gui=2, Levl=30, Room=HALL, Wimpy=0, AfBy=SIGHT,
                 Sk="100 'pick lock'")
            with mud.connect() as staff, mud.connect() as passer, mud.connect() as spirit, \
                    mud.connect() as picker:
                login(staff, "Zdvdstaff", PW)
                login(passer, "Zdvdpasser", PW)
                login(spirit, "Zdvdspirit", PW)
                login(picker, "Zdvdpicker", PW)
                # Ghost form hides from anybody without detect invisible:
                # staff see by holy light, and transfer the spirit about
                # (it walks the run without being a member of it).
                staff.must("holylight", "Holy light mode on")
                staff.must("dungeon on", "OPEN")
                picker.must("follow zdvdpasser", "")
                passer.must("group zdvdpicker", "")
                passer.must("dungeon start", "Mind the stairs")
                run = run_of(staff)
                shown = stat(staff, run)
                f1 = floor_of(shown, 1)
                vault = vaults_of(shown, f1)[0]
                self.assertTrue(vault["locked"], vault)
                way, back = vault["way"], BACK[vault["way"]]
                staff.sync(f"goto {f1['entry']}")
                staff.must("dungeon clear all", "slain")

                # From outside: nothing but the key.
                for name, client in (("zdvdpasser", passer), ("zdvdspirit", spirit)):
                    staff.must(f"transfer {name} {vault['room']}", "")
                    said = client.sync(way)
                    self.assertIn(REFUSED_PASS, said, said)
                    self.assertEqual(room_of(staff, name), vault["room"], said)
                said = passer.sync(f"doorbash {way}")
                self.assertIn(REFUSED_BASH, said, said)
                staff.must(f"transfer zdvdpicker {vault['room']}", "")
                self.assertIn("beyond any pick", picker.sync(f"pick {way}"))
                self.assertIn("You lack the key", picker.sync(f"unlock {way}"))
                self.assertTrue(vaults_of(stat(staff, run), f1)[0]["locked"])

                # From inside: the same.
                for name, client in (("zdvdpasser", passer), ("zdvdspirit", spirit)):
                    staff.must(f"transfer {name} {vault['vault']}", "")
                    said = client.sync(back)
                    self.assertIn(REFUSED_PASS, said, said)
                    self.assertEqual(room_of(staff, name), vault["vault"], said)
                said = passer.sync(f"doorbash {back}")
                self.assertIn(REFUSED_BASH, said, said)
                self.assertTrue(vaults_of(stat(staff, run), f1)[0]["locked"])

                # The run's own key opens it.
                fetch_key(staff, f1)
                staff.sync(f"goto {vault['room']}")
                staff.must("give key zdvdpicker", "You give")
                picker.must(f"unlock {way}", "*Click*")
                picker.must(f"open {way}", "Ok.")
                picker.sync(way)
                self.assertEqual(room_of(staff, "Zdvdpicker"), vault["vault"])

                # An ordinary door: PASS DOOR and ghost form go through it,
                # DOORBASH breaks it.
                staff.sync(f"goto {LOCK_ROOM}")
                for name, client in (("zdvdpasser", passer), ("zdvdspirit", spirit)):
                    staff.must(f"transfer {name} {LOCK_ROOM}", "")
                    self.assertIn("The door is closed", staff.sync("look south"))
                    client.sync("south")
                    self.assertEqual(room_of(staff, name), BEYOND_LOCK)
                staff.must(f"transfer zdvdpasser {LOCK_ROOM}", "")
                staff.must("set skill zdvdpasser 'door bash' 100", "set to", "is now")
                for _ in range(10):
                    said = passer.sync("doorbash south")
                    if "shatters" in said:
                        break
                    passer.sync("stand")
                self.assertIn("shatters", said)


if __name__ == "__main__":
    unittest.main()
