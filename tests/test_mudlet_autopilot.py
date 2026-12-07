"""The Mudlet dungeon autopilot (tools/mudlet-autopilot; owner, Dec 6, 2026).

The brain is pure Lua, so it is tested two ways:

- always: tests/autopilot_spec.lua against made-up GMCP and text, which
  also loads the built package in a stubbed Mudlet, and the package is
  checked to be built from the current sources;
- with TOC_AUTOPILOT_LIVE=1 (slow, minutes): the same brain, through
  harness.lua, plays a synthetic mortal in a disposable world from the
  warden's hall into a run, clears floor 1 and takes the stair.
  TOC_AUTOPILOT_FLOORS=N asks for N floors (the whole run: the run's
  floor count, then DUNGEON LEAVE).
"""
from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from live_mud import (IAC, DO, SB, SE, TELOPT_GMCP, LiveMud, create_character,  # noqa: E402
                      login, patch_player_file, skip_reason)

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools" / "mudlet-autopilot"
LUA = shutil.which("lua") or shutil.which("lua5.4") or shutil.which("lua5.1")
LIVE = os.environ.get("TOC_AUTOPILOT_LIVE") == "1"
PW = "Zautopilot1"
HALL = 39800
SUPPORTS = ('["Char 1","Room 1","Room.Info 1","Comm 1","Comm.Channel 1",'
            '"Dungeon 1","Map 1"]')


def lua_literal(value) -> str:
    if value is None:
        return "nil"
    if value is True:
        return "true"
    if value is False:
        return "false"
    if isinstance(value, (int, float)):
        return repr(value)
    if isinstance(value, str):
        out = []
        for ch in value:
            code = ord(ch)
            if ch in '"\\':
                out.append("\\" + ch)
            elif 32 <= code < 127:
                out.append(ch)
            else:
                out.extend("\\%d" % b for b in ch.encode("utf-8"))
        return '"' + "".join(out) + '"'
    if isinstance(value, list):
        return "{" + ",".join(lua_literal(v) for v in value) + "}"
    if isinstance(value, dict):
        return "{" + ",".join("[%s]=%s" % (lua_literal(str(k)), lua_literal(v))
                              for k, v in value.items()) + "}"
    return "nil"


def gmcp_send(client, package: str, payload: str = "") -> None:
    body = (package + (" " + payload if payload else "")).encode("latin-1")
    client.send_raw(bytes([IAC, SB, TELOPT_GMCP]) + body + bytes([IAC, SE]))


class Pilot:
    """harness.lua on pipes, fed from a live client."""

    def __init__(self, client):
        self.client = client
        self.proc = subprocess.Popen([LUA, str(TOOL / "harness.lua")], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, text=True, encoding="utf-8")
        self.raw_at = 0             # all the GMCP since connect, as Mudlet holds it
        self.text_at = len(client.transcript)
        self.partial = ""
        self.logs: list[str] = []
        self.sent: list[str] = []
        self.gmcp: list[tuple[str, dict]] = []

    def close(self) -> None:
        if self.proc.poll() is None:
            self.proc.stdin.close()
            self.proc.wait(timeout=10)
        self.proc.stdout.close()

    def feed(self, expr: str) -> None:
        self.proc.stdin.write(expr.replace("\n", " ") + "\n")
        self.proc.stdin.flush()
        while True:
            out = self.proc.stdout.readline()
            if not out:
                raise RuntimeError("harness.lua exited")
            out = out.rstrip("\n")
            if out == "OK":
                return
            if out.startswith("SEND "):
                self.sent.append(out[5:])
                self.client.send(out[5:])
            elif out.startswith("LOG "):
                self.logs.append(out[4:])

    def pump(self) -> None:
        self.client.drain(0.15)
        raw = self.client.raw
        marker = bytes([IAC, SB, TELOPT_GMCP])
        while True:
            i = raw.find(marker, self.raw_at)
            if i == -1:
                break
            end = raw.find(bytes([IAC, SE]), i + 3)
            if end == -1:
                break
            self.raw_at = end + 2
            package, _, payload = raw[i + 3:end].decode("utf-8", "replace").partition(" ")
            try:
                data = json.loads(payload) if payload else {}
            except ValueError:
                continue
            self.gmcp.append((package, data))
            self.feed('ev("gmcp", %s, %s)' % (lua_literal(package), lua_literal(data)))
        text = self.client.transcript[self.text_at:]
        self.text_at = len(self.client.transcript)
        lines = (self.partial + text).replace("\r", "").split("\n")
        self.partial = lines.pop()
        for line in lines:
            self.feed('ev("line", %s)' % lua_literal(line.strip()))
        self.feed('ev("tick", %r)' % time.monotonic())


@unittest.skipIf(LUA is None, "no lua interpreter")
class BrainTests(unittest.TestCase):
    def test_the_spec_passes(self) -> None:
        run = subprocess.run([LUA, str(ROOT / "tests" / "autopilot_spec.lua")],
                             capture_output=True, text=True, timeout=60)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn(", 0 failures", run.stdout)

    def test_the_package_is_built_from_the_sources(self) -> None:
        run = subprocess.run([sys.executable, str(TOOL / "build.py"), "--check"],
                             capture_output=True, text=True, timeout=60)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


LIVE_SKIP = skip_reason() or (None if LIVE else "TOC_AUTOPILOT_LIVE=1 runs the live autopilot")


@unittest.skipIf(LUA is None or LIVE_SKIP is not None, LIVE_SKIP or "no lua")
class LiveRunTests(unittest.TestCase):
    def test_a_run_on_its_own(self) -> None:
        self.run_pilot({}, [], "kill foe")

    def test_a_mage_casts(self) -> None:
        # Cla 0 is the mage (const.c class_table); the spells a mage of 15
        # would have learned, since the character was made a warrior.
        spells = ["magic missile", "chill touch", "burning hands",
                  "shocking grasp", "armor", "cure light"]
        self.run_pilot({"Cla": 0}, spells, "cast 'shocking grasp' foe")

    def run_pilot(self, extra: dict, spells: list, expect: str) -> None:
        floors = int(os.environ.get("TOC_AUTOPILOT_FLOORS", "1"))
        limit = float(os.environ.get("TOC_AUTOPILOT_MINUTES", "20")) * 60
        mort_fields = {"Levl": 15, "Room": HALL,
                       "HMV": "3000 3000 500 500 500 500",
                       "HMVP": "3000 500 500",
                       # a bare new character only scratches
                       # dungeon enemies: give it a fighter's reach
                       "Hit": 40, "Dam": 40,
                       "Attr": "25 25 25 25 25"}
        mort_fields.update(extra)
        with LiveMud(extra_env={"TOC_DUNGEON_ANY_ADDRESS": "1"}) as mud:
            for name, fields in (("Zapstaff", {"Levl": 70, "Room": HALL}),
                                 ("Zapmort", mort_fields)):
                with mud.connect(timeout=120) as c:
                    create_character(c, name, PW)
                    c.send("quit")
                    self.assertTrue(c.wait_closed())
                patch_player_file(mud, name, **fields)
            if spells:
                path = mud.player_dir / "Zapmort"
                text = path.read_text(encoding="latin-1")
                learned = "".join("Sk 90 '%s'\n" % sp for sp in spells)
                head, sep, tail = text.partition("\nEnd\n")
                self.assertTrue(sep, "the player section's End")
                path.write_text(head + "\n" + learned.rstrip("\n") + sep + tail,
                                encoding="latin-1")
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as mort:
                mort.send_raw(bytes([IAC, DO, TELOPT_GMCP]))
                gmcp_send(mort, "Core.Hello", '{"client":"Mudlet","version":"4.19.1"}')
                gmcp_send(mort, "Core.Supports.Set", SUPPORTS)
                login(staff, "Zapstaff", PW)
                login(mort, "Zapmort", PW)
                staff.must("dungeon on", "OPEN")
                pilot = Pilot(mort)
                try:
                    pilot.feed('ev("set", "step_delay", 0.3)')
                    pilot.feed('ev("cmd", "start")')
                    deadline = time.monotonic() + limit
                    done = False
                    while time.monotonic() < deadline and not done:
                        pilot.pump()
                        reached = [d.get("floor") for p, d in pilot.gmcp if p == "Dungeon.Map"]
                        if floors >= 99:
                            done = any("run done" in m for m in pilot.logs)
                        else:
                            done = bool(reached) and max(reached) > floors
                        if any(m.startswith("off") for m in pilot.logs):
                            break
                    tail = "\n".join(pilot.logs[-40:])
                    sys.stderr.write("\n--- autopilot log ---\n" + "\n".join(pilot.logs) + "\n")
                    self.assertTrue(done, f"did not get past floor {floors}:\n{tail}\n"
                                    + mort.transcript[-3000:])
                    self.assertIn(expect, pilot.sent)
                finally:
                    pilot.close()
                    keep = os.environ.get("TOC_AUTOPILOT_TRANSCRIPT")
                    if keep:
                        Path(keep).write_text(mort.transcript + "\n--- sent ---\n"
                                              + "\n".join(pilot.sent) + "\n--- server ---\n"
                                              + mud.server_output()[-20000:], encoding="utf-8")


if __name__ == "__main__":
    unittest.main()
