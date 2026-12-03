"""Every test module that needs lua gets it on CI (2026-12-02).

validate.yml installs lua only on shards whose module list names one of a
fixed set of modules. A module that skips without lua but is not in that
set skipped "no lua" on CI, and the deploy gate failed on the unexpected
skip (run 47004928140) although every shard passed.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class LuaModulesTests(unittest.TestCase):
    def test_every_lua_module_is_installed_for(self) -> None:
        workflow = (ROOT / ".github" / "workflows" / "validate.yml").read_text()
        match = re.search(r"grep -qxE? '?([\w|]+)'? shard-modules\.txt; then\n\s+echo \"lua=", workflow)
        self.assertIsNotNone(match, "the lua install condition in validate.yml")
        listed = set(match.group(1).split("|"))
        needing = set()
        for path in sorted((ROOT / "tests").glob("test_*.py")):
            text = path.read_text(encoding="utf-8", errors="replace")
            if re.search(r"skipTest\([^)]*no lua", text) or re.search(r"skip\w*\([^)]*no lua", text):
                needing.add(path.stem)
        self.assertTrue(needing, "no module skips without lua? the scan is broken")
        self.assertEqual(sorted(needing - listed), [],
                         "these modules skip without lua but CI never installs it for them")


if __name__ == "__main__":
    unittest.main()
