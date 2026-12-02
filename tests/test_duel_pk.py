"""DUEL keeps PK as it was (owner, 2026-12-01; review, 2026-12-01).

DUEL used to set pk_state 1 on a duellist who was not PK, for good; then
for the duel only, which still let any PK player in range attack a
duellist who was not PK (is_safe, is_safe_spell and MURDER saw an ordinary
PK). Now DUEL never touches pk_state: pcdata->duel_with names the other
duellist, and duel_pair lets the two, and only they, fight each other --
melee, spells, MURDER, and the new abilities -- whatever their PK and
levels, without making either WANTED. One already PK keeps their ordinary
exposure. The duel ends when either dies, when neither is fighting the
other any more (PEACE, FLEE, ...), and when either quits, loses link or is
extracted; nothing of it is saved.

The new abilities (Hamstring, Throat Jab, Despair) follow the ordinary PK
window between players -- is_safe, nothing more: the arena, a duel partner,
or both PK within five levels. They once added blindness's "more than five
levels below you", which no PK attack could ever meet. Synthetic Z
characters in disposable worlds.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import (LiveMud, advance_until, create_character, login, patch_player_file,
                      skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
SKIP = skip_reason()
PW = "Zduelpw123"
ROOM = 32700            # fixture world: the sparring floor (4207 is the Temple)
GALLERY = 32701         # fixture world: the sparring gallery
ARENA = 32711           # fixture world: the duelling ring (ROOM_ARENA)
HEDGE_MAGE = 32702      # fixture world: a level 2 caster, to charm
OVER = "The duel is over."
NOT_PK = "They are not a pkiller"
POOLS = dict(HMV="30000 30000 3000 3000 3000 3000", HMVP="30000 3000 3000")


def src(name: str) -> str:
    return (SRC / name).read_text(encoding="latin-1")


def body(text: str, signature: str) -> str:
    start = text.index(signature)
    return text[start:text.index("\n}\n", start)]


def pk_in_file(mud, name: str) -> int:
    m = re.search(r"^Pk_State (\d+)$", (mud.player_dir / name).read_text(encoding="latin-1"), re.M)
    return int(m.group(1)) if m else 0


class SourceTests(unittest.TestCase):
    def test_every_way_out_ends_it(self) -> None:
        fight = src("fight.c")
        stop = fight[fight.index("void stop_fighting( CHAR_DATA *ch, bool fBoth )"):]
        self.assertIn("duel_check( ch );", stop[:stop.index("\n}\n")])
        extract = src("handler.c").split("void extract_char( CHAR_DATA *ch, bool fPull )", 1)[1]
        self.assertIn("duel_end( ch );", extract[:400])
        self.assertIn("duel_end( ch );", src("comm.c"))

    def test_duel_never_touches_pk(self) -> None:
        duel = body(src("act_wiz.c"), "void do_duel(")
        self.assertNotIn("pk_state", duel)
        self.assertNotIn("pk_state", body(src("act_wiz.c"), "static void duel_release("))
        for name in ("act_wiz.c", "save.c", "merc.h", "fight.c"):
            self.assertNotIn("duel_made_pk", src(name), name)

    def test_every_pk_gate_asks_duel_pair(self) -> None:
        fight = src("fight.c")
        for signature in ("bool is_safe(CHAR_DATA *ch, CHAR_DATA *victim )",
                          "bool is_safe_spell(CHAR_DATA *ch, CHAR_DATA *victim, bool area )",
                          "void check_killer( CHAR_DATA *ch, CHAR_DATA *victim )",
                          "void do_kill( CHAR_DATA *ch, char *argument )",
                          "void do_murder( CHAR_DATA *ch, char *argument )"):
            with self.subTest(fn=signature):
                self.assertIn("duel_pair( ch, victim )", body(fight, signature))
        killer = body(fight, "void check_killer( CHAR_DATA *ch, CHAR_DATA *victim )")
        self.assertLess(killer.index("duel_pair( ch->master, victim )"),
                        killer.index("Charm-o-rama"))
        safe = body(fight, "bool is_safe(CHAR_DATA *ch, CHAR_DATA *victim )")
        self.assertLess(safe.index("duel_pair( ch, victim )"), safe.index("Pick on someone your own size"))
        # Before the safe rooms is no duel's business.
        self.assertLess(safe.index("ROOM_SAFE"), safe.index("duel_pair( ch, victim )"))

    def test_new_abilities_follow_the_pk_window(self) -> None:
        rounds = src("abilities_round.c")
        self.assertNotIn("pvp_level_gap_refuses", rounds)
        self.assertNotIn("pvp_level_gap_refuses", src("merc.h"))
        self.assertIn("is_safe( ch, victim )", body(rounds, "static bool strike_refused("))
        for fn in ("void do_hamstring(", "void do_jab(", "void do_despair("):
            with self.subTest(fn=fn):
                text = body(rounds, fn)
                self.assertLess(text.index("strike_refused( ch, victim )"), text.index("WAIT_STATE"))

    def test_the_help_says_so(self) -> None:
        commands = (ROOT / "area" / "commands.are").read_text(encoding="latin-1")
        page = commands.split("66 DUEL~", 1)[1].split("~", 1)[0]
        self.assertNotIn("PK only for the duel", page)
        self.assertIn("DUEL makes nobody PK", page)
        skills = (ROOT / "area" / "skills.are").read_text(encoding="latin-1")
        for name in ("0 HAMSTRING~", "0 JAB 'THROAT JAB'~", "0 DESPAIR~"):
            with self.subTest(page=name):
                text = skills.split(name, 1)[1].split("\n~", 1)[0]
                self.assertNotIn("five levels below you", text)
                self.assertIn("the arena, a DUEL", " ".join(text.split()))


def make(mud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def until(client, command: str, wanted: str, tries: int = 12) -> str:
    said = ""
    for _ in range(tries):
        said += client.sync(command)
        if wanted in said:
            return said
    raise AssertionError("%r never brought %r:\n%s" % (command, wanted, said[-1500:]))


def marks(*clients) -> list:
    """Where each client's new output starts. Each first reads all it was
    already sent (a barrier): a client nobody read for a while still has
    earlier steps' lines on the way -- a failed charm's hedge mage striking
    Zduelone, an earlier duel's "The duel is over." -- and a mark taken
    before them counted them as this step's (CI, 2026-12-02)."""
    for c in clients:
        c.heard(len(c.transcript))
    return [len(c.transcript) for c in clients]


def since(client, mark: int) -> str:
    client.drain(1.0)
    return client.transcript[mark:]


def act_flags(god, name: str) -> str:
    stat = god.sync(f"stat char {name}")
    return next((line for line in stat.split("\n") if "Act 1:" in line), "")


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_only_the_duellists_and_each_ending(self) -> None:
        # A frozen clock: no combat round runs unless the test runs it, so
        # nothing fights on, dies or wears off between the steps, and the
        # charmie's blow is waited for in rounds, not seconds.
        with LiveMud(fixtures=True, clock="freeze") as mud:
            make(mud, "Zduelgod", Levl=70, Room=ROOM)
            for name in ("Zduelone", "Zdueltwo", "Zduelpk", "Zduelthird"):
                make(mud, name, Cla=0, Gui=0, Levl=20, Room=ROOM, Wimpy=0, **POOLS)
            patch_player_file(mud, "Zduelpk", Pk_State=1)
            patch_player_file(mud, "Zduelthird", Pk_State=1)
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as one, \
                    mud.connect(timeout=120) as two, mud.connect(timeout=120) as pk, \
                    mud.connect(timeout=120) as third:
                login(god, "Zduelgod", PW)
                login(one, "Zduelone", PW)
                login(two, "Zdueltwo", PW)
                login(pk, "Zduelpk", PW)
                login(third, "Zduelthird", PW)
                for n in ("zduelone", "zdueltwo", "zduelthird"):
                    god.must(f"set skill {n} 'magic missile' 100", "skill")

                # Duellists fight each other, in melee and with spells, and
                # neither is PK or WANTED for it.
                m1, m2 = marks(one, two)
                god.must("duel zduelone zdueltwo", "forced a duel")
                self.assertIn("Pkill: No", god.sync("stat char zduelone"))
                self.assertIn("Pkill: No", god.sync("stat char zdueltwo"))
                self.assertIn("Zdueltwo", until(one, "cast 'magic missile' zdueltwo", "magic missile"))
                self.assertNotIn("I don't think so", two.sync("cast 'magic missile' zduelone"))
                self.assertRegex(since(one, m1), r"Your \w+ \w+ Zdueltwo")
                self.assertNotIn("wanted", act_flags(god, "zduelone"))
                self.assertNotIn("wanted", act_flags(god, "zdueltwo"))

                # A PK player of the same level cannot touch either of them.
                self.assertIn(NOT_PK, third.sync("murder zduelone"))
                self.assertIn(NOT_PK, third.sync("murder zdueltwo"))
                self.assertIn("I don't think so", third.sync("cast 'magic missile' zduelone"))
                self.assertIn("I don't think so", third.sync("cast 'magic missile' zdueltwo"))

                # A save mid-duel keeps nothing of it.
                one.sync("save")
                two.sync("save")
                self.assertEqual(pk_in_file(mud, "Zduelone"), 0)
                self.assertNotRegex((mud.player_dir / "Zduelone").read_text(encoding="latin-1"),
                                    r"(?im)^duel")

                # PEACE ends it; after it they are strangers again.
                god.sync("at zduelone peace")
                self.assertIn(OVER, since(one, m1))
                self.assertIn(OVER, since(two, m2))
                self.assertIn("Pkill: No", god.sync("stat char zduelone"))
                self.assertIn("You are not a pkiller", one.sync("murder zdueltwo"))
                self.assertIn("I don't think so", one.sync("cast 'magic missile' zdueltwo"))

                # FLEE.
                god.sync("restore all")
                m1, m2 = marks(one, two)
                god.must("duel zduelone zdueltwo", "forced a duel")
                until(two, "flee", OVER)
                self.assertIn(OVER, since(one, m1))
                god.sync(f"transfer zdueltwo {ROOM}")

                # Death.
                god.sync("restore all")
                m1, m2 = marks(one, two)
                god.must("duel zduelone zdueltwo", "forced a duel")
                god.sync("slay zdueltwo")
                self.assertIn(OVER, since(two, m2))
                self.assertIn(OVER, since(one, m1))
                self.assertIn("Pkill: No", god.sync("stat char zduelone"))
                self.assertIn("Pkill: No", god.sync("stat char zdueltwo"))
                god.sync(f"transfer zdueltwo {ROOM}")

                # One already PK stays PK and open to PK; the other is not.
                god.sync("restore all")
                m1, mp = marks(one, pk)
                god.must("duel zduelpk zduelone", "forced a duel")
                pk.sync("save")
                self.assertEqual(pk_in_file(mud, "Zduelpk"), 1)
                self.assertIn(NOT_PK, third.sync("murder zduelone"))
                self.assertNotIn(NOT_PK, third.sync("murder zduelpk"))
                god.sync("at zduelpk peace")
                self.assertIn(OVER, since(pk, mp))
                self.assertIn(OVER, since(one, m1))
                self.assertIn("Pkill: Yes", god.sync("stat char zduelpk"))
                self.assertIn("Pkill: No", god.sync("stat char zduelone"))

                # A duellist's charmie joining in is the duel too: its master
                # is not made WANTED (check_killer asks duel_pair of the
                # master before its charm branch), and keeps the charmie.
                god.sync("restore all")
                god.must("set skill zduelone 'charm person' 100", "skill")
                for _ in range(24):     # charm person is a coin flip
                    god.must(f"load mob {HEDGE_MAGE}", "You create")
                    if "now follows you" in one.sync("cast 'charm person' hedge"):
                        break
                    god.sync("at zduelone peace")
                    god.sync("slay hedge")
                else:
                    self.fail("the hedge mage was never charmed")
                self.assertIn("Master: Zduelone", god.sync("stat mob hedge"))
                m2, = marks(two)
                god.must("duel zduelone zdueltwo", "forced a duel")
                # The charmie joins on a combat round (check_assist, after
                # its master's blows), not on a command: run the rounds.
                # The first one does it; a few more are only a margin.
                said = advance_until(god, two, "A hedge mage's", limit=3, since=m2)
                self.assertRegex(said, r"A hedge mage's (\w+ )+you\b")   # a blow or a spell
                self.assertNotIn("wanted", act_flags(god, "zduelone"))
                self.assertIn("Master: Zduelone", god.sync("stat mob hedge"))
                god.sync("at zduelone peace")
                god.sync("slay hedge")

                # Losing the link (and QUIT, which extracts) ends it.
                god.sync("restore all")
                m2, = marks(two)
                god.must("duel zduelone zdueltwo", "forced a duel")
                one.sync("save")
                one.close()
                for _ in range(10):
                    if OVER in since(two, m2):
                        break
                self.assertIn(OVER, since(two, m2))
                self.assertIn(NOT_PK, third.sync("murder zdueltwo"))

                for c in (two, pk, third):
                    c.send("quit")
            self.assertEqual(pk_in_file(mud, "Zdueltwo"), 0)
            self.assertEqual(pk_in_file(mud, "Zduelone"), 0)

    def test_new_abilities_in_a_duel_an_arena_and_pk(self) -> None:
        # A hamstring that outlasts the test: a duellist who fled would be
        # in another room, and every later check would miss them.
        with LiveMud(fixtures=True, extra_env={"TOC_HAMSTRING_ROUNDS": "1000"}) as mud:
            make(mud, "Zpkgod", Levl=70, Room=GALLERY)
            make(mud, "Zpkthief", Cla=2, Gui=2, Levl=40, Room=GALLERY, Wimpy=0, **POOLS)
            make(mud, "Zpkfoe", Cla=0, Gui=0, Levl=40, Room=GALLERY, Wimpy=0, **POOLS)
            make(mud, "Zpkkiller", Cla=2, Gui=2, Levl=40, Room=GALLERY, Wimpy=0, Pk_State=1, **POOLS)
            make(mud, "Zpkrival", Cla=0, Gui=0, Levl=40, Room=GALLERY, Wimpy=0, Pk_State=1, **POOLS)
            make(mud, "Zpkfar", Cla=0, Gui=0, Levl=46, Room=GALLERY, Wimpy=0, Pk_State=1, **POOLS)
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as t, \
                    mud.connect(timeout=120) as foe, mud.connect(timeout=120) as k, \
                    mud.connect(timeout=120) as rival, mud.connect(timeout=120) as far:
                login(god, "Zpkgod", PW)
                for c, n in ((t, "Zpkthief"), (foe, "Zpkfoe"), (k, "Zpkkiller"),
                             (rival, "Zpkrival"), (far, "Zpkfar")):
                    login(c, n, PW)
                for n, c in (("zpkthief", t), ("zpkkiller", k)):
                    god.must(f"set skill {n} all 100", "skills set to 100")
                    god.must("load obj 3701", "You create")     # a dagger
                    god.sync(f"give dagger {n}")
                    c.must("wield dagger", "You wield")

                def peace() -> None:
                    god.sync("at zpkthief peace")
                    god.sync("at zpkkiller peace")
                    god.sync("restore all")

                # Not PK, no duel: refused as any attack is.
                self.assertIn("You are not a pkiller", t.sync("hamstring zpkfoe"))
                self.assertIn("You are not a pkiller", t.sync("jab zpkfoe"))

                # Both PK, more than five levels apart: refused.
                self.assertIn("Pick on someone your own size", k.sync("hamstring zpkfar"))
                self.assertIn("Pick on someone your own size", k.sync("jab zpkfar"))

                # A same-level duel: a same-level PK player cannot touch the
                # duellists, and the abilities land between the two.
                god.must("duel zpkthief zpkfoe", "forced a duel")
                self.assertIn(NOT_PK, k.sync("hamstring zpkfoe"))
                self.assertIn(NOT_PK, k.sync("jab zpkthief"))
                self.assertIn(NOT_PK, k.sync("despair zpkfoe"))
                until(t, "hamstring zpkfoe", "cut Zpkfoe's hamstring")
                until(t, "jab zpkfoe", "gags and cannot speak")
                self.assertRegex(t.sync("despair zpkfoe"), "feeling of despair|unshaken")
                peace()

                # Both PK, the same level: the ordinary window lets them.
                until(k, "hamstring zpkrival", "cut Zpkrival's hamstring")
                until(k, "jab zpkrival", "gags and cannot speak")
                peace()

                # The arena, the same level, neither PK.
                god.sync(f"transfer zpkthief {ARENA}")
                god.sync(f"transfer zpkfoe {ARENA}")
                # Still hamstrung from the duel, so no second cut: the blow
                # itself is the proof it was not refused.
                self.assertIn("Your hamstring", until(t, "hamstring zpkfoe", "Your hamstring"))
                self.assertIn("Your throat jab", until(t, "jab zpkfoe", "Your throat jab"))
                peace()


if __name__ == "__main__":
    unittest.main()
