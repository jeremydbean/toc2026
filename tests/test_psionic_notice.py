"""Untrained psionics login reminder (owner, Dec 9, 2026).

When a mortal has psionic powers sitting untrained at 1% and at least one
is trainable at their current level, login shows a boxed reminder up to
PSI_NOTICE_TIMES (3) times explaining the rarity and pointing them to
WALKTO SALIR + PRACTICE. Saved as PsiNotice; stops once any psionic power
is trained past 1%, and never spends its shots before a power is unlocked.
"""
from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason  # noqa: E402

SKIP = skip_reason()
PW = "Zpsinote1"
NOTICE = "PSIONICS: a rare gift waits untrained"


def saved_psi_notice(mud: LiveMud, name: str) -> int | None:
    m = re.search(
        r"(?m)^PsiNotice (\d+)$",
        (mud.player_dir / name).read_text(encoding="latin-1"),
    )
    return int(m.group(1)) if m else None


def make_char(mud: LiveMud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    if fields:
        patch_player_file(mud, name, **fields)


@unittest.skipIf(SKIP is not None, SKIP or "")
class PsionicNoticeTests(unittest.TestCase):
    def test_untrained_psionics_reminds_three_times_and_stops_when_trained(self) -> None:
        with LiveMud() as mud:
            make_char(mud, "Zpsicreator", Levl=70, Creator=1)
            make_char(mud, "Zpsimortal", Levl=25)
            make_char(mud, "Zpsitrained", Levl=25)
            make_char(mud, "Zpsilow", Levl=10)

            # 1. Without psionics: no notice.
            with mud.connect(timeout=120) as c:
                login(c, "Zpsimortal", PW)
                self.assertNotIn(NOTICE, " ".join(c.transcript.split()))
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertIsNone(saved_psi_notice(mud, "Zpsimortal"))

            # Grant psionics via creator GRANTPSI NOW to all three test mortals.
            with mud.connect(timeout=120) as staff:
                login(staff, "Zpsicreator", PW)
                for target in ("Zpsimortal", "Zpsitrained", "Zpsilow"):
                    staff.sync(f"grantpsi {target} now torment,mindbar")

            # 2. Level 10 mortal: powers unlock at 18/22, so reminder must NOT
            #    burn any of its 3 shots yet.
            with mud.connect(timeout=120) as c:
                login(c, "Zpsilow", PW)
                self.assertNotIn(NOTICE, " ".join(c.transcript.split()))
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertIsNone(saved_psi_notice(mud, "Zpsilow"))

            # 3. Level 25 mortal with untrained psionics (1%): shown on logins
            #    1, 2, 3, then silent on login 4.
            for expected in (1, 2, 3):
                with mud.connect(timeout=120) as c:
                    login(c, "Zpsimortal", PW)
                    said = " ".join(c.transcript.split())
                    self.assertEqual(said.count(NOTICE), 1, said[-2000:])
                    self.assertIn("WALKTO SALIR", said)
                    self.assertIn("still sitting untrained at 1%", said)
                    c.send("quit")
                    self.assertTrue(c.wait_closed())
                self.assertEqual(saved_psi_notice(mud, "Zpsimortal"), expected)

            with mud.connect(timeout=120) as c:
                login(c, "Zpsimortal", PW)
                self.assertNotIn(NOTICE, " ".join(c.transcript.split()))
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertEqual(saved_psi_notice(mud, "Zpsimortal"), 3)

            # 4. Mortal sees it once, trains one psionic power past 1%, and
            #    never sees the reminder again on the next login.
            with mud.connect(timeout=120) as c, mud.connect(timeout=120) as staff:
                login(staff, "Zpsicreator", PW)
                login(c, "Zpsitrained", PW)
                self.assertIn(NOTICE, " ".join(c.transcript.split()))
                staff.sync("set skill Zpsitrained torment 25")
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertEqual(saved_psi_notice(mud, "Zpsitrained"), 1)

            with mud.connect(timeout=120) as c:
                login(c, "Zpsitrained", PW)
                self.assertNotIn(NOTICE, " ".join(c.transcript.split()))
                c.send("quit")
                self.assertTrue(c.wait_closed())
            self.assertEqual(saved_psi_notice(mud, "Zpsitrained"), 1)


if __name__ == "__main__":
    unittest.main()
