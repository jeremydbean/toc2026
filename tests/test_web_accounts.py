"""Website accounts (Dec 6, 2026): sign-up, email confirmation, sign-in,
password reset, profile and photo, linking a character with its in-game
password, and the owner's Admin checkbox.

The links are what make an account act as a character, so they are held
to the character's password as it is now: a link goes stale when the
password in the save file changes or when the website password is reset by
email, and website admin follows only a current link to an immortal with a
recent sign-in. Synthetic characters only; every password hash here is made
by the test.
"""
from __future__ import annotations

import os
import re
import sqlite3
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

try:
    from fastapi.testclient import TestClient
    from webadmin import accounts, mailer, mudpass, server

    UNAVAILABLE = None
except Exception as exc:  # pragma: no cover - C-only environments
    TestClient = None  # type: ignore
    accounts = mailer = mudpass = server = None  # type: ignore
    UNAVAILABLE = f"web test client unavailable ({type(exc).__name__}: {exc})"

SAME_ORIGIN = {"sec-fetch-site": "same-origin"}
OWNER = {"X-Admin-Token": "owner-secret-token"}
TINY_PNG = bytes.fromhex(
    "89504e470d0a1a0a0000000d4948445200000001000000010804000000b51c0c02"
    "0000000b4944415478da63fcff1f0003030200efa29fa60000000049454e44ae426082"
)


def sha512_hash(password: str, salt: str = "$6$fixtureSalt0001") -> str:
    out = mudpass.sha512_crypt(password.encode("latin-1"), salt)
    assert out is not None
    return out


def write_player(player_dir: Path, name: str, pass_hash: str, level: int = 25,
                 trust: int = 0, creator: bool = False) -> None:
    (player_dir / name).write_text(
        "#PLAYER\n"
        f"Name {name}~\n"
        f"Pass {pass_hash}~\n"
        f"Levl {level}\n"
        + (f"Tru  {trust}\n" if trust else "")
        + ("Creator 1\n" if creator else "") +
        "Race human~\n"
        "Cla  3\n"
        "End\n"
        "#END\n",
        encoding="latin-1",
    )


class MudPasswordTests(unittest.TestCase):
    """mudpass reads the game's hashes exactly as src/password.c does."""

    @unittest.skipIf(UNAVAILABLE, UNAVAILABLE or "")
    def test_sha512_matches_the_game_self_test_vectors(self) -> None:
        source = (Path(__file__).resolve().parents[1] / "src" / "password.c").read_text(encoding="latin-1")
        block = source[source.index("sha512_self_test"):]
        block = block[block.index("v[] ="):block.index("};")]
        strings = re.findall(r'"([^"]*)"', block)
        self.assertEqual(len(strings) % 3, 0, "could not read password.c's vectors")
        vectors = [strings[i:i + 3] for i in range(0, len(strings), 3)]
        self.assertGreaterEqual(len(vectors), 5)
        for setting, key, expect in vectors:
            self.assertEqual(mudpass.sha512_crypt(key.encode("latin-1"), setting), expect)

    @unittest.skipIf(UNAVAILABLE, UNAVAILABLE or "")
    def test_a_moved_des_password_reads_only_its_first_eight_characters(self) -> None:
        stored = sha512_hash("oldpassw", "$6$.8legacySalt12")
        self.assertTrue(mudpass.password_matches("oldpassword_extra", stored))
        self.assertTrue(mudpass.password_matches("oldpassw", stored))
        self.assertFalse(mudpass.password_matches("oldpass", stored))

    @unittest.skipIf(UNAVAILABLE, UNAVAILABLE or "")
    def test_the_fingerprint_follows_the_hash_and_is_not_the_hash(self) -> None:
        a, b = sha512_hash("one"), sha512_hash("two")
        self.assertNotEqual(mudpass.pass_fingerprint(a), mudpass.pass_fingerprint(b))
        self.assertNotIn(a, mudpass.pass_fingerprint(a))
        self.assertEqual(mudpass.pass_fingerprint(None), "")


@unittest.skipIf(UNAVAILABLE, UNAVAILABLE or "")
class AccountTestCase(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.player_dir = self.root / "player"
        self.player_dir.mkdir()
        self.queue_path = self.root / "webadmin.queue"
        self.log_path = self.root / "toc.log"
        self.log_path.write_text("boot line\nsecond line\n", encoding="utf-8")
        self.store = accounts.AccountStore(self.root / "accounts.db", self.root / "uploads",
                                           character_info=server.character_info)
        self.sent: list[dict] = []
        mailer.set_mail_sender(lambda to, subject, text, page: self.sent.append(
            {"to": to, "subject": subject, "text": text}))
        self._patches = [
            mock.patch.object(server, "account_store", self.store),
            mock.patch.object(server, "auth_rate_limiter", accounts.RateLimiter()),
            mock.patch.object(server, "PLAYER_PATH", self.player_dir),
            mock.patch.object(server, "QUEUE_PATH", self.queue_path),
            mock.patch.object(server, "DEFAULT_LOG", self.log_path),
            mock.patch.object(server, "BACKUP_PATH", self.root),
            mock.patch.object(server, "_WEB_ADMIN_TOKEN", "owner-secret-token"),
            mock.patch.dict(os.environ, {"TOC_PUBLIC_URL": "https://site.test"}),
        ]
        for p in self._patches:
            p.start()
        self._qw = server.queue_writer
        server.queue_writer = server.QueueWriter(self.queue_path)

    def tearDown(self) -> None:
        server.queue_writer = self._qw
        mailer.set_mail_sender(None)
        for p in reversed(self._patches):
            p.stop()
        self._tmp.cleanup()

    def client(self) -> "TestClient":
        return TestClient(server.app, base_url="http://127.0.0.1:9001")

    def register(self, client, username: str, email: str, password: str = "StrongPassword123!") -> dict:
        res = client.post("/api/auth/register", json={"username": username, "email": email, "password": password})
        self.assertEqual(res.status_code, 200, res.text)
        return res.json()["user"]

    def confirm(self, client) -> None:
        token = re.search(r"verify_email=([A-Za-z0-9_%-]+)", self.sent[-1]["text"]).group(1)
        self.assertEqual(client.post("/api/auth/verify-email", json={"token": token}).status_code, 200)

    def link(self, client, name: str, password: str):
        return client.post("/api/account/characters/link",
                           json={"character_name": name, "password": password}, headers=SAME_ORIGIN)


class SignInTests(AccountTestCase):
    def test_register_confirm_sign_in_out_and_reset(self) -> None:
        c = self.client()
        user = self.register(c, "brindle_web", "Brindle@Example.com")
        self.assertEqual(user["email"], "brindle@example.com")
        self.assertFalse(user["email_verified"])
        self.assertFalse(user["is_admin"])
        self.assertEqual(c.post("/api/auth/register", json={
            "username": "BRINDLE_WEB", "email": "x@example.com", "password": "StrongPassword123!"}).status_code, 409)

        self.assertEqual(len(self.sent), 1)
        self.assertIn("https://site.test/?verify_email=", self.sent[0]["text"])
        token = re.search(r"verify_email=([A-Za-z0-9_%-]+)", self.sent[0]["text"]).group(1)
        self.assertTrue(c.post("/api/auth/verify-email", json={"token": token}).json()["user"]["email_verified"])
        self.assertEqual(c.post("/api/auth/verify-email", json={"token": token}).status_code, 400)

        self.assertEqual(c.post("/api/auth/logout").status_code, 200)
        self.assertFalse(c.get("/api/auth/me").json()["authenticated"])
        self.assertEqual(c.post("/api/auth/login", json={
            "identifier": "brindle@example.com", "password": "StrongPassword123!"}).status_code, 200)
        self.assertTrue(c.get("/api/auth/me").json()["authenticated"])

        self.assertEqual(c.post("/api/auth/forgot-password", json={"identifier": "nobody@example.com"}).status_code, 200)
        self.assertEqual(len(self.sent), 1, "an unknown address gets no email and the same answer")
        c.post("/api/auth/forgot-password", json={"identifier": "brindle_web"})
        reset = re.search(r"reset_token=([A-Za-z0-9_%-]+)", self.sent[-1]["text"]).group(1)
        self.assertEqual(c.post("/api/auth/reset-password",
                                json={"token": reset, "new_password": "BrandNewPassword456!"}).status_code, 200)
        self.assertFalse(c.get("/api/auth/me").json()["authenticated"], "a reset signs every session out")
        self.assertEqual(c.post("/api/auth/login", json={
            "identifier": "brindle_web", "password": "StrongPassword123!"}).status_code, 401)
        self.assertEqual(c.post("/api/auth/login", json={
            "identifier": "brindle_web", "password": "BrandNewPassword456!"}).status_code, 200)

    def test_email_links_name_the_configured_site_not_the_host_header(self) -> None:
        c = self.client()
        c.post("/api/auth/register", json={"username": "hostcheck", "email": "h@example.com",
                                           "password": "StrongPassword123!"},
               headers={"host": "evil.example"})
        self.assertIn("https://site.test/", self.sent[-1]["text"])
        self.assertNotIn("evil.example", self.sent[-1]["text"])

    def test_profile_theme_photo_and_cross_site_refusal(self) -> None:
        c = self.client()
        self.register(c, "solaris", "solaris@example.com")
        self.assertEqual(c.patch("/api/account/profile", json={"theme": "light"}).status_code, 403)
        ok = c.patch("/api/account/profile", json={"theme": "light", "bio": "Healer", "notify_board": False},
                     headers=SAME_ORIGIN).json()["user"]
        self.assertEqual((ok["theme"], ok["bio"], ok["notify_board"]), ("light", "Healer", False))
        self.assertEqual(c.patch("/api/account/profile", json={"default_character": "Nobody"},
                                 headers=SAME_ORIGIN).status_code, 400)

        bad = c.post("/api/account/avatar", content=b"<html><script>alert(1)</script></html>",
                     headers={**SAME_ORIGIN, "content-type": "image/png"})
        self.assertEqual(bad.status_code, 400)
        huge = c.post("/api/account/avatar", content=TINY_PNG + b"\0" * (accounts.MAX_AVATAR_BYTES + 10),
                      headers={**SAME_ORIGIN, "content-type": "image/png"})
        self.assertEqual(huge.status_code, 413)
        up = c.post("/api/account/avatar", content=TINY_PNG, headers={**SAME_ORIGIN, "content-type": "image/png"})
        self.assertEqual(up.status_code, 200, up.text)
        img = c.get(up.json()["avatar_url"])
        self.assertEqual((img.status_code, img.headers["content-type"]), (200, "image/png"))
        self.assertEqual(img.headers["x-content-type-options"], "nosniff")
        self.assertEqual(img.content, TINY_PNG)

    def test_the_accounts_database_is_backed_up_privately(self) -> None:
        self.register(self.client(), "backed", "backed@example.com")
        target = server.backup_accounts_db()
        self.assertIsNotNone(target)
        self.assertEqual(oct(target.stat().st_mode & 0o777), "0o600")
        with sqlite3.connect(str(target)) as conn:
            self.assertEqual(conn.execute("SELECT username FROM users").fetchone()[0], "backed")


class LinkTests(AccountTestCase):
    def test_linking_proves_the_in_game_password(self) -> None:
        write_player(self.player_dir, "Zyquorin", sha512_hash("DragonFire99"))
        write_player(self.player_dir, "Vexmarra", sha512_hash("oldpassw", "$6$.8legacySalt12"))
        c = self.client()
        self.register(c, "charowner", "owner@example.com")
        self.assertEqual(self.link(c, "zyquorin", "wrong").status_code, 401)
        self.assertEqual(self.link(c, "Nosuchone", "x").status_code, 401)
        r = self.link(c, "zyquorin", "DragonFire99")
        self.assertEqual(r.status_code, 200, r.text)
        self.assertEqual(r.json()["linked"], "Zyquorin")
        self.assertEqual(self.link(c, "Vexmarra", "oldpassword_extra").status_code, 200)
        chars = c.get("/api/account/characters").json()["characters"]
        self.assertEqual([(ch["name"], ch["stale"]) for ch in chars], [("Zyquorin", False), ("Vexmarra", False)])
        self.assertEqual(c.delete("/api/account/characters/Vexmarra", headers=SAME_ORIGIN).status_code, 200)
        self.assertEqual([ch["name"] for ch in c.get("/api/account/characters").json()["characters"]], ["Zyquorin"])

    def test_one_character_takes_only_so_many_guesses_across_accounts(self) -> None:
        write_player(self.player_dir, "Ostrelune", sha512_hash("rightone"))
        refused = 0
        for i in range(4):
            c = self.client()
            self.register(c, f"guesser{i}", f"g{i}@example.com")
            for _ in range(4):
                if self.link(c, "Ostrelune", "wrong").status_code == 429:
                    refused += 1
        self.assertGreater(refused, 0, "16 guesses at one character from four accounts were all tried")

    def test_a_password_change_in_game_makes_the_link_stale(self) -> None:
        write_player(self.player_dir, "Zyquorin", sha512_hash("first"))
        c = self.client()
        self.register(c, "staler", "staler@example.com")
        self.assertEqual(self.link(c, "Zyquorin", "first").status_code, 200)
        write_player(self.player_dir, "Zyquorin", sha512_hash("second", "$6$otherSalt000001"))
        self.assertTrue(c.get("/api/account/characters").json()["characters"][0]["stale"])
        self.assertEqual(c.post("/api/account/characters/Zyquorin/play-ticket", headers=SAME_ORIGIN).status_code, 409)
        self.assertEqual(c.get("/api/account/characters/Zyquorin/armory").status_code, 409)
        self.assertEqual(self.link(c, "Zyquorin", "second").status_code, 200)
        self.assertFalse(c.get("/api/account/characters").json()["characters"][0]["stale"])

    def test_a_website_password_reset_makes_every_link_stale(self) -> None:
        write_player(self.player_dir, "Zyquorin", sha512_hash("pw"))
        c = self.client()
        self.register(c, "resetter", "resetter@example.com")
        self.link(c, "Zyquorin", "pw")
        c.post("/api/auth/forgot-password", json={"identifier": "resetter"})
        token = re.search(r"reset_token=([A-Za-z0-9_%-]+)", self.sent[-1]["text"]).group(1)
        c.post("/api/auth/reset-password", json={"token": token, "new_password": "AnotherPassword1!"})
        c.post("/api/auth/login", json={"identifier": "resetter", "password": "AnotherPassword1!"})
        self.assertTrue(c.get("/api/account/characters").json()["characters"][0]["stale"])
        self.assertEqual(c.post("/api/account/characters/Zyquorin/play-ticket", headers=SAME_ORIGIN).status_code, 409)


class AdminTests(AccountTestCase):
    """Website staff follows the characters an account links (owner, Dec 6,
    2026): the game's own rank for them -- trust, else level, 72 for the
    creator -- with no flag to tick and no token to paste."""

    def staff_client(self, username: str, name: str, password: str, **player):
        write_player(self.player_dir, name, sha512_hash(password), **player)
        c = self.client()
        uid = self.register(c, username, f"{username}@example.com")["id"]
        self.confirm(c)
        self.link(c, name, password)
        return c, uid

    def me(self, c) -> dict:
        return c.get("/api/auth/me").json()

    def test_rank_follows_the_linked_character(self) -> None:
        write_player(self.player_dir, "Quillabeth", sha512_hash("mortal"), level=40)
        write_player(self.player_dir, "Tessaravin", sha512_hash("immortal"), level=60)
        c = self.client()
        uid = self.register(c, "trusted_mod", "mod@example.com")["id"]
        self.confirm(c)
        self.assertEqual(c.get("/api/players").status_code, 403)
        self.assertEqual(self.me(c)["staff_rank"], 0)
        self.link(c, "Quillabeth", "mortal")
        self.assertEqual(self.me(c)["staff_rank"], 0, "a mortal is not enough")
        self.assertEqual(c.get("/api/players").status_code, 403)
        self.link(c, "Tessaravin", "immortal")
        me = self.me(c)
        self.assertEqual((me["is_admin"], me["admin_mode"], me["staff_rank"]), (True, "user", 60))
        self.assertEqual(me["user"]["staff_character"], "Tessaravin")
        self.assertTrue(me["permissions"]["command"])
        self.assertFalse(me["permissions"]["announce"])
        self.assertFalse(me["permissions"]["accounts"])
        self.assertEqual(c.get("/api/players").status_code, 200)

        # Above rank 60: refused, and the refusal says why.
        res = c.post("/api/announce", json={"message": "hi"}, headers=SAME_ORIGIN)
        self.assertEqual(res.status_code, 403)
        self.assertIn("needs staff rank 64", res.text)
        self.assertEqual(c.get("/api/admin/users").status_code, 403, "accounts are the creator's")
        self.assertEqual(c.get("/api/logs").status_code, 403, "the raw log is the creator's")
        self.assertEqual(c.get("/api/host/status").status_code, 403)
        self.assertEqual(c.post("/api/wizinfo", json={"message": "x", "level": 61},
                                headers=SAME_ORIGIN).status_code, 403)
        self.assertEqual(c.post("/api/wizinfo", json={"message": "x", "level": 60},
                                headers=SAME_ORIGIN).status_code, 200)
        cookie = c.cookies.get(accounts.USER_SESSION_COOKIE)
        with c.websocket_connect("ws://127.0.0.1:9001/ws/logs", headers={
                "origin": "http://127.0.0.1:9001", "cookie": f"{accounts.USER_SESSION_COOKIE}={cookie}"}) as ws:
            ws.send_json({"type": "auth", "token": ""})
            with self.assertRaises(Exception):
                ws.receive_text()

        # There is no admin flag to set any more, for anyone.
        self.assertEqual(self.client().patch(f"/api/admin/users/{uid}", json={"is_admin": False},
                                             headers=OWNER).status_code, 400)

        # The immortal's password changes in game: the staff rank goes.
        write_player(self.player_dir, "Tessaravin", sha512_hash("changed", "$6$otherSalt000001"), level=60)
        self.assertFalse(self.me(c)["is_admin"])
        self.assertEqual(c.get("/api/players").status_code, 403)
        self.link(c, "Tessaravin", "changed")
        self.assertEqual(c.get("/api/players").status_code, 200)

    def test_commands_run_as_your_character_and_come_back_to_you(self) -> None:
        c, _uid = self.staff_client("cmd_mod", "Tessaravin", "immortal", level=60)
        self.assertEqual(c.post("/api/command", json={"command": "who"}).status_code, 403, "cross-site")
        res = c.post("/api/command", json={"command": "who"}, headers=SAME_ORIGIN)
        self.assertEqual(res.status_code, 200, res.text)
        body = res.json()
        self.assertEqual((body["rank"], body["character"]), (60, "Tessaravin"))
        self.assertRegex(body["id"], r"^[0-9a-f]{32}$")
        self.assertIn(f"command_as|{body['id']}|cmd_mod/Tessaravin|60|who",
                      self.queue_path.read_text(encoding="utf-8"))

        with mock.patch.object(server, "AREA_PATH", self.root):
            self.assertEqual(c.get(f"/api/command/{body['id']}").json(), {"done": False})
            other, _ = self.staff_client("other_mod", "Ulvereth", "immortal2", level=61)
            self.assertEqual(other.get(f"/api/command/{body['id']}").status_code, 404, "not yours")
            out_dir = self.root / "webcmd"
            out_dir.mkdir()
            (out_dir / f"{body['id']}.txt").write_text("Players online: 1\n", encoding="latin-1")
            self.assertEqual(c.get(f"/api/command/{body['id']}").json(),
                             {"done": True, "output": "Players online: 1\n"})
            self.assertFalse((out_dir / f"{body['id']}.txt").exists(), "read once")
            self.assertEqual(c.get(f"/api/command/{body['id']}").status_code, 404)

    def test_trust_and_the_creator_raise_the_rank(self) -> None:
        trusted, _ = self.staff_client("trusted", "Brannoch", "trusted", level=60, trust=64)
        me = self.me(trusted)
        self.assertEqual(me["staff_rank"], 64)
        self.assertTrue(me["permissions"]["announce"])
        self.assertFalse(me["permissions"]["backup"])
        self.assertEqual(trusted.post("/api/announce", json={"message": "hello"},
                                      headers=SAME_ORIGIN).status_code, 200)

        creator, _ = self.staff_client("maker", "Zorvane", "creator", level=70, creator=True)
        me = self.me(creator)
        self.assertEqual(me["staff_rank"], 72)
        self.assertTrue(all(me["permissions"].values()), me["permissions"])
        self.assertEqual(creator.get("/api/admin/users").status_code, 200)
        users = {u["username"]: u for u in creator.get("/api/admin/users").json()["users"]}
        self.assertEqual(users["trusted"]["linked_rank"], 64)
        cookie = creator.cookies.get(accounts.USER_SESSION_COOKIE)
        with creator.websocket_connect("ws://127.0.0.1:9001/ws/logs", headers={
                "origin": "http://127.0.0.1:9001", "cookie": f"{accounts.USER_SESSION_COOKIE}={cookie}"}) as ws:
            self.assertIn("second line", ws.receive_text())
            ws.send_json({"type": "close"})

    def test_an_unconfirmed_or_blocked_account_is_not_staff(self) -> None:
        write_player(self.player_dir, "Tessaravin", sha512_hash("immortal"), level=60)
        c = self.client()
        uid = self.register(c, "unconfirmed", "unconfirmed@example.com")["id"]
        self.link(c, "Tessaravin", "immortal")
        self.assertEqual(self.me(c)["staff_rank"], 0)
        self.assertEqual(c.get("/api/players").status_code, 403)
        self.confirm(c)
        self.assertEqual(self.me(c)["staff_rank"], 60)
        self.assertEqual(self.client().patch(f"/api/admin/users/{uid}", json={"is_blocked": True},
                                             headers=OWNER).status_code, 200)
        self.assertEqual(c.get("/api/players").status_code, 403)

    def test_events_are_shown_to_your_rank(self) -> None:
        self.assertTrue(server.event_visible({"level": 60}, 60))
        self.assertFalse(server.event_visible({"level": 64}, 63))
        self.assertTrue(server.event_visible({"channel": "server"}, 60), "no level: any staff")

    def test_admin_powers_last_the_whole_sign_in(self) -> None:
        c, _uid = self.staff_client("old_session", "Tessaravin", "immortal", level=60)
        self.assertEqual(c.get("/api/players").status_code, 200)
        with sqlite3.connect(str(self.store.db_path)) as conn:
            conn.execute("UPDATE sessions SET created_at = ?", (int(time.time()) - 13 * 3600,))
        me = c.get("/api/auth/me").json()
        self.assertTrue(me["authenticated"], "still signed in")
        self.assertEqual(me["admin_mode"], "user", "and still staff (owner, Dec 7, 2026)")
        self.assertEqual(c.get("/api/players").status_code, 200)

    def test_block_and_admin_reset(self) -> None:
        c = self.client()
        uid = self.register(c, "blockme", "blockme@example.com")["id"]
        owner = self.client()
        self.assertEqual(owner.get("/api/admin/users", headers=OWNER).json()["total"], 1)
        rst = owner.post(f"/api/admin/users/{uid}/reset-password", headers=OWNER)
        self.assertTrue(rst.json()["email_sent"])
        self.assertIn("administrator started", self.sent[-1]["text"])
        self.assertEqual(owner.patch(f"/api/admin/users/{uid}", json={"is_blocked": True}, headers=OWNER).status_code, 200)
        self.assertFalse(c.get("/api/auth/me").json()["authenticated"])
        self.assertEqual(c.post("/api/auth/login", json={
            "identifier": "blockme", "password": "StrongPassword123!"}).status_code, 403)


if __name__ == "__main__":
    unittest.main()
