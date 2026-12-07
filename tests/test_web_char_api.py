"""Unit tests for website character creation, options, prompt, and password APIs."""
from __future__ import annotations

import json
import os
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

try:
    from fastapi.testclient import TestClient
    from webadmin import accounts, char_api, mailer, mudpass, server

    UNAVAILABLE = None
except Exception as exc:  # pragma: no cover
    TestClient = None  # type: ignore
    accounts = char_api = mailer = mudpass = server = None  # type: ignore
    UNAVAILABLE = f"web test client unavailable ({type(exc).__name__}: {exc})"

SAME_ORIGIN = {"sec-fetch-site": "same-origin"}
CROSS_SITE = {"sec-fetch-site": "cross-site"}


def write_player(player_dir: Path, name: str, pass_hash: str, level: int = 1) -> None:
    (player_dir / name).write_text(
        "#PLAYER\n"
        f"Name {name}~\n"
        f"Pass {pass_hash}~\n"
        f"Levl {level}\n"
        "Race human~\n"
        "Cla  3\n"
        "End\n"
        "#END\n",
        encoding="latin-1",
    )


@unittest.skipIf(UNAVAILABLE, UNAVAILABLE or "")
class PayloadEncodingTests(unittest.TestCase):
    def test_hex_kv_round_trip(self) -> None:
        fields = {
            "name": "Zwizard",
            "pwdhash": "$6$AbCdEfGh12345678$" + "x" * 86,
            "prompt": "<%h/%H hp %m/%M mn> {0A*{00 ",
            "brief": "1",
        }
        encoded = char_api.encode_kv_hex(fields)
        self.assertRegex(encoded, r"^[0-9a-f]+$")
        self.assertNotIn("|", encoded)
        self.assertEqual(char_api.decode_kv_hex(encoded), fields)

    def test_hex_kv_rejects_bad_values(self) -> None:
        with self.assertRaises(ValueError):
            char_api.encode_kv_hex({"bad-key": "ok"})
        with self.assertRaises(ValueError):
            char_api.encode_kv_hex({"name": "line1\nline2"})
        with self.assertRaises(ValueError):
            char_api.encode_kv_hex({"name": "caf\u00e9"})


@unittest.skipIf(UNAVAILABLE, UNAVAILABLE or "")
class WebCharApiTestCase(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.area_dir = self.root / "area"
        self.area_dir.mkdir()
        self.webcmd_dir = self.area_dir / "webcmd"
        self.webcmd_dir.mkdir()
        self.player_dir = self.root / "player"
        self.player_dir.mkdir()
        self.queue_path = self.area_dir / "webadmin.queue"
        self.store = accounts.AccountStore(
            self.root / "accounts.db",
            self.root / "uploads",
            character_info=server.character_info,
        )
        self.sent: list[dict] = []
        mailer.set_mail_sender(
            lambda to, subject, text, page: self.sent.append(
                {"to": to, "subject": subject, "text": text}
            )
        )
        self.queue_writer = server.QueueWriter(self.queue_path)
        self._patches = [
            mock.patch.object(server, "account_store", self.store),
            mock.patch.object(server, "auth_rate_limiter", accounts.RateLimiter()),
            mock.patch.object(server, "AREA_PATH", self.area_dir),
            mock.patch.object(server, "PLAYER_PATH", self.player_dir),
            mock.patch.object(server, "QUEUE_PATH", self.queue_path),
            mock.patch.object(server, "queue_writer", self.queue_writer),
        ]
        for p in self._patches:
            p.start()
        self.client = TestClient(server.app)

    def tearDown(self) -> None:
        mailer.set_mail_sender(None)
        for p in reversed(self._patches):
            p.stop()
        self._tmp.cleanup()

    def _register_and_verify(
        self,
        username: str = "zwizuser",
        email: str = "zwiz@example.invalid",
        password: str = "WebPass12345!",
        verify: bool = True,
    ) -> dict:
        r = self.client.post(
            "/api/auth/register",
            json={"username": username, "email": email, "password": password},
            headers=SAME_ORIGIN,
        )
        self.assertEqual(r.status_code, 200, r.text)
        if verify:
            # Extract verify token from captured mail
            body = self.sent[-1]["text"]
            token = body.split("verify_email=")[1].split()[0]
            rv = self.client.post("/api/auth/verify-email", json={"token": token}, headers=SAME_ORIGIN)
            self.assertEqual(rv.status_code, 200, rv.text)
        return r.json()["user"]

    def _start_queue_responder(self, handler) -> tuple[threading.Event, list[str]]:
        stop = threading.Event()
        seen_lines: list[str] = []

        def loop() -> None:
            offset = 0
            while not stop.is_set():
                if self.queue_path.exists():
                    data = self.queue_path.read_text(encoding="ascii")
                    if len(data) > offset:
                        chunk = data[offset:]
                        offset = len(data)
                        for line in chunk.splitlines():
                            if not line.strip():
                                continue
                            seen_lines.append(line)
                            action, rid, hex_payload = line.split("|", 2)
                            fields = char_api.decode_kv_hex(hex_payload)
                            reply = handler(action, fields)
                            (self.webcmd_dir / f"{rid}.txt").write_text(
                                json.dumps(reply), encoding="utf-8"
                            )
                time.sleep(0.03)

        t = threading.Thread(target=loop, daemon=True)
        t.start()
        return stop, seen_lines

    def test_create_endpoints_require_auth_and_same_origin(self) -> None:
        # GET /api/create/data is public read-only so guests can explore before signing up
        pub = self.client.get("/api/create/data")
        self.assertEqual(pub.status_code, 200)
        pub_data = pub.json()
        self.assertIn("races", pub_data)
        self.assertIn("classes", pub_data)
        self.assertIn("flavour", pub_data)
        self.assertNotIn("email_verified", pub_data)
        self.assertNotIn("daily_limit", pub_data)

        # Mutating and advisory check endpoints still require auth + same-origin
        self.assertEqual(
            self.client.post("/api/create/check-name", json={"name": "Zhero"}, headers=SAME_ORIGIN).status_code,
            401,
        )
        self.assertEqual(
            self.client.post(
                "/api/create",
                json={"name": "Zhero", "password": "secret1", "race": "human", "sex": "m", "class_name": "warrior", "alignment": "n"},
                headers=SAME_ORIGIN,
            ).status_code,
            401,
        )

        self._register_and_verify()
        self.assertEqual(
            self.client.post("/api/create/check-name", json={"name": "Zhero"}, headers=CROSS_SITE).status_code,
            403,
        )
        self.assertEqual(
            self.client.post(
                "/api/create",
                json={"name": "Zhero", "password": "secret1", "race": "human", "sex": "m", "class_name": "warrior", "alignment": "n"},
                headers=CROSS_SITE,
            ).status_code,
            403,
        )

    def test_option_defaults_derived_from_creation_json_not_flavour(self) -> None:
        raw_flavour = json.loads(char_api.CREATION_FLAVOUR_PATH.read_text(encoding="utf-8"))
        for grp in raw_flavour["options_groups"]:
            for item in grp["options"]:
                self.assertNotIn("default", item, f"flavour should not hand-copy default for {item['key']}")

        data = self.client.get("/api/create/data").json()
        by_key = {
            item["key"]: item["default"]
            for grp in data["flavour"]["options_groups"]
            for item in grp["options"]
        }
        self.assertEqual(by_key["autoexit"], True)
        self.assertEqual(by_key["brief"], False)
        self.assertEqual(by_key["scroll"], 24)
        self.assertEqual(by_key["combat"], "full")
        self.assertEqual(by_key["tutorial"], True)

    def test_create_data_and_advisory_name_check(self) -> None:
        self._register_and_verify()
        r = self.client.get("/api/create/data")
        self.assertEqual(r.status_code, 200)
        data = r.json()
        self.assertIn("races", data)
        self.assertIn("classes", data)
        self.assertIn("flavour", data)
        self.assertTrue(data["email_verified"])

        # Existing player file blocks advisory check
        write_player(self.player_dir, "Zalready", mudpass.make_sha512_hash("secret1"))

        for bad in ("Z", "Zabcdefghijkl", "Zbad1", "ZABcd", "Illi", "immortal", "all", "Zalready"):
            rc = self.client.post("/api/create/check-name", json={"name": bad}, headers=SAME_ORIGIN)
            self.assertEqual(rc.status_code, 200)
            self.assertFalse(rc.json()["available"], bad)

        good = self.client.post("/api/create/check-name", json={"name": "Zwizardone"}, headers=SAME_ORIGIN)
        self.assertEqual(good.status_code, 200)
        self.assertTrue(good.json()["available"])
        self.assertEqual(good.json()["canonical"], "Zwizardone")

    def test_create_requires_verified_email(self) -> None:
        self._register_and_verify(verify=False)
        r = self.client.post(
            "/api/create",
            json={
                "name": "Zunverif",
                "password": "Zpass123",
                "password_confirm": "Zpass123",
                "race": "human",
                "sex": "m",
                "class_name": "warrior",
                "alignment": "n",
            },
            headers=SAME_ORIGIN,
        )
        self.assertEqual(r.status_code, 403)
        self.assertIn("Confirm your email", r.json()["detail"])

    def test_create_hashes_password_never_writes_plaintext_and_autolinks(self) -> None:
        self._register_and_verify()
        plaintext_pw = "ZsecretPlain99!"

        def handle_action(action: str, fields: dict[str, str]) -> dict:
            self.assertEqual(action, "web_create")
            self.assertTrue(fields["pwdhash"].startswith("$6$"))
            self.assertTrue(mudpass.password_matches(plaintext_pw, fields["pwdhash"]))
            # Queue payload includes expires=<epoch> deadline
            self.assertIn("expires", fields)
            self.assertGreater(int(fields["expires"]), int(time.time()) - 2)
            # Simulate game saving the player file with that exact hash
            write_player(self.player_dir, "Zforgedhero", fields["pwdhash"], level=1)
            return {"ok": True}

        stop, seen = self._start_queue_responder(handle_action)
        try:
            r = self.client.post(
                "/api/create",
                json={
                    "name": "Zforgedhero",
                    "password": plaintext_pw,
                    "password_confirm": plaintext_pw,
                    "race": "elf",
                    "sex": "f",
                    "class_name": "mage",
                    "alignment": "g",
                    "options": {"brief": True, "damagenumbers": True, "wimpy": 5},
                },
                headers=SAME_ORIGIN,
            )
        finally:
            stop.set()

        self.assertEqual(r.status_code, 200, r.text)
        body = r.json()
        self.assertTrue(body["ok"])
        self.assertEqual(body["character"], "Zforgedhero")

        # Queue file must NEVER contain the plaintext password
        queue_raw = self.queue_path.read_text(encoding="ascii")
        self.assertNotIn(plaintext_pw, queue_raw)
        self.assertNotIn(plaintext_pw.encode("ascii").hex(), queue_raw)
        self.assertEqual(len(seen), 1)

        # Character is auto-linked and NOT stale
        chars = body["user"]["characters"]
        linked = [c for c in chars if c["name"] == "Zforgedhero"]
        self.assertEqual(len(linked), 1)
        self.assertFalse(linked[0]["stale"])

    def test_create_respects_daily_cap_and_refusals(self) -> None:
        self._register_and_verify()

        # Race x class refusal blocked before hitting queue
        refused = self.client.post(
            "/api/create",
            json={
                "name": "Zelfmonk",
                "password": "Zpass123",
                "password_confirm": "Zpass123",
                "race": "elf",
                "sex": "m",
                "class_name": "monk",
                "alignment": "n",
            },
            headers=SAME_ORIGIN,
        )
        self.assertEqual(refused.status_code, 400)
        self.assertIn("Dwarf or Human", refused.json()["detail"])

        # Daily cap of 2: failures/bad names do NOT burn it, and it persists across limiter resets (SQLite)
        with mock.patch.dict(os.environ, {"TOC_WEB_CREATE_DAILY_LIMIT": "2"}):
            # Bad name format rejected locally before hitting queue or daily cap
            bad_name = self.client.post(
                "/api/create",
                json={
                    "name": "Zbad1",
                    "password": "Zpass123",
                    "password_confirm": "Zpass123",
                    "race": "human",
                    "sex": "m",
                    "class_name": "warrior",
                    "alignment": "n",
                },
                headers=SAME_ORIGIN,
            )
            self.assertEqual(bad_name.status_code, 400)

            fail_once = {"done": False}

            def handle_ok(action: str, fields: dict[str, str]) -> dict:
                if fields["name"] == "Zrefusedbygame" and not fail_once["done"]:
                    fail_once["done"] = True
                    return {"ok": False, "error": "That name is not allowed."}
                name = fields["name"][0].upper() + fields["name"][1:].lower()
                write_player(self.player_dir, name, fields["pwdhash"], level=1)
                return {"ok": True}

            stop, _ = self._start_queue_responder(handle_ok)
            try:
                # Game refusal must NOT consume the daily cap
                game_ref = self.client.post(
                    "/api/create",
                    json={
                        "name": "Zrefusedbygame",
                        "password": "Zpass123",
                        "password_confirm": "Zpass123",
                        "race": "human",
                        "sex": "m",
                        "class_name": "warrior",
                        "alignment": "n",
                    },
                    headers=SAME_ORIGIN,
                )
                self.assertEqual(game_ref.status_code, 400)

                for cname in ("Zcapone", "Zcaptwo"):
                    ok = self.client.post(
                        "/api/create",
                        json={
                            "name": cname,
                            "password": "Zpass123",
                            "password_confirm": "Zpass123",
                            "race": "human",
                            "sex": "m",
                            "class_name": "warrior",
                            "alignment": "n",
                        },
                        headers=SAME_ORIGIN,
                    )
                    self.assertEqual(ok.status_code, 200, ok.text)

                # Even with a brand-new in-memory RateLimiter (simulating web server restart),
                # the SQLite-backed daily cap still blocks the 3rd create.
                with mock.patch.object(server, "auth_rate_limiter", accounts.RateLimiter()):
                    third = self.client.post(
                        "/api/create",
                        json={
                            "name": "Zcapthree",
                            "password": "Zpass123",
                            "password_confirm": "Zpass123",
                            "race": "human",
                            "sex": "m",
                            "class_name": "warrior",
                            "alignment": "n",
                        },
                        headers=SAME_ORIGIN,
                    )
                    self.assertEqual(third.status_code, 429)
            finally:
                stop.set()

    def test_timeout_504_warns_may_still_complete(self) -> None:
        self._register_and_verify()
        # No queue responder running; shorten poll timeout so test is fast
        with mock.patch.object(char_api, "DEFAULT_POLL_TIMEOUT_SECONDS", 0.25):
            r = self.client.post(
                "/api/create",
                json={
                    "name": "Ztimeoutch",
                    "password": "Zpass123",
                    "password_confirm": "Zpass123",
                    "race": "human",
                    "sex": "m",
                    "class_name": "warrior",
                    "alignment": "n",
                },
                headers=SAME_ORIGIN,
            )
        self.assertEqual(r.status_code, 504)
        self.assertIn("may still complete", r.json()["detail"].lower())
        # Timed-out create must NOT burn the SQLite daily cap
        data = self.client.get("/api/create/data").json()
        self.assertEqual(data["created_today"], 0)

    def test_options_endpoint_enforces_link_and_stale_refusal(self) -> None:
        user = self._register_and_verify()
        pw_hash = mudpass.make_sha512_hash("Zoptpass1")
        write_player(self.player_dir, "Zoptchar", pw_hash, level=5)

        # Unlinked character -> 403
        r_unlinked = self.client.post(
            "/api/account/characters/Zoptchar/options",
            json={"options": {"brief": True}},
            headers=SAME_ORIGIN,
        )
        self.assertEqual(r_unlinked.status_code, 403)

        # Link character
        self.store.link_character(user["id"], "Zoptchar", mudpass.pass_fingerprint(pw_hash))

        def handle_opt(action: str, fields: dict[str, str]) -> dict:
            self.assertEqual(action, "web_options")
            self.assertEqual(fields["name"], "Zoptchar")
            self.assertEqual(fields["brief"], "1")
            return {"ok": True}

        stop, _ = self._start_queue_responder(handle_opt)
        try:
            r_ok = self.client.post(
                "/api/account/characters/Zoptchar/options",
                json={"options": {"brief": True}},
                headers=SAME_ORIGIN,
            )
            self.assertEqual(r_ok.status_code, 200, r_ok.text)
        finally:
            stop.set()

        # Change password on disk -> link becomes stale -> 409
        write_player(self.player_dir, "Zoptchar", mudpass.make_sha512_hash("Znewpass9"), level=5)
        r_stale = self.client.post(
            "/api/account/characters/Zoptchar/options",
            json={"options": {"brief": False}},
            headers=SAME_ORIGIN,
        )
        self.assertEqual(r_stale.status_code, 409)

    def test_prompt_endpoint_all_subset_and_stale_refusal(self) -> None:
        self.assertEqual(
            self.client.post(
                "/api/account/characters/prompt",
                json={"prompt": "<%hhp> ", "names": "all"},
                headers=SAME_ORIGIN,
            ).status_code,
            401,
        )

        user = self._register_and_verify()
        self.assertEqual(
            self.client.post(
                "/api/account/characters/prompt",
                json={"prompt": "<%hhp> ", "names": "all"},
                headers=CROSS_SITE,
            ).status_code,
            403,
        )

        h1 = mudpass.make_sha512_hash("Zpromptpw1")
        h2 = mudpass.make_sha512_hash("Zpromptpw2")
        write_player(self.player_dir, "Zproma", h1, level=10)
        write_player(self.player_dir, "Zpromb", h2, level=12)
        self.store.link_character(user["id"], "Zproma", mudpass.pass_fingerprint(h1))
        self.store.link_character(user["id"], "Zpromb", mudpass.pass_fingerprint(h2))

        # Prompt too long (>160) rejected with 400
        too_long = self.client.post(
            "/api/account/characters/prompt",
            json={"prompt": "x" * 161, "names": ["Zproma"]},
            headers=SAME_ORIGIN,
        )
        self.assertEqual(too_long.status_code, 400)

        # Unlinked character refused with 403
        unlinked = self.client.post(
            "/api/account/characters/prompt",
            json={"prompt": "<%hhp> ", "names": ["Zotherchar"]},
            headers=SAME_ORIGIN,
        )
        self.assertEqual(unlinked.status_code, 403)

        # Apply to "all" linked characters
        applied: list[tuple[str, str]] = []

        def handle_prompt(action: str, fields: dict[str, str]) -> dict:
            self.assertEqual(action, "web_prompt")
            applied.append((fields["name"], fields["prompt"]))
            return {"ok": True}

        stop, _ = self._start_queue_responder(handle_prompt)
        try:
            r_all = self.client.post(
                "/api/account/characters/prompt",
                json={"prompt": "<%h/%Hhp %m/%Mmn> ", "names": "all"},
                headers=SAME_ORIGIN,
            )
            self.assertEqual(r_all.status_code, 200, r_all.text)
            self.assertTrue(r_all.json()["ok"])
            self.assertEqual(len(r_all.json()["results"]), 2)
            self.assertEqual({n for n, _ in applied}, {"Zproma", "Zpromb"})

            # Make Zpromb stale: explicit request for Zpromb -> 409 STALE_LINK
            write_player(self.player_dir, "Zpromb", mudpass.make_sha512_hash("Zchanged9"), level=12)
            r_stale_one = self.client.post(
                "/api/account/characters/prompt",
                json={"prompt": "<%hhp> ", "names": ["Zpromb"]},
                headers=SAME_ORIGIN,
            )
            self.assertEqual(r_stale_one.status_code, 409)

            # "all" skips stale Zpromb (reporting stale error) and updates fresh Zproma
            applied.clear()
            r_mixed = self.client.post(
                "/api/account/characters/prompt",
                json={"prompt": "", "names": "all"},
                headers=SAME_ORIGIN,
            )
            self.assertEqual(r_mixed.status_code, 200, r_mixed.text)
            self.assertFalse(r_mixed.json()["ok"])
            by_name = {row["name"]: row for row in r_mixed.json()["results"]}
            self.assertTrue(by_name["Zproma"]["ok"])
            self.assertFalse(by_name["Zpromb"]["ok"])
            self.assertTrue(by_name["Zpromb"].get("stale"))
            self.assertEqual(applied, [("Zproma", "")])

            # Explicit list with mixed fresh + stale behaves identically to "all"
            applied.clear()
            r_mixed_list = self.client.post(
                "/api/account/characters/prompt",
                json={"prompt": "<%hhp> ", "names": ["Zproma", "Zpromb"]},
                headers=SAME_ORIGIN,
            )
            self.assertEqual(r_mixed_list.status_code, 200, r_mixed_list.text)
            self.assertFalse(r_mixed_list.json()["ok"])
            by_name_list = {row["name"]: row for row in r_mixed_list.json()["results"]}
            self.assertTrue(by_name_list["Zproma"]["ok"])
            self.assertFalse(by_name_list["Zpromb"]["ok"])
            self.assertTrue(by_name_list["Zpromb"].get("stale"))
            self.assertEqual(applied, [("Zproma", "<%hhp> ")])
        finally:
            stop.set()

        # Partial 504 timeout preserves earlier successful results in batch
        h3 = mudpass.make_sha512_hash("Zpromptpw3")
        write_player(self.player_dir, "Zpromc", h3, level=12)
        self.store.link_character(user["id"], "Zpromc", mudpass.pass_fingerprint(h3))

        # Responder replies only to Zproma and drops Zpromc so Zpromc times out
        stop2 = threading.Event()

        def partial_loop() -> None:
            offset = self.queue_path.stat().st_size if self.queue_path.exists() else 0
            while not stop2.is_set():
                if self.queue_path.exists():
                    data = self.queue_path.read_text(encoding="ascii")
                    if len(data) > offset:
                        chunk = data[offset:]
                        offset = len(data)
                        for line in chunk.splitlines():
                            if not line.strip():
                                continue
                            _, rid, hex_payload = line.split("|", 2)
                            fields = char_api.decode_kv_hex(hex_payload)
                            if fields.get("name") == "Zproma":
                                (self.webcmd_dir / f"{rid}.txt").write_text(
                                    json.dumps({"ok": True}), encoding="utf-8"
                                )
                time.sleep(0.03)

        t2 = threading.Thread(target=partial_loop, daemon=True)
        t2.start()
        try:
            with mock.patch.object(char_api, "DEFAULT_POLL_TIMEOUT_SECONDS", 0.25):
                r_part = self.client.post(
                    "/api/account/characters/prompt",
                    json={"prompt": "<%hhp> ", "names": ["Zproma", "Zpromc"]},
                    headers=SAME_ORIGIN,
                )
        finally:
            stop2.set()
            t2.join(timeout=2)

        self.assertEqual(r_part.status_code, 200, r_part.text)
        self.assertFalse(r_part.json()["ok"])
        by_name_part = {row["name"]: row for row in r_part.json()["results"]}
        self.assertTrue(by_name_part["Zproma"]["ok"])
        self.assertFalse(by_name_part["Zpromc"]["ok"])
        self.assertTrue(by_name_part["Zpromc"].get("timeout"))

        # "all" also enforces MAX_PROMPT_BATCH (25)
        with mock.patch.object(char_api, "MAX_PROMPT_BATCH", 2):
            r_cap = self.client.post(
                "/api/account/characters/prompt",
                json={"prompt": "<%hhp> ", "names": "all"},
                headers=SAME_ORIGIN,
            )
            self.assertEqual(r_cap.status_code, 400)

    def test_password_reset_reauth_stale_fingerprint_email_and_no_plaintext(self) -> None:
        self.assertEqual(
            self.client.post(
                "/api/account/characters/Zpwdchar/password",
                json={"website_password": "x", "new_password": "newpass1"},
                headers=SAME_ORIGIN,
            ).status_code,
            401,
        )

        web_pw = "WebAccountPass99!"
        user = self._register_and_verify(password=web_pw)
        old_hash = mudpass.make_sha512_hash("OldGamePw1")
        write_player(self.player_dir, "Zpwdchar", old_hash, level=15)

        # Cross-site refused
        self.assertEqual(
            self.client.post(
                "/api/account/characters/Zpwdchar/password",
                json={"website_password": web_pw, "new_password": "NewGamePw2"},
                headers=CROSS_SITE,
            ).status_code,
            403,
        )

        # Unlinked character refused (403)
        self.assertEqual(
            self.client.post(
                "/api/account/characters/Zpwdchar/password",
                json={"website_password": web_pw, "new_password": "NewGamePw2"},
                headers=SAME_ORIGIN,
            ).status_code,
            403,
        )

        # Link character
        self.store.link_character(user["id"], "Zpwdchar", mudpass.pass_fingerprint(old_hash))

        # Wrong website password -> 401
        r_bad_web = self.client.post(
            "/api/account/characters/Zpwdchar/password",
            json={"website_password": "wrong-web-password", "new_password": "NewGamePw2"},
            headers=SAME_ORIGIN,
        )
        self.assertEqual(r_bad_web.status_code, 401)

        # Too-short new game password (<5) -> 400
        r_short = self.client.post(
            "/api/account/characters/Zpwdchar/password",
            json={"website_password": web_pw, "new_password": "abcd"},
            headers=SAME_ORIGIN,
        )
        self.assertEqual(r_short.status_code, 400)

        # Successful reset: hashes before queue, updates fingerprint, emails notice
        new_plain = "FreshSecretPw42!"

        def handle_pwd(action: str, fields: dict[str, str]) -> dict:
            self.assertEqual(action, "web_password")
            self.assertEqual(fields["name"], "Zpwdchar")
            self.assertTrue(fields["pwdhash"].startswith("$6$"))
            self.assertTrue(mudpass.password_matches(new_plain, fields["pwdhash"]))
            write_player(self.player_dir, "Zpwdchar", fields["pwdhash"], level=15)
            return {"ok": True}

        sent_before = len(self.sent)
        stop, _ = self._start_queue_responder(handle_pwd)
        try:
            r_ok = self.client.post(
                "/api/account/characters/Zpwdchar/password",
                json={
                    "website_password": web_pw,
                    "new_password": new_plain,
                    "new_password_confirm": new_plain,
                },
                headers=SAME_ORIGIN,
            )
        finally:
            stop.set()

        self.assertEqual(r_ok.status_code, 200, r_ok.text)
        body = r_ok.json()
        self.assertTrue(body["ok"])
        self.assertTrue(body["email_sent"])

        # Plaintext new password must NEVER touch webadmin.queue
        queue_raw = self.queue_path.read_text(encoding="ascii")
        self.assertNotIn(new_plain, queue_raw)
        self.assertNotIn(new_plain.encode("ascii").hex(), queue_raw)

        # Link remains current (NOT stale) because fingerprint was updated
        chars = body["user"]["characters"]
        entry = next(c for c in chars if c["name"] == "Zpwdchar")
        self.assertFalse(entry["stale"])

        # Notification email sent to account email using TOC_PUBLIC_URL
        self.assertEqual(len(self.sent), sent_before + 1)
        mail = self.sent[-1]
        self.assertEqual(mail["to"], "zwiz@example.invalid")
        self.assertIn("Zpwdchar", mail["subject"])
        self.assertIn("Zpwdchar", mail["text"])

        # Now make the link stale (external in-game change) -> 409 STALE_LINK
        write_player(self.player_dir, "Zpwdchar", mudpass.make_sha512_hash("ExternalChange9"), level=15)
        r_stale = self.client.post(
            "/api/account/characters/Zpwdchar/password",
            json={"website_password": web_pw, "new_password": "AnotherPw99"},
            headers=SAME_ORIGIN,
        )
        self.assertEqual(r_stale.status_code, 409)

    def test_password_reset_unverified_email_concurrent_unlink_and_acct_ratelimit(self) -> None:
        web_pw = "WebAccountPass77!"
        user = self._register_and_verify(username="zunvuser", email="zunv@example.invalid", password=web_pw, verify=False)
        h1 = mudpass.make_sha512_hash("OldGamePw7")
        write_player(self.player_dir, "Zunvchar", h1, level=10)
        self.store.link_character(user["id"], "Zunvchar", mudpass.pass_fingerprint(h1))

        # Concurrent unlink while game handles web_password -> still returns 200 (link_updated: False),
        # and unverified email must NOT receive a security notice email.
        def handle_and_unlink(action: str, fields: dict[str, str]) -> dict:
            write_player(self.player_dir, "Zunvchar", fields["pwdhash"], level=10)
            self.store.unlink_character(user["id"], "Zunvchar")
            return {"ok": True}

        sent_before = len(self.sent)
        stop, _ = self._start_queue_responder(handle_and_unlink)
        try:
            r = self.client.post(
                "/api/account/characters/Zunvchar/password",
                json={"website_password": web_pw, "new_password": "NewGamePw8"},
                headers=SAME_ORIGIN,
            )
        finally:
            stop.set()

        self.assertEqual(r.status_code, 200, r.text)
        body = r.json()
        self.assertTrue(body["ok"])
        self.assertFalse(body["link_updated"])
        self.assertFalse(body["email_sent"])
        self.assertEqual(len(self.sent), sent_before)

        # Per-account rate limit blocks wrong website password attempts even across rotating IPs and characters
        for i in range(6):
            cname = f"Zratc{chr(ord('a') + i)}"
            chash = mudpass.make_sha512_hash(f"GamePw{i}99")
            write_player(self.player_dir, cname, chash, level=5)
            self.store.link_character(user["id"], cname, mudpass.pass_fingerprint(chash))

        # 1st attempt already counted on char_pwd_acct above; 5 more wrong passwords hit limit=6, 6th returns 429
        statuses = []
        for i in range(6):
            cname = f"Zratc{chr(ord('a') + i)}"
            ip_client = TestClient(server.app, client=(f"203.0.113.{10 + i}", 50000), cookies=dict(self.client.cookies))
            resp = ip_client.post(
                f"/api/account/characters/{cname}/password",
                json={"website_password": "wrong-pw", "new_password": "NewGamePw9"},
                headers=SAME_ORIGIN,
            )
            statuses.append(resp.status_code)
        self.assertEqual(statuses[:5], [401, 401, 401, 401, 401], statuses)
        self.assertEqual(statuses[-1], 429, statuses)


if __name__ == "__main__":
    unittest.main()
