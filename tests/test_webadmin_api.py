from __future__ import annotations

import importlib
import os
import re
import sys
import tempfile
import unittest
from contextlib import contextmanager
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

try:
    from fastapi.testclient import TestClient
    from starlette.websockets import WebSocketDisconnect

    TESTCLIENT_UNAVAILABLE_REASON = None
except Exception as exc:  # pragma: no cover - local C-only environments can skip this
    TestClient = None
    WebSocketDisconnect = Exception
    # Report why the client is missing. starlette's TestClient raises a
    # RuntimeError (not ImportError) when httpx2 is absent, so a blanket
    # "fastapi is not installed" message sends readers after the wrong
    # package. Both webadmin/requirements.txt and scripts/requirements.txt
    # are needed for these tests; CI installs both.
    TESTCLIENT_UNAVAILABLE_REASON = (
        f"web test client unavailable ({type(exc).__name__}: {exc}). "
        "Install both webadmin/requirements.txt and scripts/requirements.txt."
    )


PLAYER_FIXTURE = """#PLAYER
Name MiXeD~
Race elf~
Sex 2
Cla 3
Gui 3
Levl 12
LogO 1700050000
Plyd 7200
Room 3001
SesLogin 1700046400
SesDur   1800
HMV 100 200 150 250 75 100
Attr 14 15 16 17 18
AMod 1 2 3 4 5
ACs -10 -20 -30 -40
Hit 7
Dam 8
Exp 12345
Prac 4
Trai 2
QuestPnts 9
Alig 250
NewGold 500
NewPlat 12
NumRemorts 1
Titl the Test Hero~
Desc
A deliberately mixed-case player.
~
Sk 75 'sword'
#O
Vnum 1
Wear 6
Lev 10
End
#END
"""


class WebAdminApiTests(unittest.TestCase):
    @contextmanager
    def webadmin_client(
        self,
        local_unlock: bool = False,
        web_bind: str = "127.0.0.1",
        host_status: bool = False,
        peer: tuple[str, int] = ("127.0.0.1", 40000),
    ):
        if TestClient is None:
            self.skipTest(TESTCLIENT_UNAVAILABLE_REASON)

        repo_root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            temp_root = Path(tmp)
            player_path = temp_root / "players"
            backup_path = temp_root / "backups"
            log_path = temp_root / "toc.log"
            event_path = temp_root / "webadmin-events.tsv"
            queue_path = temp_root / "webadmin.queue"
            player_path.mkdir()
            backup_path.mkdir()
            (player_path / "MiXeD").write_text(PLAYER_FIXTURE, encoding="latin-1")
            (player_path / "notes").mkdir()
            (player_path / "invalid-name").write_text("ignored", encoding="ascii")
            log_path.write_text("first line\nsecond line\nthird line\n", encoding="utf-8")
            event_path.write_text(
                "1787680000\tinfo\t0\tA player reached level 20.\n"
                "1787680001\twizinfo\t62\tAutomated backup complete.\n",
                encoding="utf-8",
            )

            env = {
                "QUEUE_PATH": str(queue_path),
                "WEB_ADMIN_TOKEN": "secret",
                "AREA_PATH": str(repo_root / "area"),
                "BACKUP_PATH": str(backup_path),
                "PLAYER_PATH": str(player_path),
                "LOG_FILE": str(log_path),
                "EVENT_LOG_FILE": str(event_path),
                "MUD_HOST": "127.0.0.1",
                "MUD_PORT": "65534",
                "WEB_ADMIN_BIND": web_bind,
                "WEB_ADMIN_LOCAL_UNLOCK": "1" if local_unlock else "0",
                "WEB_ADMIN_HOST_STATUS": "1" if host_status else "0",
            }
            with patch.dict(os.environ, env, clear=False):
                sys.modules.pop("webadmin.server", None)
                server = importlib.import_module("webadmin.server")
                try:
                    base_url = "http://127.0.0.1:9001" if local_unlock else "http://testserver"
                    server.set_bind_address(web_bind)
                    with TestClient(server.app, base_url=base_url, client=peer) as client:
                        yield server, client, temp_root
                finally:
                    sys.modules.pop("webadmin.server", None)

    def test_self_contained_interface_and_paginated_catalogs(self) -> None:
        with self.webadmin_client() as (server, client, _):
            page = client.get("/")
            self.assertEqual(page.status_code, 200)
            self.assertIn("Times of Chaos Admin", page.text)
            self.assertIn('/static/app.js', page.text)
            self.assertIn('/static/command-sequence.js', page.text)
            self.assertIn('/static/console-output.js', page.text)
            self.assertIn('href="/client"', page.text)
            self.assertNotIn("cdn.", page.text)
            self.assertNotIn("tailwind", page.text.lower())
            self.assertIn("default-src 'self'", page.headers["Content-Security-Policy"])
            self.assertEqual(page.headers["X-Frame-Options"], "DENY")
            self.assertEqual(client.get("/docs").status_code, 404)

            stylesheet = client.get("/static/app.css")
            script = client.get("/static/app.js")
            command_sequence = client.get("/static/command-sequence.js")
            console_output = client.get("/static/console-output.js")
            self.assertEqual(stylesheet.status_code, 200)
            self.assertEqual(script.status_code, 200)
            self.assertEqual(command_sequence.status_code, 200)
            self.assertEqual(console_output.status_code, 200)
            self.assertIn("TocConsoleOutput.create", script.text)
            self.assertIn("consoleOutput.write(message)", script.text)
            self.assertIn("#game-terminal .ansi-fg-red", stylesheet.text)
            self.assertNotIn("innerHTML", console_output.text)
            self.assertNotIn("state.token", script.text)
            self.assertIn('/api/auth/local', script.text)
            # The Raspberry Pi's "Update ToC" request is gone: the live
            # host deploys through toc-auto-deploy, never the dashboard.
            self.assertNotIn('data-operation="update"', page.text)
            self.assertIn('data-view="host"', page.text)
            self.assertIn("Read-only host telemetry", page.text)
            self.assertNotIn("toc2026-", page.text + script.text)
            self.assertIn("Resource monitor", page.text)
            self.assertIn('/api/host/resources', script.text)
            # The dashboard console sends a typed line whole and lets the
            # game split it (audit, 2026-10-21); encode only counts it.
            self.assertIn("TocCommandSequence.encode(command)", script.text)
            self.assertIn("const MAX_COMMANDS = 50", command_sequence.text)
            self.assertIn('next === ";"', command_sequence.text)
            self.assertIn("quoteCanOpen", command_sequence.text)
            self.assertIn("commands, overflow", command_sequence.text)

            game_client = client.get("/client")
            self.assertEqual(game_client.status_code, 200)
            self.assertIn("Times of Chaos Client", game_client.text)
            self.assertIn('/static/client.css', game_client.text)
            self.assertIn('/static/client.js', game_client.text)
            self.assertIn('/static/command-sequence.js', game_client.text)
            # The client loads no external assets -- scripts, styles and
            # images are all local, so it runs offline. The one allowed
            # off-site URL is the Mudlet download link, a navigation anchor
            # (not a resource load, and CSP default-src 'self' does not gate
            # navigation), so the page still works with no internet.
            externals = [
                u for u in re.findall(r"https?://[^\s\"'<>]+", game_client.text)
                if "mudlet.org" not in u
            ]
            self.assertEqual(externals, [],
                             f"client should load no external assets: {externals}")
            self.assertNotIn("cdn.", game_client.text)
            self.assertIn("default-src 'self'", game_client.headers["Content-Security-Policy"])

            client_stylesheet = client.get("/static/client.css")
            client_script = client.get("/static/client.js")
            self.assertEqual(client_stylesheet.status_code, 200)
            self.assertEqual(client_script.status_code, 200)
            self.assertIn('new WebSocket(`${protocol}//${location.host}/ws`)', client_script.text)
            self.assertIn('type: "auth", token: state.token', client_script.text)
            self.assertIn('/ws/events', client_script.text)
            self.assertIn('Server activity', game_client.text)
            self.assertIn('/api/auth/local', client_script.text)
            # Line breaks are paired across WebSocket frames now (audit,
            # 2026-10-22), not by a regex within one frame; the pairing's
            # behaviour is tests/test_client_decode.js.
            self.assertIn("gameOutput.write(message);", client_script.text)
            self.assertIn("/static/console-output.js", game_client.text)
            self.assertIn('if (typeof command !== "string") return false;', client_script.text)
            self.assertIn("sendTypedLine(input.value)", client_script.text)
            self.assertIn('state.secretInput || !command.includes(";")', client_script.text)
            self.assertIn("TocCommandSequence.parse(command)", client_script.text)
            self.assertNotIn("if (!command) return false;", client_script.text)
            self.assertNotIn("if (!command || !state.terminal.socket", script.text)
            self.assertIn('addEventListener("click", focusCommandFromTerminal)', client_script.text)
            self.assertIn('addEventListener("click", focusConsoleFromTerminal)', script.text)
            self.assertIn("selection && !selection.isCollapsed", client_script.text)
            self.assertIn("selection && !selection.isCollapsed", script.text)
            self.assertNotIn("innerHTML", client_script.text)
            self.assertIn('maxlength="8191"', game_client.text)

            config = client.get("/api/config")
            self.assertEqual(config.status_code, 200)
            self.assertTrue(config.json()["admin_token_configured"])
            self.assertFalse(config.json()["local_admin_unlock"])
            self.assertEqual(config.json()["client_path"], "/client")
            self.assertEqual(config.json()["game_websocket_auth"], "same-origin")
            self.assertEqual(config.json()["log_websocket_auth"], "cookie-or-first-message")
            self.assertEqual(config.json()["event_websocket_auth"], "cookie-or-first-message")
            self.assertNotIn("update_available", config.json())
            self.assertFalse(config.json()["host_status_available"])

            health = client.get("/api/health")
            self.assertEqual(health.status_code, 200)
            self.assertTrue(health.json()["webadmin"])

            summary = client.get("/api/area_health?include_issues=false")
            self.assertEqual(summary.status_code, 200)
            self.assertNotIn("issues", summary.json())
            self.assertEqual(summary.json()["summary"]["by_severity"]["critical"], 0)

            mobs = client.get("/api/mobs", params={"limit": 2, "offset": 1})
            self.assertEqual(mobs.status_code, 200)
            self.assertEqual(len(mobs.json()), 2)
            self.assertGreater(int(mobs.headers["X-Total-Count"]), 2)

            first_mob = mobs.json()[0]
            search = client.get("/api/mobs", params={"q": first_mob["vnum"], "limit": 25})
            self.assertTrue(any(item["vnum"] == first_mob["vnum"] for item in search.json()))

            objects = client.get("/api/objects", params={"limit": 1, "offset": 1})
            rooms = client.get("/api/rooms", params={"limit": 1, "offset": 1})
            self.assertEqual(len(objects.json()), 1)
            self.assertEqual(len(rooms.json()), 1)
            self.assertGreater(int(objects.headers["X-Total-Count"]), 1)
            self.assertGreater(int(rooms.headers["X-Total-Count"]), 1)

            bad_gear_level = client.get(
                "/api/best_gear",
                params={"class_name": "warrior", "race_name": "human", "level": 71},
            )
            self.assertEqual(bad_gear_level.status_code, 400)

            self.assertEqual(
                server.telnet_negotiation_responses(bytes([255, 251, 1, 255, 253, 31])),
                bytes([255, 253, 1, 255, 252, 31]),
            )

            with patch.object(server.asyncio, "open_connection", side_effect=ConnectionRefusedError):
                with client.websocket_connect("/ws") as websocket:
                    self.assertEqual(
                        websocket.receive_text(),
                        "\0TOC_ERROR:Game server is unavailable.",
                    )

            with self.assertRaises(WebSocketDisconnect) as rejected_origin:
                with client.websocket_connect(
                    "/ws",
                    headers={"origin": "https://untrusted.example"},
                ) as websocket:
                    websocket.receive_text()
            self.assertEqual(rejected_origin.exception.code, 1008)

            with self.assertRaises(WebSocketDisconnect) as rejected_log_origin:
                with client.websocket_connect(
                    "/ws/logs",
                    headers={"origin": "https://untrusted.example"},
                ) as websocket:
                    websocket.receive_text()
            self.assertEqual(rejected_log_origin.exception.code, 1008)

            with self.assertRaises(WebSocketDisconnect) as rejected_event_origin:
                with client.websocket_connect(
                    "/ws/events",
                    headers={"origin": "https://untrusted.example"},
                ) as websocket:
                    websocket.receive_json()
            self.assertEqual(rejected_event_origin.exception.code, 1008)

            comm_source = (Path(__file__).resolve().parents[1] / "src" / "comm.c").read_text(encoding="latin-1")
            stubs_source = (Path(__file__).resolve().parents[1] / "src" / "stubs.c").read_text(encoding="latin-1")
            self.assertIn('write_web_admin_event( "wizinfo", info, level )', comm_source)
            self.assertIn('write_web_admin_event( "info", argument, 0 )', stubs_source)

            self.assertEqual(server.MAX_GAME_FRAME_BYTES, 8192)

            self.assertGreater(len(server.parser.rooms), 7000)

    def test_area_health_page_hides_room_and_item_findings(self) -> None:
        # Owner, 2026-12-04: the website's area warnings leave out every
        # finding about rooms and items; area_lint keeps them.
        def issue(severity: str, code: str, section: str = "") -> dict:
            found = {"severity": severity, "code": code, "area_file": "z.are", "message": code}
            if section:
                found["detail"] = {"section": section, "files": ["z.are"]}
            return found

        report = {
            "summary": {"areas": 1, "issues": 13,
                        "by_severity": {"critical": 4, "warning": 4, "info": 5}},
            "issues": [
                issue("warning", "disconnected-area-rooms"),
                issue("info", "restricted-isolated-rooms"),
                issue("info", "exit-placeholder"),
                issue("critical", "exit-target-missing"),
                issue("warning", "exit-target-invalid"),
                issue("info", "one-way-exit"),
                issue("info", "area-has-no-rooms"),
                issue("info", "object-has-no-source"),
                issue("critical", "duplicate-vnum", "rooms"),
                issue("critical", "duplicate-vnum", "objects"),
                issue("critical", "duplicate-vnum", "mobiles"),
                issue("warning", "area-has-no-content"),
                issue("warning", "mob-level-outlier"),
            ],
        }
        with self.webadmin_client() as (server, client, _):
            original = server.AREA_HEALTH_CACHE
            server.AREA_HEALTH_CACHE = report
            try:
                full = client.get("/api/area_health").json()
                summary = client.get("/api/area_health?include_issues=false").json()
            finally:
                server.AREA_HEALTH_CACHE = original
        self.assertEqual([i["code"] for i in full["issues"]],
                         ["duplicate-vnum", "area-has-no-content", "mob-level-outlier"])
        self.assertEqual(full["issues"][0]["detail"]["section"], "mobiles")
        for shown in (full, summary):
            self.assertEqual(shown["summary"]["issues"], 3)
            self.assertEqual(shown["summary"]["by_severity"],
                             {"critical": 1, "warning": 2, "info": 0})
        self.assertEqual(len(report["issues"]), 13, "the cached report itself is untouched")

    def test_log_and_event_views_page_instead_of_capping(self) -> None:
        """Both count back from the newest entry, so offset 0 is current."""
        with self.webadmin_client() as (server, client, temp_root):
            headers = {"X-Admin-Token": "secret"}

            self.assertEqual(client.get("/api/logs/page").status_code, 403)

            page = client.get("/api/logs/page?limit=2&offset=0",
                              headers=headers).json()
            self.assertTrue(page["present"])
            self.assertEqual(page["total"], 3)
            # Newest first: the fixture's last line comes back first.
            self.assertEqual(page["lines"], ["third line", "second line"])
            self.assertTrue(page["has_more"])

            older = client.get("/api/logs/page?limit=2&offset=2",
                               headers=headers).json()
            self.assertEqual(older["lines"], ["first line"])
            self.assertFalse(older["has_more"])

            # The bare list keeps its old shape and its old ordering.
            plain = client.get("/api/events", headers=headers).json()
            self.assertIsInstance(plain, list)
            self.assertEqual(plain[0]["channel"], "info")

            paged = client.get("/api/events?paged=1&limit=1&offset=0",
                               headers=headers).json()
            self.assertEqual(paged["total"], 2)
            self.assertTrue(paged["has_more"])
            # Newest first here too, which is the reverse of file order.
            self.assertEqual(paged["events"][0]["channel"], "wizinfo")

    def test_archived_players_are_searched_and_marked(self) -> None:
        """Owner, 2026-11-24: the website's player search finds archived
        characters too (player/archive/, moved there by the game after two
        years unseen), and opening one says it is archived. Synthetic."""
        with self.webadmin_client() as (server, client, temp_root):
            archive = server.PLAYER_PATH / "archive"
            archive.mkdir()
            (archive / "Zoldtimer").write_text(PLAYER_FIXTURE.replace("MiXeD", "Zoldtimer"),
                                               encoding="latin-1")
            # Archived and live under one name (a login brought it back and
            # the old copy stayed): the live file is the one.
            (archive / "MiXeD").write_text(PLAYER_FIXTURE, encoding="latin-1")
            headers = {"X-Admin-Token": "secret"}
            self.assertEqual(client.get("/api/players", headers=headers).json(),
                             ["MiXeD", "Zoldtimer"])
            old = client.get("/api/player/zoldtimer", headers=headers)
            self.assertEqual(old.status_code, 200)
            self.assertEqual(old.json()["name"], "Zoldtimer")
            self.assertTrue(old.json()["archived"])
            live = client.get("/api/player/MiXeD", headers=headers).json()
            self.assertFalse(live["archived"])
            self.assertEqual(client.get("/api/player/archive", headers=headers).status_code, 404)
        app = (Path(__file__).resolve().parents[1] / "webadmin" / "static" / "app.js").read_text(
            encoding="utf-8")
        self.assertIn('player.archived ? [["Status", "Archived', app)

    def test_player_privacy_case_preservation_and_log_auth(self) -> None:
        with self.webadmin_client() as (server, client, temp_root):
            event_path = temp_root / "webadmin-events.tsv"
            self.assertEqual(client.get("/api/players").status_code, 403)
            self.assertEqual(client.get("/api/player/MiXeD").status_code, 403)
            self.assertEqual(client.get("/api/auth/check").status_code, 403)
            self.assertEqual(client.get("/api/events").status_code, 403)
            self.assertEqual(client.get("/api/admin/status").status_code, 403)
            self.assertEqual(client.get("/api/host/status").status_code, 403)
            self.assertEqual(client.get("/api/host/resources").status_code, 403)

            headers = {"X-Admin-Token": "secret"}
            auth = client.get("/api/auth/check", headers=headers)
            self.assertEqual(auth.status_code, 200)
            self.assertTrue(auth.json()["authenticated"])

            players = client.get("/api/players", headers=headers)
            self.assertEqual(players.json(), ["MiXeD"])

            # Case-insensitive lookup must preserve the actual save filename and
            # must not use str.capitalize(), which broke mixed-case filenames.
            player = client.get("/api/player/mixed", headers=headers)
            self.assertEqual(player.status_code, 200)
            self.assertEqual(player.json()["name"], "MiXeD")
            self.assertEqual(player.json()["equipment"][0]["wear_slot"], "Head")
            self.assertEqual(client.get("/api/player/bad.name", headers=headers).status_code, 400)

            logs = client.get("/api/logs", params={"lines": 2}, headers=headers)
            self.assertEqual(logs.status_code, 200)
            self.assertEqual(logs.text.splitlines(), ["second line", "third line"])

            events = client.get("/api/events", params={"limit": 10}, headers=headers)
            self.assertEqual(events.status_code, 200)
            self.assertEqual([event["channel"] for event in events.json()], ["info", "wizinfo"])
            self.assertIsNone(events.json()[0]["level"])
            self.assertEqual(events.json()[1]["level"], 62)
            self.assertEqual(client.get("/api/events", params={"limit": 0}, headers=headers).status_code, 422)

            self.assertIsNone(server.parse_server_event_line("not-an-event"))
            self.assertIsNone(server.parse_server_event_line("1787680002\tprivate\t70\tHidden"))
            self.assertIsNone(server.parse_server_event_line("1787680002\twizinfo\t71\tToo high"))

            with client.websocket_connect("/ws/events") as websocket:
                websocket.send_json({"type": "auth", "token": "secret"})
                snapshot = websocket.receive_json()
                self.assertEqual(snapshot["type"], "snapshot")
                self.assertEqual(len(snapshot["events"]), 2)
                with event_path.open("a", encoding="utf-8") as event_file:
                    event_file.write("1787680002\twizinfo\t70\tLive event.\n")
                live_update = websocket.receive_json()
                self.assertEqual(live_update["type"], "events")
                self.assertEqual(live_update["events"][0]["message"], "Live event.")
                websocket.send_json({"type": "close"})
                with self.assertRaises(WebSocketDisconnect):
                    websocket.receive_json()

            with client.websocket_connect("/ws/logs") as websocket:
                websocket.send_json({"type": "auth", "token": "secret"})
                self.assertIn("third line", websocket.receive_text())
                websocket.send_json({"type": "close"})
                with self.assertRaises(WebSocketDisconnect) as closed:
                    websocket.receive_text()
            self.assertEqual(closed.exception.code, 1000)

            with self.assertRaises(WebSocketDisconnect) as rejected:
                with client.websocket_connect("/ws/logs") as websocket:
                    websocket.send_json({"type": "auth", "token": "wrong"})
                    websocket.receive_text()
            self.assertEqual(rejected.exception.code, 4003)

    def test_admin_status_reports_operations_without_exposing_queue_payloads(self) -> None:
        with self.webadmin_client() as (_, client, temp_root):
            headers = {"X-Admin-Token": "secret"}
            queue_path = temp_root / "webadmin.queue"
            queue_path.write_text("backup\n\ncommand|look\n", encoding="utf-8")
            backup_path = temp_root / "backups" / "toc-test.tar.gz"
            backup_path.write_bytes(b"backup data")

            response = client.get("/api/admin/status", headers=headers)
            self.assertEqual(response.status_code, 200)
            status = response.json()

            self.assertTrue(status["runtime"]["webadmin"])
            self.assertEqual(status["queue"]["pending_actions"], 2)
            self.assertFalse(status["queue"]["truncated"])
            self.assertTrue(status["queue"]["readable"])
            self.assertNotIn("command|look", response.text)
            self.assertEqual(status["backups"]["count"], 1)
            self.assertEqual(status["backups"]["latest"]["name"], "toc-test.tar.gz")
            self.assertEqual(status["players"]["count"], 1)
            self.assertEqual(status["players"]["recent"][0]["name"], "MiXeD")
            self.assertTrue(status["activity"]["log"]["exists"])
            self.assertTrue(status["activity"]["events"]["exists"])

    def test_host_actions_need_the_token_and_only_name_an_action(self) -> None:
        # webadmin/host_actions.py and deploy/windows-vm/toc-host-action
        # (tests/test_host_actions.py plays the helper itself).
        headers = {"X-Admin-Token": "secret"}
        with self.webadmin_client() as (_, client, temp_root):
            requests = temp_root / "host-actions"
            results = temp_root / "host-results"
            env = {"TOC_HOST_ACTION_REQUESTS": str(requests),
                   "TOC_HOST_ACTION_RESULTS": str(results)}
            with patch.dict(os.environ, env):
                self.assertEqual(client.get("/api/host/actions").status_code, 403)
                self.assertEqual(client.post("/api/host/actions",
                                             json={"action": "deploy", "confirm": "deploy"}).status_code, 403)
                # Not installed: the snapshot says so and nothing is written.
                snap = client.get("/api/host/actions", headers=headers)
                self.assertEqual(snap.status_code, 200)
                self.assertFalse(snap.json()["available"])
                self.assertEqual(client.post("/api/host/actions", headers=headers,
                                             json={"action": "state-sync", "confirm": "state-sync"}).status_code, 503)
                results.mkdir()
                self.assertEqual(client.post("/api/host/actions", headers=headers,
                                             json={"action": "sh -c id", "confirm": "sh -c id"}).status_code, 400)
                self.assertEqual(client.post("/api/host/actions", headers=headers,
                                             json={"action": "deploy"}).status_code, 400)
                self.assertFalse(requests.exists())
                asked = client.post("/api/host/actions", headers=headers,
                                    json={"action": "state-sync", "confirm": "state-sync"})
                self.assertEqual(asked.status_code, 200, asked.text)
                self.assertEqual((requests / "request").read_text(),
                                 f"{asked.json()['id']} state-sync\n")
                self.assertEqual(client.post("/api/host/actions", headers=headers,
                                             json={"action": "deploy", "confirm": "deploy"}).status_code, 409)
                snap = client.get("/api/host/actions", headers=headers).json()
                self.assertTrue(snap["available"])
                self.assertEqual(snap["busy"], "waiting")
                self.assertEqual({a["name"] for a in snap["actions"]},
                                 {"state-sync", "state-sync-reclone", "auto-deploy", "deploy", "restart-web",
                                  "status"})

    def test_host_status_is_opt_in_authenticated_and_read_only(self) -> None:
        headers = {"X-Admin-Token": "secret"}
        with self.webadmin_client() as (_, client, _):
            self.assertEqual(client.get("/api/host/status", headers=headers).status_code, 503)
            self.assertEqual(client.get("/api/host/resources", headers=headers).status_code, 503)

        payload = {
            "generated": 1788000000,
            "read_only": True,
            "host": {
                "hostname": "toc",
                "boot_id": "123456789abc",
                "uptime_seconds": 3600,
                "cpu_count": 4,
                "load_average": [0.1, 0.2, 0.3],
                "temperature_c": 40.5,
                "cpu_percent": 12.5,
                "memory": {"total_bytes": 1024, "available_bytes": 512, "used_bytes": 512},
                "swap": {"total_bytes": 1024, "free_bytes": 768, "used_bytes": 256},
                "root_filesystem": {"total_bytes": 4096, "used_bytes": 1024, "free_bytes": 3072},
                "network": {"receive_bytes_per_second": 200, "transmit_bytes_per_second": 100},
            },
            "repository": {
                "head": "abc123",
                "known_origin_main": "abc123",
                "deployed": "abc123",
                "tracked_changes": 0,
                "ahead": 0,
                "behind": 0,
                "matches_known_origin": True,
            },
            "services": [{
                "unit": "toc-game.service", "description": "Times of Chaos",
                "load_state": "loaded", "active_state": "active", "sub_state": "running",
                "result": "success", "pid": 123, "restarts": 1,
                "since": "Tue 2026-09-15 12:00:00 EDT", "exit_status": "0",
            }],
            "timers": [],
            "boots": [{"index": "0", "boot_id": "123456789abc", "range": "Tue 2026-09-15 - Tue 2026-09-15"}],
            "journal": [{
                "timestamp": 1788000000, "source": "toc-auto-deploy.service",
                "priority": "6", "message": "deployed abc123", "boot_id": "123456789abc",
            }],
            "errors": [],
        }
        with self.webadmin_client(host_status=True) as (server, client, _):
            self.assertTrue(client.get("/api/config").json()["host_status_available"])
            self.assertEqual(client.get("/api/host/status").status_code, 403)
            self.assertEqual(client.get("/api/host/resources").status_code, 403)
            # Unset, the units are the live host's: every one is a unit
            # deploy/windows-vm/ installs.
            self.assertIn("toc-game.service", server.HOST_SERVICE_UNITS)
            self.assertIn("toc-state-sync.timer", server.HOST_TIMER_UNITS)
            units_dir = Path(__file__).resolve().parents[1] / "deploy" / "windows-vm"
            for unit in server.HOST_SERVICE_UNITS + server.HOST_TIMER_UNITS + server.HOST_JOURNAL_UNITS:
                self.assertTrue((units_dir / unit).is_file(), unit)
            self.assertIsNone(server.run_host_command(("sh", "-c", "id")))
            self.assertEqual(
                server.parse_cpu_counters("cpu 10 2 3 80 5 0 0 0\ncpu0 1 1 1 1"),
                (100, 85),
            )
            self.assertEqual(
                server.parse_network_counters(
                    "lo: 100 0 0 0 0 0 0 0 100 0 0 0 0 0 0 0\n"
                    "eth0: 200 0 0 0 0 0 0 0 300 0 0 0 0 0 0 0\n"
                ),
                (200, 300),
            )
            shutdown_entries = server.parse_journal_output(
                '{"_SYSTEMD_UNIT":"init.scope","SYSLOG_IDENTIFIER":"systemd-shutdown",'
                '"MESSAGE":"Syncing filesystems.","__REALTIME_TIMESTAMP":"1788000000000000"}',
                "systemd-shutdown",
            )
            self.assertEqual(shutdown_entries[0]["source"], "systemd-shutdown")
            with patch.object(server, "host_status_snapshot", return_value=payload):
                response = client.get("/api/host/status", headers=headers)
            self.assertEqual(response.status_code, 200)
            self.assertTrue(response.json()["read_only"])
            self.assertEqual(response.json()["services"][0]["unit"], "toc-game.service")
            self.assertNotIn("command", response.json())
            resource_payload = {
                "generated": payload["generated"],
                "read_only": True,
                "host": payload["host"],
            }
            with patch.object(server, "host_resource_snapshot", return_value=resource_payload):
                resources = client.get("/api/host/resources", headers=headers)
            self.assertEqual(resources.status_code, 200)
            self.assertEqual(resources.json()["host"]["cpu_percent"], 12.5)
            self.assertNotIn("journal", resources.json())

    def test_loopback_client_can_open_and_close_a_local_admin_session(self) -> None:
        with self.webadmin_client(local_unlock=True) as (_, client, _):
            config = client.get("/api/config")
            self.assertTrue(config.json()["local_admin_unlock"])
            self.assertEqual(client.get("/api/auth/check").status_code, 403)

            unlocked = client.post("/api/auth/local")
            self.assertEqual(unlocked.status_code, 200)
            self.assertEqual(unlocked.json()["mode"], "local")
            cookie = unlocked.headers["set-cookie"].lower()
            self.assertIn("httponly", cookie)
            self.assertIn("samesite=strict", cookie)

            self.assertEqual(client.get("/api/auth/check").status_code, 200)
            self.assertEqual(client.get("/api/players").json(), ["MiXeD"])

            # A state-changing request on the cookie alone must come from
            # the dashboard's own pages (roadmap A3): a cross-site form is
            # refused before anything runs; the header token never asks.
            cross = client.post("/api/command", json={"command": "fsave"},
                                headers={"origin": "https://untrusted.example"})
            self.assertEqual(cross.status_code, 403)
            self.assertIn("Cross-site", cross.json()["detail"])
            fetched = client.post("/api/command", json={"command": "fsave"},
                                  headers={"sec-fetch-site": "cross-site"})
            self.assertEqual(fetched.status_code, 403)
            bare = client.post("/api/command", json={"command": "fsave"})
            self.assertEqual(bare.status_code, 403, "a cookie POST that says nothing")
            same = client.post("/api/command", json={"command": "fsave"},
                               headers={"sec-fetch-site": "same-origin"})
            self.assertNotEqual(same.status_code, 403, same.text)

            session_cookie = client.cookies.get("toc_admin_session")
            with client.websocket_connect(
                "ws://127.0.0.1:9001/ws/logs",
                headers={"cookie": f"toc_admin_session={session_cookie}"},
            ) as websocket:
                self.assertIn("third line", websocket.receive_text())
                websocket.send_json({"type": "close"})
                with self.assertRaises(WebSocketDisconnect):
                    websocket.receive_text()

            with client.websocket_connect(
                "ws://127.0.0.1:9001/ws/events",
                headers={"cookie": f"toc_admin_session={session_cookie}"},
            ) as websocket:
                self.assertEqual(websocket.receive_json()["type"], "snapshot")
                websocket.send_json({"type": "close"})
                with self.assertRaises(WebSocketDisconnect):
                    websocket.receive_json()

            self.assertEqual(client.post("/api/auth/logout").status_code, 200)
            self.assertEqual(client.get("/api/auth/check").status_code, 403)

        with self.webadmin_client(local_unlock=True, web_bind="0.0.0.0") as (_, client, _):
            self.assertFalse(client.get("/api/config").json()["local_admin_unlock"])
            self.assertEqual(client.post("/api/auth/local").status_code, 403)

    def test_channel_history_is_token_gated_and_filterable(self) -> None:
        """What was said on the shared channels, and nothing else.

        The journal is appended to by a running game, so a read can land
        on a half-written line; the parser skips those rather than
        raising. The channel list is built from the whole file, not the
        filtered window, or filtering to one channel would drop every
        other channel out of its own dropdown.
        """
        with self.webadmin_client() as (server, client, temp_root):
            journal = temp_root / "channels.tsv"
            journal.write_text(
                "\n".join([
                    "1700000000\tgossip\tAlaric\tanyone selling a shield",
                    "1700000060\tauction\tEclipse\tselling a tower shield",
                    "1700000120\tgossip\tAlaric\tI will take it",
                    # a questmaster's patter, from before the game stopped
                    # journaling it (owner, 2026-11-24): never shown
                    "1700000130\tsay\tQuestor Thews\tFortune favors the bold - good luck!",
                    "1700000131\tsay\tQuestor Thews\tHere's your 77p 6g 45s 70c - well earned!",
                    "1700000132\tsay\tQuestor Thews\tStreak of 6 in a row! A +50% bonus has been added!",
                    # an immortal switched into Questor: the game journals
                    # it on purpose, and it is shown (review, 2026-11-24)
                    "1700000133\tsay\tQuestor Thews\tMeet me at the great oak, all of you.",
                    # a tab inside the text must not split into a column
                    "1700000180\tgossip\tMisery\tone\ttwo",
                    # junk from a read that landed mid-write
                    "not-a-timestamp\tgossip\tBad\tnope",
                    "1700000240\ttruncated",
                ]) + "\n",
                encoding="latin-1",
            )

            with patch.object(server, "CHANNEL_JOURNAL", journal):
                denied = client.get("/api/channels")
                self.assertEqual(
                    denied.status_code, 403,
                    "chat history must stay behind the token",
                )

                headers = {"X-Admin-Token": "secret"}
                payload = client.get("/api/channels", headers=headers).json()
                one = client.get(
                    "/api/channels?channel=auction", headers=headers
                ).json()
                found = client.get(
                    "/api/channels?search=shield", headers=headers
                ).json()

        self.assertTrue(payload["journal_present"])
        self.assertEqual(payload["channels"], ["auction", "gossip", "say"])

        # Newest first, and the two unparseable rows are gone.
        texts = [line["text"] for line in payload["lines"]]
        self.assertEqual(texts[0], "one\ttwo")
        self.assertEqual(len(payload["lines"]), 5)
        questor = [line["text"] for line in payload["lines"] if line["speaker"] == "Questor Thews"]
        self.assertEqual(questor, ["Meet me at the great oak, all of you."],
                         "the patter hidden, a switched immortal's say shown")

        self.assertEqual([line["speaker"] for line in one["lines"]], ["Eclipse"])
        self.assertEqual(
            one["channels"], ["auction", "gossip", "say"],
            "filtering to a channel must not empty the channel list",
        )

        self.assertEqual(
            sorted(line["speaker"] for line in found["lines"]),
            ["Alaric", "Eclipse"],
        )

    def test_login_history_pairs_sessions_and_reports_playtime(self) -> None:
        """The journal is two half-records per session; the API joins them.

        The game writes a row when a session starts and another when it ends,
        so a duration only exists once both have been seen. The awkward cases
        are the ones that actually happen: a session still open, and an end
        whose start has already been trimmed off the front of the file.
        """
        with self.webadmin_client() as (server, client, temp_root):
            journal = temp_root / "logins.tsv"
            journal.write_text(
                "\n".join([
                    # a complete session, ended by quit
                    "1700000000\tMixed\t10.0.0.5\tconnect",
                    "1700003600\tMixed\t10.0.0.5\tquit\t3600",
                    # a complete session, ended by a dropped link
                    "1700010000\tOther\t10.0.0.9\tnew",
                    "1700010090\tOther\t10.0.0.9\tlinkdead\t90",
                    # still connected: no end row yet
                    "1700020000\tThird\t10.0.0.7\treconnect",
                    # an end with no start, as after a journal trim
                    "1700030000\tOrphan\t10.0.0.3\tquit\t120",
                    # junk the game could leave behind on a crash mid-write
                    "not-a-timestamp\tBad\thost\tconnect",
                    "1700040000\ttruncated",
                ]) + "\n",
                encoding="latin-1",
            )

            with patch.object(server, "LOGIN_JOURNAL", journal):
                denied = client.get("/api/logins")
                self.assertEqual(denied.status_code, 403, "IPs must stay behind the token")

                payload = client.get(
                    "/api/logins", headers={"X-Admin-Token": "secret"}
                ).json()

            self.assertTrue(payload["journal_present"])
            sessions = {s["name"]: s for s in payload["sessions"]}

            self.assertEqual(sessions["Mixed"]["duration"], 3600)
            self.assertEqual(sessions["Mixed"]["ended"], "quit")
            self.assertEqual(sessions["Mixed"]["host"], "10.0.0.5")

            self.assertEqual(sessions["Other"]["duration"], 90)
            self.assertEqual(sessions["Other"]["ended"], "linkdead")

            # Open session: reported, but with no invented duration.
            self.assertIsNone(sessions["Third"]["duration"])
            self.assertIsNone(sessions["Third"]["ended"])
            self.assertEqual(sessions["Third"]["login"], 1700020000)

            # Orphaned end: the playtime is kept even though the start is gone.
            self.assertEqual(sessions["Orphan"]["duration"], 120)
            self.assertIsNone(sessions["Orphan"]["login"])

            # Malformed rows are skipped, not fatal.
            self.assertNotIn("Bad", sessions)
            self.assertEqual(len(payload["sessions"]), 4)

            # Newest first.
            stamps = [s["logout"] or s["login"] for s in payload["sessions"]]
            self.assertEqual(stamps, sorted(stamps, reverse=True))

            # Lifetime totals come from the save file, not the journal.
            saved = payload["players"]["MiXeD"]
            self.assertEqual(saved["played"], 7200)
            self.assertEqual(saved["last_session"], 1800)
            self.assertEqual(saved["last_login"], 1700046400)
            # The character's level, not the level of an object it carries.
            self.assertEqual(saved["level"], 12)

    def test_login_history_is_empty_not_broken_before_any_login(self) -> None:
        """A server that has not been logged into yet still renders."""
        with self.webadmin_client() as (server, client, temp_root):
            missing = temp_root / "no-such-logins.tsv"
            with patch.object(server, "LOGIN_JOURNAL", missing):
                payload = client.get(
                    "/api/logins", headers={"X-Admin-Token": "secret"}
                ).json()
            self.assertFalse(payload["journal_present"])
            self.assertEqual(payload["sessions"], [])

    def test_login_history_closes_superseded_and_stale_open_sessions(self) -> None:
        """A second connect (e.g. after dropping at MOTD or switching to TLS)
        or a reconnect must not leave the earlier row permanently open as
        'still connected', and MSSP live_count caps stale unclosed ends."""
        with self.webadmin_client() as (server, client, temp_root):
            journal = temp_root / "logins.tsv"
            journal.write_text(
                "\n".join([
                    # Dropped during MOTD, then connected again and quit:
                    "1700001000\tZalpha\t203.0.113.10\tconnect",
                    "1700001019\tZalpha\t203.0.113.10\tconnect",
                    "1700004600\tZalpha\t203.0.113.10\tquit\t3581",
                    # New character immediately followed by connect and quit:
                    "1700005000\tZbeta\t203.0.113.11\tnew",
                    "1700005006\tZbeta\t203.0.113.11\tconnect",
                    "1700005090\tZbeta\t203.0.113.11\tquit\t84",
                    # Reconnect without prior linkdead row:
                    "1700006000\tZgamma\t203.0.113.12\tconnect",
                    "1700006100\tZgamma\t203.0.113.12\treconnect",
                    "1700006500\tZgamma\t203.0.113.12\tquit\t500",
                    # Two unclosed starts at EOF: older stale, newer live:
                    "1700007000\tZstale\t203.0.113.13\tconnect",
                    "1700008000\tZlive\t203.0.113.14\tconnect",
                ]) + "\n",
                encoding="latin-1",
            )

            with patch.object(server, "LOGIN_JOURNAL", journal), \
                    patch.object(server, "probe_game", return_value=(True, 1)):
                payload = client.get(
                    "/api/logins", headers={"X-Admin-Token": "secret"}
                ).json()

            sessions = payload["sessions"]
            by_key = [(s["name"], s["login"], s["event"], s["ended"], s["duration"])
                      for s in sessions]

            # Zalpha: earlier connect closed as 'no logout', later quit cleanly.
            self.assertIn(("Zalpha", 1700001000, "connect", "no logout", None), by_key)
            self.assertIn(("Zalpha", 1700001019, "connect", "quit", 3581), by_key)
            # Zbeta: 'new' closed as 'no logout', later connect quit cleanly.
            self.assertIn(("Zbeta", 1700005000, "new", "no logout", None), by_key)
            self.assertIn(("Zbeta", 1700005006, "connect", "quit", 84), by_key)
            # Zgamma: earlier connect marked 'reconnected', later quit cleanly.
            self.assertIn(("Zgamma", 1700006000, "connect", "reconnected", None), by_key)
            self.assertIn(("Zgamma", 1700006100, "reconnect", "quit", 500), by_key)
            # With live_count=1, Zstale is marked 'no logout' and only Zlive stays open.
            self.assertIn(("Zstale", 1700007000, "connect", "no logout", None), by_key)
            self.assertIn(("Zlive", 1700008000, "connect", None, None), by_key)

            # With live_count=0, neither Zstale nor Zlive shows as still connected.
            with patch.object(server, "LOGIN_JOURNAL", journal), \
                    patch.object(server, "probe_game", return_value=(True, 0)):
                zero = client.get(
                    "/api/logins", headers={"X-Admin-Token": "secret"}
                ).json()["sessions"]
            self.assertFalse(
                any(s["ended"] is None and s["login"] is not None for s in zero),
                zero,
            )

    def test_admin_only_interface_is_marked_and_hidden_until_unlocked(self) -> None:
        """The dashboard is on a public port, so the locked view has to be tidy.

        Every section whose data comes only from a token-protected route is
        marked `data-admin`, the stylesheet hides those until the body carries
        `admin-unlocked`, and the script sets that class from the auth state
        alone. A view added later without the marker shows up as a panel of
        "Locked" rows to anyone who opens the page.
        """
        static = Path(__file__).resolve().parents[1] / "webadmin" / "static"
        markup = (static / "index.html").read_text(encoding="utf-8")
        styles = (static / "app.css").read_text(encoding="utf-8")
        script = (static / "app.js").read_text(encoding="utf-8")

        for view in ("players", "console", "logs", "host", "operations"):
            self.assertIn(
                f'<button class="nav-item" type="button" data-admin data-view="{view}">',
                markup,
                f"{view} nav item is not marked admin-only",
            )
            self.assertIn(
                f'<section class="view" data-admin id="{view}-view"',
                markup,
                f"{view} view is not marked admin-only",
            )

        self.assertIn("body:not(.admin-unlocked) [data-admin]", styles)
        self.assertIn('classList.toggle("admin-unlocked", state.authenticated)', script)

        # And the locked page must not be reachable into an admin view by hash.
        self.assertIn(
            'if (ADMIN_VIEWS.has(view) && !canView(view)) view = "overview";',
            script,
        )
        # Staff access is the signed-in account's rank: no token box.
        self.assertNotIn('id="auth-button"', markup)
        self.assertNotIn('id="auth-dialog"', markup)
        self.assertIn('applyStaff(await api("/api/auth/me"))', script)

    def test_local_unlock_ignores_a_spoofed_loopback_host_header(self) -> None:
        """The unlock must read the connection, not the request.

        It used to gate on the Host header, which the caller writes: a request
        from anywhere carrying `Host: 127.0.0.1` was handed an admin session
        cookie, and that cookie opens every protected endpoint. The peer
        address is the one part of a request a remote caller cannot choose.
        """
        remote = ("203.0.113.9", 51000)
        with self.webadmin_client(local_unlock=True, peer=remote) as (server, client, _):
            self.assertFalse(
                client.get("/api/config", headers={"host": "127.0.0.1"}).json()[
                    "local_admin_unlock"
                ]
            )
            denied = client.post("/api/auth/local", headers={"host": "127.0.0.1"})
            self.assertEqual(denied.status_code, 403)
            self.assertIsNone(denied.cookies.get(server.LOCAL_ADMIN_COOKIE))

            # Nor by presenting the cookie the loopback path would have set.
            client.cookies.set(
                server.LOCAL_ADMIN_COOKIE, server.local_admin_session_value()
            )
            self.assertEqual(
                client.get("/api/auth/check", headers={"host": "127.0.0.1"}).status_code,
                403,
            )

    def test_local_unlock_is_off_whenever_the_bound_address_is_not_loopback(self) -> None:
        """The gate reads the address that was actually bound.

        It used to read WEB_ADMIN_BIND while uvicorn bound whatever --host
        said, and the production unit passes --host 0.0.0.0 with no such
        variable set, so the gate believed it was loopback-bound.
        """
        with self.webadmin_client(local_unlock=True) as (server, client, _):
            self.assertTrue(server.local_admin_unlock_enabled())
            self.assertEqual(client.post("/api/auth/local").status_code, 200)

            server.set_bind_address("0.0.0.0")
            self.assertFalse(server.local_admin_unlock_enabled())
            self.assertEqual(client.post("/api/auth/local").status_code, 403)
            self.assertEqual(client.get("/api/auth/check").status_code, 403)

    def test_commands_reload_and_queue_validation(self) -> None:
        with self.webadmin_client() as (server, client, temp_root):
            queue_path = temp_root / "webadmin.queue"
            headers = {"X-Admin-Token": "secret"}

            accepted = client.post(
                "/api/command",
                json={"command": "look"},
                headers=headers,
            )
            self.assertEqual(accepted.status_code, 200)
            # The shared token runs at the creator's rank, as WebAdmin.
            self.assertIn(f"command_as|{accepted.json()['id']}|WebAdmin|72|look",
                          queue_path.read_text(encoding="utf-8"))

            original_queue = queue_path.read_text(encoding="utf-8")
            for invalid_command in ("look\nshutdown", "look|shutdown", "x" * 256):
                rejected = client.post(
                    "/api/command",
                    json={"command": invalid_command},
                    headers=headers,
                )
                self.assertEqual(rejected.status_code, 400)
            self.assertEqual(queue_path.read_text(encoding="utf-8"), original_queue)

            # The game sends only ASCII; clients decode Latin-1, so a
            # pasted em dash reached players as mojibake.
            dashed = client.post(
                "/api/announce",
                json={"message": "Back soon \u2014 \u201cbrb\u201d\u2026"},
                headers=headers,
            )
            self.assertEqual(dashed.status_code, 200)
            self.assertIn('announce|Back soon -- "brb"...',
                          queue_path.read_text(encoding="utf-8"))
            accented = client.post(
                "/api/wizinfo",
                json={"message": "caf\u00e9", "level": 62},
                headers=headers,
            )
            self.assertEqual(accented.status_code, 400)
            self.assertTrue(queue_path.read_text(encoding="utf-8").isascii())

            bad_level = client.post(
                "/api/wizinfo",
                json={"message": "Test", "level": 71},
                headers=headers,
            )
            self.assertEqual(bad_level.status_code, 400)

            backups = client.get("/api/backups", headers=headers)
            self.assertEqual(backups.status_code, 200)
            self.assertEqual(backups.json(), [])

            # With no token set on the server, a token opens nothing; staff
            # then comes only from accounts (Dec 6, 2026), so it is 403, not
            # the old "admin API disabled" 503.
            with patch.object(server, "_WEB_ADMIN_TOKEN", ""):
                disabled = client.post("/api/backup", headers=headers)
            self.assertEqual(disabled.status_code, 403)

            # The Pi's update request route is gone with the Pi.
            self.assertIn(client.post("/api/update", headers=headers).status_code, (404, 405))

            original_parser = server.parser
            original_health = server.AREA_HEALTH_CACHE
            broken_parser = SimpleNamespace(
                areas={}, mobiles={}, objects={}, rooms={}, resets={},
                errors=[{"file": "broken.are", "error": "bad data"}],
                parse_all=Mock(),
            )
            critical_health = {
                "summary": {
                    "areas": 0, "mobiles": 0, "objects": 0, "rooms": 0,
                    "listed_area_files": 1, "parse_errors": 1, "issues": 1,
                    "by_severity": {"critical": 1, "warning": 0, "info": 0},
                },
                "issues": [{
                    "severity": "critical", "code": "area-parse-error",
                    "message": "broken.are failed to parse",
                }],
            }
            with (
                patch.object(server, "AreaParser", return_value=broken_parser),
                patch.object(server, "build_area_health", return_value=critical_health),
            ):
                rejected_reload = client.post("/api/reload", headers=headers)
            self.assertEqual(rejected_reload.status_code, 422)
            self.assertIs(server.parser, original_parser)

            healthy_parser = SimpleNamespace(
                areas={"test.are": object()}, mobiles={1: object()},
                objects={2: object()}, rooms={3: object()}, resets={"test.are": []},
                errors=[], parse_all=Mock(),
            )
            healthy_health = {
                "summary": {
                    "areas": 1, "mobiles": 1, "objects": 1, "rooms": 1,
                    "listed_area_files": 1, "parse_errors": 0, "issues": 0,
                    "by_severity": {"critical": 0, "warning": 0, "info": 0},
                },
                "issues": [],
            }
            try:
                with (
                    patch.object(server, "AreaParser", return_value=healthy_parser),
                    patch.object(server, "build_area_health", return_value=healthy_health),
                ):
                    accepted_reload = client.post("/api/reload", headers=headers)
                self.assertEqual(accepted_reload.status_code, 200)
                self.assertIs(server.parser, healthy_parser)
                self.assertIs(server.AREA_HEALTH_CACHE, healthy_health)
                self.assertEqual(accepted_reload.json()["rooms"], 1)
            finally:
                server.parser = original_parser
                server.AREA_HEALTH_CACHE = original_health

            nested_queue = temp_root / "nested" / "admin.queue"
            writer = server.QueueWriter(nested_queue)
            writer.append("backup")
            self.assertEqual(nested_queue.read_text(encoding="utf-8"), "backup\n")
            with self.assertRaises(ValueError):
                writer.append("backup\nshutdown")


    def test_dungeons_page_is_staff_only_read_only_and_by_serial(self) -> None:
        """Dungeons phase 3b: the switch, the open runs from the journal (by
        serial), recent runs from log/dungeons.tsv, tuning defaults beside
        the live overrides, and tools/dungeon_report.py's flags and drift."""
        with self.webadmin_client() as (server, client, temp_root):
            headers = {"X-Admin-Token": "secret"}
            area = temp_root / "area"
            (area / "dungeon").mkdir(parents=True)
            (area / "dungeon_switch.txt").write_text("open\n", encoding="ascii")
            (area / "dungeon_runs.txt").write_text(
                "next 9\nopen 7 1796247009 14591626 0 54 4 133148 140022\n"
                "mode 7 hard cave\ntier 7 3\nopen 8 1796247100 99 1 20 4 133148\n"
                "tier 8 0\ntier 42 5\ncrashed 3 1796240000\n", encoding="ascii")
            (area / "dungeon" / "tuning.dat").write_text(
                "# defaults\nversion 12\nfloors            normal 4 hard 5\n"
                "timers            start_cooldown 20 limit_normal 90\n", encoding="ascii")
            (area / "dungeon" / "tuning.live.dat").write_text(
                "# overrides\nversion 3\ntimers start_cooldown 15 limit_normal 90\n"
                "made.up 1\n", encoding="ascii")
            now = int(server.time.time())
            (temp_root / "dungeons.tsv").write_text(
                "%d\tswitch\trun=0\twho=staff open=1\n"
                "%d\tstart\trun=5\tmode=normal theme=crypt seed=1 level=12 party=1\n"
                "%d\tend\trun=5\treason=boss mode=normal theme=crypt affixes=strong seed=1 "
                "level=12 floors=4/4 secs=2400 xp=900 qp=480 levels=4.40 "
                "party=133148:thief:12>16:+4.40 tuning=12/1 overrides=0/2\n"
                "%d\tend\trun=6\treason=wipe mode=hard theme=ember affixes=fire seed=2 "
                "level=30 floors=2/5 secs=900 xp=10 qp=0 levels=0.10 "
                "party=140022:mage:30>30:+0.10:died tuning=12/1 overrides=0/2\n"
                "%d\tend\trun=7\treason=boss mode=nightmare tier=3 theme=cave affixes=none "
                "seed=3 level=54 floors=5/5 secs=1800 xp=50 qp=9 levels=0.20 "
                "party=133148:thief:54>54:+0.20 tuning=12/1 overrides=0/2\n"
                % (now - 300, now - 290, now - 200, now - 100, now - 50), encoding="latin-1")
            with patch.object(server, "AREA_PATH", area):
                self.assertEqual(client.get("/api/dungeons").status_code, 403)
                self.assertEqual(client.get("/api/dungeons/report").status_code, 403)
                data = client.get("/api/dungeons", headers=headers).json()
            self.assertTrue(data["switch"]["open"])
            runs = data["journal"]["open"]
            self.assertEqual([r["run"] for r in runs], [7, 8])
            self.assertEqual((runs[0]["mode"], runs[0]["theme"], runs[0]["members"]),
                             ("hard", "cave", [133148, 140022]))
            self.assertTrue(runs[1]["test"])
            # Nightmare tiers: the journal's "tier <id> <n>" line (src/
            # dungeon_tiers.c), on its open run only, and 0 for any other.
            self.assertEqual([r["tier"] for r in runs], [3, 0])
            self.assertEqual(data["journal"]["next"], 9)
            self.assertEqual(data["journal"]["crashed"], [{"run": 3, "time": 1796240000}])
            self.assertEqual([r["run"] for r in data["recent"]], ["7", "6", "5"], "newest first")
            self.assertEqual((data["recent"][0]["mode"], data["recent"][0]["tier"]),
                             ("nightmare", "3"))
            self.assertEqual(data["recent"][1]["tier"], "")
            self.assertEqual(data["recent"][1]["reason"], "wipe")
            self.assertEqual(data["recent"][2]["party"], "133148:thief:12>16:+4.40")
            self.assertEqual(data["today"]["ends_today"], 3)
            self.assertEqual(data["today"]["reasons_today"], {"boss": 2, "wipe": 1})
            self.assertEqual([e["kind"] for e in data["events"]], ["switch"])
            rows = {r["key"]: r for r in data["tuning"]["rows"]}
            self.assertEqual(rows["timers"]["default"], "start_cooldown 20 limit_normal 90")
            self.assertEqual(rows["timers"]["live"], "start_cooldown 15 limit_normal 90")
            self.assertIsNone(rows["floors"]["live"])
            self.assertTrue(rows["made.up"]["unknown"])
            self.assertEqual((data["tuning"]["version"], data["tuning"]["live_version"],
                              data["tuning"]["overrides"]), ("12", "3", 2))
            # By serial only: the fixture's player is named nowhere.
            self.assertNotIn("MiXeD", str(data))

            # The report tool's own reading: a wipe share over its target.
            (temp_root / "dungeons").mkdir()
            (temp_root / "dungeons" / "20261202-5.tsv").write_text(
                "1796247009000\trun\tseed=1 members=133148:12:thief:0:10:100:5:4:6:0.5\n"
                "1796247100000\tfloor\tfloor=1 kills=20/22 secs=600\n", encoding="latin-1")
            report = client.get("/api/dungeons/report", headers=headers).json()
            self.assertTrue(report["available"], report)
            self.assertEqual(report["finished"], 3)
            self.assertEqual(report["runs_read"], 1)
            self.assertFalse(report["partial"])
            self.assertTrue(any("wipes" in f for f in report["flags"]), report["flags"])
            self.assertIsInstance(report["drift"], list)

            # Nothing on the page writes: both are GETs, no POST answers.
            self.assertEqual(client.post("/api/dungeons", headers=headers).status_code, 405)

        static = Path(__file__).resolve().parents[1] / "webadmin" / "static"
        markup = (static / "index.html").read_text(encoding="utf-8")
        script = (static / "app.js").read_text(encoding="utf-8")
        self.assertIn('<button class="nav-item" type="button" data-admin data-view="dungeons">',
                      markup)
        self.assertIn('<section class="view" data-admin id="dungeons-view"', markup)
        self.assertIn('dungeons: "dashboard"', script)
        self.assertIn("const ADMIN_VIEWS = new Set(Object.keys(VIEW_PERMISSION));", script)
        self.assertIn('api("/api/dungeons?limit=50", { auth: true })', script)
        # The page shows a run's Nightmare tier, open or ended.
        self.assertIn("return n > 0 ? `nightmare ${n}` : mode;", script)
        self.assertIn('dungeonModeLabel(r.mode || "?", r.tier)', script)
        self.assertIn('dungeonModeLabel(r.mode || "normal", r.tier)', script)

    # ---------------------------------------- performance pass (2026-12-04)

    @staticmethod
    def _bump_mtime(path: Path, step_ns: int = 5_000_000_000) -> None:
        """Move a file's mtime on by `step_ns` whatever the clock's
        resolution, so a same-size rewrite still has a new stamp."""
        st = path.stat()
        os.utime(path, ns=(st.st_atime_ns, st.st_mtime_ns + step_ns))

    def test_login_journal_and_playtime_reads_are_cached_by_stamp(self) -> None:
        """/api/logins reads logins.tsv and every save file; a repeat visit
        with nothing changed reads neither again, and the answer is the
        same. A changed size or mtime reads that one file again."""
        with self.webadmin_client() as (server, client, temp_root):
            headers = {"X-Admin-Token": "secret"}
            journal = temp_root / "logins.tsv"
            journal.write_text("1700000000\tMixed\t10.0.0.5\tconnect\n"
                               "1700003600\tMixed\t10.0.0.5\tquit\t3600\n",
                               encoding="latin-1")
            players = temp_root / "players"
            (players / "Other").write_text("#PLAYER\nName Other~\nLevl 3\nPlyd 60\n#END\n",
                                           encoding="latin-1")
            journal_reads = Mock(wraps=server._read_login_journal)
            save_reads = Mock(wraps=server._read_playtime_record)
            with patch.object(server, "LOGIN_JOURNAL", journal), \
                    patch.object(server, "_read_login_journal", journal_reads), \
                    patch.object(server, "_read_playtime_record", save_reads):
                first = client.get("/api/logins", headers=headers).json()
                self.assertEqual((journal_reads.call_count, save_reads.call_count), (1, 2))
                second = client.get("/api/logins", headers=headers).json()
                self.assertEqual((journal_reads.call_count, save_reads.call_count), (1, 2),
                                 "an unchanged journal and saves are not read again")
                first.pop("generated")
                second.pop("generated")
                self.assertEqual(first, second)
                self.assertEqual(second["players"]["Other"],
                                 {"played": 60, "last_session": None, "last_login": None,
                                  "level": 3})
                self.assertEqual(second["players"]["MiXeD"]["logout"], 1700050000)

                # An appended row: a new size, so the journal is read again.
                with journal.open("a", encoding="latin-1") as fh:
                    fh.write("1700010000\tOther\t10.0.0.9\tnew\n")
                third = client.get("/api/logins", headers=headers).json()
                self.assertEqual(journal_reads.call_count, 2)
                self.assertEqual(third["total"], 2)
                self.assertEqual(save_reads.call_count, 2)

                # Same size, new mtime: only that save file is read again.
                (players / "Other").write_text("#PLAYER\nName Other~\nLevl 4\nPlyd 90\n#END\n",
                                               encoding="latin-1")
                self._bump_mtime(players / "Other")
                fourth = client.get("/api/logins", headers=headers).json()
                self.assertEqual(save_reads.call_count, 3)
                self.assertEqual(save_reads.call_args.args[0].name, "Other")
                self.assertEqual((fourth["players"]["Other"]["level"],
                                  fourth["players"]["Other"]["played"]), (4, 90))

                # A removed file drops out, a cached answer is not reused.
                (players / "Other").unlink()
                self.assertNotIn("Other", client.get("/api/logins", headers=headers).json()["players"])

            # The rows parse_login_journal hands out are copies of the list:
            # a caller slicing or appending cannot change the cache.
            rows = server.parse_login_journal(journal)
            rows.append({"when": 0})
            self.assertEqual(len(server.parse_login_journal(journal)), 3)
            self.assertEqual(len(server.parse_login_journal(journal, limit=1)), 1)
            self.assertEqual(server.parse_login_journal(temp_root / "missing.tsv"), [])

    def test_login_and_player_routes_read_disk_in_a_thread(self) -> None:
        """The blocking reads behind /api/logins, /api/players and
        /api/player/{name} go through asyncio.to_thread, not the loop."""
        with self.webadmin_client() as (server, client, _):
            headers = {"X-Admin-Token": "secret"}
            real = server.asyncio.to_thread
            seen = []

            async def spy(fn, *args, **kwargs):
                seen.append(getattr(fn, "__name__", repr(fn)))
                return await real(fn, *args, **kwargs)

            with patch.object(server.asyncio, "to_thread", spy):
                self.assertEqual(client.get("/api/logins", headers=headers).status_code, 200)
                self.assertEqual(client.get("/api/players", headers=headers).json(), ["MiXeD"])
                self.assertEqual(client.get("/api/player/MiXeD", headers=headers).json()["name"],
                                 "MiXeD")
                self.assertEqual(client.get("/api/player/Nobody", headers=headers).status_code, 404)
            for name in ("login_history", "player_names", "parse_player_file"):
                self.assertIn(name, seen)

    def test_dungeon_pages_are_cached_by_their_files_stamps(self) -> None:
        """/api/dungeons and /api/dungeons/report rebuild only when a file
        they read changes: log/dungeons.tsv, the area files, a run file."""
        with self.webadmin_client() as (server, client, temp_root):
            headers = {"X-Admin-Token": "secret"}
            area = temp_root / "area"
            (area / "dungeon").mkdir(parents=True)
            (area / "dungeon_switch.txt").write_text("open\n", encoding="ascii")
            now = int(server.time.time())
            summary = temp_root / "dungeons.tsv"
            summary.write_text(
                "%d\tend\trun=5\treason=wipe mode=normal theme=crypt level=12 floors=1/4 "
                "secs=60 party=133148:thief:12>12:+0.00:died\n" % (now - 60),
                encoding="latin-1")
            runs = temp_root / "dungeons"
            runs.mkdir()
            run_file = runs / "20261204-5.tsv"
            run_file.write_text("1796247009000\trun\tseed=1 members=133148:12:thief:0:10:100:5:4:6:0.5\n",
                                encoding="latin-1")
            overview_builds = Mock(wraps=server._build_dungeon_overview)
            report_loads = Mock(wraps=server._dungeon_report_module)
            with patch.object(server, "AREA_PATH", area), \
                    patch.object(server, "_build_dungeon_overview", overview_builds), \
                    patch.object(server, "_dungeon_report_module", report_loads):
                first = client.get("/api/dungeons", headers=headers).json()
                report = client.get("/api/dungeons/report", headers=headers).json()
                self.assertTrue(report["available"], report)
                self.assertEqual(client.get("/api/dungeons", headers=headers).json(), first)
                self.assertEqual(client.get("/api/dungeons/report", headers=headers).json(), report)
                self.assertEqual((overview_builds.call_count, report_loads.call_count), (1, 1),
                                 "nothing changed, nothing rebuilt")

                # Another limit is another answer.
                client.get("/api/dungeons?limit=5", headers=headers)
                self.assertEqual(overview_builds.call_count, 2)

                # A new row in log/dungeons.tsv: both are rebuilt.
                with summary.open("a", encoding="latin-1") as fh:
                    fh.write("%d\tend\trun=6\treason=boss mode=normal theme=crypt level=12 "
                             "floors=4/4 secs=60 party=133148:thief:12>13:+1.00\n" % (now - 30))
                after = client.get("/api/dungeons?limit=5", headers=headers).json()
                self.assertEqual([r["run"] for r in after["recent"]], ["6", "5"])
                self.assertEqual(client.get("/api/dungeons/report", headers=headers)
                                 .json()["finished"], 2)
                self.assertEqual((overview_builds.call_count, report_loads.call_count), (3, 2))

                # A run file rewritten at the same size: only the report.
                run_file.write_text(run_file.read_text(encoding="latin-1"), encoding="latin-1")
                self._bump_mtime(run_file)
                client.get("/api/dungeons?limit=5", headers=headers)
                client.get("/api/dungeons/report", headers=headers)
                self.assertEqual((overview_builds.call_count, report_loads.call_count), (3, 3))

                # An area file the overview reads (the switch): only it.
                (area / "dungeon_switch.txt").write_text("shut\n", encoding="ascii")
                self._bump_mtime(area / "dungeon_switch.txt")
                self.assertFalse(client.get("/api/dungeons?limit=5", headers=headers)
                                 .json()["switch"]["open"])
                client.get("/api/dungeons/report", headers=headers)
                self.assertEqual((overview_builds.call_count, report_loads.call_count), (4, 3))

    def test_large_answers_are_gzipped_and_websockets_are_untouched(self) -> None:
        """GZipMiddleware: a large JSON answer is compressed for a client
        that asks, the decoded body is the same, a small one or a client
        that does not ask gets it plain, and the WebSockets still work."""
        with self.webadmin_client() as (server, client, _):
            plain = client.get("/api/objects", headers={"Accept-Encoding": "identity"})
            self.assertEqual(plain.status_code, 200)
            self.assertNotIn("content-encoding", plain.headers)
            self.assertGreater(len(plain.content), server.GZIP_MINIMUM_SIZE)
            packed = client.get("/api/objects", headers={"Accept-Encoding": "gzip"})
            self.assertEqual(packed.headers.get("content-encoding"), "gzip")
            self.assertIn("Accept-Encoding", packed.headers.get("vary", ""))
            self.assertEqual(packed.json(), plain.json())
            # The security headers are still set on a compressed answer.
            self.assertEqual(packed.headers.get("x-frame-options"), "DENY")

            small = client.get("/api/auth/check", headers={"X-Admin-Token": "secret",
                                                           "Accept-Encoding": "gzip"})
            self.assertEqual(small.status_code, 200)
            self.assertNotIn("content-encoding", small.headers)

            with client.websocket_connect("/ws/logs", headers={"Accept-Encoding": "gzip"}) as ws:
                ws.send_json({"type": "auth", "token": "secret"})
                self.assertIn("third line", ws.receive_text())
                ws.send_json({"type": "close"})
            with patch.object(server.asyncio, "open_connection", side_effect=ConnectionRefusedError):
                with client.websocket_connect("/ws", headers={"Accept-Encoding": "gzip"}) as ws:
                    self.assertEqual(ws.receive_text(), "\0TOC_ERROR:Game server is unavailable.")

if __name__ == "__main__":
    unittest.main()
