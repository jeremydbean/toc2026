"""Tests for shared character creation helpers and web character queue actions."""
from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from live_mud import LiveMud, create_character, skip_reason  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()


def normalize_pfile(text: str) -> str:
    """Normalize per-character identity, timestamps, password salt, and rolled luck.

    Everything else (race, class, alignment, stats 1-5, skills, groups, room,
    outfit objects, flags, defaults) must match byte-for-byte.
    """
    out = []
    for line in text.splitlines():
        if line.startswith("Name "):
            out.append("Name <NAME>~")
        elif line.startswith("Id   "):
            out.append("Id   <ID>")
        elif line.startswith("Serial "):
            out.append("Serial <SERIAL>")
        elif line.startswith("LogO "):
            out.append("LogO <TIME>")
        elif line.startswith("LastOut "):
            out.append("LastOut <TIME>")
        elif line.startswith("SesLogin "):
            out.append("SesLogin <TIME>")
        elif line.startswith("SesDur "):
            out.append("SesDur <DUR>")
        elif line.startswith("Plyd "):
            out.append("Plyd <PLAYED>")
        elif line.startswith("Pass "):
            out.append("Pass <HASH>~")
        elif line.startswith("WebNotice "):
            out.append("WebNotice <N>")
        elif line.startswith("Achv "):
            parts = line.split()
            out.append(f"Achv {parts[1]} <TIME>" if len(parts) >= 3 else line)
        elif line.startswith("Attr "):
            # Attr str int wis dex con lck -- luck is rolled 3..10
            parts = line.split()
            if len(parts) == 7:
                out.append(" ".join(parts[:6] + ["<LCK>"]))
            else:
                out.append(line)
        else:
            out.append(line)
    return "\n".join(out) + "\n"


class SharedCreationSourceTests(unittest.TestCase):
    def test_nanny_calls_shared_creation_helpers(self) -> None:
        comm = (ROOT / "src" / "comm.c").read_text(encoding="latin-1")
        for fn in (
            "char_create_name_is_npc",
            "char_create_apply_race",
            "char_create_apply_sex",
            "char_create_apply_class_skills",
            "char_create_finalize_level1",
        ):
            self.assertIn(fn + "(", comm, f"comm.c should call {fn}")


@unittest.skipIf(SKIP is not None, SKIP or "")
class SharedCreationLiveTests(unittest.TestCase):
    def test_telnet_creation_produces_consistent_player_files(self) -> None:
        self.maxDiff = None
        with LiveMud() as mud:
            with mud.connect() as c1:
                create_character(c1, "Zcharrefa", "Ztestpass1")
                c1.send("quit")
                c1.expect("good things", "reconsider", timeout=10)

            with mud.connect() as c2:
                create_character(c2, "Zcharrefb", "Ztestpass2")
                c2.send("quit")
                c2.expect("good things", "reconsider", timeout=10)

            p1 = (mud.root / "player" / "Zcharrefa").read_text(encoding="latin-1")
            p2 = (mud.root / "player" / "Zcharrefb").read_text(encoding="latin-1")

            self.assertEqual(normalize_pfile(p1), normalize_pfile(p2))
            self.assertIn("Room 3700", p1)
            self.assertIn("Levl 1", p1)
            self.assertIn("Race human~", p1)


if __name__ == "__main__":
    unittest.main()
