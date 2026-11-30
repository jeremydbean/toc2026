"""The giant turkey of Pilgrim's Bounty (src/disaster.c, owner 2026-11-24).

"change the dragon disaster to a giant turkey for thanksgiving and make it
more common he comes and picks you up, i'd like the players we have to see
it", "only picking up level 40+ and make the gear scale also", "have the
turkey do some funny things during fight", and "1% isn't good enough for
the holiday. make it likely to happen without doing it multiple times per
player ruining their play".

So in Pilgrim's Bounty the dragon is a giant turkey that visits every
mortal of level 40 or more once, a while into their play, and never twice
that holiday; it is scaled to them, clowns about in the fight, and drops a
piece of its own gear made for their level. Synthetic characters only.
"""
from __future__ import annotations

import os
import pathlib
import re
import signal
import time
import unittest

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
ROOT = pathlib.Path(__file__).resolve().parents[1]
PW = "Zturkey1"
SQUARE = 2401            # Center of Oak Tree Square: outdoors, not safe
TEMPLE = 4207
QUIET_ROOM = 32700       # the fixture world's sparring floor: joined to nothing
SOURCE = (ROOT / "src" / "disaster.c").read_text(encoding="latin-1")
GEAR = {"Drumstick of Destiny": "drumstick", "gravy-boat helm": "gravy",
        "cloak of turkey feathers": "cloak", "Wishbone of Second Helpings": "wishbone",
        "Golden Wattle": "wattle"}


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as client:
        create_character(client, name, PW)
        client.send("quit")
        if not client.wait_closed():
            raise AssertionError(f"{name} did not leave the world")
    patch_player_file(mud, name, **fields)


def wait_for(client, text: str, seconds: float) -> bool:
    deadline = time.time() + seconds
    while time.time() < deadline:
        client.drain(1.0)
        if text in client.transcript:
            return True
    return False


class TurkeySourceTests(unittest.TestCase):
    def body(self, signature: str) -> str:
        text = SOURCE[SOURCE.index(signature):]
        return text[:text.index("\n}\n")]

    def test_once_a_holiday_level_40_and_not_from_the_disaster_roll(self) -> None:
        update = self.body("static void turkey_update(")
        self.assertIn("fch->pcdata->turkey_year == year", update)
        self.assertIn("current_time - fch->pcdata->session_logon < grace", update)
        self.assertIn("#define TURKEY_MIN_LEVEL     40", SOURCE)
        self.assertIn("vch->level >= TURKEY_MIN_LEVEL", self.body("static bool turkey_can_snatch("))
        self.assertIn("!IS_SET(vch->act, PLR_AFK)", self.body("static bool turkey_can_snatch("))
        self.assertIn("afk_playing_within( vch,", self.body("static bool turkey_can_snatch("))
        self.assertIn("turkey_refund_unseen( );", self.body("static void dragon_update("))
        self.assertIn("!( type == DISASTER_DRAGON && turkey_season( ) )",
                      self.body("void disaster_update( void )"))
        save = (ROOT / "src" / "save.c").read_text(encoding="latin-1")
        self.assertIn('fprintf( fp, "Turkey %d\\n", ch->pcdata->turkey_year );', save)
        self.assertIn('KEY( "Turkey",\tch->pcdata->turkey_year, fread_number( fp ) );', save)

    def test_an_unseen_visit_is_judged_by_the_last_new_line_not_the_second(self) -> None:
        # CI, 2026-11-29: a say processed in the same second as the snatch,
        # just before it, read as typed after it (played_at >= the snatch
        # second), so the visit was not given back and the live test above
        # waited for a "left in a huff" that never came.
        # Review, 2026-11-30: by the play count, which a step the prey's own
        # command takes moves too, as it keeps them from auto-AFK.
        refund = self.body("static void turkey_refund_unseen(")
        self.assertIn("prey->pcdata->afk_activity != dragon_prey_line", refund)
        # CI, 2026-11-30: a say sent as it struck was read in the pulse
        # after; only play past the reaction window answers it.
        self.assertIn("prey->pcdata->played_at > dragon_snatched_at + TURKEY_REACT", refund)
        self.assertIn("dragon_snatched_at = current_time;", self.body("static bool dragon_snatch("))
        snatch = self.body("static bool dragon_snatch(")
        self.assertIn("dragon_prey_line = prey->pcdata != NULL ? prey->pcdata->afk_activity : 0;",
                      snatch)
        moved = (ROOT / "src" / "act_comm.c").read_text(encoding="latin-1")
        moved = moved[moved.index("void afk_note_moved("):]
        self.assertIn("pc->afk_activity++;", moved[:moved.index("\n}\n")])

    def test_the_pop_up_timer_and_no_dragon_achievements(self) -> None:
        self.assertIn("pop-up timer", self.body("static bool spec_giant_turkey("))
        slain = self.body("void disaster_dragon_slain(")
        self.assertIn("!dragon_is_turkey", slain)


@unittest.skipIf(SKIP is not None, SKIP or "")
class TurkeyLiveTests(unittest.TestCase):
    ENV = {"TOC_SEASON": "pilgrim", "TOC_TURKEY": "on", "TOC_TURKEY_ODDS": "1",
           "TOC_TURKEY_GRACE": "0", "TOC_TURKEY_GAP": "0", "TOC_TURKEY_GAGS": "100",
           "TOC_DRAGON_WAIT": "90"}

    def test_it_visits_once_scales_clowns_and_drops_gear_for_the_level(self) -> None:
        with LiveMud(extra_env=self.ENV, fixtures=True) as mud:
            make(mud, "Zcarver", Levl=70, Room=TEMPLE)
            make(mud, "Zgobble", Levl=45, Room=SQUARE, AfBy=512,
                 HMV="3000 3000 1000 1000 1000 1000", HMVP="3000 1000 1000")
            make(mud, "Zpoult", Levl=39, Room=SQUARE)
            with mud.connect(timeout=120) as imm, mud.connect(timeout=120) as prey, \
                    mud.connect(timeout=120) as young:
                for client, name in ((imm, "Zcarver"), (prey, "Zgobble"), (young, "Zpoult")):
                    login(client, name, PW)
                    client.sync("scroll 0")
                imm.sync("holylight")

                # It comes on its own, for the level 45, within a few cycles.
                self.assertTrue(wait_for(prey, "GOBBLE GOBBLE GOBBLE", 40), prey.transcript[-1500:])
                self.assertIn("KILL TURKEY", prey.transcript)
                self.assertIn("not on the menu", prey.transcript)
                status = imm.sync("disaster")
                self.assertRegex(status, r"giant turkey \(level 47\) waits in room \d+ with Zgobble")

                # The fight, where nothing can walk in: it clowns about.
                imm.sync("goto zgobble")
                imm.must(f"transfer turkey {QUIET_ROOM}", "Ok.")
                imm.must(f"transfer zgobble {QUIET_ROOM}", "Ok.")
                imm.must(f"goto {QUIET_ROOM}", "Sparring Floor")
                mark = len(prey.transcript)
                prey.send("kill turkey")
                gags = ("cranberry sauce", "feathers", "plays dead", "chickens", "pilgrim hat",
                        "gravy boat", "LOOK! A HAM!", "birds fall out of trees", "baster",
                        "trips over its own wattle")
                deadline = time.time() + 30
                while time.time() < deadline:
                    prey.drain(1.0)
                    if any(g in prey.transcript[mark:] for g in gags):
                        break
                fought = prey.transcript[mark:]
                self.assertTrue(any(g in fought for g in gags), fought[-1500:])

                # Slain: coin, dinner, and its gear made for level 45.
                slain = imm.sync("slay turkey")
                self.assertIn("feast's worth of loot", slain + prey.transcript[-800:])
                corpse = imm.sync("look in corpse")
                self.assertIn("plate of roast turkey", corpse)
                dropped = [kw for short, kw in GEAR.items() if short in corpse]
                self.assertTrue(dropped, corpse)
                imm.sync("get all corpse")
                stat = imm.sync(f"stat obj {dropped[0]}")
                self.assertIn("Level: 45", stat)
                # "Affects hit roll by 4, level 45." -- made for the level.
                self.assertRegex(stat, r"Affects [a-z ]+ by -?\d+, level 45\.")

                # Never twice in a holiday; never below level 40.
                mark = len(prey.transcript)
                young_mark = len(young.transcript)
                imm.must(f"transfer zgobble {SQUARE}", "Ok.")
                prey.drain(25.0)
                self.assertNotIn("GOBBLE GOBBLE GOBBLE", prey.transcript[mark:])
                self.assertNotIn("GOBBLE GOBBLE GOBBLE", young.transcript)
                self.assertIn("cannot reach them", imm.sync("disaster dragon zpoult"))
                # QUIT saves, for certain: SAVE can be refused as too soon
                # (CI, 2026-11-24: the file read was the login's save).
                prey.send("quit")
                self.assertTrue(prey.wait_closed())
            saved = (mud.player_dir / "Zgobble").read_text(encoding="latin-1")
            log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1")
        self.assertRegex(saved, r"\nTurkey 20\d\d\n")
        self.assertIn("Giant turkey: snatched Zgobble (level 45)", log)
        self.assertEqual(log.count("Giant turkey: snatched"), 1)
        self.assertRegex(log, r"Giant turkey: slain by Zcarver, dropping [^\n]*(Drumstick|gravy|"
                              r"turkey feathers|Wishbone|Wattle)")

    def test_a_crash_right_after_the_visit_does_not_bring_a_second(self) -> None:
        """Review, 2026-11-24: turkey_year was set when the turkey came but
        not saved until the next autosave, up to a minute or more later; a
        crash in that window, and the restored character was visited again
        that holiday. It is saved at once -- save_char_obj writes a temp
        file, flushes it and renames it, so a failed save leaves the old
        file as it was."""
        with LiveMud(extra_env=self.ENV) as mud:
            make(mud, "Zgobble", Levl=45, Room=SQUARE)
            with mud.connect(timeout=120) as prey:
                login(prey, "Zgobble", PW)
                self.assertTrue(wait_for(prey, "GOBBLE GOBBLE GOBBLE", 40), prey.transcript[-1500:])
                # At once: well inside any autosave's tick.
                os.kill(mud.proc.pid, signal.SIGKILL)
                mud.proc.wait(timeout=15)
            saved = (mud.player_dir / "Zgobble").read_text(encoding="latin-1")
            self.assertRegex(saved, r"\nTurkey 20\d\d\n", "the visit was on the disk before the crash")
            mud.restart()
            with mud.connect(timeout=120) as prey:
                login(prey, "Zgobble", PW)
                prey.drain(25.0)
                self.assertNotIn("GOBBLE GOBBLE GOBBLE", prey.transcript, "no second visit")

    def test_it_passes_over_an_idler_and_gives_an_unseen_visit_back(self) -> None:
        """Owner, 2026-11-28: it carried off a player who had stopped
        typing, waited, and left; the visit was spent unseen. It passes over
        anyone who has not typed a new command for TOC_TURKEY_IDLE seconds,
        and a visit that ends unfought before its prey types anything new is
        given back -- once they type, it may come again. One they answer
        counts."""
        # Roomy windows: CI runs several worlds at once on one runner, and a
        # loaded game's disaster cycle comes round late (CI, 2026-11-29).
        env = dict(self.ENV, TOC_TURKEY_GRACE="12", TOC_TURKEY_IDLE="12", TOC_DRAGON_WAIT="10")
        with LiveMud(extra_env=env) as mud:
            make(mud, "Zgobble", Levl=45, Room=SQUARE)
            with mud.connect(timeout=120) as prey:
                login(prey, "Zgobble", PW)
                # Past the grace and well idle: never taken.
                prey.drain(40.0)
                self.assertNotIn("GOBBLE GOBBLE GOBBLE", prey.transcript)

                said = iter(range(1000))

                def type_until_taken() -> bool:
                    # New commands each time: repeats are an anti-idle
                    # client's, not play (afk_playing_within). Each say is
                    # answered before the wait: a say still in flight when
                    # the turkey struck was read after the snatch on a
                    # loaded CI runner, counted as an answer, and rightly
                    # spent the visit (CI, 2026-11-30).
                    deadline = time.time() + 90
                    mark = len(prey.transcript)
                    while time.time() < deadline:
                        n = next(said)
                        prey.send(f"say gobble {n}")
                        prey.expect(f"gobble {n}'", timeout=30)
                        prey.drain(2.0)
                        if "GOBBLE GOBBLE GOBBLE" in prey.transcript[mark:]:
                            return True
                    return False

                # At the keyboard: it comes. Then nothing typed until it leaves.
                self.assertTrue(type_until_taken(), prey.transcript[-1500:])
                self.assertTrue(wait_for(prey, "left in a huff", 90), prey.transcript[-1500:])

                # The visit was given back: typing again brings it again.
                self.assertTrue(type_until_taken(), prey.transcript[-1500:])
                # This time it is seen: one command, past the moment in
                # which a line already on its way does not count, then let
                # it go.
                prey.drain(4.0)
                prey.send("look")
                mark = len(prey.transcript)
                prey.drain(25.0)
                self.assertNotIn("left in a huff", prey.transcript[mark:])
                prey.send("quit")
                self.assertTrue(prey.wait_closed())
            saved = (mud.player_dir / "Zgobble").read_text(encoding="latin-1")
            log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1")
        self.assertEqual(log.count("Giant turkey: snatched Zgobble"), 2, log[-3000:])
        self.assertEqual(log.count("their visit is given back"), 1, log[-3000:])
        self.assertRegex(saved, r"\nTurkey 20\d\d\n")

    def test_a_walker_on_repeated_directions_is_at_the_keyboard(self) -> None:
        """Review, 2026-11-30: eligibility follows the activity rules --
        steps the player's own NORTH and SOUTH take are play, though the
        words repeat, so a walker is not passed over as an idler."""
        env = dict(self.ENV, TOC_TURKEY_GRACE="30", TOC_TURKEY_IDLE="12", TOC_DRAGON_WAIT="10")
        with LiveMud(extra_env=env) as mud:
            make(mud, "Zstrider", Levl=45, Room=SQUARE)
            with mud.connect(timeout=120) as prey:
                login(prey, "Zstrider", PW)
                prey.send("north")
                prey.drain(1.5)
                prey.send("south")
                # Idle past the grace: passed over, as an idler is.
                prey.drain(36.0)
                self.assertNotIn("GOBBLE GOBBLE GOBBLE", prey.transcript)
                # From here every line is a repeat; only the walking is new.
                deadline = time.time() + 120
                i = 0
                while time.time() < deadline and "GOBBLE GOBBLE GOBBLE" not in prey.transcript:
                    prey.send(["north", "south"][i % 2])
                    i += 1
                    prey.drain(2.0)
                self.assertIn("GOBBLE GOBBLE GOBBLE", prey.transcript, prey.transcript[-1500:])
                prey.send("quit")
                self.assertTrue(prey.wait_closed())

    def test_a_staff_turkey_is_a_show_with_no_feast(self) -> None:
        """Review, 2026-11-24: DISASTER DRAGON <player> does not use up the
        player's visit -- it is staff showing it off -- but its kill still
        paid coin and scaled gear, so it could be called again and again
        for loot. A staff turkey is a show: dinner, and nothing else."""
        env = dict(self.ENV, TOC_TURKEY="off")
        with LiveMud(extra_env=env, fixtures=True) as mud:
            make(mud, "Zcarver", Levl=70, Room=TEMPLE)
            make(mud, "Zgobble", Levl=45, Room=SQUARE)
            with mud.connect(timeout=120) as imm, mud.connect(timeout=120) as prey:
                login(imm, "Zcarver", PW)
                login(prey, "Zgobble", PW)
                imm.sync("holylight")
                for _ in range(2):
                    self.assertIn("Done.", imm.sync("disaster dragon zgobble"))
                    self.assertTrue(wait_for(prey, "GOBBLE GOBBLE GOBBLE", 5))
                    imm.sync("goto zgobble")
                    imm.must(f"transfer turkey {QUIET_ROOM}", "Ok.")
                    imm.must(f"goto {QUIET_ROOM}", "Sparring Floor")
                    slain = imm.sync("slay turkey")
                    corpse = imm.sync("look in corpse")
                    self.assertIn("plate of roast turkey", corpse)
                    self.assertFalse([s for s in GEAR if s in corpse], corpse)
                    self.assertNotRegex(corpse.lower(), r"coins?\b|platinum|gold coin")
                    self.assertIn("only dinner", slain)
                    imm.sync("purge")
                    imm.must(f"transfer zgobble {SQUARE}", "Ok.")
                    prey.transcript = ""
            log = (mud.root / "log" / "toc.log").read_text(encoding="latin-1")
        self.assertEqual(log.count("a staff demonstration: no feast"), 2)

    def test_out_of_the_holiday_it_is_the_dragon(self) -> None:
        env = dict(self.ENV, TOC_SEASON="none")
        with LiveMud(extra_env=env) as mud:
            make(mud, "Zcarver", Levl=70, Room=TEMPLE)
            make(mud, "Zgobble", Levl=45, Room=SQUARE)
            with mud.connect(timeout=120) as imm, mud.connect(timeout=120) as prey:
                login(imm, "Zcarver", PW)
                login(prey, "Zgobble", PW)
                prey.drain(15.0)
                self.assertNotIn("GOBBLE", prey.transcript, "no turkey visits out of season")
                self.assertIn("Done.", imm.sync("disaster dragon zgobble"))
                prey.drain(1.0)
                self.assertIn("snatches you up in its claws", prey.transcript)


if __name__ == "__main__":
    unittest.main()
