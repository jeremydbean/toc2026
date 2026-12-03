"""log/progress.tsv: what leveling is made of (2026-10-22).

The watch log and the play journal could not say how long a fight took,
how much experience was actually accepted, or how often a hunt ended in a
flee -- only arrivals and adjacent timestamps, which measure nothing.
Every credited kill now writes a line with the encounter's length, the
base, rested and accepted experience and the group size, and a flee or a
player's death writes one too. The character is the file's numeric Id,
never a name, and the finest place written is the area file.
"""
from __future__ import annotations

import re
import sys
import time
import unittest

from live_mud import (SPARRING_GUARD, LiveMud, create_character, login, patch_player_file,
                      place_sparring_guard, room_of, skip_reason)

SKIP = skip_reason()
PW = "Zprogress1"
HALLS = 4202            # not safe
# The foes are the fixture world's sparring guard, which never moves: a
# handy smurf (104) and a construction worker (13428) were the foes until
# 2026-11-10, and either walked off between LOAD and KILL often enough to
# fail the module ("They aren't here"). One set to level 3 and one hit
# point stands for the smurf; one left as it is, for the worker.
SMURF = SPARRING_GUARD
WORKER = SPARRING_GUARD


def seen(client, since: int, text: str, timeout: float) -> bool:
    """Drain until text is in the transcript after `since`."""
    deadline = time.monotonic() + timeout
    while text not in client.transcript[since:]:
        if time.monotonic() > deadline:
            return False
        client.drain(0.5)
    return True


def run(client, command: str, settle: float = 1.2) -> str:
    client.drain(0.3)
    mark = len(client.transcript)
    client.send(command)
    client.drain(settle)
    return client.transcript[mark:]


@unittest.skipIf(SKIP is not None, SKIP or "")
class ProgressLogTests(unittest.TestCase):
    def test_a_kill_and_a_flee_are_recorded_without_a_name(self) -> None:
        with LiveMud(fixtures=True) as mud:
            # Level 5 against a level 3 smurf earns experience; a level 20
            # earns none (xp_compute's range is 3 - 20 + 3), which is the
            # second kill: a kill that pays nothing is logged too.
            for name, level in (("Zhunter", 5), ("Zsetter", 70)):
                with mud.connect(timeout=120) as client:
                    create_character(client, name, PW)
                    client.send("quit")
                    self.assertTrue(client.wait_closed())
                patch_player_file(mud, name, Levl=level, Room=HALLS,
                                  HMV="9000 9000 500 500 500 500", HMVP="9000 500 500")
            with mud.connect(timeout=120) as hunter, mud.connect(timeout=120) as setter:
                login(hunter, "Zhunter", PW)
                login(setter, "Zsetter", PW)
                setter.must("set char zhunter hitroll 40", "")
                setter.must(f"load mob {SMURF}", "You create")
                setter.must("set char sparring level 3", "")
                # One hit point: the first blow that lands kills.
                # SET sets the maximum; RESTORE brings it down to it.
                setter.must("set char sparring hp 1", "")
                setter.must("restore sparring", "")
                # Coin it carries when it falls: the last column (2026-11-05).
                setter.must("set char sparring gold 3", "Gold amount")
                hunter.buffer = ""
                run(hunter, "kill sparring", 1.0)
                hunter.expect("is DEAD", timeout=60)
                hunter.drain(1.0)

                run(setter, "advance zhunter 20", 1.5)
                setter.must(f"load mob {SMURF}", "You create")
                setter.must("set char sparring level 3", "")
                # SET sets the maximum; RESTORE brings it down to it.
                setter.must("set char sparring hp 1", "")
                setter.must("restore sparring", "")
                hunter.buffer = ""
                run(hunter, "kill sparring", 1.0)
                hunter.expect("is DEAD", timeout=60)
                hunter.drain(1.0)

                setter.must(f"load mob {WORKER}", "You create")
                run(hunter, "kill sparring", 1.0)
                # Watch everything since the first FLEE: a success that
                # arrives late lands in the next command's leading drain,
                # and a slice per command missed it and fled on and on.
                mark = len(hunter.transcript)
                for _ in range(30):
                    hunter.send("flee")
                    hunter.drain(2.0)
                    if "You flee from combat" in hunter.transcript[mark:]:
                        break
                else:
                    self.fail("thirty tries never fled:\n" + hunter.transcript[-1500:])
                run(setter, "peace", 0.5)
                for client in (hunter, setter):
                    client.send("quit")
                    client.wait_closed()
            text = (mud.root / "log" / "progress.tsv").read_text(encoding="latin-1")
            journal = (mud.root / "log" / "play.tsv").read_text(encoding="latin-1")
            # The character's serial: unique, where the file Id is not
            # (review of d19b0e92).
            hunter_id = next(line.split()[1] for line in
                             (mud.player_dir / "Zhunter").read_text(encoding="latin-1").splitlines()
                             if line.startswith("Serial "))

        rows = [line.split("\t") for line in text.splitlines()]
        # One reward row per player paid, one slain row per mobile death
        # (2026-11-10: a group kill read as one kill per member), joined
        # by the encounter id.
        kills = [r for r in rows if r[1] == "reward"]
        slain = [r for r in rows if r[1] == "slain"]
        flees = [r for r in rows if r[1] == "flee"]
        self.assertEqual(len(kills), 2, text)
        self.assertEqual(len(slain), 2, text)
        kill, unpaid = kills
        self.assertEqual(len(kill), 32, kill)
        self.assertEqual([r[11] for r in slain], [kill[25], unpaid[25]], text)
        self.assertRegex(kill[25], r"^\d+-\d+$")
        self.assertEqual(kill[26], "1", "one foe at the kill")
        self.assertEqual(kill[2], hunter_id)                  # the serial, not a name
        self.assertEqual((kill[3], kill[8], kill[9]), ("5", str(SMURF), "3"))
        self.assertTrue(kill[10].endswith(".are"), kill)       # an area file, never a room
        self.assertGreaterEqual(int(kill[11]), 0, "encounter length")
        self.assertGreater(int(kill[14]), 0, "accepted experience")
        self.assertEqual(kill[15], "1", "group size")
        # The fight's ledger (class review, 2026-10-26): guild, buffs worn,
        # damage dealt and taken, hit points recovered, mana spent --
        # numbers only.
        self.assertRegex(kill[16], r"^-?\d+$", "guild")
        self.assertRegex(kill[17], r"^(-|[TESH]+)$", "buffs")
        self.assertGreater(int(kill[18]), 0, "damage dealt")
        for col in kill[19:23]:
            self.assertRegex(col, r"^-?\d+$", kill)
        self.assertGreaterEqual(int(kill[20]), 0, "healing is only ever seen to rise")
        # Three gold set on the smurf, in copper, and whatever it rolled.
        self.assertGreaterEqual(int(kill[23]), 3 * 100 * 100, kill)
        self.assertRegex(unpaid[23], r"^\d+$", unpaid)
        # And the foe's maximum hit points (2026-11-10, balance).
        self.assertGreater(int(kill[24]), 0, kill)
        # Fifteen levels over the smurf: nothing earned, still recorded.
        self.assertEqual((unpaid[3], unpaid[8]), ("20", str(SMURF)), unpaid)
        self.assertEqual(int(unpaid[14]), 0, unpaid)
        self.assertEqual(len(flees), 1, text)
        self.assertEqual(flees[0][8], str(WORKER))
        # How much of the foe was left, its maximum, and what it cost.
        self.assertEqual(len(flees[0]), 15, flees[0])
        engaged = {r[11] for r in rows if r[1] == "engage"}
        self.assertIn(flees[0][14], engaged, "the flee names its encounter")
        self.assertNotIn("Zhunter", text)
        self.assertNotIn(str(HALLS), text)
        # The session says where the experience came from and went
        # (2026-11-05): the paid kill, and the ten a flee costs.
        session = [r for r in (line.split("\t") for line in journal.splitlines())
                   if len(r) > 2 and r[1] == "session" and r[2] == "Zhunter"][-1]
        exp = next(f for f in session if f.startswith("exp: "))
        self.assertRegex(exp, r"kills \+\d+", session)
        self.assertIn("flee -10", exp, session)


    def test_a_chase_is_one_encounter_and_every_fight_ends_in_a_row(self) -> None:
        """2026-11-14: 35 of the first 125 encounters had no outcome. A
        mobile that fled and was followed and fought again began a new
        encounter, with a new prediction against a wounded foe and a
        ledger begun at the second fight, and the first was never closed.
        Its flight is a "fled" row now, the chase carries the encounter
        on, and a fight that just stops (PEACE) is "parted"."""
        floor, gallery = 32700, 32701       # the sparring floor's one exit is north
        with LiveMud(fixtures=True) as mud:
            for name, level in (("Zchaser", 20), ("Zreferee", 70)):
                with mud.connect(timeout=120) as client:
                    create_character(client, name, PW)
                    client.send("quit")
                    self.assertTrue(client.wait_closed())
                patch_player_file(mud, name, Levl=level, Room=floor,
                                  HMV="9000 9000 500 500 500 500", HMVP="9000 500 500")
            with mud.connect(timeout=120) as chaser, mud.connect(timeout=120) as ref:
                login(chaser, "Zchaser", PW)
                login(ref, "Zreferee", PW)
                ref.must("set char zchaser hitroll 40", "")
                place_sparring_guard(ref, "Zreferee", floor)
                mark = len(chaser.transcript)
                chaser.send("kill sparring")
                # Until a blow has landed: a foe at full health is a new fight.
                self.assertTrue(seen(chaser, mark, "sparring guard", 30), chaser.transcript[-800:])
                chaser.drain(4.0)
                # Until a blow has landed (CI run 47053211298: every swing
                # missed, and the guard fled at 100%).
                for _ in range(20):
                    hp = re.search(r"Hp: (-?\d+)/(\d+)", ref.must("stat char sparring", "Hp:"))
                    if hp and int(hp.group(1)) < int(hp.group(2)):
                        break
                    chaser.drain(1.5)
                else:
                    self.fail("no blow landed on the guard:\n" + chaser.transcript[-800:])
                mark = len(ref.transcript)
                for _ in range(25):
                    ref.send("force sparring flee")
                    ref.drain(1.5)
                    if "has fled" in ref.transcript[mark:]:
                        break
                else:
                    self.fail("the guard never fled:\n" + ref.transcript[-1000:])
                self.assertEqual(gallery, room_of(ref, "sparring"))
                chaser.sync("north")
                mark = len(chaser.transcript)
                chaser.send("kill sparring")
                self.assertTrue(seen(chaser, mark, "sparring guard", 30), chaser.transcript[-800:])
                chaser.drain(3.0)
                ref.must(f"at {gallery} peace", "")
                for client in (chaser, ref):
                    client.send("quit")
                    client.wait_closed()
            text = (mud.root / "log" / "progress.tsv").read_text(encoding="latin-1")

        rows = [line.split("\t") for line in text.splitlines() if "\t" in line]
        guard = str(SPARRING_GUARD)
        engages = [r for r in rows if r[1] == "engage" and r[8] == guard]
        self.assertEqual(len(engages), 1, "the chase began a second encounter:\n" + text)
        enc = engages[0][11]
        fled = [r for r in rows if r[1] == "fled"]
        self.assertEqual(len(fled), 1, text)
        self.assertEqual(len(fled[0]), 15, fled[0])       # laid out as a flee row
        self.assertEqual(fled[0][14], enc)
        self.assertLess(int(fled[0][11]), 100, "fled hurt")
        parted = [r for r in rows if r[1] == "parted"]
        self.assertEqual(len(parted), 1, text)
        self.assertEqual((parted[0][14], parted[0][15]), (enc, "stopped"))
        self.assertNotIn("Zchaser", text)

    def test_reflected_damage_is_a_loss_not_negative_healing(self) -> None:
        """A foe's fire shield burns the attacker outside damage(): the
        ledger inferred healing as now - start + taken and wrote a negative
        heal with no heal cast (review, 2026-10-27). Losses outside damage()
        are counted where they happen now, and healing is only ever seen to
        rise."""
        with LiveMud(fixtures=True) as mud:
            for name, level in (("Zburner", 20), ("Zsetter", 70)):
                with mud.connect(timeout=120) as client:
                    create_character(client, name, PW)
                    client.send("quit")
                    self.assertTrue(client.wait_closed())
                patch_player_file(mud, name, Levl=level, Room=HALLS,
                                  HMV="9000 9000 500 500 500 500", HMVP="9000 500 500")
            with mud.connect(timeout=120) as hunter, mud.connect(timeout=120) as setter:
                login(hunter, "Zburner", PW)
                login(setter, "Zsetter", PW)
                setter.must("set char zburner hitroll 40", "")
                # A fire shield on its own, cast by staff: EMPOWER also gave
                # the guard divine protection, whose spared death began the
                # next fight before the test did, sometimes with no shield
                # (CI and local, 2026-11-11).
                setter.must("set skill zsetter 'fire shield' 100", "")

                def burning_guard() -> None:
                    """A guard with a fire shield, loaded again if the last
                    fight killed it."""
                    if "Vnum:" not in setter.sync("stat mob sparring", timeout=60):
                        setter.must(f"load mob {SMURF}", "You create")
                        # Low enough that the level 20 hunter's blows land
                        # (CI: a level 27 guard dodged and parried a minute
                        # of them), high enough to pay experience.
                        setter.must("set char sparring level 15", "")
                    if "Flaming Aura" not in setter.sync("stat mob sparring", timeout=60):
                        setter.sync("cast 'fire shield' sparring", timeout=60)
                    stat = setter.sync("stat mob sparring", timeout=60)
                    self.assertIn("fire shield", stat.lower(), stat)

                # Too many hit points to die by blows: it stands and burns
                # the hunter until staff end it at one hit point.
                burning_guard()
                # Each fight is fought until the aura has burned the hunter
                # before staff end it; the next fight starts a new ledger
                # (set_fighting).
                mark = len(hunter.transcript)
                for _ in range(3):
                    burning_guard()
                    setter.must("set char sparring hp 30000", "")
                    setter.must("restore sparring", "")
                    burn = len(hunter.transcript)
                    hunter.send("kill sparring")
                    # Waited for by the transcript since this fight began, not
                    # expect(): the death can come in the same burst as the
                    # aura, and expect() would have used it up (CI,
                    # 2026-11-10).
                    self.assertTrue(seen(hunter, burn, "Flaming Aura", 180),
                                    hunter.transcript[-1500:])
                    setter.must("set char sparring hp 1", "")
                    setter.must("restore sparring", "")
                    self.assertTrue(seen(hunter, burn, "is DEAD", 120),
                                    hunter.transcript[-1500:])
                    hunter.drain(2.0)
                    if "experience points" in hunter.transcript[mark:]:
                        break
                self.assertIn("experience points", hunter.transcript[mark:])
                for client in (hunter, setter):
                    client.send("quit")
                    client.wait_closed()
            text = (mud.root / "log" / "progress.tsv").read_text(encoding="latin-1")

        kills = [r for r in (line.split("\t") for line in text.splitlines()) if r[1] == "reward"]
        self.assertEqual(len(kills), 1, text)
        kill = kills[0]
        self.assertEqual(len(kill), 32, kill)
        taken, healed, direct = int(kill[19]), int(kill[20]), int(kill[22])
        self.assertGreater(direct, 0, f"the shield's burns are direct losses: {kill}")
        self.assertGreaterEqual(taken, direct, kill)
        self.assertGreaterEqual(healed, 0, kill)


class ProgressReportTests(unittest.TestCase):
    def test_the_report_aggregates_and_prints_no_ids(self) -> None:
        import io
        import sys
        from contextlib import redirect_stdout
        from datetime import datetime, timezone
        from pathlib import Path
        from types import SimpleNamespace
        sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
        import log_report

        text = ("1792700000\tkill\t4242\t30\t3\t0\t80\t100\t24112\t32\tcoven.are\t60000\t900\t0\t900\t1\n"
                "1792700100\tkill\t5353\t31\t0\t1\t60\t40\t24112\t32\tcoven.are\t60000\t800\t100\t900\t1\n"
                "1792700200\tflee\t5353\t31\t0\t1\t10\t40\t24112\t32\tcoven.are\n"
                "1792700300\tdeath\t4242\t30\t3\t0\t0\t0\t24112\t32\tcoven.are\n")
        summary = log_report.progress_summary(text, datetime(2026, 1, 1, tzinfo=timezone.utc))
        foe = summary["by_foe"][("coven.are", "24112", "32")]
        self.assertEqual((summary["characters"], foe["kills"], foe["xp"], foe["ms"]), (2, 2, 1800, 120000))
        area = summary["by_area"]["coven.are"]
        self.assertEqual((area["kills"], area["flee"], area["death"]), (2, 1, 1))

        original = log_report.git_show
        log_report.git_show = lambda ref, path: text
        try:
            out = io.StringIO()
            with redirect_stdout(out):
                log_report.progress_report(SimpleNamespace(ref="x"),
                                           datetime(2026, 1, 1, tzinfo=timezone.utc))
        finally:
            log_report.git_show = original
        printed = out.getvalue()
        self.assertIn("2 distinct characters", printed)
        self.assertIn("900", printed)               # 1800 xp over two combat minutes
        self.assertNotIn("4242", printed)
        self.assertNotIn("5353", printed)

    def test_an_untimed_kill_does_not_inflate_the_rate(self) -> None:
        """A kill with no measured encounter (-1, or 0) adds to the total
        experience but not to the rate: 100 xp over one timed minute is
        100 a minute, whatever the untimed 900 beside it (review,
        2026-10-22)."""
        from datetime import datetime, timezone
        from pathlib import Path
        sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
        import log_report

        text = ("1792700000\tkill\t4242\t30\t3\t0\t80\t100\t24112\t32\tcoven.are\t60000\t100\t0\t100\t1\n"
                "1792700100\tkill\t4242\t30\t3\t0\t80\t100\t24112\t32\tcoven.are\t-1\t900\t0\t900\t1\n"
                "1792700200\tkill\t4242\t30\t3\t0\t80\t100\t24112\t32\tcoven.are\t0\t50\t0\t50\t1\n")
        foe = log_report.progress_summary(text, datetime(2026, 1, 1, tzinfo=timezone.utc))[
            "by_foe"][("coven.are", "24112", "32")]
        self.assertEqual((foe["xp"], foe["timed_xp"], foe["ms"], foe["untimed"]), (1050, 100, 60000, 2))
        self.assertEqual(foe["timed_xp"] / (foe["ms"] / 60000), 100)

    def test_coin_carried_and_the_session_economy(self) -> None:
        """2026-11-05: a kill row's last column is the coin the foe
        carried, averaged per foe; a session's "spent on" and "exp"
        columns add up across sittings (a link loss and the quit after it
        counted once), and quest outcomes are priced in kills."""
        from datetime import datetime, timezone
        from pathlib import Path
        sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
        import log_report

        tail = "\t1\t-\t500\t20\t0\t0\t0"
        text = ("1792700000\tkill\t4242\t30\t3\t0\t80\t100\t24112\t32\tcoven.are\t60000\t900\t0\t900\t1"
                + tail + "\t30000\n"
                "1792700100\tkill\t4242\t30\t3\t0\t80\t100\t24112\t32\tcoven.are\t60000\t900\t0\t900\t1"
                + tail + "\t10000\n"
                # A row from before the column: counted as a kill, not as coin.
                "1792700200\tkill\t4242\t30\t3\t0\t80\t100\t24112\t32\tcoven.are\t60000\t900\t0\t900\t1\n")
        foe = log_report.progress_summary(text, datetime(2026, 1, 1, tzinfo=timezone.utc))[
            "by_foe"][("coven.are", "24112", "32")]
        self.assertEqual((foe["kills"], foe["coin"], foe["coined"]), (3, 40000, 2))

        def session(at, secs, how, spent, exp):
            return [str(at), "session", "Zeco", "30", "4207", "midgaard.are", how, f"{secs}s",
                    "+0 levels", "+0 exp", "+0 copper", "0 kills", "0 deaths", "0 quests",
                    "5 commands", "0 refused", "coin: none", f"spent on: {spent}", f"exp: {exp}"]
        rows = [
            # One sitting written twice: only the quit's totals count.
            session(1000, 100, "linkdead", "stash 1g", "kills +100"),
            session(1050, 150, "quit", "stash 1g, heal 5s", "kills +300, flee -10"),
            session(5000, 60, "quit", "stash 2g", "capped:kills +40"),
            ["1792700300", "outcome", "Zeco", "30", "4207", "midgaard.are", "quest-complete",
             "success", "-", "-", "rush qp=10->10 offered=50 daily=0->0 coin=+400000 kill=20000"
             " streak=2 level=30 target=3011"],
            ["1792700400", "outcome", "Zeco", "30", "4207", "midgaard.are", "quest-complete",
             "refusal", "-", "-", "ordinary qp=10->10 offered=0 daily=0->0 coin=+0 kill=20000"
             " streak=0 level=30 target=3011"],
        ]
        economy = log_report.economy_summary(rows)
        self.assertEqual(dict(economy["spent"]), {"stash": 30000, "heal": 500})
        self.assertEqual(dict(economy["exp"]), {"kills": 300, "flee": -10, "capped:kills": 40})
        self.assertEqual(economy["quests"], {"rush": {"n": 1, "coin": 400000, "kills": 20.0,
                                                      "priced": 1, "points": 50}})


if __name__ == "__main__":
    unittest.main()
