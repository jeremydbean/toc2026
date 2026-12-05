"""A new player's sitting reaches the owner (owner, 2026-12-04: "i want to
know when new players finish playing and a summary of their play").

The game writes one file to area/notify/ when a new player quits or loses
their link (src/playlog.c, newplayer_notice); webadmin/newplayer_notify.py
sends each and removes it. The live tests here check the game's side; the
rest check the sender's without any network.
"""
import os
import sys
import tempfile
import time
import unittest
from unittest import mock
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason
from webadmin import newplayer_notify as notify

PW = "testpw12"
_SKIP = skip_reason()


def notices(mud) -> list:
    d = mud.root / "area" / "notify"
    if not d.is_dir():
        return []
    return sorted(p for p in d.iterdir() if p.is_file() and not p.name.startswith("."))


def wait_for(fn, timeout: float = 8.0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        got = fn()
        if got:
            return got
        time.sleep(0.2)
    return fn()


@unittest.skipIf(_SKIP is not None, _SKIP or "")
class GameWritesNotices(unittest.TestCase):
    def test_quit_writes_one_notice_with_the_sitting(self):
        with LiveMud() as mud:
            with mud.connect(timeout=120) as c:
                create_character(c, "Znewbie", PW)
                c.sync("lok")
                c.sync("lok")
                c.sync("inventroy")
                c.sync("look")
                c.send("quit")
                self.assertTrue(c.wait_closed())
            files = wait_for(lambda: notices(mud))
            self.assertEqual(len(files), 1, files)
            fields = notify.parse(files[0].read_text(encoding="latin-1"))
            self.assertIsNotNone(fields)
            self.assertEqual(fields["name"], "Znewbie")
            self.assertEqual(fields["how"], "quit")
            self.assertEqual(fields["link"], "connected")
            self.assertEqual(fields["created"], "yes")
            self.assertEqual(fields["level_to"], "1")
            self.assertIn("lok +2", fields["unknown"])
            self.assertIn("inventroy +1", fields["unknown"])
            self.assertNotEqual(fields["ended_in"], "-")
            self.assertGreaterEqual(int(fields["commands"]), 4)
            subject, body = notify.render(fields)
            self.assertIn("Znewbie", subject)
            self.assertIn("first session", subject)
            self.assertIn("lok x2", body)
            # Not in the published journals' directory.
            self.assertFalse((mud.root / "log" / "notify").exists())

    def test_lost_link_is_told_once_and_a_veteran_never(self):
        with LiveMud() as mud:
            with mud.connect(timeout=120) as c:
                create_character(c, "Zdropper", PW)
                c.sync("look")
            # The socket closed without QUIT: told at the link loss.
            files = wait_for(lambda: notices(mud))
            self.assertEqual(len(files), 1, files)
            fields = notify.parse(files[0].read_text(encoding="latin-1"))
            self.assertEqual(fields["how"], "linkdead")
            for f in files:
                f.unlink()

            with mud.connect(timeout=120) as c:
                create_character(c, "Zveteran", PW)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            for f in wait_for(lambda: notices(mud)):
                f.unlink()
            patch_player_file(mud, "Zveteran", Plyd=6 * 3600)
            with mud.connect(timeout=120) as c:
                login(c, "Zveteran", PW)
                c.sync("look")
                c.send("quit")
                self.assertTrue(c.wait_closed())
            time.sleep(1.5)
            self.assertEqual(notices(mud), [], "a six-hour player was told of")

    def test_hours_zero_turns_notices_off(self):
        with LiveMud(extra_env={"TOC_NEWPLAYER_HOURS": "0"}) as mud:
            with mud.connect(timeout=120) as c:
                create_character(c, "Zquiet", PW)
                c.send("quit")
                self.assertTrue(c.wait_closed())
            time.sleep(1.5)
            self.assertEqual(notices(mud), [])


class SenderReadsAndSends(unittest.TestCase):
    def setUp(self):
        notify._RETRY.clear()
        self.tmp = tempfile.TemporaryDirectory()
        self.spool = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, name="1-Testplayer-0.txt", text=None):
        p = self.spool / name
        p.write_text(text if text is not None else notify.SAMPLE % 1765000000,
                     encoding="latin-1")
        return p

    def test_render_says_what_happened(self):
        subject, body = notify.render(notify.parse(notify.SAMPLE % 1765000000))
        self.assertIn("new player Testplayer finished their first session", subject)
        self.assertIn("32m", subject)
        self.assertIn("level 1 to 3", subject)
        self.assertIn("Testplayer quit", body)
        self.assertIn("Areas: school 25m, midgaard 7m", body)
        self.assertIn("lok x3, inventroy", body)
        self.assertIn("Kills: 14   Deaths: 1", body)

    def test_how_left(self):
        self.assertEqual(notify.how_left({"how": "linkdead"}), "lost their connection")
        self.assertIn("timed out", notify.how_left({"how": "quit", "link": "lost"}))
        self.assertIn("restarted", notify.how_left({"how": "shutdown"}))

    def test_sent_notice_is_removed(self):
        p = self.write()
        sent = []
        self.assertEqual(notify.poll_once(self.spool, sender=lambda s, b: sent.append(s) or []), 1)
        self.assertFalse(p.exists())
        self.assertEqual(len(sent), 1)

    def test_failed_send_waits_backs_off_then_sets_aside(self):
        p = self.write()
        fail = lambda s, b: ["email: SMTPAuthenticationError"]  # noqa: E731
        now = 1000.0
        self.assertEqual(notify.poll_once(self.spool, sender=fail, now=now), 0)
        self.assertTrue(p.exists())
        calls = []
        # Inside the back-off nothing is tried.
        notify.poll_once(self.spool, sender=lambda s, b: calls.append(1) or [], now=now + 1)
        self.assertEqual(calls, [])
        for _ in range(notify.MAX_ATTEMPTS):
            now += notify.BACKOFF_MAX + 1
            notify.poll_once(self.spool, sender=fail, now=now)
        self.assertFalse(p.exists())
        self.assertTrue((self.spool / "failed" / p.name).exists())

    def test_a_retry_resends_only_the_way_that_failed(self):
        """Review, Dec 5, 2026: the email went and the webhook failed, and
        every retry sent the email again with the webhook."""
        p = self.write()
        calls = []

        def sender(subject, body, skip=()):
            # The email always goes; the webhook fails the first time only.
            calls.append(frozenset(skip))
            return ["webhook: HTTPError"] if len(calls) == 1 else []

        now = 1000.0
        self.assertEqual(notify.poll_once(self.spool, sender=sender, now=now), 0)
        self.assertTrue(p.exists())
        self.assertEqual(calls, [frozenset()])
        self.assertEqual(notify.poll_once(self.spool, sender=sender,
                                          now=now + notify.BACKOFF_MAX + 1), 1)
        self.assertEqual(calls, [frozenset(), frozenset({"email"})])
        self.assertFalse(p.exists())
        self.assertNotIn(p.name, notify._RETRY)

    def test_send_skips_a_channel_already_done(self):
        sent = []
        env = {"TOC_NOTIFY_SMTP_HOST": "smtp.invalid", "TOC_NOTIFY_EMAIL_TO": "z@example.invalid",
               "TOC_NOTIFY_WEBHOOK_URL": "https://example.invalid/hook"}
        with mock.patch.dict(os.environ, env), \
             mock.patch.object(notify, "send_email", lambda *a: sent.append("email")), \
             mock.patch.object(notify, "send_webhook", lambda *a: sent.append("webhook")):
            self.assertEqual(notify.send("s", "b", skip={"email"}), [])
            self.assertEqual(sent, ["webhook"])

    def test_temp_and_foreign_files(self):
        self.write(".1-x-0.tmp")
        self.write("junk.txt", "hello\n")
        self.assertEqual(notify.poll_once(self.spool, sender=lambda s, b: []), 0)
        self.assertTrue((self.spool / ".1-x-0.tmp").exists())
        self.assertTrue((self.spool / "failed" / "junk.txt").exists())

    def test_unconfigured_leaves_files_waiting(self):
        p = self.write()
        saved = {k: os.environ.pop(k) for k in list(os.environ) if k.startswith("TOC_NOTIFY_")}
        try:
            self.assertFalse(notify.configured())
            self.assertEqual(notify.poll_once(self.spool), 0)
            self.assertTrue(p.exists())
        finally:
            os.environ.update(saved)

    def test_password_from_the_encrypted_credential(self):
        # The owner, 2026-12-04: "can we not hide the smtp2go user password
        # and store it somewhere encrypted". systemd decrypts the credential
        # into $CREDENTIALS_DIRECTORY for toc-web alone (ImportCredential=).
        creds = self.spool / "creds"
        creds.mkdir()
        (creds / notify.PASSWORD_CREDENTIAL).write_text("synthetic-pw", encoding="utf-8")
        env = {"TOC_NOTIFY_SMTP_HOST": "smtp.example.test", "TOC_NOTIFY_EMAIL_TO": "a@example.test",
               "TOC_NOTIFY_SMTP_USER": "user.example.test", "CREDENTIALS_DIRECTORY": str(creds)}
        saved = {k: os.environ.pop(k) for k in list(os.environ)
                 if k.startswith("TOC_NOTIFY_") or k == "CREDENTIALS_DIRECTORY"}
        try:
            os.environ.update(env)
            self.assertEqual(notify._smtp_config()["password"], "synthetic-pw")
            # web.env's own password, if any, wins.
            os.environ["TOC_NOTIFY_SMTP_PASSWORD"] = "from-env"
            self.assertEqual(notify._smtp_config()["password"], "from-env")
            del os.environ["TOC_NOTIFY_SMTP_PASSWORD"]
            # No credential imported (the file absent): no password, no error.
            (creds / notify.PASSWORD_CREDENTIAL).unlink()
            self.assertEqual(notify._smtp_config()["password"], "")
            del os.environ["CREDENTIALS_DIRECTORY"]
            self.assertEqual(notify._smtp_config()["password"], "")
        finally:
            for k in env:
                os.environ.pop(k, None)
            os.environ.update(saved)

    def test_the_service_imports_the_credential(self):
        unit = (Path(__file__).resolve().parents[1] / "deploy" / "windows-vm" /
                "toc-web.service").read_text(encoding="utf-8")
        self.assertIn("ImportCredential=%s\n" % notify.PASSWORD_CREDENTIAL, unit)
        self.assertNotIn("LoadCredentialEncrypted", unit,
                         "LoadCredential* fails the service when the file is missing")

    def test_webhook_shapes(self):
        import json
        r = notify.webhook_request("S", "B", "https://example.invalid/h", "discord")
        self.assertEqual(json.loads(r.data)["content"], "**S**\nB")
        r = notify.webhook_request("S", "B", "https://example.invalid/h", "slack")
        self.assertEqual(json.loads(r.data)["text"], "S\nB")
        r = notify.webhook_request("S", "B", "https://example.invalid/h", "ntfy")
        self.assertEqual(r.data, b"B")
        self.assertEqual(r.headers["Title"], "S")


if __name__ == "__main__":
    unittest.main()
