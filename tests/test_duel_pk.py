"""DUEL keeps PK as it was (owner, 2026-12-01).

DUEL used to set pk_state 1 on a duellist who was not PK, for good. Now it
is for the duel only: pcdata->duel_with and duel_made_pk remember it, the
duel ends when either dies, when neither is fighting the other any more
(PEACE, FLEE, ...), and when either quits, loses link or is extracted, and
whoever it made PK is put back and told. While it lasts the player file
keeps the 0 (save.c), so a crash leaves nobody PK. One already PK is
untouched. Synthetic Z characters in disposable worlds.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
SKIP = skip_reason()
PW = "Zduelpw123"
ROOM = 4207
OVER = "The duel is over; you are no longer a player killer."
POOLS = dict(HMV="30000 30000 500 500 500 500", HMVP="30000 500 500")


def src(name: str) -> str:
    return (SRC / name).read_text(encoding="latin-1")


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
        save = src("save.c")
        self.assertIn("ch->pcdata->pk_state > 0 && !ch->pcdata->duel_made_pk", save)
        duel = src("act_wiz.c")
        duel = duel[duel.index("void do_duel("):]
        duel = duel[:duel.index("\n}\n")]
        self.assertIn("duel_made_pk = p1->pcdata->pk_state == 0", duel)

    def test_the_help_says_so(self) -> None:
        commands = (ROOT / "area" / "commands.are").read_text(encoding="latin-1")
        page = commands.split("66 DUEL~", 1)[1].split("~", 1)[0]
        self.assertNotIn("stays so afterwards", page)
        self.assertIn("PK only for the duel", page)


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
    return [len(c.transcript) for c in clients]


def since(client, mark: int) -> str:
    client.drain(1.0)
    return client.transcript[mark:]


@unittest.skipIf(SKIP is not None, SKIP or "")
class LiveTests(unittest.TestCase):
    def test_each_ending_and_the_file_mid_duel(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zduelgod", Levl=70, Room=ROOM)
            for name in ("Zduelone", "Zdueltwo", "Zduelpk"):
                make(mud, name, Levl=20, Room=ROOM, **POOLS)
            patch_player_file(mud, "Zduelpk", Pk_State=1)
            with mud.connect(timeout=120) as god, mud.connect(timeout=120) as one, \
                    mud.connect(timeout=120) as two, mud.connect(timeout=120) as pk:
                login(god, "Zduelgod", PW)
                login(one, "Zduelone", PW)
                login(two, "Zdueltwo", PW)
                login(pk, "Zduelpk", PW)

                # PEACE, and the file written mid-duel.
                m1, m2 = marks(one, two)
                god.must("duel zduelone zdueltwo", "forced a duel")
                self.assertIn("Pkill: Yes", god.sync("stat char zduelone"))
                one.sync("save")
                two.sync("save")
                self.assertEqual(pk_in_file(mud, "Zduelone"), 0)
                self.assertEqual(pk_in_file(mud, "Zdueltwo"), 0)
                god.sync("at zduelone peace")
                self.assertIn(OVER, since(one, m1))
                self.assertIn(OVER, since(two, m2))
                self.assertIn("Pkill: No", god.sync("stat char zduelone"))
                self.assertIn("Pkill: No", god.sync("stat char zdueltwo"))

                # FLEE.
                god.sync("restore all")
                m1, m2 = marks(one, two)
                god.must("duel zduelone zdueltwo", "forced a duel")
                until(two, "flee", OVER)
                self.assertIn(OVER, since(one, m1))
                self.assertIn("Pkill: No", god.sync("stat char zdueltwo"))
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

                # One already PK stays PK; the other is put back.
                god.sync("restore all")
                m1, mp = marks(one, pk)
                god.must("duel zduelpk zduelone", "forced a duel")
                pk.sync("save")
                self.assertEqual(pk_in_file(mud, "Zduelpk"), 1)
                god.sync("at zduelpk peace")
                said = since(pk, mp)
                self.assertIn("The duel is over.", said)
                self.assertNotIn("no longer a player killer", said)
                self.assertIn(OVER, since(one, m1))
                self.assertIn("Pkill: Yes", god.sync("stat char zduelpk"))
                self.assertIn("Pkill: No", god.sync("stat char zduelone"))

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
                self.assertIn("Pkill: No", god.sync("stat char zduelone"))
                self.assertIn("Pkill: No", god.sync("stat char zdueltwo"))

                for c in (two, pk):
                    c.send("quit")
            self.assertEqual(pk_in_file(mud, "Zdueltwo"), 0)


if __name__ == "__main__":
    unittest.main()
