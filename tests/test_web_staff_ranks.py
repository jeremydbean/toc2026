"""The website's staff ranks are the game's.

Staff on the website follows the immortal an account links (owner, Dec 6,
2026): what you may see and do there is what that character could do in
game. webadmin/server.py's STAFF_PERMISSIONS names a rank for each page or
action; this holds each one to the level of the game command it stands for
in src/interp.c, and the rank constants to src/merc.h, so the two cannot
drift apart.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

try:
    from webadmin import accounts, server
    UNAVAILABLE = None
except Exception as exc:  # pragma: no cover - fastapi missing
    UNAVAILABLE = f"webadmin does not import: {exc}"

# website permission -> the game command whose level it mirrors
MIRRORS = {
    "announce": "announce",
    "logins": "lastlog",
    "player_files": "pstat",
    "backup": "backup",
    "shutdown": "shutdown",
    "server_log": "log",
    "wizinfo": "wizinfo",
}


def merc_levels() -> dict[str, int]:
    text = (ROOT / "src" / "merc.h").read_text(encoding="latin-1")
    raw = dict(re.findall(r"^#define\s+(MAX_LEVEL|LEVEL_TRUST_MAX|LEVEL_CREATOR|LEVEL_IMMORTAL)\s+(.+?)\s*(?:/\*.*)?$",
                          text, re.M))
    values: dict[str, int] = {}
    for _ in range(3):
        for name, expr in raw.items():
            try:
                values[name] = int(eval(expr, {}, dict(values)))  # noqa: S307 - our own header
            except NameError:
                pass
    return values


def command_levels() -> dict[str, int]:
    levels = merc_levels()
    header = (ROOT / "src" / "interp.h").read_text(encoding="latin-1")
    for name, expr in re.findall(r"^#define\s+(ML|L\d+|CR|IM)\s+([^/\n]+)", header, re.M):
        levels[name] = int(eval(expr.strip(), {}, dict(levels)))  # noqa: S307
    table = (ROOT / "src" / "interp.c").read_text(encoding="latin-1")
    found = {}
    for cmd, level in re.findall(r'\{\s*"([a-z]+)",\s*\w+,\s*POS_\w+,\s*(\w+),', table):
        value = int(level) if level.isdigit() else levels.get(level)
        if value is not None:
            found.setdefault(cmd, value)
    return found


@unittest.skipIf(UNAVAILABLE, UNAVAILABLE or "")
class StaffRankTests(unittest.TestCase):
    def test_the_rank_constants_are_the_games(self) -> None:
        levels = merc_levels()
        self.assertEqual(accounts.MAX_LEVEL, levels["MAX_LEVEL"])
        self.assertEqual(accounts.LEVEL_TRUST_MAX, levels["LEVEL_TRUST_MAX"])
        self.assertEqual(accounts.LEVEL_CREATOR, levels["LEVEL_CREATOR"])
        self.assertEqual(accounts.LEVEL_IMMORTAL, levels["LEVEL_IMMORTAL"])
        self.assertEqual(server.RANK_IMMORTAL, levels["LEVEL_IMMORTAL"])
        self.assertEqual(server.RANK_CREATOR, levels["LEVEL_CREATOR"])

    def test_each_permission_needs_its_commands_level(self) -> None:
        commands = command_levels()
        for permission, command in MIRRORS.items():
            self.assertIn(command, commands, command)
            self.assertEqual(server.STAFF_PERMISSIONS[permission], commands[command],
                             f"{permission} mirrors {command}")
        for permission, need in server.STAFF_PERMISSIONS.items():
            self.assertGreaterEqual(need, server.RANK_IMMORTAL, permission)
            self.assertLessEqual(need, server.RANK_CREATOR, permission)

    def test_a_save_files_rank_is_get_trust(self) -> None:
        rank = accounts.staff_rank_from_save
        self.assertEqual(rank("Someone", 40, 0, False), 0, "mortals are not staff")
        self.assertEqual(rank("Someone", 60, 0, False), 60)
        self.assertEqual(rank("Someone", 60, 64, False), 64)
        self.assertEqual(rank("Someone", 60, 99, False), accounts.LEVEL_TRUST_MAX)
        self.assertEqual(rank("Someone", 70, 0, True), accounts.LEVEL_CREATOR)
        self.assertEqual(rank("Someone", 40, 70, False), 0, "trust alone is not staff")

    def test_the_page_hides_each_view_below_its_rank(self) -> None:
        script = (ROOT / "webadmin" / "static" / "app.js").read_text(encoding="utf-8")
        block = script.split("const VIEW_PERMISSION = {", 1)[1].split("};", 1)[0]
        views = dict(re.findall(r'(\w+): "(\w+)"', block))
        for view, permission in views.items():
            self.assertIn(permission, server.STAFF_PERMISSIONS, view)
        self.assertEqual(views["logs"], "server_log")
        self.assertEqual(views["host"], "host")
        self.assertEqual(views["logins"], "logins")


if __name__ == "__main__":
    unittest.main()
