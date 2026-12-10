"""Scheduled Hermie visits, feature-discovery HINTS, and player QoL polish (Dec 9, 2026)."""

from __future__ import annotations

import sys
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "webadmin"))

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
PW = "Zhermhint1"
SQUARE = 2401
TEMPLE = 4208
MONK_TRAIN = 4805
MONK_SILENT = 4806
MONK_MOVE = 4807
SALIR_ROOM = 7599
NO_RECALL_ROOM = 28101


def make(mud: LiveMud, name: str, level: int = 10, room: int = TEMPLE, **extra) -> None:
    with mud.connect(timeout=120) as client:
        create_character(client, name, PW)
        client.send("quit")
        assert client.wait_closed()
    patch_player_file(mud, name, Levl=level, Room=room, **extra)


def wait_for(check, timeout: float = 35.0) -> bool:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if check():
            return True
        time.sleep(0.5)
    return False


class OraclePromptUnitTests(unittest.TestCase):
    def test_oracle_system_prompt_bans_context_leak_and_recommends_walkto(self) -> None:
        import oracle

        prompt = oracle._SYSTEM_RULES.lower()
        self.assertIn("your context", prompt)
        self.assertIn("walkto corpse", prompt)
        self.assertIn("walkto", prompt)


@unittest.skipIf(SKIP is not None, SKIP or "")
class HermieScheduleAndHintsLiveTests(unittest.TestCase):
    def test_hermie_scheduled_visit_echoes_and_flies_away(self) -> None:
        env = {
            "TOC_HERMIE_SCHED_DELAY": "10",
            "TOC_HERMIE_VISIT_SECONDS": "12",
        }
        with LiveMud(extra_env=env) as mud:
            make(mud, "Zhschedst", level=70, room=TEMPLE)
            make(mud, "Zhschedpl", level=10, room=TEMPLE)
            # Clear online.txt so restart doesn't trigger the restart-reward window,
            # then restart cleanly so the 10s scheduled-visit delay starts now.
            (mud.root / "log" / "online.txt").unlink(missing_ok=True)
            mud.restart()

            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as player:
                login(staff, "Zhschedst", PW)
                login(player, "Zhschedpl", PW)

                # Wait for Hermie to arrive at Center Oak Tree Square and echo to players
                self.assertTrue(
                    wait_for(lambda: "Hermie" in staff.sync(f"at {SQUARE} look", timeout=30), timeout=40),
                    "Hermie did not arrive at Oak Tree Square on schedule",
                )
                player.drain(1)
                self.assertIn("Hermie glides down into the center of Oak Tree Square", player.transcript)

                # WALKTO HERMIE finds her
                walk = player.sync("walkto hermie")
                self.assertIn("You set off for Hermie", walk)
                player.sync("walkto stop")

                # After her visit window expires, she flies away with a world echo
                self.assertTrue(
                    wait_for(lambda: "Hermie" not in staff.sync(f"at {SQUARE} look", timeout=30), timeout=40),
                    "Hermie did not fly away when the scheduled visit ended",
                )
                player.drain(1)
                self.assertIn("flies away from Oak Tree Square", player.transcript)

                player.send("quit")
                staff.send("quit")

    def test_hints_help_collisions_gain_practice_recall_and_walkto_corpse(self) -> None:
        env = {"TOC_HINT_COOLDOWN": "0"}
        with LiveMud(extra_env=env) as mud:
            make(mud, "Zhqolimm", level=70, room=TEMPLE)
            make(
                mud,
                "Zhqolpl",
                level=22,
                room=TEMPLE,
                Cla=4,        # monk
                Guild=4,      # monk guild
                Prac=45,
                Trai=2,
                Psionic=1,
            )
            # Give Zhqolpl psionic armor at 1% so `practice arm` at Salir can be tested
            pfile = mud.player_dir / "Zhqolpl"
            txt = pfile.read_text(encoding="latin-1")
            txt = txt.replace("End\n", "Sk 1 'psionic armor'\nEnd\n", 1)
            pfile.write_text(txt, encoding="latin-1")

            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as pl:
                login(staff, "Zhqolimm", PW)
                login(pl, "Zhqolpl", PW)
                pl.sync("scroll 0")

                # 1. HINTS lists untried features; using WIMPY removes WIMPY from untried list
                h1 = pl.sync("hints")
                self.assertIn("WIMPY", h1)
                self.assertIn("WALKTO", h1)
                pl.sync("wimpy 20")
                h2 = pl.sync("hints")
                self.assertNotIn("  WIMPY", h2)

                # 2. Failed HELP triggers one-time Oracle hint, then doesn't repeat
                nohelp1 = pl.sync("help zzzzznotaword")
                self.assertIn("Type PRAY to visit the Oracle", nohelp1)
                nohelp2 = pl.sync("help zzzzznotaword")
                self.assertNotIn("Type PRAY to visit the Oracle", nohelp2)

                # 3. HINTS OFF / ON persists cleanly
                self.assertIn("OFF", pl.sync("hints off"))
                self.assertIn("ON", pl.sync("hints on"))

                # 4. HELP prefix collisions: dun/dung -> DUNGEON, area -> AREAS, guild masters -> TRAINERS
                hdun = pl.sync("help dun")
                self.assertIn("DUNGEON", hdun)
                self.assertNotIn("HYRULE DUNGEONS", hdun)
                harea = pl.sync("help area")
                self.assertIn("AREAS", harea)
                self.assertNotIn("MAPS EXPLORATION", harea)
                hgm = pl.sync("help guild masters")
                self.assertIn("TRAINERS GUILDMASTERS", hgm)

                # 5. BUY at Temple healer explains HEAL
                buy_empty = pl.sync("buy")
                self.assertIn("This is a healer, not a shopkeeper", buy_empty)
                buy_buff = pl.sync("buy buff")
                self.assertIn("This is a healer, not a shopkeeper", buy_buff)

                # 6. Sleeping reply includes WAKE hint
                pl.sync("sleep")
                dream = pl.sync("look")
                self.assertIn("In your dreams, or what?", dream)
                self.assertIn("WAKE", dream)
                pl.sync("wake")

                # 7. Monk guild: `look man` finds masters, `gain` at stat trainer explains TRAIN,
                #    and `gain convert 20 practices` converts 2 trains at once
                staff.sync(f"transfer Zhqolpl {MONK_TRAIN}")
                self.assertIn("Grand Monk", pl.sync("look man"))
                gain_here = pl.sync("gain")
                self.assertIn("raises stats (TRAIN), not skills", gain_here)

                staff.sync(f"transfer Zhqolpl {MONK_SILENT}")
                self.assertIn("Silent Master", pl.sync("look man"))
                conv = pl.sync("gain convert 20 practices")
                self.assertIn("convert 20 practices into 2 training sessions", conv)

                staff.sync(f"transfer Zhqolpl {MONK_MOVE}")
                self.assertIn("Master of Movement", pl.sync("look man"))

                # 8. `practice arm` at Salir matches `psionic armor`
                staff.sync(f"transfer Zhqolpl {SALIR_ROOM}")
                prac = pl.sync("practice arm")
                self.assertIn("psionic armor", prac.lower())

                # 9. NO_RECALL room explains clearly while keeping "The Gods have forsaken you."
                staff.sync(f"transfer Zhqolpl {NO_RECALL_ROOM}")
                rec = pl.sync("recall")
                self.assertIn("The Gods have forsaken you.", rec)
                self.assertIn("blocks recall", rec)

                # 10. WALKTO CORPSE with no corpse reports clearly
                staff.sync(f"transfer Zhqolpl {TEMPLE}")
                wc = pl.sync("walkto corpse")
                self.assertIn("no corpse lying anywhere", wc)

                # 11. PRAY inside sanctum reminds about SAY/ASK and LEAVE
                pl.sync("pray")
                again = pl.sync("pray done")
                self.assertIn("You are already in her sanctum.", again)
                self.assertIn("LEAVE", again)

                pl.send("quit")
                staff.send("quit")


if __name__ == "__main__":
    unittest.main()
