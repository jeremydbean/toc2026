"""An automatic deploy waits for players, not for staff (owner, 2026-11-29).

"is killuminati still skipped from the 'no one on' check?" -- nobody was:
the deploy read MSSP's PLAYERS, every playing descriptor, so the owner
online alone held it. The game now also sends MORTALS (players who are not
staff), and toc-auto-deploy asks toc-game-probe --mortals. A game too old
to send MORTALS is answered with PLAYERS, never taken for empty.
Synthetic characters only.
"""
from __future__ import annotations

import socket
import subprocess
import sys
import threading
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
ROOT = Path(__file__).resolve().parents[1]
PROBE = ROOT / "deploy" / "windows-vm" / "toc-game-probe"
PW = "Zprobepw1"


def probe(port: int, *flags: str) -> str:
    return subprocess.run([sys.executable, str(PROBE), *flags, "127.0.0.1", str(port)],
                          capture_output=True, text=True, timeout=30).stdout.strip()


class OldGameFallbackTests(unittest.TestCase):
    def test_a_game_without_mortals_is_answered_with_players(self) -> None:
        server = socket.socket()
        server.bind(("127.0.0.1", 0))
        server.listen(1)
        port = server.getsockname()[1]

        def answer() -> None:
            conn, _ = server.accept()
            with conn:
                conn.recv(16)
                conn.sendall(bytes([255, 250, 70, 1]) + b"PLAYERS" + bytes([2]) + b"2"
                             + bytes([255, 240]))

        threading.Thread(target=answer, daemon=True).start()
        self.addCleanup(server.close)
        self.assertEqual(probe(port, "--mortals"), "2")


@unittest.skipIf(SKIP is not None, SKIP or "")
class MortalsLiveTests(unittest.TestCase):
    def test_staff_alone_are_nobody_to_wait_for(self) -> None:
        with LiveMud() as mud:
            for name, level in (("Zstaffy", 70), ("Zmortal", 10)):
                with mud.connect(timeout=120) as setup:
                    create_character(setup, name, PW)
                    setup.send("quit")
                    self.assertTrue(setup.wait_closed())
                patch_player_file(mud, name, Levl=level)
            with mud.connect(timeout=120) as staff:
                login(staff, "Zstaffy", PW)
                staff.sync("scroll 0")
                self.assertEqual(probe(mud.port), "1", "PLAYERS counts everyone")
                self.assertEqual(probe(mud.port, "--mortals"), "0", "staff are not waited for")
                with mud.connect(timeout=120) as mortal:
                    login(mortal, "Zmortal", PW)
                    mortal.sync("scroll 0")
                    self.assertEqual(probe(mud.port), "2")
                    self.assertEqual(probe(mud.port, "--mortals"), "1")


if __name__ == "__main__":
    unittest.main()
