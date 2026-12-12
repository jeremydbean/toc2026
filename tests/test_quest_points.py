"""An ordinary quest's points: 20 to 30, and the sum shown (Dec 11, 2026).

Alaric: "The randomness of qps is odd. I'm at like 50-60 percent bonus
and I think I got like 18qps last quest." The base was 10 to 40, so with
the full +50% streak a quest paid anything from 15 to 60 (103 with a
rush): one quest could pay a quarter of the next, and the bonus on a 12
read as nothing. The base is 20 to 30 now -- the same 25 on average --
and the questmaster shows the sum. Synthetic Z characters in a disposable
world; TOC_QUEST_KIND=item makes the quest a recovery.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zqptest123"
QUESTMASTER_ROOM = 2497
TOKENS = range(25038, 25044)


def quest_c() -> str:
    return (ROOT / "src" / "quest.c").read_text(encoding="latin-1")


class SourceTests(unittest.TestCase):
    def test_the_base_is_twenty_to_thirty(self) -> None:
        src = quest_c()
        self.assertRegex(src, r"#define QUEST_POINTS_MIN\s+20\b")
        self.assertRegex(src, r"#define QUEST_POINTS_MAX\s+30\b")
        self.assertIn("number_range( QUEST_POINTS_MIN, QUEST_POINTS_MAX )", src)
        self.assertNotIn("number_range(10,40)", src)

    def test_the_guide_says_so(self) -> None:
        guide = (ROOT / "wiki" / "oracle-reference-progression.md").read_text()
        self.assertIn("Base: 20 to 30 quest points", guide)


@unittest.skipIf(SKIP is not None, SKIP or "")
class QuestPointLiveTests(unittest.TestCase):
    def test_a_recovery_pays_twenty_to_thirty_and_shows_the_sum(self) -> None:
        with LiveMud(extra_env={"TOC_QUEST_KIND": "item"}) as mud:
            for name in ("Zqpimm", "Zqphero"):
                with mud.connect(timeout=120) as c:
                    create_character(c, name, PW)
                    c.send("quit")
                    self.assertTrue(c.wait_closed())
            patch_player_file(mud, "Zqpimm", Levl=70, Room=QUESTMASTER_ROOM)
            patch_player_file(mud, "Zqphero", Levl=30, Room=QUESTMASTER_ROOM)
            with mud.connect(timeout=120) as imm, mud.connect(timeout=120) as hero:
                login(imm, "Zqpimm", PW)
                login(hero, "Zqphero", PW)
                imm.must("wizinvis 70", "invisib", "vanish", "fade")
                # At night the token can lie in a dark room, where a staff
                # member without holylight cannot see -- or transfer -- the
                # hero ("They aren't here."): CI failed so, twice, at 05:30 UTC.
                imm.must("holylight", "Holy light mode on")
                said = hero.sync("aquest request", timeout=60)
                found, seen = None, []
                for _ in range(3):           # the world may still be settling
                    for vnum in TOKENS:
                        where = imm.sync("owhere %d" % vnum, timeout=30)
                        seen.append(where)
                        m = re.search(r"[Rr]oom \[\s*(\d+)\]", where)
                        if m:
                            found = (vnum, int(m.group(1)))
                            break
                    if found:
                        break
                self.assertIsNotNone(found, "%s\n%s" % (said, "\n".join(seen)))
                vnum, room = found
                imm.sync("transfer Zqphero %d" % room)
                got = hero.sync("get all", timeout=30)
                done = ""
                for _ in range(3):           # a transfer under load may lag a beat
                    imm.sync("transfer Zqphero %d" % QUESTMASTER_ROOM, timeout=30)
                    done = hero.sync("aquest complete", timeout=60)
                    if "Quest points:" in done or "no questmaster here" not in done:
                        break
                m = re.search(r"Quest points: (\d+) for the quest(.*?) = (\d+)\.", done)
                self.assertIsNotNone(m, got + done)
                base, total = int(m.group(1)), int(m.group(3))
                self.assertTrue(20 <= base <= 30, done)
                self.assertGreaterEqual(total, base, done)


if __name__ == "__main__":
    unittest.main()
