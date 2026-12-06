"""Playing a linked character from the website, as the game sees it.

The bridge sends `WEBLOGIN <secret> <Name>` right behind its PROXY header.
The game writes a fresh secret to area/.weblogin.secret at every boot and
takes the line only on a connection that sent a header (which it accepts
only over loopback) and only with this boot's secret; then it skips that
one character's password. Everything else must be refused or treated as
an ordinary name -- above all, a website login must never fall back to the
name prompt and open some other character.
"""
from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from live_mud import (  # noqa: E402
    LiveMud,
    _enter_game,
    create_character,
    login,
    skip_reason,
)

SKIP = skip_reason()

NAME = "Zwebloginer"
PASSWORD = "Zwebpw123"
HEADER = "PROXY TCP4 203.0.113.40 127.0.0.1 51000 {port}"


@unittest.skipIf(SKIP is not None, SKIP or "")
class WebLoginTests(unittest.TestCase):
    def test_the_website_login_and_its_refusals(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as client:
                client.send(HEADER.format(port=mud.port))
                create_character(client, NAME, PASSWORD)
                client.send("quit")
                self.assertTrue(client.wait_closed())

            secret_file = mud.root / "area" / ".weblogin.secret"
            secret = secret_file.read_text(encoding="ascii").strip()
            self.assertRegex(secret, r"^[0-9a-f]{64}$")
            self.assertEqual(secret_file.stat().st_mode & 0o777, 0o600)

            # This boot's secret behind a header: in, with no password asked.
            with mud.connect() as client:
                client.send(HEADER.format(port=mud.port))
                client.send(f"WEBLOGIN {secret} {NAME.lower()}")
                _enter_game(client)
                self.assertNotIn("password:", client.transcript.lower())
                client.send("quit")
                self.assertTrue(client.wait_closed())
            self.assertRegex(mud.server_output(), rf"{NAME}@\S+ has connected from the website")

            # A wrong secret: refused and hung up.
            with mud.connect() as client:
                client.send(HEADER.format(port=mud.port))
                client.send(f"WEBLOGIN {'0' * 64} {NAME}")
                client.expect("website login has expired")
                self.assertTrue(client.wait_closed())

            # No header: the line is only a (bad) name, and nothing is skipped.
            with mud.connect() as client:
                client.expect("by what name", "name:")
                client.send(f"WEBLOGIN {secret} {NAME}")
                client.expect("name")
                self.assertNotIn("expired", client.transcript)
                client.send(NAME)
                client.expect("password")

            # A character that does not exist is not created from the website.
            with mud.connect() as client:
                client.send(HEADER.format(port=mud.port))
                client.send(f"WEBLOGIN {secret} Zneverwasone")
                client.expect("no longer exists")
                self.assertTrue(client.wait_closed())

            # "Connect anyway?" answered no: back at the name prompt, the
            # website login ends rather than taking another name.
            with mud.connect() as player:
                login(player, NAME, PASSWORD)
                with mud.connect() as web:
                    web.send(HEADER.format(port=mud.port))
                    web.send(f"WEBLOGIN {secret} {NAME}")
                    web.expect("connect anyway")
                    web.send("N")
                    web.expect("name")
                    web.send("Zsomeoneelse")
                    web.expect("play from the website again")
                    self.assertTrue(web.wait_closed())
                player.send("quit")
                self.assertTrue(player.wait_closed())


if __name__ == "__main__":
    unittest.main()
