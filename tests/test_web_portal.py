"""The player portal (Dec 6, 2026): the Armory, playing a linked character
from the website without typing its password, the community board, and
Help & Bugs tickets with screenshots.

Playing from the website hands the game a one-use ticket's character over
the bridge as `WEBLOGIN <boot secret> <Name>`; these tests watch what the
bridge sends a stand-in game server, so a replayed ticket or a link gone
stale is seen to send nothing. Synthetic characters and accounts only.
"""
from __future__ import annotations

import socket
import threading
import unittest
from pathlib import Path
from unittest import mock

import test_web_accounts as base

server = base.server
SAME_ORIGIN = base.SAME_ORIGIN
OWNER = base.OWNER
SECRET = "ab" * 32


class FakeGame:
    """Accepts bridge connections and records the first bytes of each."""

    def __init__(self) -> None:
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(4)
        self.sock.settimeout(5)
        self.port = self.sock.getsockname()[1]
        self.received: list[bytes] = []
        self.done = threading.Event()

    def serve_one(self) -> None:
        def run() -> None:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                self.done.set()
                return
            data = b""
            conn.settimeout(0.6)
            try:
                while len(data) < 4096:
                    chunk = conn.recv(4096)
                    if not chunk:
                        break
                    data += chunk
            except OSError:
                pass
            self.received.append(data)
            self.done.set()
            conn.close()
        self.done.clear()
        threading.Thread(target=run, daemon=True).start()

    def close(self) -> None:
        self.sock.close()


class PortalTestCase(base.AccountTestCase):
    def setUp(self) -> None:
        super().setUp()
        base.write_player(self.player_dir, "Zyquorin", base.sha512_hash("DragonFire99"), level=25)
        base.write_player(self.player_dir, "Brindlewick", base.sha512_hash("OtherPass1"), level=12)

    def member(self, username: str, confirm: bool = True):
        c = self.client()
        user = self.register(c, username, f"{username}@example.com")
        if confirm:
            self.confirm(c)
        return c, user


class ArmoryTests(PortalTestCase):
    def test_only_the_owner_or_staff_sees_a_characters_armory(self) -> None:
        owner, _ = self.member("armory_owner")
        self.assertEqual(self.link(owner, "Zyquorin", "DragonFire99").status_code, 200)
        res = owner.get("/api/account/characters/Zyquorin/armory")
        self.assertEqual(res.status_code, 200, res.text)
        sheet = res.json()
        self.assertEqual((sheet["name"], sheet["level"]), ("Zyquorin", 25))
        for key in ("vitals", "attributes", "currency", "stats"):
            self.assertIn(key, sheet)

        stranger, _ = self.member("armory_stranger")
        self.assertEqual(stranger.get("/api/account/characters/Zyquorin/armory").status_code, 403)
        self.assertEqual(self.client().get("/api/account/characters/Zyquorin/armory").status_code, 401)
        staff = self.client().get("/api/account/characters/Brindlewick/armory", headers=OWNER)
        self.assertEqual(staff.status_code, 200, staff.text)
        self.assertEqual(staff.json()["name"], "Brindlewick")


class PlayFromWebsiteTests(PortalTestCase):
    def setUp(self) -> None:
        super().setUp()
        self.area = self.root / "area"
        self.area.mkdir()
        (self.area / ".weblogin.secret").write_text(SECRET + "\n", encoding="ascii")
        self.game = FakeGame()
        for p in (mock.patch.object(server, "AREA_PATH", self.area),
                  mock.patch.object(server, "MUD_HOST", "127.0.0.1"),
                  mock.patch.object(server, "MUD_PORT", self.game.port)):
            p.start()
            self.addCleanup(p.stop)
        self.addCleanup(self.game.close)

    def bridge(self, client, query: str = "") -> bytes:
        self.game.serve_one()
        cookie = client.cookies.get(base.accounts.USER_SESSION_COOKIE)
        with client.websocket_connect(f"/ws{query}", headers={
                "cookie": f"{base.accounts.USER_SESSION_COOKIE}={cookie}"}) as ws:
            self.assertEqual(ws.receive_text(), "\0TOC_CONNECTED")
            self.assertTrue(self.game.done.wait(5))
        return self.game.received[-1]

    def test_a_ticket_opens_its_character_once(self) -> None:
        c, _ = self.member("player_one")
        self.assertEqual(c.post("/api/account/characters/Zyquorin/play-ticket",
                                headers=SAME_ORIGIN).status_code, 403, "not linked yet")
        self.link(c, "Zyquorin", "DragonFire99")
        issued = c.post("/api/account/characters/zyquorin/play-ticket", headers=SAME_ORIGIN)
        self.assertEqual(issued.status_code, 200, issued.text)
        ticket = issued.json()["ticket"]
        self.assertEqual(issued.json()["character"], "Zyquorin")

        first = self.bridge(c, f"?ticket={ticket}").decode("latin-1")
        lines = first.split("\r\n")
        self.assertTrue(lines[0].startswith("PROXY "), lines[0])
        self.assertEqual(lines[1], f"WEBLOGIN {SECRET} Zyquorin")

        again = self.bridge(c, f"?ticket={ticket}").decode("latin-1")
        self.assertNotIn("WEBLOGIN", again, "a ticket is good once")
        plain = self.bridge(c).decode("latin-1")
        self.assertNotIn("WEBLOGIN", plain)
        launched = c.get("/api/account/characters").json()["characters"][0]
        self.assertTrue(launched["last_launched_at"])

    def test_another_account_cannot_spend_the_ticket(self) -> None:
        c, _ = self.member("ticket_owner")
        self.link(c, "Zyquorin", "DragonFire99")
        ticket = c.post("/api/account/characters/Zyquorin/play-ticket", headers=SAME_ORIGIN).json()["ticket"]
        thief, _ = self.member("ticket_thief")
        self.assertNotIn("WEBLOGIN", self.bridge(thief, f"?ticket={ticket}").decode("latin-1"))

    def test_a_link_gone_stale_after_the_ticket_sends_nothing(self) -> None:
        c, _ = self.member("player_two")
        self.link(c, "Zyquorin", "DragonFire99")
        ticket = c.post("/api/account/characters/Zyquorin/play-ticket", headers=SAME_ORIGIN).json()["ticket"]
        base.write_player(self.player_dir, "Zyquorin", base.sha512_hash("Changed1", "$6$otherSalt000001"))
        self.assertNotIn("WEBLOGIN", self.bridge(c, f"?ticket={ticket}").decode("latin-1"))

    def test_no_secret_from_the_game_sends_nothing(self) -> None:
        (self.area / ".weblogin.secret").write_text("not-a-secret\n", encoding="ascii")
        c, _ = self.member("player_three")
        self.link(c, "Zyquorin", "DragonFire99")
        ticket = c.post("/api/account/characters/Zyquorin/play-ticket", headers=SAME_ORIGIN).json()["ticket"]
        self.assertNotIn("WEBLOGIN", self.bridge(c, f"?ticket={ticket}").decode("latin-1"))


class BoardTests(PortalTestCase):
    def test_posting_needs_a_confirmed_email(self) -> None:
        c, _ = self.member("unconfirmed", confirm=False)
        res = c.post("/api/board/posts", json={"flair": "LFG", "title": "Group for the crypt?",
                                               "body": "Anyone around tonight?"}, headers=SAME_ORIGIN)
        self.assertEqual(res.status_code, 403)
        self.assertIn("Confirm your email", res.json()["detail"])

    def test_posts_votes_comments_badges_lock_and_news(self) -> None:
        author, _ = self.member("board_author")
        self.link(author, "Zyquorin", "DragonFire99")
        self.assertEqual(author.post("/api/board/posts", json={"flair": "LFG", "title": "No cross-site",
                                                               "body": "x" * 10}).status_code, 403)
        made = author.post("/api/board/posts", json={
            "flair": "LFG", "title": "Group for the crypt?", "body": "Anyone around tonight?",
            "char_badge": "Zyquorin"}, headers=SAME_ORIGIN)
        self.assertEqual(made.status_code, 200, made.text)
        post = made.json()["post"]
        self.assertEqual((post["char_badge"], post["score"]), ("Zyquorin", 1))
        pid = post["id"]

        news = author.post("/api/board/posts", json={"flair": "News", "title": "Fake news",
                                                     "body": "Double xp forever"}, headers=SAME_ORIGIN)
        self.assertEqual(news.status_code, 403, "only staff post News")

        reader, _ = self.member("board_reader")
        borrowed = reader.post(f"/api/board/posts/{pid}/comments", json={
            "body": "I can come", "char_badge": "Zyquorin"}, headers=SAME_ORIGIN).json()["post"]
        self.assertEqual(borrowed["comments"][0]["char_badge"], "", "a badge must be your own character")
        parent = borrowed["comments"][0]["id"]
        reply = author.post(f"/api/board/posts/{pid}/comments", json={
            "body": "Great, see you at the gate", "parent_id": parent}, headers=SAME_ORIGIN).json()["post"]
        self.assertEqual(reply["comments"][0]["replies"][0]["body"], "Great, see you at the gate")

        self.assertEqual(reader.post(f"/api/board/posts/{pid}/vote", json={"value": 1},
                                     headers=SAME_ORIGIN).status_code, 200)
        self.assertEqual(reader.post(f"/api/board/posts/{pid}/vote", json={"value": 5},
                                     headers=SAME_ORIGIN).status_code, 400)
        listed = self.client().get("/api/board/posts?sort=top").json()["posts"]
        self.assertEqual((listed[0]["id"], listed[0]["score"]), (pid, 2))

        self.assertEqual(self.client().patch(f"/api/admin/board/posts/{pid}", json={"locked": True},
                                             headers=OWNER).status_code, 200)
        late = reader.post(f"/api/board/posts/{pid}/comments", json={"body": "late"}, headers=SAME_ORIGIN)
        self.assertEqual(late.status_code, 403)
        self.assertIn("locked", late.json()["detail"])
        self.assertEqual(reader.delete(f"/api/board/posts/{pid}", headers=SAME_ORIGIN).status_code, 403)
        self.assertEqual(author.delete(f"/api/board/posts/{pid}", headers=SAME_ORIGIN).status_code, 200)
        self.assertEqual(self.client().get(f"/api/board/posts/{pid}").status_code, 404)


class TicketTests(PortalTestCase):
    def test_screenshots_stay_private_and_replies_are_emailed(self) -> None:
        c, user = self.member("ticket_author")
        made = c.post("/api/tickets", json={"category": "Bug Report", "title": "Door will not open",
                                            "body": "The north door in the tower stays shut."},
                      headers=SAME_ORIGIN)
        self.assertEqual(made.status_code, 200, made.text)
        ticket = made.json()["ticket"]
        self.assertEqual(ticket["code"], f"TK-{100 + ticket['id']}")
        shot = c.post(f"/api/tickets/{ticket['id']}/attachments", content=base.TINY_PNG,
                      headers={**SAME_ORIGIN, "content-type": "image/png"})
        self.assertEqual(shot.status_code, 200, shot.text)
        url = shot.json()["ticket"]["attachments"][0]["url"]

        mine = c.get(url)
        self.assertEqual(mine.status_code, 200)
        self.assertIn("no-store", mine.headers["cache-control"])
        other, _ = self.member("ticket_other")
        self.assertEqual(other.get(url).status_code, 404)
        self.assertEqual(self.client().get(url).status_code, 404)
        self.assertEqual(self.client().get(url, headers=OWNER).status_code, 200)
        self.assertEqual(other.post(f"/api/tickets/{ticket['id']}/attachments", content=base.TINY_PNG,
                                    headers={**SAME_ORIGIN, "content-type": "image/png"}).status_code, 404)

        staff = self.client()
        self.assertEqual(staff.get("/api/admin/tickets", headers=OWNER).json()["total"], 1)
        before = len(self.sent)
        res = staff.patch(f"/api/admin/tickets/{ticket['id']}", json={
            "status": "Resolved", "staff_reply": "Fixed in the next reboot."}, headers=OWNER)
        self.assertEqual(res.status_code, 200, res.text)
        self.assertEqual(len(self.sent), before + 1)
        self.assertEqual(self.sent[-1]["to"], "ticket_author@example.com")
        self.assertIn("Fixed in the next reboot.", self.sent[-1]["text"])
        self.assertEqual(c.get("/api/tickets").json()["tickets"][0]["status"], "Resolved")


if __name__ == "__main__":
    unittest.main()
