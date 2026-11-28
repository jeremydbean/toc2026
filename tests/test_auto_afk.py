"""Auto-AFK (src/act_comm.c, owner 2026-11-28).

"can the afk marker be auto-enabled and smarter based on if a player
clearly isn't playing, but maybe their MUD client is typing repeated
commands to keep them from idling out?" and "then un-afk them automatically
when they begin typing different commands and is clearly playing?"

A command unlike the player's last few is play; repeats are not. Without
play for TOC_AUTOAFK_SECS the game marks them AFK, and their next new
command takes it off. An AFK they set themselves stays until they lift it.
Synthetic characters only.
"""
from __future__ import annotations

import time
import unittest

from live_mud import LiveMud, create_character, login, skip_reason

SKIP = skip_reason()
PW = "Zafkpass1"
MARKED = "so you are marked AFK"
BACK = "Welcome back: you are no longer marked AFK."


@unittest.skipIf(SKIP is not None, SKIP or "")
class AutoAfkTests(unittest.TestCase):
    ENV = {"TOC_AUTOAFK_SECS": "8", "TOC_TICK_PULSES": "8"}

    def keep_sending(self, client, commands, seconds: float, until: str | None = None) -> bool:
        """An anti-idle client: the same few commands, round and round."""
        deadline = time.time() + seconds
        mark = len(client.transcript)
        i = 0
        while time.time() < deadline:
            client.send(commands[i % len(commands)])
            i += 1
            client.drain(1.5)
            if until is not None and until in client.transcript[mark:]:
                return True
        return False

    def test_repeats_are_not_play_and_a_new_command_comes_back(self) -> None:
        with LiveMud(extra_env=self.ENV) as mud:
            with mud.connect(timeout=120) as setup:
                create_character(setup, "Zdozer", PW)
                setup.send("quit")
                self.assertTrue(setup.wait_closed())
            with mud.connect(timeout=120) as pc:
                login(pc, "Zdozer", PW)
                pc.sync("score")
                # Two commands over and over: marked AFK all the same.
                self.assertTrue(self.keep_sending(pc, ["look", "time"], 40, until=MARKED),
                                pc.transcript[-1500:])
                # LOOK is one of the repeats: the prompt still says AFK.
                self.assertIn("[*AFK*]", pc.sync("look"))
                # Still repeats: still AFK, no welcome back.
                mark = len(pc.transcript)
                self.keep_sending(pc, ["look", "time"], 6)
                self.assertNotIn(BACK, pc.transcript[mark:])
                # Something new: back at once.
                self.assertIn(BACK, pc.sync("inventory"))
                self.assertNotIn("[*AFK*]", pc.sync("look"))
                # Saying nothing at all for a while marks them too.
                mark = len(pc.transcript)
                deadline = time.time() + 40
                while time.time() < deadline and MARKED not in pc.transcript[mark:]:
                    pc.drain(1.0)
                self.assertIn(MARKED, pc.transcript[mark:])
                self.assertIn(BACK, pc.sync("equipment"))

    def test_an_afk_the_player_set_stays_theirs(self) -> None:
        with LiveMud(extra_env=self.ENV) as mud:
            with mud.connect(timeout=120) as setup:
                create_character(setup, "Zaway", PW)
                setup.send("quit")
                self.assertTrue(setup.wait_closed())
            with mud.connect(timeout=120) as pc:
                login(pc, "Zaway", PW)
                self.assertIn("You are now AFK: brb", pc.sync("afk brb"))
                reply = pc.sync("equipment") + pc.sync("say still here")
                self.assertNotIn(BACK, reply)
                self.assertIn("[*AFK*]", pc.sync("who"))
                self.assertIn("AFK mode removed", pc.sync("afk"))


if __name__ == "__main__":
    unittest.main()
