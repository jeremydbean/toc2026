"""Tests for shared character creation helpers and web character queue actions."""
from __future__ import annotations

import json
import re
import secrets
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from live_mud import LiveMud, create_character, login, skip_reason  # noqa: E402
from webadmin import mudpass  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()


def encode_kv_hex(fields: dict[str, str]) -> str:
    lines = [f"{k}={v}" for k, v in fields.items()]
    return ("\n".join(lines) + "\n").encode("ascii").hex()


def send_web_action(mud: LiveMud, action: str, fields: dict[str, str], wait: float = 20.0) -> dict:
    rid = secrets.token_hex(16)
    payload_hex = encode_kv_hex(fields)
    queue = mud.root / "area" / "webadmin.queue"
    with queue.open("a", encoding="ascii") as handle:
        handle.write(f"{action}|{rid}|{payload_hex}\n")
    result_path = mud.root / "area" / "webcmd" / f"{rid}.txt"
    deadline = time.time() + wait
    while time.time() < deadline:
        if result_path.exists():
            text = result_path.read_text(encoding="utf-8")
            result_path.unlink()
            return json.loads(text)
        time.sleep(0.15)
    raise AssertionError(f"Timed out waiting for {action} result {rid}")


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
        elif line.startswith("SesLvlG "):
            out.append("SesLvlG <LVLG>")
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


@unittest.skipIf(SKIP is not None, SKIP or "")
class WebCreateLiveTests(unittest.TestCase):
    def test_web_create_matches_telnet_and_can_login(self) -> None:
        self.maxDiff = None
        pw = "Zwizpass99"
        pw_hash = mudpass.make_sha512_hash(pw)

        with LiveMud() as mud:
            # 1. Create a reference character via telnet (human male warrior neutral)
            with mud.connect() as c_tel:
                create_character(c_tel, "Ztelrefa", "Ztelpass1")
                c_tel.send("quit")
                c_tel.expect("good things", "reconsider", timeout=10)

            # 2. Create a matching character via web_create
            res = send_web_action(mud, "web_create", {
                "name": "Zwebrefa",
                "pwdhash": pw_hash,
                "race": "human",
                "sex": "m",
                "class": "warrior",
                "align": "n",
                "actor": "testacct",
                "host": "203.0.113.10",
            })
            self.assertEqual(res, {"ok": True})

            # Log line must record creation without leaking the password hash
            server_log = mud.server_output()
            self.assertIn("Web character created: Zwebrefa (human warrior) by account testacct.", server_log)
            self.assertNotIn(pw_hash, server_log)
            self.assertNotIn(pw, server_log)

            # 3. First login as the web-created character: verify first-login NEWBIE INFO & Mudlet notice,
            #    Mud School & outfit, then quit.
            with mud.connect() as c_web:
                login(c_web, "Zwebrefa", pw)
                first_transcript = c_web.transcript
                self.assertIn("[Mudlet]", first_transcript)
                self.assertIn("NEWBIE", first_transcript.upper())
                c_web.buffer = ""
                c_web.send("look")
                c_web.expect("mud school", "entrance to mud school", "classroom", timeout=10)
                c_web.buffer = ""
                c_web.send("equipment")
                c_web.expect("sub issue", timeout=10)
                c_web.send("quit")
                c_web.expect("good things", "reconsider", timeout=10)

            p_tel = (mud.root / "player" / "Ztelrefa").read_text(encoding="latin-1")
            p_web = (mud.root / "player" / "Zwebrefa").read_text(encoding="latin-1")
            # WebWelcome flag must have been cleared after first login so save matches telnet byte-for-byte
            self.assertNotIn("WebWelcome", p_web)
            self.assertEqual(normalize_pfile(p_tel), normalize_pfile(p_web))

            # 4. Second login must NOT repeat the [Mudlet] creation notice
            with mud.connect() as c_web2:
                login(c_web2, "Zwebrefa", pw)
                self.assertNotIn("[Mudlet]", c_web2.transcript)
                c_web2.send("quit")
                c_web2.expect("good things", "reconsider", timeout=10)

    def test_web_create_applies_options_and_tutorial(self) -> None:
        pw_hash = mudpass.make_sha512_hash("Zwizopt55")
        with LiveMud(extra_env={"TOC_NO_TUTORIAL": "0"}) as mud:
            res = send_web_action(mud, "web_create", {
                "name": "Zwebopts",
                "pwdhash": pw_hash,
                "race": "elf",
                "sex": "f",
                "class": "necromancer",
                "align": "e",
                "brief": "1",
                "compact": "1",
                "damagenumbers": "1",
                "noloot": "0",
                "color": "0",
                "screenreader": "1",
                "combat": "quiet",
                "scroll": "30",
                "wimpy": "5",
                "tutorial": "1",
                "prompt": "<%h/%H %m/%M> ",
            })
            self.assertEqual(res, {"ok": True})
            pfile = (mud.root / "player" / "Zwebopts").read_text(encoding="latin-1")
            self.assertIn("Race elf~", pfile)
            self.assertIn("Sex  2", pfile)
            self.assertIn("Cla  5", pfile)
            self.assertIn("Alig  -750", pfile)
            self.assertIn("Scro 28", pfile)
            self.assertIn("Wimp  5", pfile)
            self.assertIn("ColFlag 0", pfile)
            self.assertIn("ScreenReader 1", pfile)
            self.assertIn("CombatVerb 2", pfile)
            self.assertIn("Tutorial 1 0", pfile)
            self.assertIn("Prom <%h/%H %m/%M> %c~", pfile)

    def test_web_create_refusals(self) -> None:
        good_hash = mudpass.make_sha512_hash("Zwizref11")
        with LiveMud() as mud:
            # First create one valid character to test taken-name refusal
            ok = send_web_action(mud, "web_create", {
                "name": "Ztakenone",
                "pwdhash": good_hash,
                "race": "dwarf",
                "sex": "m",
                "class": "monk",
                "align": "g",
            })
            self.assertEqual(ok, {"ok": True})

            cases = [
                # Bad names
                ("too short", {"name": "Z", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                ("too long", {"name": "Zabcdefghijkl", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                ("digits", {"name": "Zbad1", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                ("adjacent caps", {"name": "ZABcd", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                ("only i/l", {"name": "Illi", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                # Reserved words
                ("reserved all", {"name": "all", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                ("reserved immortal", {"name": "immortal", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                ("reserved someone", {"name": "someone", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                # NPC name
                ("npc fido", {"name": "fido", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                # Taken name
                ("taken", {"name": "Ztakenone", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                # Race/class refusals
                ("elf monk", {"name": "Zelfmonk", "pwdhash": good_hash, "race": "elf", "sex": "m", "class": "monk", "align": "n"}),
                ("dwarf necro", {"name": "Zdwarfnecro", "pwdhash": good_hash, "race": "dwarf", "sex": "m", "class": "necromancer", "align": "n"}),
                ("saurian monk", {"name": "Zsaurmonk", "pwdhash": good_hash, "race": "saurian", "sex": "m", "class": "monk", "align": "n"}),
                ("hobbit necro", {"name": "Zhobnecro", "pwdhash": good_hash, "race": "hobbit", "sex": "m", "class": "necromancer", "align": "n"}),
                # Bad password hashes
                ("plaintext password", {"name": "Zbadhasha", "pwdhash": "plaintextpw", "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                ("wrong prefix", {"name": "Zbadhashb", "pwdhash": "$5$saltsaltsalt$" + "a" * 86, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                ("legacy .8 salt", {"name": "Zbadhashc", "pwdhash": "$6$.8abcdef123456$" + "a" * 86, "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                ("short digest", {"name": "Zbadhashd", "pwdhash": "$6$saltsalt$short", "race": "human", "sex": "m", "class": "warrior", "align": "n"}),
                # Invalid race / class / align
                ("bad race", {"name": "Zbadrace", "pwdhash": good_hash, "race": "dragon", "sex": "m", "class": "warrior", "align": "n"}),
                ("bad class", {"name": "Zbadclass", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "paladin", "align": "n"}),
                ("bad align", {"name": "Zbadalign", "pwdhash": good_hash, "race": "human", "sex": "m", "class": "warrior", "align": "x"}),
            ]
            for label, fields in cases:
                res = send_web_action(mud, "web_create", fields)
                self.assertFalse(res.get("ok"), f"{label}: expected failure, got {res}")
                self.assertTrue(res.get("error"), f"{label}: expected error message")

            # None of the refused names should have created a file
            for refused in ("Zelfmonk", "Zdwarfnecro", "Zbadhasha", "Zbadrace", "Fido"):
                self.assertFalse((mud.root / "player" / refused).exists(), refused)

            # 1-char salt SHA-512 crypt hash ($6$a$<86 chars>, 91 chars total) must be accepted
            short_salt_hash = "$6$a$" + "A" * 86
            ok_short_salt = send_web_action(mud, "web_create", {
                "name": "Zshortsalt",
                "pwdhash": short_salt_hash,
                "race": "human",
                "sex": "m",
                "class": "warrior",
                "align": "n",
            })
            self.assertEqual(ok_short_salt, {"ok": True})

            # Expired queue actions must be refused without mutating anything
            past = str(int(time.time()) - 60)
            exp_create = send_web_action(mud, "web_create", {
                "name": "Zexpiredch",
                "pwdhash": good_hash,
                "race": "human",
                "sex": "m",
                "class": "warrior",
                "align": "n",
                "expires": past,
            })
            self.assertFalse(exp_create.get("ok"))
            self.assertIn("expired", exp_create.get("error", "").lower())
            self.assertFalse((mud.root / "player" / "Zexpiredch").exists())

            exp_opts = send_web_action(mud, "web_options", {
                "name": "Ztakenone",
                "brief": "1",
                "expires": past,
            })
            self.assertFalse(exp_opts.get("ok"))
            self.assertIn("expired", exp_opts.get("error", "").lower())

            exp_prompt = send_web_action(mud, "web_prompt", {
                "name": "Ztakenone",
                "prompt": "<EXPIRED> ",
                "expires": past,
            })
            self.assertFalse(exp_prompt.get("ok"))
            self.assertIn("expired", exp_prompt.get("error", "").lower())

            exp_pwd = send_web_action(mud, "web_password", {
                "name": "Ztakenone",
                "pwdhash": mudpass.make_sha512_hash("Zneverapplied1"),
                "expires": past,
            })
            self.assertFalse(exp_pwd.get("ok"))
            self.assertIn("expired", exp_pwd.get("error", "").lower())

    def test_web_options_online_and_offline(self) -> None:
        pw = "Zweboptpw1"
        pw_hash = mudpass.make_sha512_hash(pw)
        with LiveMud() as mud:
            self.assertEqual(
                send_web_action(mud, "web_create", {
                    "name": "Zoptlive",
                    "pwdhash": pw_hash,
                    "race": "human",
                    "sex": "m",
                    "class": "warrior",
                    "align": "n",
                }),
                {"ok": True},
            )

            # Offline update
            self.assertEqual(
                send_web_action(mud, "web_options", {
                    "name": "Zoptlive",
                    "brief": "1",
                    "damagenumbers": "1",
                    "scroll": "40",
                    "actor": "testacct",
                }),
                {"ok": True},
            )
            p_off = (mud.root / "player" / "Zoptlive").read_text(encoding="latin-1")
            self.assertIn("Scro 38", p_off)

            # Online update while logged in
            with mud.connect() as c:
                login(c, "Zoptlive", pw)
                # Atomic refusal: valid option + invalid option must fail and leave online char untouched
                bad_online = send_web_action(mud, "web_options", {
                    "name": "Zoptlive",
                    "screenreader": "1",
                    "scroll": "5",
                    "actor": "testacct",
                })
                self.assertFalse(bad_online.get("ok"))
                c.buffer = ""
                c.send("save")
                c.expect("saving", timeout=10)
                p_mid = (mud.root / "player" / "Zoptlive").read_text(encoding="latin-1")
                self.assertNotIn("ScreenReader 1", p_mid)

                # Customize a color slot and turn color off, then verify color_defaults=1 resets both
                c.send("color regular blue")
                c.expect("regular", timeout=10)
                c.send("color off")
                c.expect("color", timeout=10)

                # Now send a valid online update
                self.assertEqual(
                    send_web_action(mud, "web_options", {
                        "name": "Zoptlive",
                        "screenreader": "1",
                        "combat": "brief",
                        "color_defaults": "1",
                        "actor": "testacct",
                    }),
                    {"ok": True},
                )
                c.expect("game options were updated", timeout=10)
                c.buffer = ""
                c.send("color")
                c.expect("ON", timeout=10)
                c.expect("bright_grey", timeout=10)
                # Verify another atomic refusal does NOT revert screenreader=1
                bad_online2 = send_web_action(mud, "web_options", {
                    "name": "Zoptlive",
                    "screenreader": "0",
                    "combat": "invalidmode",
                    "actor": "testacct",
                })
                self.assertFalse(bad_online2.get("ok"))
                c.send("quit")
                c.expect("good things", "reconsider", timeout=10)

            p_on = (mud.root / "player" / "Zoptlive").read_text(encoding="latin-1")
            self.assertIn("ScreenReader 1", p_on)
            self.assertIn("CombatVerb 1", p_on)

    def test_web_prompt_online_offline_and_renders(self) -> None:
        pw = "Zpromptpw1"
        pw_hash = mudpass.make_sha512_hash(pw)
        with LiveMud() as mud:
            self.assertEqual(
                send_web_action(mud, "web_create", {
                    "name": "Zpromptliv",
                    "pwdhash": pw_hash,
                    "race": "human",
                    "sex": "m",
                    "class": "warrior",
                    "align": "n",
                }),
                {"ok": True},
            )

            # Offline prompt update (tilde smashed, %c appended)
            self.assertEqual(
                send_web_action(mud, "web_prompt", {
                    "name": "Zpromptliv",
                    "prompt": "OFFLINE[%h/%H~] ",
                    "actor": "testacct",
                }),
                {"ok": True},
            )
            p_off = (mud.root / "player" / "Zpromptliv").read_text(encoding="latin-1")
            self.assertIn("Prom OFFLINE[%h/%H-] %c~", p_off)

            # Log in and verify rendered prompt shows substituted HP
            with mud.connect() as c:
                login(c, "Zpromptliv", pw)
                c.buffer = ""
                c.send("score")
                c.expect("offline[20/20-]", timeout=10)

                # Online prompt update while playing
                self.assertEqual(
                    send_web_action(mud, "web_prompt", {
                        "name": "Zpromptliv",
                        "prompt": "ONLINE<%h|%m|%v> ",
                        "actor": "testacct",
                    }),
                    {"ok": True},
                )
                c.expect("prompt was updated", timeout=10)
                c.buffer = ""
                c.send("time")
                c.expect("online<20|100|100>", timeout=10)

                # Reset to default (empty string)
                self.assertEqual(
                    send_web_action(mud, "web_prompt", {
                        "name": "Zpromptliv",
                        "prompt": "",
                        "actor": "testacct",
                    }),
                    {"ok": True},
                )
                c.expect("prompt was updated", timeout=10)
                c.send("quit")
                c.expect("good things", "reconsider", timeout=10)

            p_reset = (mud.root / "player" / "Zpromptliv").read_text(encoding="latin-1")
            self.assertIn("Prom ~", p_reset)

            # Over-length prompt refused (>160)
            bad = send_web_action(mud, "web_prompt", {
                "name": "Zpromptliv",
                "prompt": "a" * 161,
            })
            self.assertFalse(bad.get("ok"))

    def test_web_password_offline_and_refuses_online(self) -> None:
        old_pw = "Zoldpass11"
        new_pw = "Znewpass22"
        old_hash = mudpass.make_sha512_hash(old_pw)
        new_hash = mudpass.make_sha512_hash(new_pw)

        with LiveMud() as mud:
            self.assertEqual(
                send_web_action(mud, "web_create", {
                    "name": "Zpwdlive",
                    "pwdhash": old_hash,
                    "race": "human",
                    "sex": "m",
                    "class": "warrior",
                    "align": "n",
                }),
                {"ok": True},
            )

            # While character is online, web_password must refuse
            with mud.connect() as c:
                login(c, "Zpwdlive", old_pw)
                refused = send_web_action(mud, "web_password", {
                    "name": "Zpwdlive",
                    "pwdhash": new_hash,
                    "actor": "testacct",
                })
                self.assertFalse(refused.get("ok"))
                self.assertIn("online", refused.get("error", "").lower())
                c.send("quit")
                c.expect("good things", "reconsider", timeout=10)

            # Bad hash (plaintext) refused even offline
            bad_hash = send_web_action(mud, "web_password", {
                "name": "Zpwdlive",
                "pwdhash": "plaintextpw",
                "actor": "testacct",
            })
            self.assertFalse(bad_hash.get("ok"))

            # Offline reset succeeds
            ok = send_web_action(mud, "web_password", {
                "name": "Zpwdlive",
                "pwdhash": new_hash,
                "actor": "testacct",
            })
            self.assertEqual(ok, {"ok": True})

            # Server log records the reset without leaking any password or hash
            server_log = mud.server_output()
            self.assertIn("Web password reset for offline character Zpwdlive by account testacct.", server_log)
            self.assertNotIn(new_hash, server_log)
            self.assertNotIn(new_pw, server_log)

            # Old password no longer works
            with mud.connect() as c_old:
                c_old.expect("by what name", "name:")
                c_old.send("Zpwdlive")
                c_old.expect("password")
                c_old.send(old_pw)
                c_old.expect("wrong password", timeout=10)

            # New password logs in cleanly
            with mud.connect() as c_new:
                login(c_new, "Zpwdlive", new_pw)
                c_new.send("quit")
                c_new.expect("good things", "reconsider", timeout=10)


if __name__ == "__main__":
    unittest.main()
