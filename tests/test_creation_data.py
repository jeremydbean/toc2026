"""Verify webadmin/static/data/creation.json matches the compiled game tables."""
from __future__ import annotations

import json
import os
import re
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CREATION_JSON = ROOT / "webadmin" / "static" / "data" / "creation.json"
ACT_INFO_C = ROOT / "src" / "act_info.c"


def find_merc_binary() -> Path | None:
    env_bin = os.environ.get("TOC_MERC_BIN")
    candidates = [Path(env_bin)] if env_bin else []
    candidates += [ROOT / "merc", ROOT / "bin" / "rom"]
    for path in candidates:
        if path.is_file() and os.access(path, os.X_OK):
            return path
    return None


def parse_act_info_prompt_codes() -> list[tuple[str, str]]:
    text = ACT_INFO_C.read_text(encoding="latin-1")
    start = text.index("prompt_codes[] =")
    end = text.index("};", start)
    block = text[start:end]
    pairs = re.findall(r'\{\s*"([^"]+)"\s*,\s*"([^"]+)"\s*\}', block)
    return pairs


class CreationDataTests(unittest.TestCase):
    def test_committed_json_is_valid_and_complete(self) -> None:
        self.assertTrue(CREATION_JSON.is_file(), f"Missing {CREATION_JSON}")
        data = json.loads(CREATION_JSON.read_text(encoding="utf-8"))

        race_names = [r["name"] for r in data["races"]]
        self.assertEqual(race_names, ["human", "elf", "dwarf", "hobbit", "saurian"])

        class_names = [c["name"] for c in data["classes"]]
        self.assertEqual(
            class_names,
            ["mage", "cleric", "thief", "warrior", "monk", "necromancer"],
        )

        # Verify race x class refusals match class_race_refusal()
        refused_pairs = {(r["race"], r["class"]) for r in data["refusals"]}
        self.assertEqual(
            refused_pairs,
            {
                ("elf", "monk"),
                ("dwarf", "necromancer"),
                ("hobbit", "monk"),
                ("hobbit", "necromancer"),
                ("saurian", "monk"),
                ("saurian", "necromancer"),
            },
        )

        # Every race has 6 stats and max_stats
        for race in data["races"]:
            self.assertEqual(list(race["stats"].keys()), data["stats"])
            self.assertEqual(list(race["max_stats"].keys()), data["stats"])
            for stat in data["stats"]:
                self.assertGreaterEqual(race["max_stats"][stat], race["stats"][stat])

        # Every class has skills and weapon proficiencies
        for cls in data["classes"]:
            self.assertEqual(list(cls["weapon_prof"].keys()), data["weapons"])
            self.assertGreater(len(cls["skills"]), 0)
            self.assertIn(cls["prime_stat"], data["stats"])
            self.assertGreaterEqual(cls["hp_max"], cls["hp_min"])

        # Alignments
        align_map = {a["code"]: a["value"] for a in data["alignments"]}
        self.assertEqual(align_map, {"g": 750, "n": 0, "e": -750})

    def test_prompt_codes_match_act_info_c(self) -> None:
        data = json.loads(CREATION_JSON.read_text(encoding="utf-8"))
        c_codes = parse_act_info_prompt_codes()
        json_codes = [(item["code"], item["description"]) for item in data["prompt"]["codes"]]
        self.assertGreater(len(c_codes), 10)
        self.assertEqual(json_codes, c_codes)
        self.assertEqual(data["prompt"]["max_length"], 160)
        self.assertEqual(data["prompt"]["default"], "%C<%hhp %mm %vmv>%c ")

    def test_committed_json_matches_compiled_binary(self) -> None:
        binary = find_merc_binary()
        if binary is None:
            self.skipTest("compiled merc/rom binary not found")
        proc = subprocess.run(
            [str(binary), "--dump-creation-data"],
            capture_output=True,
            text=True,
            check=True,
            timeout=15,
        )
        committed_text = CREATION_JSON.read_text(encoding="utf-8")
        self.assertEqual(
            json.loads(proc.stdout),
            json.loads(committed_text),
            "webadmin/static/data/creation.json is out of date; run `make creation-data`",
        )
        self.assertEqual(
            proc.stdout,
            committed_text,
            "webadmin/static/data/creation.json bytes differ from `merc --dump-creation-data`",
        )


if __name__ == "__main__":
    unittest.main()
