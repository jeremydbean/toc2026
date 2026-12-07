"""Live tests for the loopback TLS backend listener and PROXY v1 handling.

Covers every case from .github/SECURITY.md ("Planned: A TLS Player Port For
Mudlet's Secure Box"):
  - off by default (no second listener, no MSSP TLS key)
  - valid TCP4, TCP6, IPv4-mapped IPv6, and loopback health-probe headers
  - SOCKETS and DNS LIST showing (tls), (web), (direct), with wizinvis hiding
  - fragmented byte-by-byte header, coalesced name line, and coalesced GMCP
    Core.Supports + Char.Login.Credentials (Char.Login.Default after header)
  - every malformed/missing/oversized/UNKNOWN/lowercase/duplicate header case
    plus rate-limited refusal logging and header deadline timeout
  - TOC_TLS_PEERS allowlist refusal
  - connection guard strikes & pause on TLS vs bridge exemption
  - numeric IPv4/IPv6 bans and PTR hostname ban after async DNS resolution
  - login lockouts shared across TLS, 9000, and bridge
  - shared-address wizinfo notices at staff_notice_level
  - TOC_MSSP_TLS_PORT valid and invalid values

Synthetic Z-named characters and RFC 5737 / RFC 3849 documentation addresses
only, in disposable worlds.
"""
from __future__ import annotations

import json
import re
import socket
import sys
import time
import unittest
from contextlib import ExitStack
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from live_mud import (  # noqa: E402
    DO,
    IAC,
    SB,
    SE,
    TELOPT_GMCP,
    TELOPT_MSSP,
    LiveMud,
    MudClient,
    create_character,
    free_port,
    login,
    parse_mssp,
    patch_player_file,
    skip_reason,
)

SKIP = skip_reason()
PW = "Ztlspass1"
TEMPLE = 4207


def gmcp_frame(package: str, payload: str = "") -> bytes:
    body = (package + (" " + payload if payload else "")).encode("latin-1")
    return bytes([IAC, SB, TELOPT_GMCP]) + body + bytes([IAC, SE])


def gmcp_messages(client: MudClient) -> list[tuple[str, str]]:
    out = []
    for raw in client.subnegotiations(TELOPT_GMCP):
        text = raw.decode("latin-1")
        pkg, _, payload = text.partition(" ")
        out.append((pkg, payload))
    return out


def wait_gmcp(client: MudClient, package: str, timeout: float = 20.0) -> str:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        found = [p for p in gmcp_messages(client) if p[0] == package]
        if found:
            return found[0][1]
        client.drain(0.25)
    raise AssertionError(f"no {package}; saw {[p[0] for p in gmcp_messages(client)]}")


def ask_mssp(port: int, prefix: bytes = b"") -> dict[str, str]:
    with MudClient(port, timeout=30) as c:
        if prefix:
            c.send_raw(prefix)
        c.expect("by what name", "name:", timeout=15)
        c.send_raw(bytes([IAC, DO, TELOPT_MSSP]))
        deadline = time.monotonic() + 10.0
        while time.monotonic() < deadline:
            subs = c.subnegotiations(TELOPT_MSSP)
            if subs:
                return parse_mssp(subs[0])
            c.drain(0.2)
    raise AssertionError("no MSSP response received")


def make_char(mud: LiveMud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        if not c.wait_closed(30):
            raise AssertionError(f"{name} did not quit")
    if fields:
        patch_player_file(mud, name, **fields)


def tls_open(tls_port: int, header: str, timeout: float = 60.0) -> MudClient:
    c = MudClient(tls_port, timeout=timeout)
    c.send_raw((header + "\r\n").encode("ascii"))
    return c


def raw_tls_probe(tls_port: int, payload: bytes, wait_secs: float = 5.0) -> tuple[bool, bytes]:
    """Send raw bytes to the TLS backend and return (closed_by_peer, bytes_received)."""
    received = bytearray()
    with socket.create_connection(("127.0.0.1", tls_port), timeout=10) as s:
        s.settimeout(0.5)
        if payload:
            s.sendall(payload)
        deadline = time.monotonic() + wait_secs
        while time.monotonic() < deadline:
            try:
                chunk = s.recv(4096)
                if not chunk:
                    return True, bytes(received)
                received.extend(chunk)
            except socket.timeout:
                continue
            except ConnectionResetError:
                return True, bytes(received)
    return False, bytes(received)


@unittest.skipIf(SKIP is not None, SKIP or "")
class TlsBackendDefaultAndMsspTests(unittest.TestCase):
    def test_off_by_default_and_mssp_tls_port(self) -> None:
        # 1. Default: no TLS backend, no MSSP TLS key.
        with LiveMud() as mud:
            self.assertNotIn("TLS backend listener", mud.server_output())
            mssp = ask_mssp(mud.port)
            self.assertIn("PLAYERS", mssp)
            self.assertNotIn("TLS", mssp)

        # 2. Invalid TOC_MSSP_TLS_PORT values are ignored.
        for bad in ("0", "70000", "abc", "09443"):
            with LiveMud(extra_env={"TOC_MSSP_TLS_PORT": bad}) as mud:
                mssp = ask_mssp(mud.port)
                self.assertNotIn("TLS", mssp, f"invalid {bad!r} should not be advertised")

        # 3. Valid TOC_MSSP_TLS_PORT advertises TLS=<port>.
        with LiveMud(extra_env={"TOC_MSSP_TLS_PORT": "9443"}) as mud:
            mssp = ask_mssp(mud.port)
            self.assertEqual(mssp.get("TLS"), "9443")


@unittest.skipIf(SKIP is not None, SKIP or "")
class TlsBackendHeaderAndLoginTests(unittest.TestCase):
    def test_valid_headers_coalesced_fragmented_gmcp_and_listings(self) -> None:
        tls_port = free_port()
        env = {
            "TOC_TLS_BACKEND_PORT": str(tls_port),
            "TOC_TLS_PEERS": "127.0.0.1",
            "TOC_TLS_HEADER_SECS": "5",
        }
        with LiveMud(extra_env=env) as mud, ExitStack() as stack:
            make_char(mud, "Ztlsstaff", Levl=70, Room=TEMPLE)
            make_char(mud, "Killuminati", Levl=72, Room=TEMPLE)
            make_char(mud, "Ztlsfour", Room=TEMPLE)
            make_char(mud, "Ztlssix", Room=TEMPLE)
            make_char(mud, "Ztlsmap", Room=TEMPLE)
            make_char(mud, "Ztlsfrag", Room=TEMPLE)
            make_char(mud, "Ztlscoal", Room=TEMPLE)
            make_char(mud, "Ztlsgmcp", Room=TEMPLE)
            make_char(mud, "Ztlsweb", Room=TEMPLE)

            # Direct staff viewer on public port
            staff = stack.enter_context(mud.connect(timeout=120))
            login(staff, "Ztlsstaff", PW)
            staff.sync("scroll 0")

            # Web bridge viewer on public port (PROXY header -> web)
            web = stack.enter_context(mud.connect(timeout=120))
            web.expect("by what name", "name:")
            web.send(f"PROXY TCP4 198.51.100.20 127.0.0.1 50001 {mud.port}")
            login(web, "Ztlsweb", PW)

            # 1. Valid TCP4 on TLS backend + shared address test later
            c4 = stack.enter_context(
                tls_open(tls_port, "PROXY TCP4 203.0.113.11 198.51.100.1 51001 9443")
            )
            login(c4, "Ztlsfour", PW)

            # 2. Valid TCP6 on TLS backend
            c6 = stack.enter_context(
                tls_open(tls_port, "PROXY TCP6 2001:0db8::42 2001:db8::1 51002 9443")
            )
            login(c6, "Ztlssix", PW)

            # 3. IPv4-mapped IPv6 under TCP6 canonicalizes to IPv4 + triggers same-host notice with Ztlsfour
            mark = len(staff.transcript)
            cm = stack.enter_context(
                tls_open(tls_port, "PROXY TCP6 ::ffff:203.0.113.11 ::ffff:198.51.100.1 51003 9443")
            )
            login(cm, "Ztlsmap", PW)
            notice = staff.heard(mark)
            self.assertIn("shares an address", notice.lower())
            self.assertIn("Ztlsmap", notice)

            # 4. Wizinvis creator over TLS must be hidden whole from level-70 implementor
            creator = stack.enter_context(
                tls_open(tls_port, "PROXY TCP4 203.0.113.12 198.51.100.1 51004 9443")
            )
            login(creator, "Killuminati", PW)
            creator.sync("wizinvis 72")

            # Check SOCKETS and DNS LIST show (tls), (web), (direct), and hide Killuminati
            socks_out = staff.must("sockets", "[")
            dns_out = staff.must("dns list", "Connected descriptors")
            for listing in (socks_out, dns_out):
                self.assertIn("Ztlsfour", listing)
                self.assertIn("(tls)", listing)
                self.assertIn("(web)", listing)
                self.assertIn("(direct)", listing)
                self.assertNotIn("Killuminati", listing)
            self.assertIn("203.0.113.11 (tls)", dns_out)
            self.assertIn("2001:db8::42 (tls)", dns_out)

            # Server log shows claimed addresses with (tls), never 127.0.0.1 for these players
            log = mud.server_output()
            self.assertIn("Sock.sinaddr:  203.0.113.11 (tls)", log)
            self.assertIn("Sock.sinaddr:  2001:db8::42 (tls)", log)

            # 5. Fragmented byte-by-byte header under the deadline
            frag = stack.enter_context(MudClient(tls_port, timeout=60))
            for b in b"PROXY TCP4 203.0.113.13 198.51.100.1 51005 9443\r\n":
                frag.send_raw(bytes([b]))
                time.sleep(0.01)
            login(frag, "Ztlsfrag", PW)
            frag.send("quit")
            self.assertTrue(frag.wait_closed(20))

            # 6. Coalesced header + name line in one write
            coal = stack.enter_context(MudClient(tls_port, timeout=60))
            coal.send_raw(b"PROXY TCP4 203.0.113.14 198.51.100.1 51006 9443\r\nZtlscoal\r\n")
            coal.expect("password:", timeout=20)
            coal.send(PW)
            coal.expect("type motd", "welcome to the times of chaos", "reconnecting", timeout=20)
            if "welcome to the times of chaos" not in coal.transcript.lower():
                coal.send("")
                coal.expect("welcome to the times of chaos", "reconnecting", timeout=20)
            coal.send("quit")
            self.assertTrue(coal.wait_closed(20))

            # 7. Coalesced header + GMCP Core.Supports + Char.Login.Credentials in ONE write
            gmcp_c = stack.enter_context(MudClient(tls_port, timeout=60))
            bundle = (
                b"PROXY TCP4 203.0.113.15 198.51.100.1 51007 9443\r\n"
                + bytes([IAC, DO, TELOPT_GMCP])
                + gmcp_frame("Core.Hello", '{"client":"Mudlet","version":"4.19.1"}')
                + gmcp_frame("Core.Supports.Set", '["Char 1","Char.Login 1"]')
                + gmcp_frame("Char.Login.Credentials", f'{{"account":"Ztlsgmcp","password":"{PW}"}}')
            )
            gmcp_c.send_raw(bundle)
            default_offer = wait_gmcp(gmcp_c, "Char.Login.Default")
            self.assertIn("password-credentials", default_offer)
            login_res = json.loads(wait_gmcp(gmcp_c, "Char.Login.Result"))
            self.assertEqual(login_res, {"success": True})
            gmcp_c.expect("motd", timeout=20)
            gmcp_c.send("")
            gmcp_c.sync("time")
            gmcp_c.send("quit")
            self.assertTrue(gmcp_c.wait_closed(20))

            # 8. Loopback source header accepted for health checks (answers MSSP)
            mssp = ask_mssp(tls_port, prefix=b"PROXY TCP4 127.0.0.1 127.0.0.1 51008 9443\r\n")
            self.assertIn("PLAYERS", mssp)

            # 9. Duplicate PROXY line after valid header is treated as an ordinary (refused) name
            dup = stack.enter_context(
                tls_open(tls_port, "PROXY TCP4 203.0.113.16 198.51.100.1 51009 9443")
            )
            dup.expect("by what name", "name:", timeout=15)
            dup.send("PROXY TCP4 198.51.100.99 198.51.100.1 51010 9443")
            dup.expect("illegal name", "try another", timeout=15)
            self.assertNotIn("198.51.100.99", mud.server_output())

    def test_bad_headers_deadline_and_peer_allowlist(self) -> None:
        tls_port = free_port()
        # First check default TOC_TLS_PEERS (127.0.0.2): connecting from 127.0.0.1 is refused!
        with LiveMud(extra_env={"TOC_TLS_BACKEND_PORT": str(tls_port)}) as mud:
            closed, data = raw_tls_probe(
                tls_port,
                b"PROXY TCP4 203.0.113.5 198.51.100.1 50000 9443\r\n",
                wait_secs=3.0,
            )
            self.assertTrue(closed, "unauthorized peer 127.0.0.1 must be closed")
            self.assertEqual(data, b"", "unauthorized peer must receive zero game output")
            self.assertIn("peer not in TOC_TLS_PEERS", mud.server_output())

        # Now allow 127.0.0.1 with short 1s header deadline and test every bad header case
        tls_port2 = free_port()
        env = {
            "TOC_TLS_BACKEND_PORT": str(tls_port2),
            "TOC_TLS_PEERS": "127.0.0.1",
            "TOC_TLS_HEADER_SECS": "1",
        }
        with LiveMud(extra_env=env) as mud:
            bad_cases = [
                ("missing", b"Zvictim\r\n"),
                ("UNKNOWN", b"PROXY UNKNOWN\r\n"),
                ("lowercase", b"proxy tcp4 203.0.113.1 198.51.100.1 1000 9443\r\n"),
                ("bad family", b"PROXY TCP5 203.0.113.1 198.51.100.1 1000 9443\r\n"),
                ("wrong family v4", b"PROXY TCP4 ::1 198.51.100.1 1000 9443\r\n"),
                ("wrong family v6", b"PROXY TCP6 203.0.113.1 ::1 1000 9443\r\n"),
                ("bad ip", b"PROXY TCP4 not-an-ip 198.51.100.1 1000 9443\r\n"),
                ("bad port 0", b"PROXY TCP4 203.0.113.1 198.51.100.1 0 9443\r\n"),
                ("bad port 65536", b"PROXY TCP4 203.0.113.1 198.51.100.1 65536 9443\r\n"),
                ("bad port alpha", b"PROXY TCP4 203.0.113.1 198.51.100.1 abc 9443\r\n"),
                ("extra field", b"PROXY TCP4 203.0.113.1 198.51.100.1 1000 9443 extra\r\n"),
                ("missing field", b"PROXY TCP4 203.0.113.1 198.51.100.1 1000\r\n"),
                ("bare LF", b"PROXY TCP4 203.0.113.1 198.51.100.1 1000 9443\n"),
                ("over 107 bytes", b"PROXY TCP4 " + b"A" * 105 + b"\r\n"),
                ("non-ASCII", b"\xff\xfb\xc9PROXY TCP4 203.0.113.1 198.51.100.1 1000 9443\r\n"),
            ]
            for label, payload in bad_cases:
                closed, data = raw_tls_probe(tls_port2, payload, wait_secs=3.0)
                self.assertTrue(closed, f"{label}: must close")
                self.assertEqual(data, b"", f"{label}: must never send greeting or prompt")

            # Deadline: silent connection and incomplete header both close within ~3s
            for label, payload in (("silent timeout", b""), ("partial timeout", b"PROXY TCP4 ")):
                closed, data = raw_tls_probe(tls_port2, payload, wait_secs=4.0)
                self.assertTrue(closed, f"{label}: must time out and close")
                self.assertEqual(data, b"", f"{label}: must send no bytes")

            # Rate-limited refusal log: all 17 rejections from 127.0.0.1 within 60s -> 1 line!
            refusals = [
                ln for ln in mud.server_output().splitlines()
                if "TLS backend: refused 127.0.0.1:" in ln
            ]
            self.assertEqual(len(refusals), 1, f"expected 1 rate-limited log line, got {refusals}")


@unittest.skipIf(SKIP is not None, SKIP or "")
class TlsBackendSecurityEnforcementTests(unittest.TestCase):
    def test_guard_strikes_on_tls_versus_bridge_exemption(self) -> None:
        tls_port = free_port()
        env = {
            "TOC_TLS_BACKEND_PORT": str(tls_port),
            "TOC_TLS_PEERS": "127.0.0.1",
            "TOC_GUARD_STRIKES": "3",
            "TOC_GUARD_LOOPBACK": "1",
        }
        with LiveMud(extra_env=env) as mud:
            tls_addr = "203.0.113.81"
            bridge_addr = "203.0.113.82"

            # 3 silent disconnects over TLS -> paused on 4th
            for i in range(3):
                with tls_open(tls_port, f"PROXY TCP4 {tls_addr} 198.51.100.1 {52000 + i} 9443") as c:
                    c.expect("by what name", "name:", timeout=15)

            with tls_open(tls_port, f"PROXY TCP4 {tls_addr} 198.51.100.1 52010 9443") as blocked:
                self.assertTrue(blocked.wait_closed(15), "paused TLS address must be refused")
                self.assertNotIn("by what name", blocked.transcript.lower())

            # Same 4 silent disconnects through bridge (9000 + PROXY) -> still NOT paused
            for i in range(4):
                with mud.connect(timeout=30) as b:
                    b.expect("by what name", "name:", timeout=15)
                    b.send(f"PROXY TCP4 {bridge_addr} 127.0.0.1 {52100 + i} {mud.port}")
                    b.expect("Name:", timeout=15)

    def test_numeric_and_ptr_bans_on_tls(self) -> None:
        tls_port = free_port()
        env = {
            "TOC_TLS_BACKEND_PORT": str(tls_port),
            "TOC_TLS_PEERS": "127.0.0.1",
            "TOC_DNS_LOOPBACK": "1",
            "TOC_DNS_DELAY_MS": "800",
        }
        with LiveMud(extra_env=env) as mud:
            make_char(mud, "Ztlsbanv")
            mud._stop()
            (mud.root / "area" / "ban.txt").write_text(
                "203.0.113.91~\n"
                "2001:0DB8:0000:0000:0000:0000:0000:0091~\n"
                "localhost~\n",
                encoding="latin-1",
            )
            mud._launch()

            # Numeric IPv4 ban matches TLS claimed address
            with tls_open(tls_port, "PROXY TCP4 203.0.113.91 198.51.100.1 53001 9443") as c4:
                c4.expect("by what name", "name:", timeout=15)
                c4.send("Ztlsbanv")
                c4.expect("access denied", timeout=15)

            # Expanded IPv6 ban matches compressed TCP6 header on TLS
            with tls_open(tls_port, "PROXY TCP6 2001:db8::91 2001:db8::1 53002 9443") as c6:
                c6.expect("by what name", "name:", timeout=15)
                c6.send("Ztlsbanv")
                c6.expect("access denied", timeout=15)

            # PTR hostname ban on loopback source triggers once async DNS resolves
            # (only if the host resolves 127.0.0.1 to a name containing "localhost")
            try:
                host = socket.gethostbyaddr("127.0.0.1")[0].lower()
            except OSError:
                host = ""
            if "localhost" in host:
                with tls_open(tls_port, "PROXY TCP4 127.0.0.1 127.0.0.1 53003 9443") as ptr:
                    ptr.expect("by what name", "name:", timeout=15)
                    ptr.expect("access denied", timeout=15)
                    self.assertTrue(ptr.wait_closed(15))

    def test_lockout_on_tls_shared_with_public_and_bridge(self) -> None:
        tls_port = free_port()
        env = {
            "TOC_TLS_BACKEND_PORT": str(tls_port),
            "TOC_TLS_PEERS": "127.0.0.1",
            "TOC_THROTTLE_LOOPBACK": "1",
        }
        with LiveMud(extra_env=env) as mud:
            make_char(mud, "Ztlslock")
            claimed = "203.0.113.95"

            # 5 wrong passwords over TLS lock the claimed address
            for attempt in range(5):
                with tls_open(tls_port, f"PROXY TCP4 {claimed} 198.51.100.1 {54000 + attempt} 9443") as c:
                    c.expect("by what name", "name:", timeout=15)
                    c.send("Ztlslock")
                    c.expect("password:", timeout=15)
                    c.send("WrongPass99")
                    c.expect("wrong password", "too many", "try again", timeout=15)

            # Locked on TLS
            with tls_open(tls_port, f"PROXY TCP4 {claimed} 198.51.100.1 54010 9443") as c_tls:
                c_tls.expect("too many", "try again", timeout=15)
                self.assertTrue(c_tls.wait_closed(15))

            # Same lockout refuses the claimed address on the bridge (port 9000) too
            with mud.connect(timeout=30) as c_bridge:
                c_bridge.expect("by what name", "name:", timeout=15)
                c_bridge.send(f"PROXY TCP4 {claimed} 127.0.0.1 54011 {mud.port}")
                c_bridge.expect("too many", "try again", timeout=15)
                self.assertTrue(c_bridge.wait_closed(15))


if __name__ == "__main__":
    unittest.main()
