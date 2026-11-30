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

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
PW = "Zafkpass1"
MARKED = "so you are marked AFK"
BACK = "Welcome back: you are no longer marked AFK."
SQUARE = 2401          # Oak Tree Square: NORTH and SOUTH walk out and back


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

    def test_an_afk_the_player_set_lifts_when_they_play_or_walk(self) -> None:
        """Owner, 2026-11-29: "if players flag themselves as AFK, when they
        move or begin to play, remove the AFK tag automatically so they
        can't avoid thieves and such by just sitting AFK by choice"."""
        with LiveMud(extra_env=self.ENV) as mud:
            with mud.connect(timeout=120) as setup:
                create_character(setup, "Zaway", PW)
                setup.send("quit")
                self.assertTrue(setup.wait_closed())
            with mud.connect(timeout=120) as pc:
                login(pc, "Zaway", PW)
                pc.sync("look")
                self.assertIn("You are now AFK: brb", pc.sync("afk brb"))
                # Repeats (LOOK, and SYNC's own TIME) are no sign of play.
                self.assertIn("[*AFK*]", pc.sync("look"))
                # A new command is.
                self.assertIn("You are back: AFK mode removed.", pc.sync("equipment"))
                self.assertNotIn("[*AFK*]", pc.sync("look"))
                # AFK itself still turns it on and off.
                self.assertIn("You are now in AFK mode", pc.sync("afk"))
                self.assertIn("AFK mode removed", pc.sync("afk"))
                self.assertNotIn("[*AFK*]", pc.sync("look"))
                # Walking off lifts it, even by a direction typed before.
                pc.sync("north")
                pc.sync("south")
                pc.sync("afk")
                self.assertIn("You are back: AFK mode removed.", pc.sync("north"))


    def make_at_square(self, mud, *names: str) -> None:
        for name in names:
            with mud.connect(timeout=120) as setup:
                create_character(setup, name, PW)
                setup.send("quit")
                self.assertTrue(setup.wait_closed())
            patch_player_file(mud, name, Room=SQUARE)

    def test_walking_is_play_even_by_the_same_two_directions(self) -> None:
        """Review, 2026-11-30: someone walking north and south was marked
        AFK while they changed rooms -- the directions were repeats, but
        the walking was play. A step their own command takes counts, and
        lifts an auto-AFK; a repeat that moves nobody still does not."""
        with LiveMud(extra_env=self.ENV) as mud:
            self.make_at_square(mud, "Zpacer")
            with mud.connect(timeout=120) as pc:
                login(pc, "Zpacer", PW)
                pc.sync("look")
                mark = len(pc.transcript)
                self.assertFalse(self.keep_sending(pc, ["north", "south"], 40, until=MARKED),
                                 pc.transcript[-1500:])
                walked = pc.transcript[mark:]
                self.assertNotIn("Alas, you cannot go that way", walked)
                self.assertGreater(walked.count("Oak Tree Square"), 5, walked[-1500:])
                # Standing still on repeats: marked, as before.
                self.assertTrue(self.keep_sending(pc, ["look", "time"], 40, until=MARKED),
                                pc.transcript[-1500:])
                # NORTH is a repeat, but the step it takes is play: back.
                self.assertIn(BACK, pc.sync("north"))
                self.assertNotIn("[*AFK*]", pc.sync("look"))

    def test_being_led_is_not_play(self) -> None:
        """A follower moved by the leader's command did not type it: only
        the walker's own steps count."""
        with LiveMud(extra_env=self.ENV) as mud:
            self.make_at_square(mud, "Zleader", "Zfollower")
            with mud.connect(timeout=120) as lead, mud.connect(timeout=120) as led:
                login(lead, "Zleader", PW)
                login(led, "Zfollower", PW)
                lead.sync("look")
                led.sync("follow zleader")
                led.sync("look")
                mark = len(led.transcript)
                deadline = time.time() + 40
                i = 0
                while time.time() < deadline and MARKED not in led.transcript[mark:]:
                    lead.send(["north", "south"][i % 2])
                    lead.send("say keeping on " + str(i))
                    i += 1
                    led.drain(1.5)
                self.assertIn(MARKED, led.transcript[mark:], led.transcript[-1500:])
                self.assertIn("Oak Tree Square", led.transcript[mark:], "they were led about")
                self.assertNotIn(MARKED, lead.transcript)


if __name__ == "__main__":
    unittest.main()
