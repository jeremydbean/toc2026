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
import os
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
GUARD = 32700                  # the fixture sparring guard: a pet with hands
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
    """The fixture's sparring guard as a charmed pet (it can carry)."""
    path = mud.player_dir / owner
    text = path.read_text(encoding="latin-1")
    pet = ("#PET\nVnum %d\nName %s sparring guard~\nSex  0\nLevl 20\n"
           "AfBy %d\nHMV  200 200 100 100 100 100\nEnd\n\n" % (GUARD, keyword, CHARM))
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
                self.assertIn("closed", staff.sync("look in chest").lower())
                self.assertIn("locked", staff.sync("open chest").lower())
                staff.sync("set obj chest value1 0")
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

            # One vault roll a vault for each member, the absent one too; a
            # secret room's cache (Dec 2026) rolls as a vault does.
            made = len(first) + len(vaults) + len(re.findall(r"Secret \d+ \(cache\)", shown))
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


@unittest.skipIf(SKIP is not None, SKIP or "")
class VaultKeyTests(unittest.TestCase):
    """14: a key is its run's: another run's vault refuses it. LEAVE, a
    collapse and a login strip keys from the character and from a pet
    following them, in bags at any depth, wherever the pet stands; an
    ORDERed pet has nothing left to hand back."""

    def test_keys_stay_in_their_run(self) -> None:
        with LiveMud(clock="freeze", extra_env=ENV, fixtures=True) as mud:
            make(mud, "Zdvkstaff", Levl=70, Room=HALL)
            make(mud, "Zdvkowner", Levl=30, Room=HALL, Wimpy=0, AfBy=SIGHT)
            plant_pet(mud, "Zdvkowner", "zdvkpet")
            with mud.connect() as staff, mud.connect() as owner:
                login(staff, "Zdvkstaff", PW)
                login(owner, "Zdvkowner", PW)
                staff.must("dungeon on", "OPEN")
                staff.must("dungeon tune set timers start_cooldown 0", "Tuning now")
                self.assertEqual(room_of(staff, "zdvkpet"), HALL)

                # Run A: the pet comes too.
                owner.must("dungeon start", "Mind the stairs")
                run_a = run_of(staff)
                shown = stat(staff, run_a)
                fa = floor_of(shown, 1)
                vault_a = vaults_of(shown, fa)[0]
                self.assertEqual(room_of(staff, "zdvkpet"), fa["entry"])
                fetch_key(staff, fa)
                staff.must(f"transfer zdvkowner {vault_a['room']}", "")
                staff.must(f"transfer zdvkpet {vault_a['room']}", "")
                staff.sync(f"goto {vault_a['room']}")
                staff.must("give key zdvkowner", "You give")
                # A's key opens A's vault.
                owner.must(f"unlock {vault_a['way']}", "*Click*")
                owner.must(f"lock {vault_a['way']}", "*Click*")

                # Run B, staff's test run: A's key is refused at its vault;
                # B's own key opens it.
                staff.sync(f"goto {HALL}")
                staff.must("dungeon start test 30", "Mind the stairs")
                run_b = run_of(staff)
                shown = stat(staff, run_b)
                fb = floor_of(shown, 1)
                vault_b = vaults_of(shown, fb)[0]
                fetch_key(staff, fb)
                staff.must(f"transfer zdvkowner {vault_b['room']}", "")
                self.assertIn("You lack the key", owner.sync(f"unlock {vault_b['way']}"))
                self.assertTrue(vaults_of(stat(staff, run_b), fb)[0]["locked"],
                                "run A's key opened run B's vault")
                staff.sync(f"goto {vault_b['room']}")
                staff.must("give key zdvkowner", "You give")
                owner.must(f"unlock {vault_b['way']}", "*Click*")
                owner.must(f"lock {vault_b['way']}", "*Click*")
                owner.must("drop 1.key", "You drop")

                # The pet is given A's key, and another in a sack in a sack;
                # ORDERed, it hands one back, and is given it again.
                staff.must(f"transfer zdvkowner {vault_a['room']}", "")
                staff.sync(f"goto {vault_a['room']}")
                owner.must("give key zdvkpet", "You give")
                owner.must("order zdvkpet give key zdvkowner", "Ok.")
                self.assertIn("vault key", owner.sync("inventory"))
                owner.must("give key zdvkpet", "You give")
                self.nest_a_key(staff, "zdvkpet")
                self.assertEqual(len(self.keys_on(staff)), 2, keys_where(staff))

                # LEAVE, the pet left standing in run B: every key on it goes.
                staff.must(f"transfer zdvkpet {vault_b['room']}", "")
                owner.must("dungeon leave", "warden's hall")
                self.assertEqual(self.keys_on(staff), [], keys_where(staff))
                staff.must(f"transfer zdvkpet {HALL}", "")
                owner.sync("order zdvkpet give key zdvkowner")
                self.assertNotIn("vault key", owner.sync("inventory"))

                # A collapse: the pet beside its owner in a new run, keys
                # given to it there, the run closed.
                owner.must("dungeon start", "Mind the stairs")
                run_c = run_of(staff)
                fc = floor_of(stat(staff, run_c), 1)
                self.assertEqual(room_of(staff, "zdvkpet"), fc["entry"])
                staff.sync(f"goto {fc['entry']}")
                staff.must("load obj %d" % KEY, "You create")
                staff.must("give key zdvkpet", "You give")
                self.nest_a_key(staff, "zdvkpet")
                self.assertEqual(len(self.keys_on(staff)), 2, keys_where(staff))
                staff.must(f"dungeon close {run_c}", "closed")
                self.assertEqual(room_of(staff, "zdvkpet"), HALL)
                self.assertEqual(self.keys_on(staff), [], keys_where(staff))
                owner.send("quit")
                self.assertTrue(owner.wait_closed())

            # A login with no open run: a key in a sack in a sack is gone.
            path = mud.player_dir / "Zdvkowner"
            text = path.read_text(encoding="latin-1")
            planted = ("#O\nVnum %d\nNest 0\nWear -1\nLev 1\nCond 100\nEnd\n\n"
                       "#O\nVnum %d\nNest 1\nWear -1\nLev 1\nCond 100\nEnd\n\n"
                       "#O\nVnum %d\nNest 2\nWear -1\nLev 1\nCond 100\nEnd\n\n"
                       % (FIXTURE_SACK, FIXTURE_SACK, KEY))
            path.write_text(text.replace("#END", planted + "#END", 1), encoding="latin-1",
                            newline="")
            with mud.connect() as staff, mud.connect() as owner:
                login(staff, "Zdvkstaff", PW)
                login(owner, "Zdvkowner", PW)
                self.assertEqual(self.keys_on(staff), [], keys_where(staff))
                self.assertIn("fixture sack", owner.sync("inventory"))

    @staticmethod
    def nest_a_key(staff, holder: str) -> None:
        """A key in a sack in a sack, given to `holder`."""
        staff.must(f"load obj {FIXTURE_SACK}", "You create")
        staff.must(f"load obj {FIXTURE_SACK}", "You create")
        staff.must("load obj %d" % KEY, "You create")
        staff.must("open 1.sack", "Ok.")
        staff.must("open 2.sack", "Ok.")
        staff.must("put key 1.sack", "You put")
        staff.must("put 1.sack 2.sack", "You put")
        staff.must(f"give sack {holder}", "You give")

    @staticmethod
    def keys_on(staff) -> list[str]:
        return [w for w, _ in keys_where(staff) if "sparring guard" in w or "sack" in w
                or "Zdvkowner" in w]


@unittest.skipIf(SKIP is not None, SKIP or "")
class TuneResetTests(unittest.TestCase):
    """16: a RESET whose write fails leaves the settings and the count of
    unsaved changes exactly as they were."""

    def test_a_failed_reset_changes_nothing(self) -> None:
        with LiveMud(clock="freeze", extra_env={**ENV, "TOC_FAULT_FILE": "../fault.once"}) as mud:
            make(mud, "Zdvtstaff", Levl=70, Room=HALL)
            overrides = mud.root / "area" / "dungeon" / "tuning.live.dat"
            with mud.connect() as staff:
                login(staff, "Zdvtstaff", PW)
                staff.must("dungeon tune set timers collapse_empty 2", "Tuning now 17+t1")
                staff.must("dungeon tune save", "Saved to tuning.live.dat")
                saved = overrides.read_text()
                staff.must("dungeon tune set timers collapse_boss 3", "Tuning now 17+t1")
                staff.must("dungeon tune set features shrine 10", "Tuning now 17+t2")
                before = staff.must("dungeon tune show", "Tuning")
                self.assertIn("unsaved changes", before)
                # A folder the game cannot write in (root writes anyway).
                folder = overrides.parent
                if os.geteuid() != 0:
                    folder.chmod(0o555)
                    try:
                        said = staff.must("dungeon tune reset", "Refused")
                    finally:
                        folder.chmod(0o755)
                    self.assertEqual(staff.must("dungeon tune show", "Tuning"), before, said)
                    self.assertEqual(overrides.read_text(), saved)
                # The fault point, once each way.
                for reset in ("dungeon tune reset", "dungeon tune reset timers"):
                    (mud.root / "fault.once").write_text("dungeon-tune-write\n")
                    said = staff.must(reset, "Refused")
                    self.assertFalse((mud.root / "fault.once").exists(), said)
                    self.assertEqual(staff.must("dungeon tune show", "Tuning"), before, reset)
                    self.assertEqual(overrides.read_text(), saved)
                # Without the fault it goes through.
                staff.must("dungeon tune reset", "Overrides all cleared")
                self.assertIn("No overrides", staff.must("dungeon tune show", "Tuning"))
                self.assertNotIn("timers", overrides.read_text())


def state_files() -> list[str]:
    sync = (ROOT / "deploy" / "windows-vm" / "toc-state-sync").read_text()
    return re.search(r'STATE_FILES="([^"]*)"', sync).group(1).split()


DUNGEON_STATE = ("area/dungeon_switch.txt", "area/dungeon_runs.txt")


class StateSyncListTests(unittest.TestCase):
    """15: backed up by the state sync, never deployed over, never a
    trigger for CI, never copied into a test world."""

    def test_synced_and_never_deployed(self) -> None:
        import sys
        sys.path.insert(0, str(ROOT / "scripts" / "ci"))
        import classify  # noqa: E402
        files = state_files()
        deploy = (ROOT / "deploy" / "windows-vm" / "toc-deploy").read_text()
        runtime = deploy.split("runtime_txt=", 1)[1].split('"')[1].split()
        auto = (ROOT / "deploy" / "windows-vm" / "toc-auto-deploy").read_text()
        area_sync = (ROOT / "scripts" / "toc_sync_area.sh").read_text()
        area_runtime = area_sync.split("runtime_txt=", 1)[1].split('"')[1].split()
        workflow = (ROOT / ".github" / "workflows" / "validate.yml").read_text()
        ignored = re.findall(r"- '([^']+)'",
                             workflow[workflow.index("paths-ignore:"):
                                      workflow.index("pull_request:")])
        live = (ROOT / "tests" / "live_mud.py").read_text()
        for path in DUNGEON_STATE:
            name = path.split("/", 1)[1]
            self.assertIn(path, files)
            self.assertIn(name, runtime, "toc-deploy would copy git's over the host's")
            self.assertIn(name, area_runtime, "toc_sync_area.sh would copy it")
            self.assertIn(f":(exclude){path}", auto)
            self.assertIn(path, ignored)
            self.assertTrue(any(fnmatch.fnmatchcase(path, g) for g in classify.STATE_GLOBS))
            self.assertIn(path, classify.DEPLOY_EXCLUDES)
            self.assertIn(f'"{name}"', live)

    @unittest.skipUnless(shutil.which("rsync"), "rsync is required")
    def test_a_deploy_keeps_the_hosts_copies(self) -> None:
        deploy = (ROOT / "deploy" / "windows-vm" / "toc-deploy").read_text()
        head = deploy[deploy.index("runtime_txt="):]
        head = head[:head.index('"', head.index('"') + 1) + 1]
        fn = deploy[deploy.index("sync_code() {"):]
        fn = fn[:fn.index("\n}\n") + 3]
        area_sync = ROOT / "scripts" / "toc_sync_area.sh"
        with tempfile.TemporaryDirectory() as tmp:
            code, live = Path(tmp) / "code", Path(tmp) / "live"
            for tree in (code, live):
                (tree / "area").mkdir(parents=True)
            (code / "area" / "dungeon_switch.txt").write_text("closed\n")
            (code / "area" / "dungeon_runs.txt").write_text("next 2\n")
            (code / "area" / "other.txt").write_text("code\n")
            (code / "area" / "area.lst").write_text("$\n")
            (live / "area" / "dungeon_switch.txt").write_text("open\n")
            (live / "area" / "dungeon_runs.txt").write_text("next 9\nopen 8 1 1 0 10 3 5\n")
            subprocess.run(["sh", "-eu", "-c", head + "\n" + fn + f'\nsync_code "{code}" "{live}"\n'],
                           check=True)
            self.assertEqual((live / "area" / "dungeon_switch.txt").read_text(), "open\n")
            self.assertTrue((live / "area" / "dungeon_runs.txt").read_text().startswith("next 9"))
            self.assertEqual((live / "area" / "other.txt").read_text(), "code\n")
            # The area sync of the build tree does the same.
            subprocess.run(["sh", str(area_sync), str(code / "area"), str(live / "area")],
                           check=True, capture_output=True)
            self.assertEqual((live / "area" / "dungeon_switch.txt").read_text(), "open\n")
            self.assertTrue((live / "area" / "dungeon_runs.txt").read_text().startswith("next 9"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class RestoreTests(unittest.TestCase):
    """15: what toc-state-sync copies -- an open run's journal and the
    switch ON -- laid into a fresh world boots with the switch on, the run
    closed as a crash, and the member's wait refunded at login."""

    def test_a_restore_keeps_the_switch_and_the_journal(self) -> None:
        with tempfile.TemporaryDirectory() as backup:
            backup = Path(backup)
            with LiveMud(clock="freeze", extra_env=ENV) as mud:
                make(mud, "Zdvsstaff", Levl=70, Room=HALL)
                make(mud, "Zdvsmort", Levl=12, Room=HALL)
                with mud.connect() as staff, mud.connect() as mort:
                    login(staff, "Zdvsstaff", PW)
                    login(mort, "Zdvsmort", PW)
                    staff.must("dungeon on", "OPEN")
                    mort.must("dungeon start", "Mind the stairs")
                    run = run_of(staff)
                    mort.send("quit")
                    self.assertTrue(mort.wait_closed())
                # toc-state-sync's copy loop, as it runs on the host.
                for path in state_files() + ["player/Zdvsmort", "player/Zdvsstaff"]:
                    source = mud.root / path
                    if source.is_file():
                        (backup / path).parent.mkdir(parents=True, exist_ok=True)
                        shutil.copy2(source, backup / path)
            for path in DUNGEON_STATE:
                self.assertTrue((backup / path).is_file(), path)
            self.assertIn(f"open {run} ", (backup / "area" / "dungeon_runs.txt").read_text())
            with LiveMud(clock="freeze", extra_env=ENV) as mud:
                for path in state_files() + ["player/Zdvsmort", "player/Zdvsstaff"]:
                    if (backup / path).is_file():
                        shutil.copy2(backup / path, mud.root / path)
                mud.restart()
                ends = [row for row in (mud.root / "log" / "dungeons.tsv")
                        .read_text(encoding="latin-1").splitlines()
                        if f"\tend\trun={run}\t" in row]
                self.assertEqual(len(ends), 1, ends)
                self.assertIn("reason=crash", ends[0])
                with mud.connect() as mort:
                    login(mort, "Zdvsmort", PW)
                    self.assertIn("lost when the world stopped", mort.transcript)
                    # The switch is on (a mortal may start one) and the wait
                    # is refunded (start_cooldown is the shipped 20 minutes).
                    mort.must("dungeon start", "Mind the stairs")


if __name__ == "__main__":
    unittest.main()
