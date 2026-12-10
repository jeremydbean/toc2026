from __future__ import annotations

import argparse
import asyncio
import codecs
import hashlib
import hmac
import ipaddress
import json
import os
import re
import secrets
import shutil
import socket
import statistics
import subprocess
import threading
import time
from collections import deque
from contextlib import asynccontextmanager
from pathlib import Path
from stat import S_ISREG
from typing import Optional, Dict, Any, Tuple
from urllib.parse import urlparse

from fastapi import Depends, FastAPI, Header, HTTPException, Query, Request, Response, WebSocket, WebSocketDisconnect
from starlette.datastructures import Address
from starlette.requests import HTTPConnection
from fastapi.responses import FileResponse, JSONResponse, PlainTextResponse
from fastapi.staticfiles import StaticFiles
from starlette.middleware.gzip import GZipMiddleware
from pydantic import BaseModel

# Shared-secret authentication for operational endpoints. An unset token
# disables those endpoints instead of exposing immortal commands anonymously.
_WEB_ADMIN_TOKEN: str = os.environ.get("WEB_ADMIN_TOKEN", "")
_WEB_ADMIN_BIND: str = os.environ.get("WEB_ADMIN_BIND", "127.0.0.1").strip().lower()
_LOCAL_ADMIN_UNLOCK_REQUESTED: bool = (
    os.environ.get("WEB_ADMIN_LOCAL_UNLOCK", "0").strip().lower()
    in {"1", "true", "yes", "on"}
)
# toc-ops-summary's redacted verdict (deploy/windows-vm/toc-ops-summary).
OPS_SUMMARY_PATH: Path = Path(os.getenv("WEB_ADMIN_OPS_SUMMARY", "/var/lib/toc/ops-summary.json"))
HOST_STATUS_ENABLED: bool = (
    os.environ.get("WEB_ADMIN_HOST_STATUS", "0").strip().lower()
    in {"1", "true", "yes", "on"}
)
LOCAL_ADMIN_COOKIE = "toc_admin_session"
LOOPBACK_HOSTS = {"127.0.0.1", "localhost", "::1"}

# Behind a reverse proxy (deploy/windows-vm/Caddyfile, 2026-11-12) every
# request arrives from 127.0.0.1, so the player's address and the scheme
# they used come from the proxy's X-Forwarded-For and X-Forwarded-Proto --
# believed only when the connection itself comes from an address listed
# here, and only when WEB_ADMIN_PROXY_HEADERS (--proxy-headers) is on. Off
# by default, so a dashboard nobody stands in front of cannot be told a
# false address by anybody who writes the header.
#
# uvicorn has its own copy of this, on by default and trusting loopback;
# main() turns it off so this one, which runs under the test client too
# and keeps the true peer, is the only one (see socket_peer).
FORWARDING_HEADERS = (
    "x-forwarded-for", "x-forwarded-proto", "x-forwarded-host",
    "x-real-ip", "forwarded",
)
PEER_SCOPE_KEY = "toc.peer"


def _env_flag(name: str, default: str = "0") -> bool:
    return os.environ.get(name, default).strip().lower() in {"1", "true", "yes", "on"}


def parse_forwarded_allow(value: str) -> tuple:
    """The proxies whose forwarding headers are believed, as networks.

    Addresses or CIDR blocks, comma separated. A wildcard is refused: it
    would let anybody who reaches the port name their own address.
    """
    networks = []
    for item in (value or "").split(","):
        item = item.strip()
        if not item:
            continue
        if item == "*":
            raise ValueError("forwarded-allow-ips may not be '*': name the proxy's address")
        networks.append(ipaddress.ip_network(item, strict=False))
    if not networks:
        raise ValueError("forwarded-allow-ips names no address")
    return tuple(networks)


_PROXY_HEADERS: bool = _env_flag("WEB_ADMIN_PROXY_HEADERS")
_FORWARDED_ALLOW: tuple = parse_forwarded_allow(
    os.environ.get("WEB_ADMIN_FORWARDED_ALLOW_IPS", "127.0.0.1")
)


def configure_proxy_headers(enabled: bool, allow: str = "127.0.0.1") -> None:
    """Turn proxy mode on or off; raises ValueError for a bad allow list."""
    global _PROXY_HEADERS, _FORWARDED_ALLOW
    networks = parse_forwarded_allow(allow)
    _PROXY_HEADERS = bool(enabled)
    _FORWARDED_ALLOW = networks


def proxy_headers_enabled() -> bool:
    return _PROXY_HEADERS


def _address_in(host: str, networks: tuple) -> bool:
    try:
        address = ipaddress.ip_address(host)
    except ValueError:
        return False
    return any(address in network for network in networks)


def _forwarded_client(raw_headers) -> Optional[str]:
    """The client X-Forwarded-For names, read from the nearest hop back.

    Each trusted proxy appends the address it saw, so the last entry not a
    trusted proxy's is the client; with every entry trusted, the first.
    Anything unparseable in the chain and no address is believed.
    """
    values = [
        value.decode("latin-1")
        for name, value in raw_headers
        if name.lower() == b"x-forwarded-for"
    ]
    if not values:
        return None
    entries = [entry.strip() for entry in ",".join(values).split(",")]
    if not entries or any(not entry for entry in entries):
        return None
    try:
        addresses = [ipaddress.ip_address(entry) for entry in entries]
    except ValueError:
        return None
    for address in reversed(addresses):
        if not any(address in network for network in _FORWARDED_ALLOW):
            return address.compressed
    return addresses[0].compressed


def _forwarded_scheme(raw_headers, kind: str) -> Optional[str]:
    values = [
        value.decode("latin-1")
        for name, value in raw_headers
        if name.lower() == b"x-forwarded-proto"
    ]
    if not values:
        return None
    proto = values[-1].split(",")[-1].strip().lower()
    if proto not in {"http", "https"}:
        return None
    if kind == "websocket":
        return "wss" if proto == "https" else "ws"
    return proto


class ForwardedPeerMiddleware:
    """Record the true peer, then believe a trusted proxy's headers.

    The peer is kept in the scope under PEER_SCOPE_KEY before anything is
    rewritten, because the security decisions (the local unlock) are about
    the connection, never about what a header claims. Then, in proxy mode
    and only for a connection from a listed proxy, `client` becomes the
    address the proxy saw (port 0: the proxy does not say) and `scheme` the
    one the browser used, so request.client, websocket.client, request.url
    and the bridge's PROXY line all name the player.
    """

    def __init__(self, app) -> None:
        self.app = app

    async def __call__(self, scope, receive, send) -> None:
        kind = scope.get("type")
        if kind in ("http", "websocket"):
            peer = scope.get("client")
            scope[PEER_SCOPE_KEY] = tuple(peer) if peer else None
            if _PROXY_HEADERS and peer and _address_in(str(peer[0]), _FORWARDED_ALLOW):
                raw_headers = scope.get("headers") or []
                client = _forwarded_client(raw_headers)
                if client:
                    scope["client"] = (client, 0)
                scheme = _forwarded_scheme(raw_headers, kind)
                if scheme:
                    scope["scheme"] = scheme
        await self.app(scope, receive, send)


def socket_peer(connection: HTTPConnection) -> Optional[Address]:
    """The far end of the TCP connection itself, whatever a header said.

    ForwardedPeerMiddleware records it before rewriting `client`. Without
    that record (the middleware did not run) `client` was never rewritten
    by this module, so it is still the peer.
    """
    scope = connection.scope
    if PEER_SCOPE_KEY in scope:
        peer = scope[PEER_SCOPE_KEY]
        return Address(*peer) if peer else None
    return connection.client


def forwarded_request(connection: HTTPConnection) -> bool:
    """Did this request come through something that forwards for others?"""
    return any(name in connection.headers for name in FORWARDING_HEADERS)


def set_bind_address(host: str) -> None:
    """Record the address actually bound, so the unlock gate can see it.

    The gate used to read WEB_ADMIN_BIND while uvicorn bound whatever --host
    said. Nothing reconciled the two, so a service started with --host 0.0.0.0
    and no WEB_ADMIN_BIND -- which is exactly how the production unit runs --
    still looked loopback-bound to the gate.
    """
    global _WEB_ADMIN_BIND
    _WEB_ADMIN_BIND = (host or "").strip().lower()


def bound_to_loopback() -> bool:
    return _WEB_ADMIN_BIND in LOOPBACK_HOSTS


def local_admin_unlock_enabled() -> bool:
    """The local unlock is possible at all: asked for, loopback, no proxy.

    Behind a reverse proxy on the same machine every request arrives from
    loopback, so the unlock would hand an admin session to the whole
    internet. Proxy mode therefore turns it off whatever
    WEB_ADMIN_LOCAL_UNLOCK says (2026-11-12).
    """
    return (
        _LOCAL_ADMIN_UNLOCK_REQUESTED
        and bound_to_loopback()
        and not _PROXY_HEADERS
    )


def loopback_peer(client: Optional[Address]) -> bool:
    """Is the far end of this connection actually on the loopback interface?

    The peer address is the only part of a request the caller cannot choose.
    """
    if client is None or not client.host:
        return False
    try:
        return ipaddress.ip_address(client.host).is_loopback
    except ValueError:
        return False


def local_admin_session_value() -> str:
    if not _WEB_ADMIN_TOKEN:
        return ""
    return hmac.new(
        _WEB_ADMIN_TOKEN.encode("utf-8"),
        b"toc-local-admin-session-v1",
        hashlib.sha256,
    ).hexdigest()


def local_admin_request_allowed(request: Request) -> bool:
    """Loopback unlock, decided by the connection rather than by the request.

    This used to trust the Host header, which any client sets to anything it
    likes: `Host: 127.0.0.1` from the far side of the internet was enough to
    be issued an admin session cookie. Gate on the peer address instead.
    """
    return bool(_WEB_ADMIN_TOKEN) and local_admin_connection_allowed(request)


def local_admin_connection_allowed(connection: HTTPConnection) -> bool:
    """The unlock's test for an HTTP request or a WebSocket alike.

    The peer is the TCP peer (socket_peer), never request.client, which
    proxy mode rewrites to whatever the proxy forwarded; and a connection
    carrying any forwarding header came through a proxy, so it is refused
    even if proxy mode is off -- a proxy in front that nobody told this
    process about is still a proxy.
    """
    return (
        local_admin_unlock_enabled()
        and not forwarded_request(connection)
        and loopback_peer(socket_peer(connection))
    )


def local_admin_websocket_authenticated(websocket: WebSocket) -> bool:
    if not local_admin_connection_allowed(websocket):
        return False
    supplied = websocket.cookies.get(LOCAL_ADMIN_COOKIE, "")
    expected = local_admin_session_value()
    return bool(supplied and expected and secrets.compare_digest(supplied, expected))


SAFE_METHODS = frozenset({"GET", "HEAD", "OPTIONS"})


def same_origin_request(request: Request) -> bool:
    """Whether a browser sent this request from the dashboard's own pages.

    A cookie rides along with any request the browser makes, a cross-site
    form's included, and SameSite treats every localhost port as one site;
    so a state-changing request authenticated by the local session cookie
    must also say where it came from (roadmap A3, 2026-11-09). Fetch
    Metadata first, then Origin; a request that says neither is refused.
    The X-Admin-Token header is never sent by a browser on its own, so a
    request carrying it is not asked.
    """
    site = request.headers.get("sec-fetch-site", "").strip().lower()
    if site:
        return site in {"same-origin", "none"}
    origin = request.headers.get("origin", "").strip().rstrip("/")
    host = request.headers.get("host", "").strip()
    return bool(origin and host) and origin == f"{request.url.scheme}://{host}"


# What each part of the dashboard needs, as the game ranks staff (owner,
# Dec 6, 2026: "if you are logging in as an immortal you should be able to
# see and do commands from the web that you'd be able to do in game"). Each
# mirrors the command in src/interp.c that does the same in game; tests/
# test_web_staff_ranks.py holds them to it. A website account's rank is its
# highest current linked character's (accounts.staff_rank_from_save); the
# shared token and the loopback unlock count as the creator.
RANK_IMMORTAL = 60     # IM: any immortal
RANK_ANNOUNCE = 64     # announce, echo (L6)
RANK_PLAYER_FILE = 69  # pstat (L1)
RANK_BACKUP = 69       # backup (L1)
RANK_LASTLOG = 63      # lastlog (L7): logins, with addresses
RANK_CREATOR = 72      # shutdown, reboot, log, snoop, ban, wizlock (CR)
STAFF_PERMISSIONS: Dict[str, int] = {
    "dashboard": RANK_IMMORTAL,      # status, players online, areas, dungeons
    "command": RANK_IMMORTAL,        # runs as your character, at its rank
    "wizinfo": RANK_IMMORTAL,        # wizinfo (60), to your rank or below
    "events": RANK_IMMORTAL,         # WIZINFO up to your rank
    "moderate": RANK_IMMORTAL,       # the board and Help & Bugs tickets
    "announce": RANK_ANNOUNCE,
    "logins": RANK_LASTLOG,
    "player_files": RANK_PLAYER_FILE,
    "backup": RANK_BACKUP,
    "server_log": RANK_CREATOR,      # the raw game log: addresses and all
    "shutdown": RANK_CREATOR,
    "host": RANK_CREATOR,            # the host's own maintenance actions
    "accounts": RANK_CREATOR,        # website accounts
}


def staff_permissions(rank: int) -> Dict[str, bool]:
    return {name: rank >= need for name, need in STAFF_PERMISSIONS.items()}


async def staff_rank(request: Request, x_admin_token: str = "") -> int:
    """The rank this request acts at: the creator's for the shared token or
    the loopback unlock, a signed-in account's own staff rank, else 0. A
    browser's change from the page must come from the page itself."""
    unsafe = request.method.upper() not in SAFE_METHODS
    if _WEB_ADMIN_TOKEN and x_admin_token and secrets.compare_digest(x_admin_token, _WEB_ADMIN_TOKEN):
        return RANK_CREATOR
    if local_admin_request_allowed(request):
        supplied = request.cookies.get(LOCAL_ADMIN_COOKIE, "")
        expected = local_admin_session_value()
        if supplied and expected and secrets.compare_digest(supplied, expected):
            if unsafe and not same_origin_request(request):
                raise HTTPException(status_code=403, detail="Cross-site request refused")
            return RANK_CREATOR
    user = await asyncio.to_thread(get_authenticated_user, request)
    rank = int(user.get("staff_rank") or 0) if user else 0
    if rank and unsafe and not same_origin_request(request):
        raise HTTPException(status_code=403, detail="Cross-site request refused")
    return rank


def require_rank(need: int):
    """A dependency that refuses a request below `need`, and gives the
    route the rank it acts at."""
    async def check(request: Request, x_admin_token: str = Header(default="")) -> int:
        rank = await staff_rank(request, x_admin_token)
        if rank < need:
            if rank:
                raise HTTPException(status_code=403,
                                    detail=f"That needs staff rank {need}; yours is {rank}.")
            raise HTTPException(status_code=403, detail="Forbidden")
        return rank
    return check


async def verify_token(request: Request, x_admin_token: str = Header(default="")) -> None:
    """Any immortal: the shared token, the loopback unlock, or a website
    account whose linked character is one."""
    await require_rank(RANK_IMMORTAL)(request, x_admin_token)


try:
    from webadmin.area_health import build_area_health
    from webadmin.area_parser import AreaParser, APPLY_LOCATIONS
    from webadmin.area_parser import parse_flag_value, flag_bit, format_area_name
    from webadmin.area_parser import decode_applies, decode_flags, ITEM_FLAGS, ITEM_FLAGS2, WEAR_FLAGS, ITEM_TYPES, interpret_values, interpret_mob_values, SECTOR_TYPES
    from webadmin.area_parser import ACT_FLAGS, OFF_FLAGS, IMM_FLAGS, RES_FLAGS, VULN_FLAGS, FORM_FLAGS, PART_FLAGS, AFFECTED_FLAGS, ROOM_FLAGS
    from webadmin import oracle
    from webadmin import hyrule_oracle
    from webadmin import help_index
    from webadmin import balance
    from webadmin import gear_drops
    from webadmin import changes_index
    from webadmin import hunting
    from webadmin import host_actions
    from webadmin import ops_status
    from webadmin import area_layout
    from webadmin import newplayer_notify
    from webadmin import accounts
    from webadmin import accounts_api
    from webadmin import mailer
    from webadmin import mudpass
    from webadmin import portal_api
    from webadmin import char_api
except ImportError:
    from area_health import build_area_health
    from area_parser import AreaParser, APPLY_LOCATIONS
    from area_parser import parse_flag_value, flag_bit, format_area_name
    from area_parser import decode_applies, decode_flags, ITEM_FLAGS, ITEM_FLAGS2, WEAR_FLAGS, ITEM_TYPES, interpret_values, interpret_mob_values, SECTOR_TYPES
    from area_parser import ACT_FLAGS, OFF_FLAGS, IMM_FLAGS, RES_FLAGS, VULN_FLAGS, FORM_FLAGS, PART_FLAGS, AFFECTED_FLAGS, ROOM_FLAGS
    import oracle
    import hyrule_oracle
    import help_index
    import balance
    import gear_drops
    import changes_index
    import hunting
    import host_actions
    import ops_status
    import area_layout
    import newplayer_notify
    import accounts
    import accounts_api
    import mailer
    import mudpass
    import portal_api
    import char_api

# Default paths
QUEUE_PATH: Path = Path(os.getenv("QUEUE_PATH", "area/webadmin.queue"))
DEFAULT_LOG: Path = Path(os.getenv("LOG_FILE", "log/toc.log"))
EVENT_LOG: Path = Path(os.getenv("EVENT_LOG_FILE", "log/webadmin-events.tsv"))
AREA_PATH: Path = Path(os.getenv("AREA_PATH", "area"))
BACKUP_PATH: Path = Path(os.getenv("BACKUP_PATH", "backups"))
PLAYER_PATH: Path = Path(os.getenv("PLAYER_PATH", "player"))
# The game appends one row per login, and since this release one per logout
# too. It writes it as ../log/logins.tsv from the area directory.
LOGIN_JOURNAL: Path = Path(os.getenv("LOGIN_JOURNAL", "log/logins.tsv"))
# The game appends every line that reaches a shared channel here, in
# the same tab-separated shape. Tells are deliberately absent: they
# live per-character in memory and never reach this file.
CHANNEL_JOURNAL: Path = Path(
    os.getenv("CHANNEL_JOURNAL", "log/channels.tsv")
)
# What players' kills paid (src/playlog.c): the leveling guide, the Oracle
# and the Gear Finder read it through balance.py. main() puts it beside
# --log-file unless PROGRESS_LOG says otherwise.
PROGRESS_LOG: Path = Path(os.getenv("PROGRESS_LOG", "log/progress.tsv"))
STATIC_PATH = Path(__file__).resolve().parent / "static"
REPOSITORY_ROOT = Path(
    os.getenv("TOC_REPOSITORY_ROOT", str(Path(__file__).resolve().parents[1]))
).resolve()
# What is live: toc-deploy writes it beside the game's log (log/deployed-
# commit). main() points it beside --log-file unless
# TOC_DEPLOYED_COMMIT_FILE says otherwise.
DEPLOYED_COMMIT_FILE = Path(
    os.getenv("TOC_DEPLOYED_COMMIT_FILE",
              str(REPOSITORY_ROOT / "log" / "deployed-commit"))
)

def _units_from_env(name: str, default: tuple) -> tuple:
    """Unit names for this host, or the live host's if unset.

    The names belong in the environment, beside the rest of the host's
    configuration (deploy/toc-restore writes them to /etc/toc/web.env);
    the defaults are the units deploy/windows-vm/ installs.
    """
    raw = os.environ.get(name, "").strip()
    if not raw:
        return default
    return tuple(u.strip() for u in raw.replace(",", " ").split() if u.strip())


HOST_SERVICE_UNITS = _units_from_env("TOC_HOST_SERVICE_UNITS", (
    "toc-game.service",
    "toc-web.service",
    "toc-state-sync.service",
    "toc-state-sync-check.service",
    "toc-game-recovery.service",
    "toc-auto-deploy.service",
))
HOST_TIMER_UNITS = _units_from_env("TOC_HOST_TIMER_UNITS", (
    "toc-state-sync.timer",
    "toc-state-sync-check.timer",
    "toc-game-recovery.timer",
    "toc-auto-deploy.timer",
))
HOST_JOURNAL_UNITS = _units_from_env("TOC_HOST_JOURNAL_UNITS", (
    "toc-game.service",
    "toc-web.service",
    "toc-state-sync.service",
    "toc-game-recovery.service",
    "toc-auto-deploy.service",
))
HOST_COMMANDS = {"git", "journalctl", "systemctl"}
HOST_COMMAND_OUTPUT_LIMIT = 1024 * 1024
HOST_RESOURCE_SAMPLE_MIN_INTERVAL = 0.2
_HOST_RESOURCE_LOCK = threading.Lock()
_HOST_RESOURCE_SAMPLE: Optional[Dict[str, float]] = None
_HOST_RESOURCE_RATES: Dict[str, Optional[float]] = {
    "cpu_percent": None,
    "receive_bytes_per_second": None,
    "transmit_bytes_per_second": None,
}

MUD_HOST = os.getenv("MUD_HOST", "127.0.0.1")
MUD_PORT = int(os.getenv("MUD_PORT", 9000))

# What the dashboard *shows* as the game endpoint. MUD_HOST is where this
# service dials, which is loopback because both run on the same box -- so
# displaying it told a reader nothing they could connect to. The game's
# name is the default because it follows the host's address instead of
# going stale the next time it moves.
MUD_PUBLIC_HOST = os.getenv("MUD_PUBLIC_HOST", "timesofchaos.com")
MUD_PUBLIC_PORT = int(os.getenv("MUD_PUBLIC_PORT", MUD_PORT))

# Resolved form of MUD_PUBLIC_HOST, so the dashboard shows the address
# rather than a name somebody then has to look up. Cached because config is
# polled and the answer changes a few times a year at most.
_PUBLIC_IP_CACHE: tuple[float, str] = (0.0, "")
_PUBLIC_IP_TTL = 300.0
# Held while resolving, so requests arriving on a cold cache wait for the
# one lookup in flight instead of each starting their own.
_PUBLIC_IP_LOCK = threading.Lock()


def public_game_host() -> str:
    """The game's address as a player would dial it.

    Resolving the configured name keeps this current through a DDNS update,
    which a hard-coded address would not. A name that will not resolve is
    returned unchanged -- still more use than loopback, and the same path a
    literal IP in MUD_PUBLIC_HOST takes.

    A cold cache blocks on the resolver, so async callers must run this in
    a thread (asyncio.to_thread), never on the event loop.
    """
    global _PUBLIC_IP_CACHE

    host = MUD_PUBLIC_HOST
    if not host:
        return MUD_HOST

    cached_at, cached = _PUBLIC_IP_CACHE
    if cached and time.monotonic() - cached_at < _PUBLIC_IP_TTL:
        return cached

    with _PUBLIC_IP_LOCK:
        # Another thread may have resolved it while this one waited.
        cached_at, cached = _PUBLIC_IP_CACHE
        now = time.monotonic()
        if cached and now - cached_at < _PUBLIC_IP_TTL:
            return cached

        resolved = host
        try:
            resolved = socket.gethostbyname(host)
        except OSError:
            pass

        _PUBLIC_IP_CACHE = (time.monotonic(), resolved)
        return resolved
WEB_ADMIN_PORT = int(os.getenv("WEB_ADMIN_PORT", 9001))
QUEUE_LINE_MAX_BYTES = 4094
COMMAND_MAX_LENGTH = 255
TELNET_IAC = 255
TELNET_WILL = 251
TELNET_WONT = 252
TELNET_DO = 253
TELNET_DONT = 254
TELNET_SUPPORTED_SERVER_OPTIONS = {1, 3}  # ECHO and SUPPRESS-GO-AHEAD
MAX_GAME_FRAME_BYTES = 8192
MAX_EVENT_HISTORY = 1000
WEB_ALLOWED_ORIGINS = {
    origin.strip().rstrip("/").lower()
    for origin in os.getenv("WEB_ALLOWED_ORIGINS", "").split(",")
    if origin.strip()
}

try:
    import fcntl as _fcntl
except ImportError:  # Windows development; the game server runs on POSIX.
    _fcntl = None

# QueueWriter for inter-process communication with the MUD server
class QueueWriter:
    def __init__(self, queue_path: Path) -> None:
        self.queue_path = queue_path
        self.queue_path.parent.mkdir(parents=True, exist_ok=True)
        self.queue_path.touch(exist_ok=True)
        self._thread_lock = threading.Lock()

    def append(self, line: str) -> None:
        if "\n" in line or "\r" in line or "\0" in line:
            raise ValueError("Queue actions must fit on one line")
        if len(line.encode("utf-8")) > QUEUE_LINE_MAX_BYTES:
            raise ValueError("Queue action is too long")

        with self._thread_lock:
            with self.queue_path.open("a", encoding="utf-8") as queue_file:
                if _fcntl is not None:
                    _fcntl.lockf(queue_file.fileno(), _fcntl.LOCK_EX)
                try:
                    queue_file.write(line + "\n")
                    queue_file.flush()
                finally:
                    if _fcntl is not None:
                        _fcntl.lockf(queue_file.fileno(), _fcntl.LOCK_UN)


queue_writer: Optional[QueueWriter] = None


def require_queue_writer() -> QueueWriter:
    if queue_writer is None:
        raise HTTPException(status_code=503, detail="Queue writer is not ready")
    return queue_writer


# How often the Oracle poller drains the game's question spool. The feed is
# tiny and rate-limited, so a couple of seconds is ample.
ORACLE_POLL_SECONDS = float(os.getenv("ORACLE_POLL_SECONDS", "2.0"))

# Question words that make a best-in-slot lookup worth the tokens. Current
# gear is always supplied (it is small); BiS only when the question is clearly
# about gear.
_ORACLE_GEAR_HINTS = (
    "gear", "upgrade", "item", "weapon", "armor", "armour", "wield", "wear",
    "equip", "slot", "best", "bis", "ring", "amulet", "neck", "shield",
    "sword", "mace", "dagger", "boots", "helm", "cloak", "drop", "where",
    "better", "worn", "wearing",
)

# A "where is it / who has it" question is worth a live lookup in the running
# game; these mark one. The stopwords carry no item meaning.
_ORACLE_LIVE_TRIGGERS = (
    "who has", "who carries", "who is carrying", "who's carrying",
    "who is wearing", "who's wearing", "who is holding", "who is wielding",
    "who owns", "who got", "where is", "where's", "where are", "what room",
    "what area", "located", "find the", "find a",
)
_ORACLE_STOPWORDS = frozenset((
    "the a an of is are was were right now currently who whos has have carries "
    "carrying wearing wielding holding owns got where wheres what which room "
    "area located find in on at does do anyone someone today still it there any "
    "my me i can get to you know tell please oracle s").split())
_ORACLE_DIR_HINTS = (
    "how do i get", "how to get", "how can i get", "directions", "direction to",
    "route", "walk to", "path to", "way to", "get to", "how far",
)
_ORACLE_LEVEL_HINTS = (
    "leveling", "levelling", "level up", "exp ", "experience", " xp", "grind",
    "what mobs", "which mobs", "mobs to", "where should i level",
    "best place to level", "kill for",
)
# Questions about the asker's own current state, which must never be answered
# from the cache.
_ORACLE_PERSONAL_HINTS = (
    "my gear", "my eq", "my equipment", "i'm wearing", "im wearing",
    "i am wearing", "i have", "my current", "what i have", "upgrade",
    "online", "who's on", "whos on", "right now", "currently",
    "missing", "can i learn", "should i learn", "haven't learned",
    "have not learned", "my skills", "my spells", "abilities",
)


def _copper_words(copper) -> str:
    """A sum as the game writes one: 1p 4g, 52g 3s, 7c."""
    try:
        n = max(0, int(round(float(copper))))
    except (TypeError, ValueError):
        return "0c"
    parts = []
    for unit, letter in ((1_000_000, "p"), (10_000, "g"), (100, "s"), (1, "c")):
        if n >= unit:
            parts.append("%d%s" % (n // unit, letter))
            n %= unit
    return " ".join(parts[:2]) if parts else "0c"


def _oracle_live_keyword(question: str) -> str:
    """The item or mob a "where is / who has" question is about, as up to four
    content words for the game's own keyword match -- or "" if the question is
    not that kind. Deterministic: the model never chooses what is looked up."""
    ql = (question or "").lower()
    hit = None
    for trigger in _ORACLE_LIVE_TRIGGERS:
        i = ql.find(trigger)
        if i != -1 and (hit is None or i < hit[0]):
            hit = (i, trigger)
    if hit is None:
        return ""
    tail = ql[hit[0] + len(hit[1]):]
    words = [w for w in re.findall(r"[a-z]{2,20}", tail) if w not in _ORACLE_STOPWORDS]
    return " ".join(_oracle_correct(words[:4], "any"))


# "Is Augustus wearing the sword of justice?", "what is the cityguard
# wielding?", "does the dragon have a ring?" -- a question about what one
# particular someone has on. The subject is looked up as a mobile (players
# are found by name separately), the item as an object. Matched by shape,
# so "what should I be wearing at 20?" is not mistaken for one.
_ORACLE_WEAR_VERBS = r"(?:wearing|wielding|carrying|holding|using|equipped with)"
_ORACLE_WEAR_PATTERNS = (
    re.compile(r"\b(?:is|was)\s+(?P<subj>[a-z' ]{2,40}?)\s+(?:still\s+)?"
               + _ORACLE_WEAR_VERBS + r"\b(?P<item>.*)"),
    re.compile(r"\bwhat(?:\s+is|'s|s)\s+(?P<subj>[a-z' ]{2,40}?)\s+"
               + _ORACLE_WEAR_VERBS + r"\b(?P<item>)"),
    re.compile(r"\bwhat\s+(?:does|do)\s+(?P<subj>[a-z' ]{2,40}?)\s+"
               r"(?:wear|wield|carry|hold|use|have)\b(?P<item>)"),
    re.compile(r"\bdoes\s+(?P<subj>[a-z' ]{2,40}?)\s+"
               r"(?:have|wear|wield|carry|hold)\b(?P<item>.*)"),
)
# Pronouns and the like: "is it wearing", "what are you wearing".
_ORACLE_NOT_A_SUBJECT = frozenset("i me my you your he she they them it this that "
                                  "someone anyone somebody anybody he's she's".split())


def _oracle_wear_question(question: str) -> Tuple[str, str]:
    """(subject words, item words) for a "what is X wearing" question, or
    ("", "") when it is not one."""
    ql = " ".join((question or "").lower().replace("?", " ").split())
    for pat in _ORACLE_WEAR_PATTERNS:
        m = pat.search(ql)
        if not m:
            continue
        subj = [w for w in re.findall(r"[a-z]{2,20}", m.group("subj"))
                if w not in _ORACLE_STOPWORDS and w not in _ORACLE_NOT_A_SUBJECT]
        if not subj:
            continue
        item = [w for w in re.findall(r"[a-z]{2,20}", m.group("item") or "")
                if w not in _ORACLE_STOPWORDS]
        return " ".join(subj[:3]), " ".join(item[:4])
    return "", ""


# Keyword vocabularies from the world, for correcting a misspelt name before
# the game's exact keyword match sees it: the first live question anybody
# asked her was about "agustus", and Augustus is spelt with a u.
_ORACLE_VOCAB: Dict[str, Any] = {"parser": None}


def _oracle_vocab(kind: str) -> list:
    if _ORACLE_VOCAB.get("parser") is not parser:
        def words(table) -> list:
            out = set()
            for rec in (table or {}).values():
                out.update(re.findall(r"[a-z]{3,20}",
                                      str(getattr(rec, "keywords", "")).lower()))
            return sorted(out)
        objs = words(getattr(parser, "objects", {}))
        mobs = words(getattr(parser, "mobiles", None) or getattr(parser, "mobs", {}))
        _ORACLE_VOCAB.update({"parser": parser, "obj": objs, "mob": mobs,
                              "any": sorted(set(objs) | set(mobs))})
    return _ORACLE_VOCAB.get(kind) or []


def _oracle_correct(words, kind: str) -> list:
    """Each word as it is, if the world knows it; otherwise the closest word
    the world does know, if one is close enough; otherwise as it is."""
    import difflib

    vocab = _oracle_vocab(kind)
    if not vocab:
        return list(words)
    known = set(vocab)
    out = []
    for w in words:
        if w in known or len(w) < 4:
            out.append(w)
            continue
        near = difflib.get_close_matches(w, vocab, n=1, cutoff=0.8)
        out.append(near[0] if near else w)
    return out


# "Where does the X drop?" -- answered from the area files: which mobiles
# load it, which rooms it lies in, which containers hold it.
_ORACLE_DROP_HINTS = (
    "drop", "dropped", "where can i get", "where can i find", "where do i get",
    "where do i find", "how do i get", "how can i get", "how to get", "obtain",
    "loot", "comes from", "come from", "where does", "who has a", "farm",
)
_ORACLE_DROP_FILLER = frozenset(
    "drop drops dropped get find obtain loot comes come from does can how "
    "where who farm best good one some".split())


def _oracle_drop_lines(question: str, objs: dict, mobs: dict, rooms: dict) -> list:
    """Where an item named in the question comes from, from the world data.
    Only items whose keywords contain every word asked about are reported --
    a near miss is a guess, and she should not guess where loot is."""
    ql = (question or "").lower()
    if not any(h in ql for h in _ORACLE_DROP_HINTS) or "get to" in ql:
        return []
    words = [w for w in re.findall(r"[a-z]{3,20}", ql)
             if w not in _ORACLE_STOPWORDS and w not in _ORACLE_DROP_FILLER]
    words = _oracle_correct(words[:4], "obj")
    if not words:
        return []

    matches = []
    for vnum, obj in objs.items():
        kw = set(re.findall(r"[a-z]+", str(getattr(obj, "keywords", "")).lower()))
        if all(w in kw for w in words):
            matches.append(obj)
    if not matches or len(matches) > 12:
        return []   # nothing, or so many that the question was not specific

    in_rooms: Dict[int, list] = {}
    for rv, room in rooms.items():
        for ov in getattr(room, "objects", []) or []:
            in_rooms.setdefault(ov, []).append(room)
    # What a death makes, which no reset shows (gear_drops): every source,
    # a holiday's out of season too, marked with its dates.
    try:
        from types import SimpleNamespace
        made = gear_drops.dynamic_sources(
            SimpleNamespace(objects=objs, mobiles=mobs, rooms=rooms), _gear_today())
    except Exception:
        made = {}

    def sources(obj) -> list:
        out = []
        for mv in (getattr(obj, "carried_by", None) or [])[:3]:
            mob = mobs.get(mv)
            if mob is not None:
                out.append("carried by %s (lvl %s) in %s" % (
                    getattr(mob, "short_desc", "?"), getattr(mob, "level", "?"),
                    getattr(mob, "area_name", "?")))
        for room in in_rooms.get(getattr(obj, "vnum", None), [])[:2]:
            out.append("lies in %s in %s" % (getattr(room, "name", "?"),
                                              getattr(room, "area_name", "?")))
        for cv in (getattr(obj, "contained_by", None) or [])[:2]:
            box = objs.get(cv)
            if box is not None:
                out.append("inside %s in %s" % (getattr(box, "short_desc", "?"),
                                                getattr(box, "area_name", "?")))
        for made_by in made.get(getattr(obj, "vnum", None), [])[:4]:
            out.append(gear_drops.describe(made_by))
        return out

    matches.sort(key=lambda o: (-len(sources(o)), getattr(o, "vnum", 0)))
    lines = []
    for obj in matches[:3]:
        src = sources(obj)
        lines.append("Where %s (lvl %s) comes from, per the area files and the "
                     "game's drop tables -- %s." % (
            getattr(obj, "short_desc", "?"), getattr(obj, "level", "?"),
            "; ".join(src) if src else "nothing in the world loads it"))
    return lines


# HELP entries that answer the question, so she can quote the game's own
# help on a spell, skill or command instead of guessing at it.
_ORACLE_HELP_SKIP = frozenset(
    "help level levels class classes race races game player players time "
    "what where when how who which mud times chaos".split())


_ORACLE_HELP_INDEX: Dict[str, Any] = {"entries": None, "records": []}


def _oracle_help_records(entries: list) -> list:
    """Each help entry as a searchable record, rebuilt when the list changes."""
    if _ORACLE_HELP_INDEX["entries"] is not entries:
        records = []
        for entry in entries:
            body = re.sub(r"\{(?:[0-9A-Fa-f]{2}|.)", "", entry.get("body", ""))
            # A help entry's keywords say what it is about far more surely
            # than a passing mention in a long body: AQUEST names "gamble"
            # four times and is not where anybody goes to gamble.
            rec = oracle.term_counts(body, " ".join(entry.get("keywords", [])),
                                     title_weight=6)
            rec["entry"] = entry
            records.append(rec)
        _ORACLE_HELP_INDEX.update({"entries": entries, "records": records})
    return _ORACLE_HELP_INDEX["records"]


def _oracle_help_lines(question: str, entries: list, limit: int = 2,
                       search: bool = True) -> list:
    """The help entries that answer the question. A keyword named outright
    ("sanctuary") wins; otherwise the bodies are searched, so "where can I
    store my loot?" still finds STASH, which it never names. `search` False
    keeps only the topics named outright: for a gear question the body
    search finds combat skills whose text mentions weapons -- "the next
    best weapon" brought HELP BASH and HELP TRIP -- and the gear finder has
    the answer anyway."""
    ql = " " + " ".join(re.findall(r"[a-z0-9']+", (question or "").lower())) + " "
    picked: list = []
    named = []
    for entry in entries:
        best = 0
        for kw in entry.get("keywords", []):
            k = " ".join(re.findall(r"[a-z0-9']+", kw.lower()))
            if len(k) < 4 or k in _ORACLE_STOPWORDS or k in _ORACLE_HELP_SKIP:
                continue
            if (" " + k + " ") in ql:
                best = max(best, len(k))
        if best:
            named.append((best, len(entry.get("body", "")), entry))
    named.sort(key=lambda s: (-s[0], s[1]))
    # A topic named outright comes first; the search fills what is left, since
    # the topic named is not always the one that answers ("what was said on
    # gossip while I was offline" names GOSSIP and wants HISTORY).
    picked = [e for _b, _l, e in named[:limit]]
    for _s, rec in (oracle.rank(question, _oracle_help_records(entries))
                    if search else []):
        if len(picked) >= limit:
            break
        if rec["entry"] not in picked:
            picked.append(rec["entry"])
    lines = []
    for entry in picked:
        body = re.sub(r"\{(?:[0-9A-Fa-f]{2}|.)", "", entry.get("body", ""))
        body = " ".join(body.split())[:1500]
        lines.append("HELP %s -- %s" % (entry.get("title", "?").upper(), body))
    return lines


# Words that name a piece of gear outright, unlike the looser hints above
# ("where", "best", "drop") that ask for the gear finder's help but also
# begin questions about anything else.
_ORACLE_GEAR_NOUNS = ("gear", "upgrade", "armor", "armour", "equip", "slot", "bis",
                      "ring", "amulet", "shield", "boots", "helm", "cloak", "wield",
                      "weapon", "sword", "axe", "mace", "dagger", "whip", "spear",
                      "flail", "polearm", "staff", "blade")


def _oracle_names_gear(ql: str) -> bool:
    return any(w in ql for w in _ORACLE_GEAR_NOUNS)


_ORACLE_TOP_HINTS = ("most powerful", "strongest", "best weapon", "deadliest",
                     "top weapon", "highest damage", "most damage", "best sword",
                     "best axe", "best mace", "best dagger")
_ORACLE_WEAPON_WORDS = ("weapon", "sword", "axe", "mace", "dagger", "whip",
                        "spear", "flail", "polearm", "staff", "blade")
_ORACLE_WORLD_HINTS = ("in the game", "in the world", "overall", "anywhere",
                       "in existence", "of all", "ever", "there is", "on the mud")
# The highest level a mortal reaches (the fifth remort's life).
_ORACLE_MORTAL_CAP = 59

# A slot named in a question, by the words players use for it, mapped to the
# gear finder's slot names. Asked "upgrades for my arm slot" on 2026-10-13 she
# answered "compare upgrades arms" with the answer in her context already: a
# list of eighteen slots buries the one asked about, as it did for weapons.
_ORACLE_SLOT_WORDS = {
    "arm": ("Arms",), "arms": ("Arms",), "sleeves": ("Arms",),
    "head": ("Head",), "helm": ("Head",), "helmet": ("Head",), "hat": ("Head",),
    "leg": ("Legs",), "legs": ("Legs",), "leggings": ("Legs",), "pants": ("Legs",),
    "feet": ("Feet",), "boots": ("Feet",), "boot": ("Feet",), "shoes": ("Feet",),
    "hands": ("Hands",), "gloves": ("Hands",), "gauntlets": ("Hands",),
    "body": ("Body",), "chest": ("Body",), "breastplate": ("Body",),
    "shield": ("Shield",), "cloak": ("About Body",), "cape": ("About Body",),
    "waist": ("Waist",), "belt": ("Waist",),
    "wrist": ("Left Wrist", "Right Wrist"), "wrists": ("Left Wrist", "Right Wrist"),
    "bracer": ("Left Wrist", "Right Wrist"), "bracers": ("Left Wrist", "Right Wrist"),
    "bracelet": ("Left Wrist", "Right Wrist"),
    "ring": ("Left Finger", "Right Finger"), "rings": ("Left Finger", "Right Finger"),
    "finger": ("Left Finger", "Right Finger"),
    "neck": ("Neck (1st)", "Neck (2nd)"), "amulet": ("Neck (1st)", "Neck (2nd)"),
    "necklace": ("Neck (1st)", "Neck (2nd)"),
    "light": ("Light",), "lantern": ("Light",), "torch": ("Light",),
    "held": ("Held",),
}


def _oracle_slots_named(ql: str) -> List[str]:
    """The gear finder's slots a question names, in the order named."""
    out: List[str] = []
    for word in re.findall(r"[a-z]+", ql):
        for slot in _ORACLE_SLOT_WORDS.get(word, ()):
            if slot not in out:
                out.append(slot)
    return out


# "I died while afk. Where did I last die, and is my equipment still there?"
# (2026-10-23): she answered that she could not see it, and the corpse
# registry had it all along.
_ORACLE_CORPSE_HINTS = ("corpse", "died", "death", "killed",
                        "my body", "my stuff", "my eq", "my gear", "my equipment")


def _corpse_live_dir() -> Path:
    """The game's corpse registry: ../corpse/live beside player/."""
    return PLAYER_PATH.parent / "corpse" / "live"


def _oracle_corpse_lines(player: str, rooms: Dict[int, Any]) -> List[str]:
    """The asker's own corpses lying in the world now, from the registry the
    game writes (src/corpses.c): where, since when, and how much is in each.
    Only the asker's own -- never anybody else's."""
    live = _corpse_live_dir()
    try:
        files = sorted(live.glob("*.corpse"))
    except OSError:
        return []
    if not live.is_dir():
        return []
    found = []
    for path in files:
        name = path.name
        if name.endswith((".ending.corpse", ".stale.corpse")):
            continue
        head: Dict[str, str] = {}
        try:
            with path.open(encoding="latin-1") as fh:
                for line in fh:
                    key, _, value = line.strip().partition(" ")
                    if key.startswith("#O"):
                        break
                    head[key] = value.strip()
                    if key == "Objects":
                        break
        except OSError:
            continue
        if head.get("Owner", "").casefold() != (player or "").casefold():
            continue
        try:
            vnum = int(head.get("Room", "0"))
            died = int(head.get("Died", "0"))
            count = int(head.get("Objects", "0"))
        except ValueError:
            continue
        found.append((died, vnum, count))
    if not found:
        return ["The supplicant has no corpse lying anywhere in the world now: "
                "any corpse of theirs has been looted, has rotted or was "
                "returned to them."]
    lines = []
    routes: List[Dict[str, Any]] = []
    try:
        routes = load_directions().get("routes") or []
    except Exception:
        routes = []
    for died, vnum, count in sorted(found, reverse=True)[:3]:
        room = rooms.get(vnum)
        where = getattr(room, "name", None) or "room %d" % vnum
        area_file = getattr(room, "area_file", "")
        hours = max(0, int(time.time()) - died) // 3600
        line = ("The supplicant's own corpse, from a death %s ago, lies in %s "
                "holding %d object%s." % (
                    ("%d hour%s" % (hours, "" if hours == 1 else "s")) if hours
                    else "under an hour", where, count, "" if count == 1 else "s"))
        route = next((r for r in routes if area_file and getattr(
            rooms.get(r.get("vnum")), "area_file", None) == area_file), None)
        if route:
            area_label = route.get("area_display") or route.get("name")
            walk_name = route.get("name") or area_label
            line += " Its area is %s (tell the player to use WALKTO CORPSE or WALKTO %s)." % (
                area_label, walk_name)
        lines.append(line)
    return lines

_ORACLE_WHO_HINTS = (
    "online", "who's on", "whos on", "who is on", "anyone on", "anybody on",
    "who is playing", "who's playing", "whos playing", "logged in", "logged on",
    "how many players", "players on",
)


def _oracle_live_lookup(reqs, timeout: float = 2.5, asker: str = "") -> list:
    """Ask the running game a few read-only questions and wait for the answers.

    reqs is a list of (kind, arg) with kind in obj/mob/eq. They are appended to
    area/oracle.query; the game drains that on its pulse, runs a fixed
    read-only scan for each, and appends "<id>\\t<finding>" to
    area/oracle.queryresult. Returns findings in request order ("" for any
    that did not come back in time). Never raises."""
    if not reqs:
        return []
    base = QUEUE_PATH.parent
    qpath = base / "oracle.query"
    rpath = base / "oracle.queryresult"
    stamp = int(time.time() * 1000)
    ids: list = []
    out_lines = []
    # The game answers every lookup as the asker would see it: no staff,
    # nobody stealthed or melded, nothing hidden from them. "-" names nobody,
    # which the game treats as an asker with no detections at all.
    who = "".join(re.findall(r"[A-Za-z]", str(asker or "")))[:12] or "-"
    for i, (kind, arg) in enumerate(reqs):
        clean = " ".join(re.findall(r"[A-Za-z]+", str(arg)))[:60]
        if kind not in ("obj", "mob", "eq", "mobeq", "who") or not clean:
            ids.append(None)
            continue
        rid = "q%d_%d" % (stamp, i)
        ids.append(rid)
        out_lines.append("%s\t%s\t%s\t%s" % (rid, kind, who, clean))
    if not out_lines:
        return ["" for _ in reqs]
    try:
        with open(qpath, "a", encoding="utf-8") as fh:
            oracle._lock_ex(fh)
            fh.write("\n".join(out_lines) + "\n")
    except OSError:
        return ["" for _ in reqs]

    wanted = {r for r in ids if r}
    got: Dict[str, str] = {}
    deadline = time.time() + timeout
    while time.time() < deadline and len(got) < len(wanted):
        time.sleep(0.15)
        try:
            text = rpath.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        for line in text.splitlines():
            rid, _, rest = line.partition("\t")
            if rid in wanted and rid not in got:
                got[rid] = rest.strip()

    # Only one lookup batch is ever outstanding (the poller is one thread), so
    # clearing the whole result file is safe; a straggler from an earlier,
    # timed-out batch is simply discarded.
    try:
        with open(rpath, "r+", encoding="utf-8") as fh:
            oracle._lock_ex(fh)
            fh.seek(0)
            fh.truncate(0)
    except OSError:
        pass
    return [got.get(r, "") if r else "" for r in ids]


def _oracle_gear_where(item: Dict[str, Any], objs, mobs, brief: bool = False) -> str:
    """'from the pirate in Pirate Ship': the finder's own source when it gave
    one -- it has already ruled out carriers a player cannot loot -- else the
    first carrier on file. Gear a death makes says who drops it, where, the
    chance a kill and what the way there needs -- in a few words when
    brief, for the list of every slot."""
    # "The Shire (Poohb)", not the raw "Poohb   The Shire" of the file.
    area = format_area_name(item.get("area", "") or "") or "?"
    source = item.get("source")
    if item.get("drop_sources"):
        # Made at a death (gear_drops): the object's own area (a holiday
        # piece's is "Seasonal Items") is not where it is found.
        return (gear_drops.brief(item["drop_sources"]) if brief
                else source or gear_drops.source_label(item["drop_sources"]))
    if source:
        return "%s in %s" % (source, area)
    carriers = getattr(objs.get(item.get("vnum")), "carried_by", None) or []
    carrier = getattr(mobs.get(carriers[0]), "short_desc", None) if carriers else None
    return "from %s in %s" % (carrier, area) if carrier else "from %s" % area


# "Where is the necro guild", "where can a mage practise", "who teaches
# fireball", "where do I join a guild" -- answered from the trainers list
# tools/build_directions.py writes into directions.json: every guild hall,
# the guild clerk and every guildmaster and trainer, each with its route
# from the Oak Tree Square and who the guard lets in. She once had only the
# area routes, and an area route does not say which room the master is in
# or that the door is guarded.
_ORACLE_TRAINER_STEMS = ("train", "guild", "practi", "learn", "teach", "gain",
                         "master", "clerk", "join")
_ORACLE_GUILD_WORDS = {
    "mage": ("mage", "mages", "magic", "wizard", "wizards", "magician",
             "university"),
    "cleric": ("cleric", "clerics", "priest", "priests", "breas"),
    "thief": ("thief", "thieves", "rogue", "rogues"),
    "warrior": ("warrior", "warriors", "fighter", "fighters", "citadel"),
    "monk": ("monk", "monks", "palm"),
    "necro": ("necro", "necros", "necromancer", "necromancers", "morgue"),
}
# A class or a guild as the player file names it, to the guild it means.
_ORACLE_TO_GUILD = {"mage": "mage", "cleric": "cleric", "thief": "thief",
                    "warrior": "warrior", "monk": "monk",
                    "necromancer": "necro", "necro": "necro"}
_ORACLE_TRAINER_CHARS = 3000


def _oracle_walk_name(entry: Dict[str, Any]) -> str:
    """What to type after WALKTO: the name without its "(place)"."""
    name = str(entry.get("name", ""))
    if entry.get("role") == "guild clerk":
        name = name.split(",")[0]
    return name.split(" (")[0].strip().upper()


def _oracle_trainer_route(entry: Dict[str, Any]) -> str:
    where = entry.get("room") or "?"
    cmds = entry.get("commands") or "(you are there)"
    return "%s, in %s: from the Oak Tree Square %s (or type WALKTO %s)" % (
        str(entry.get("name", "?")).split(" (")[0], str(where).rstrip("."),
        cmds, _oracle_walk_name(entry))


def _oracle_trainer_lines(question: str, asker_class: str = "",
                          asker_guild: str = "", trainers=None) -> list:
    """Trainer and guild directions that answer the question, or []."""
    ql = (question or "").lower()
    tokens = re.findall(r"[a-z]+", ql)
    if not any(t.startswith(s) for t in tokens for s in _ORACLE_TRAINER_STEMS):
        return []
    if trainers is None:
        try:
            trainers = load_directions().get("trainers") or []
        except Exception:
            trainers = []
    if not trainers:
        return []

    asked = [g for g, words in _ORACLE_GUILD_WORDS.items()
             if any(t in words for t in tokens)]
    guilds = list(asked)
    if not guilds:
        # "Where can I practise?" is about the asker's own guild and class.
        for name in (asker_guild, asker_class):
            g = _ORACLE_TO_GUILD.get(str(name or "").lower())
            if g and g not in guilds:
                guilds.append(g)
    guilds = guilds[:2]

    lines: list = []

    # A skill or spell named outright: who teaches it, members first.
    skills = sorted({s for e in trainers
                     for s in list(e.get("teaches") or []) + list(e.get("gains") or [])
                     if len(s) >= 3
                     and re.search(r"\b%s\b" % re.escape(s.lower()), ql)},
                    key=lambda s: (-len(s), s))
    for skill in skills[:2]:
        teachers = [e for e in trainers
                    if skill in (e.get("teaches") or []) or skill in (e.get("gains") or [])]
        teachers.sort(key=lambda e: (e.get("guild") not in guilds,
                                     e.get("rooms_away") or 0))
        parts = []
        for e in teachers[:4]:
            who = e.get("learners") or "anyone"
            gate = (" -- only %s may enter" % e.get("who")) if e.get("members_only") else ""
            parts.append("%s (teaches %s%s)" % (_oracle_trainer_route(e), who, gate))
        if parts:
            lines.append("Who teaches %s: %s." % (skill, "; ".join(parts)))

    for g in guilds:
        hall = next((e for e in trainers
                     if e.get("role") == "guild hall" and e.get("guild") == g), None)
        inside = [e for e in trainers
                  if e.get("members_only") == g and e.get("role") != "guild hall"]
        outside = [e for e in trainers
                   if not e.get("members_only") and e.get("role") != "guild clerk"
                   and _ORACLE_TO_GUILD.get(str(e.get("class", ""))) == g]
        text = []
        if hall:
            text.append("The %s guild's hall is the %s; only %s may enter. Route: %s." % (
                g, hall.get("place"), hall.get("who"), _oracle_trainer_route(hall)))
        if inside:
            text.append("Its guildmasters and trainers: " + "; ".join(
                "%s [teaches %s]" % (_oracle_trainer_route(e),
                                     e.get("learners") or "anyone")
                for e in inside) + ".")
        if outside:
            text.append("Outside the hall: " + "; ".join(
                "%s [teaches %s]" % (_oracle_trainer_route(e),
                                     e.get("learners") or "anyone")
                for e in outside[:3]) + ".")
        if text:
            lines.append(" ".join(text))

    if any(t in ("join", "joining", "clerk") for t in tokens) or (
            not guilds and not skills and "guild" in " ".join(tokens)):
        clerk = next((e for e in trainers if e.get("role") == "guild clerk"), None)
        if clerk:
            lines.append("To join a guild (levels 3 to 6, and only if never in "
                         "one): %s. Monks and necromancers are given their guild "
                         "with the class." % _oracle_trainer_route(clerk))

    if not lines:
        halls = [e for e in trainers if e.get("role") == "guild hall"]
        if any(t.startswith("train") for t in tokens):
            stats = sorted((e for e in trainers
                            if e.get("trains") and not e.get("members_only")),
                           key=lambda e: e.get("rooms_away") or 0)[:3]
            if stats:
                lines.append("Trainers anyone may TRAIN stats with: " + "; ".join(
                    _oracle_trainer_route(e) for e in stats) + ".")
        if halls:
            lines.append("The guild halls, each open only to its own members: "
                         + "; ".join(_oracle_trainer_route(e) for e in halls) + ".")

    if lines:
        lines.append("WALKTO <name> walks a player to any of these from wherever "
                     "they stand; WALKTO TRAINERS lists every trainer in game.")
    out, used = [], 0
    for line in lines:
        if used + len(line) > _ORACLE_TRAINER_CHARS:
            line = line[:max(0, _ORACLE_TRAINER_CHARS - used - 3)] + "..."
        out.append(line)
        used += len(line)
        if used >= _ORACLE_TRAINER_CHARS:
            break
    return out


_ORACLE_GRAPH: Tuple[int, Any] | None = None


def _oracle_world_graph(rooms: Dict[int, Any], directions: Dict[str, Any]):
    """The walking graph hyrule_oracle routes over, rebuilt only when the
    parser's room table is replaced (a reload)."""
    global _ORACLE_GRAPH
    if _ORACLE_GRAPH is not None and _ORACLE_GRAPH[0] == id(rooms):
        return _ORACLE_GRAPH[1]
    graph = hyrule_oracle.build_graph(rooms, directions.get("links") or [])
    _ORACLE_GRAPH = (id(rooms), graph)
    return graph


def _oracle_wants_bis(ql: str, cls: str, race: str) -> bool:
    """Whether the context carries the gear finder's best-in-slot."""
    return (cls in CLASS_WEIGHTS and race in RACE_FLAGS
            and (any(k in ql for k in _ORACLE_GEAR_HINTS) or bool(_oracle_slots_named(ql))))


def _oracle_wants_top(ql: str, has_profile: bool) -> bool:
    """Whether the context carries the game's strongest weapons."""
    return (any(h in ql for h in _ORACLE_TOP_HINTS)
            and any(w in ql for w in _ORACLE_WEAPON_WORDS)
            and (any(w in ql for w in _ORACLE_WORLD_HINTS) or not has_profile))


def _oracle_wants_leveling(ql: str) -> bool:
    """Whether the context carries the leveling guide."""
    return any(h in ql for h in _ORACLE_LEVEL_HINTS)


def _oracle_wants_corpse(ql: str) -> bool:
    """Whether the question is about the asker's own death or corpse."""
    return any(h in ql for h in _ORACLE_CORPSE_HINTS) or bool(re.search(r"\bdie\b", ql))


def _oracle_gear_season() -> str:
    """The holidays whose items the gear finder offers today (gear_drops):
    a cached gear answer from one season is not another's."""
    today = _gear_today()
    on = [name for name, start, end, *_rest in
          list(gear_drops.EVENT_BOSSES.values()) + list(gear_drops.HOLIDAY_TREATS.values())
          if gear_drops.in_window(today, start, end)]
    return ",".join(sorted(on)) or "none"


# Dungeons phase 3b: the asker's own run and standing, which the game sends
# with each question (STATE's dungeon=, src/dungeon.c dungeon_oracle_state).
# A question about it, or any from inside a run, is never cached: the answer
# is theirs alone.
_ORACLE_DUNGEON_ROOMS = (40000, 59999)
_ORACLE_DUNGEON_HINTS = (
    "dungeon", "floor", "boss", "affix", "portal", "run again", "another run",
    "next run", "cooldown", "how far", "how long", "time left", "minutes left",
    "hard mode", "quest point", " qp", "daily", "this run", "my run", "how deep",
    "stair", "vault", "can i run", "can i start", "level cap",
)


def _oracle_dungeon_question(question: str) -> bool:
    ql = " " + " ".join(re.findall(r"[a-z0-9']+", (question or "").lower())) + " "
    return any(h in ql for h in _ORACLE_DUNGEON_HINTS)


def _oracle_dungeon_lines(state: Optional[Dict[str, Any]]) -> List[str]:
    """One short line of the asker's dungeon standing, or none."""
    d = (state or {}).get("dungeon")
    if not isinstance(d, dict) or not d:
        return []

    def num(key: str) -> int:
        try:
            return int(float(d.get(key, "0") or 0))
        except ValueError:
            return 0

    parts = []
    if d.get("open") == "0":
        parts.append("the dungeons are closed now")
    if d.get("run") == "1":
        run = "in a %s run of %s (%s theme), on floor %s of %s at level %s, %s cleared, " \
              "%d minutes left, a party of %s" % (
                  ("Nightmare tier %s" % d["tier"]) if num("tier") > 0
                  else "Hard" if d.get("mode") == "hard" else "Normal",
                  d.get("name") or "a dungeon",
                  d.get("theme", "?"), d.get("floor", "?"), d.get("floors", "?"),
                  d.get("level", "?"), d.get("cleared", "?"), num("left"), d.get("party", "1"))
        parts.append(run)
        parts.append("this run so far: %s levels of a %s-level cap, %s quest points"
                     % (d.get("levels", "0"), d.get("cap", "5"), d.get("qp", "0")))
        if d.get("modifier"):
            parts.append("their floor's modifier is %s" % d["modifier"])
        if d.get("vault_level") == "1":
            parts.append("they are in a hidden vault level off their floor (UP climbs back)")
        if d.get("boss"):
            parts.append("the boss on the last floor is %s, affixes: %s"
                         % (d["boss"], d.get("affixes") or "none"))
        if d.get("complete") == "1":
            parts.append("the boss is slain: DUNGEON LEAVE goes home")
        elif d.get("inside") == "0":
            parts.append("they are out of the run now: DUNGEON RETURN takes them back to "
                         "the start of the floor")
        if num("portal") > 0:
            parts.append("their town portal waits in the warden's hall for %d more minutes "
                         "(DUNGEON PORTAL there takes them back to where they stood)"
                         % num("portal"))
    else:
        parts.append("not in a dungeon run now")
        wait = num("cooldown")
        parts.append("they may start another run %s"
                     % ("now" if wait <= 0 else "in %d minutes" % wait))
    if d.get("run") == "1" and num("cooldown") > 0:
        parts.append("their next run may start in %d minutes" % num("cooldown"))
    parts.append("Hard mode is %s" % ("open to them" if d.get("hard_open") == "1"
                                       else "not open to them yet (it opens after a Normal clear)"))
    if num("best") > 0:
        parts.append("best Normal clear %d minutes" % num("best"))
    # Nightmare tiers (src/dungeon_tiers.c): the best beaten and how deep
    # they may start (DUNGEON START NIGHTMARE <tier>).
    if num("tier_best") > 0:
        parts.append("best Nightmare tier beaten: %d" % num("tier_best"))
    if num("tier_open") > 0:
        parts.append("Nightmare tiers 1 to %d are open to them" % num("tier_open"))
    elif "tier_open" in d and d.get("hard_open") == "1":
        parts.append("Nightmare tiers open to them after their first Hard clear")
    if "qp_today" in d:
        full, half, today = num("qp_full"), num("qp_half"), num("qp_today")
        parts.append("hero dungeon quest points today: %d counted of %d at full rate, then %d "
                     "at half" % (today, full, half))
    return ["Their own dungeon standing, live from the game (tell it only to them) -- "
            + "; ".join(parts) + "."]


def _oracle_context(player: str, question: str, state: Optional[Dict[str, Any]] = None,
                    shared: bool = False) -> str:
    """Build live grounding for one question: the asker's level, class and worn
    gear, and -- for gear questions -- the obtainable best-in-slot for their
    class and level, with where it drops. Runs in the poller's thread; the
    dashboard already reads player files and parses the world here.

    state is what the game sends with the question (oracle.parse_state): the
    room the asker stands in and their Hyrule progress. Hyrule questions, and
    any from somebody standing in Hyrule, lead with hyrule_oracle's guide,
    progress and routes, which get the room the rest would crowd out.

    shared is for an answer the cache will hand to others (_oracle_provider
    asks for it only with a cache key): nothing of this character but what
    the key holds -- level, class, race and guild -- goes in. Not their name,
    not what they wear, no live lookup, no corpse, no Hyrule progress: a
    second player with the same key would be answered from it."""
    # Without a readable player file there is nothing personal to say, but
    # the help, the drop tables and the live world still answer the question.
    prof = parse_player_file(player) or {}
    if shared:
        state = {}

    cls = str(prof.get("class_name", "")).lower()
    race = str(prof.get("race", "")).lower()
    try:
        lvl = max(1, min(70, int(prof.get("level", 1) or 1)))
    except (TypeError, ValueError):
        lvl = 1

    objs = getattr(parser, "objects", {}) or {}
    # The parser calls its mob table `mobiles`.
    mobs = getattr(parser, "mobiles", None) or getattr(parser, "mobs", {}) or {}
    rooms = getattr(parser, "rooms", {}) or {}

    if not prof:
        lines = []
    elif shared:
        lines = ["Supplicant: a level %d %s %s." % (lvl, race or "?", cls or "?")]
    else:
        lines = ["Supplicant: %s, a level %d %s %s." % (player, lvl, race or "?", cls or "?")]
    ql = (question or "").lower()

    # Who is connected is asked of the game itself (the "who" lookup below),
    # never read from the login journal: the journal does not know who is
    # wizinvis, and she told mortals which hidden immortals were on.

    worn = []
    for it in prof.get("equipment", []):
        obj = objs.get(it.get("vnum"))
        name = getattr(obj, "short_desc", None) or ("item %s" % it.get("vnum"))
        slot = WEAR_SLOT_NAMES.get(it.get("wear", -1), "worn")
        worn.append("%s: %s (lvl %s)" % (slot, name, it.get("level", "?")))
    if prof and not shared:
        lines.append("Currently worn -- " + ("; ".join(worn[:20]) if worn
                                              else "nothing of note") + ".")
    if not shared:
        lines += _oracle_dungeon_lines(state)     # dungeons phase 3b

    # Other players named in the question, so she can answer "is X wearing Y?".
    # Only their names are taken from here. What they have on comes from the
    # game's live "eq" lookup, which answers only for somebody the asker could
    # see -- never staff, never anyone stealthed, melded or hidden. Their saved
    # file is not read: an offline player's kit, level or class is nothing a
    # player could look at, and a file names a hidden immortal as readily as
    # anyone else.
    seen = {player.casefold()}
    named: list = []
    for tok in re.findall(r"[A-Za-z]{3,12}", question or ""):
        cap = tok.capitalize()
        if cap.casefold() in seen:
            continue
        seen.add(cap.casefold())
        try:
            if not (PLAYER_PATH / cap).is_file():
                continue
        except OSError:
            continue
        named.append(cap)
        if len(named) >= 2:
            break

    # Live, from the running game (read-only): the current gear of any player
    # named in the question, and -- for "where is / who has" -- where an item
    # or mob is right now. The poller chooses these lookups, never the model.
    reqs = [("eq", n) for n in named]
    live_kw = _oracle_live_keyword(question)
    if live_kw:
        reqs += [("obj", live_kw), ("mob", live_kw)]
    # "Is Augustus wearing the sword of justice?" -- a mobile's gear, and the
    # item asked about wherever it is. A subject that is a player was already
    # handled by name above.
    subj, item = _oracle_wear_question(question)
    if subj and not any(subj.casefold() == n.casefold() for n in named):
        reqs.append(("mobeq", " ".join(_oracle_correct(subj.split(), "mob"))))
    if item and not live_kw:
        reqs.append(("obj", " ".join(_oracle_correct(item.split(), "obj"))))
    if any(h in ql for h in _ORACLE_WHO_HINTS):
        reqs.append(("who", "all"))
    if shared:
        reqs = []       # a live finding is never a cached answer's (no key is given)
    live_rooms: list = []
    if reqs:
        for (kind, _arg), found in zip(reqs, _oracle_live_lookup(reqs, asker=player)):
            if not found:
                continue
            if kind == "mob" and found.startswith("No '"):
                continue   # it was an item, not a mob
            lines.append("Live right now -- %s" % found)
            if kind in ("obj", "mob", "mobeq"):
                live_rooms += [int(v) for v in re.findall(r"\((\d+)\)", found)]

    # A route to wherever the live lookup found it, from the Directions data.
    if live_rooms:
        try:
            all_routes = load_directions().get("routes") or []
        except Exception:
            all_routes = []
        by_area: Dict[str, Any] = {}
        for r in all_routes:
            for k in (r.get("area"), r.get("area_display")):
                if k:
                    by_area.setdefault(" ".join(str(k).split()), r)
        done = set()
        for v in live_rooms:
            area = getattr(rooms.get(v), "area_name", "") or ""
            key = " ".join(area.split())
            if not key or key in done:
                continue
            done.add(key)
            r = by_area.get(key)
            if r:
                lines.append("Route to %s, where that is (%s rooms from the Oak "
                             "Tree Square): %s" % (r.get("area_display") or key,
                                                   r.get("rooms_away", "?"),
                                                   r.get("commands", "")))
            if len(done) >= 2:
                break

    # Where an item comes from, from the area files.
    try:
        lines += _oracle_drop_lines(question, objs, mobs, rooms)
    except Exception:
        pass

    # The game's own help on whatever spell, skill or command was named.
    try:
        lines += _oracle_help_lines(question, load_player_help(),
                                    search=not _oracle_names_gear(ql))
    except Exception:
        pass

    if prof and not shared and _oracle_wants_corpse(ql):
        try:
            lines += _oracle_corpse_lines(player, rooms)
        except Exception:
            pass

    slots_named = _oracle_slots_named(ql)
    if _oracle_wants_bis(ql, cls, race):
        try:
            best = asyncio.run(get_best_gear(
                class_name=cls, race_name=race, level=lvl, limit=1))
        except Exception:
            best = {}
        bis = []
        chance_drops = False
        for slot, items in best.items():
            if not items:
                continue
            top = items[0]
            chance_drops = chance_drops or bool(top.get("drop_sources"))
            bis.append("%s: %s (lvl %s), %s%s" % (
                slot, top.get("name", "?"), top.get("level", "?"),
                _oracle_gear_where(top, objs, mobs, brief=True),
                (" (players' kills have dropped it %d times)" % top["seen_drops"])
                if top.get("seen_drops") else ""))
        if bis:
            lines.append("Obtainable best-in-slot for this class and level -- "
                         + "; ".join(bis) + ".")
            if chance_drops:
                lines.append("A piece 'dropped by' somebody falls by chance, not "
                             "every kill: say the chance, and what the way to it "
                             "needs, when you name one.")
        # A slot named outright gets its answer outright, as a weapon does.
        for slot in slots_named[:2]:
            items = best.get(slot) or []
            if items:
                top = items[0]
                lines.append("Asked about the %s slot: the best this supplicant can "
                             "get at level %s is %s (lvl %s), %s. Name it in the "
                             "answer, and where it is." % (
                                 slot.lower(), lvl, top.get("name", "?"),
                                 top.get("level", "?"),
                                 _oracle_gear_where(top, objs, mobs)))
        # A question about a weapon gets the weapon said outright. In a list
        # of eighteen slots she passed it by: asked for "the next best
        # weapon" twice on 2026-10-07, she answered "compare upgrades" and
        # "I cannot see what swords are available to you".
        wielded = best.get("Wielded") or []
        if wielded and any(w in ql for w in _ORACLE_WEAPON_WORDS):
            top = wielded[0]
            lines.append("Asked about a weapon: the best weapon this supplicant can "
                         "get at level %s is %s (lvl %s), %s. Name it in the answer, "
                         "and where it is." % (lvl, top.get("name", "?"),
                                               top.get("level", "?"),
                                               _oracle_gear_where(top, objs, mobs)))

    # "The most powerful weapon in the game" is not a best-in-slot question --
    # it has no level -- so answer it at the mortal cap, from the same finder.
    if _oracle_wants_top(ql, bool(prof)):
        c = cls if cls in CLASS_WEIGHTS else "warrior"
        r = race if race in RACE_FLAGS else "human"
        try:
            top = asyncio.run(get_best_gear(class_name=c, race_name=r,
                                            level=_ORACLE_MORTAL_CAP, limit=3))
        except Exception:
            top = {}
        picks = []
        for it in (top.get("Wielded") or [])[:3]:
            picks.append("%s (lvl %s), %s" % (it.get("name", "?"),
                                              it.get("level", "?"),
                                              _oracle_gear_where(it, objs, mobs)))
        if picks:
            # Stated as a fact about the game. Worded as "what a warrior can
            # wield", she hedged that she could not see the asker's class.
            whose = ("for a %s like the supplicant" % c) if cls in CLASS_WEIGHTS \
                else "overall"
            lines.append("The most powerful weapons in the game %s, as the gear "
                         "finder ranks them at the mortal cap (level %d) -- %s. "
                         "Answer with the first of these." % (
                             whose, _ORACLE_MORTAL_CAP, "; ".join(picks)))

    # Guild halls, guildmasters and trainers, with their routes.
    try:
        lines += _oracle_trainer_lines(question, cls,
                                       str(prof.get("guild_name", "")).lower())
    except Exception:
        pass

    # The website's Directions data: walking routes from the Oak Tree Square.
    if any(h in ql for h in _ORACLE_DIR_HINTS) or "where is" in ql:
        try:
            routes = load_directions().get("routes") or []
        except Exception:
            routes = []
        # "guild" and the like are the trainer lines' business: here they
        # only matched the Assassins Guild, which is an area, not a guild
        # anybody joins.
        words = [w for w in re.findall(r"[a-z]{3,20}", ql)
                 if w not in _ORACLE_STOPWORDS
                 and w not in ("how", "directions", "direction", "route", "walk",
                               "path", "way", "far", "from", "here", "there",
                               "guild", "guilds", "master", "guildmaster",
                               "trainer", "trainers", "practice", "practise",
                               "learn", "teach", "teaches", "train", "gain")]
        scored = []
        for r in routes:
            hay = " ".join(str(r.get(k, "")) for k in
                           ("name", "area", "area_display", "room")).lower()
            score = sum(1 for w in words if w in hay)
            if score:
                scored.append((score, r))
        if scored:
            scored.sort(key=lambda x: (-x[0], x[1].get("rooms_away") or 9999))
            best_score = scored[0][0]
            for score, r in [s for s in scored if s[0] == best_score][:2]:
                lines.append("Route to %s (%s rooms from the Oak Tree Square): %s" % (
                    r.get("area_display") or r.get("name"),
                    r.get("rooms_away", "?"), r.get("commands", "")))

    # The website's Leveling guide: best mobs for the asker's level.
    if _oracle_wants_leveling(ql):
        try:
            lv = asyncio.run(get_leveling(level=lvl, limit=5))
        except Exception:
            lv = {}
        picks = []
        for m in (lv.get("mobs") or [])[:5]:
            o = m.get("observed") or {}
            told = ""
            if o:
                # What players found: a measured mobile says how long it
                # took them, what it paid, how often it sent them running,
                # and on how many kills that rests, so she can warn as well
                # as recommend, and say how sure the figure is.
                told = ("; players: %s kills by %s characters, ~%ss a kill, %s coin a kill, "
                        "%d%% fled or died%s"
                        % (o.get("kills"), o.get("characters"),
                           int(o.get("median_seconds") or 0),
                           _copper_words(o.get("coin_per_kill") or 0),
                           round(100 * float(o.get("risk") or 0)),
                           (", gear in %d%% of corpses" % round(100 * o["drop_rate"]))
                           if o.get("drop_rate") else ""))
            needs = ("; needs " + " and ".join(m["needs"])) if m.get("needs") else ""
            picks.append("%s (lvl %s) in %s: %s xp/kill, ~%s xp/hr (%s)%s, %s around%s%s%s" % (
                m.get("name"), m.get("level"), m.get("area"), m.get("xp_per_kill"),
                m.get("xp_per_hour"), m.get("basis", "modelled"), told, m.get("count"),
                ", aggressive" if m.get("aggressive") else "", needs,
                ("; route: " + m["directions"]) if m.get("directions") else ""))
        if picks:
            lines.append("Best leveling for level %d (the site's leveling guide; "
                         "measured means timed from players' own kills near this "
                         "level, modelled is an estimate for a mobile too seldom "
                         "killed to measure -- say which) -- %s."
                         % (lvl, " | ".join(picks)))

    hyrule: list = []
    try:
        directions = load_directions()
        hyrule = hyrule_oracle.oracle_lines(question, state or {}, rooms, directions,
                                            _oracle_world_graph(rooms, directions)
                                            if rooms else None)
    except Exception:
        hyrule = []
    if hyrule:
        return ("\n".join(hyrule) + "\n" + "\n".join(lines))[:16000]
    return "\n".join(lines)[:9000]


def _oracle_cache_key(player: str, question: str):
    """A cache key for a question whose answer depends only on class, race and
    level -- "best sword for my level", "how do I remort", "where should I
    level" -- or None for anything about the asker's own current state, a named
    player, a live "where is / who has" lookup, or their own death, which must
    be fresh.

    The answer given under a key is built from the shared context alone
    (_oracle_context(shared=True)), so the key holds everything that context
    reads of the asker -- class, race, level, guild; their ABILITIES are added
    by oracle.poll_once -- and of the world that changes between deploys: the
    balance feed's version when the answer quotes players' kills (the leveling
    guide, and the gear finder's drop counts), and the holidays on when it
    quotes the gear finder. A new row in log/progress.tsv retires a leveling
    answer; a question that reads none of it keeps its key."""
    ql = " ".join(re.findall(r"[a-z0-9']+", (question or "").lower()))
    if not ql:
        return None
    raw = (question or "").lower()
    if any(h in ql for h in _ORACLE_PERSONAL_HINTS) or _oracle_live_keyword(question) \
            or _oracle_wear_question(question)[0] \
            or any(h in ql for h in _ORACLE_WHO_HINTS) \
            or _oracle_wants_corpse(raw):
        return None
    for tok in re.findall(r"[A-Za-z]{3,12}", question or ""):
        cap = tok.capitalize()
        if cap.casefold() == (player or "").casefold():
            continue
        try:
            if (PLAYER_PATH / cap).is_file():
                return None
        except OSError:
            return None
    prof = parse_player_file(player) or {}
    # The guild too: it decides what a character may learn and from whom.
    # The asker's ABILITIES, which the game sends with the question, are
    # folded in by oracle.poll_once, the one place that has them.
    cls = str(prof.get("class_name", "")).lower()
    race = str(prof.get("race", "")).lower()
    key = "|".join((ql, cls, race, str(prof.get("level", "")),
                    str(prof.get("guild_name", "")).lower()))
    # What the shared context reads that changes while the game runs. The
    # conditions are the context's own (_oracle_wants_*), on the same text.
    bis = _oracle_wants_bis(raw, cls, race)
    top = _oracle_wants_top(raw, bool(prof))
    if bis or top or _oracle_wants_leveling(raw):
        key += "|balance:" + balance.version(PROGRESS_LOG)
    if bis or top:
        key += "|season:" + _oracle_gear_season()
    return key


def _oracle_provider(player: str, question: str, state: Optional[Dict[str, Any]] = None):
    """What the poller hands each question: (live grounding, cache key). A
    question about Hyrule, or from somebody standing in it, depends on where
    they stand and what they carry, so it is never cached.

    A question with a key gets the shared context -- nothing of the asker but
    what the key holds -- and gets it lazily: oracle.consult builds it only
    when the cache has no answer, so a hit costs no gear finder, leveling
    guide or help search. A question without one gets the asker's own
    context, now."""
    key = _oracle_cache_key(player, question)
    if hyrule_oracle.is_hyrule_question(question) \
            or hyrule_oracle.in_hyrule(int((state or {}).get("room") or 0)):
        key = None
    # Dungeons phase 3b: from inside a run, or about their own run, the
    # answer is the asker's alone.
    room = int((state or {}).get("room") or 0)
    if _ORACLE_DUNGEON_ROOMS[0] <= room <= _ORACLE_DUNGEON_ROOMS[1] \
            or ((state or {}).get("dungeon") and _oracle_dungeon_question(question)):
        key = None
    if key is None:
        return _oracle_context(player, question, state), None
    return (lambda: _oracle_context(player, question, state, shared=True)), key


async def _oracle_poll_loop():
    """Drain the Oracle's ask spool and write answers, beside the game's queue.

    Runs for the life of the web service and never raises out: a bad batch is
    swallowed so this can never take the dashboard down. poll_once itself does
    nothing (bar a quiet reply) until the Oracle is enabled with an API key.
    """
    ask = QUEUE_PATH.parent / "oracle.ask"
    answer = QUEUE_PATH.parent / "oracle.answer"
    while True:
        try:
            await asyncio.to_thread(oracle.poll_once, ask, answer, _oracle_provider)
        except asyncio.CancelledError:
            raise
        except Exception:
            pass
        await asyncio.sleep(ORACLE_POLL_SECONDS)


def oracle_report(limit: int = 50) -> Dict[str, Any]:
    """Aggregate the Oracle usage log for the admin dashboard: recent calls
    (question, answer, tokens, cost), per-player totals, grand totals, and
    today's spend against the daily cap."""
    usage_path = Path(os.environ.get("ORACLE_USAGE")
                      or (QUEUE_PATH.parent.parent / "log" / "oracle_usage.tsv"))
    calls: list = []
    per_player: dict = {}
    totals = {"chats": 0, "tokens": 0, "cost": 0.0, "cached": 0}

    try:
        text = usage_path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        text = ""

    for line in text.splitlines():
        parts = line.split("\t")
        if len(parts) < 10:
            continue
        try:
            epoch = int(parts[0]); inp = int(parts[3]); out = int(parts[4])
            cread = int(parts[5]); cwrite = int(parts[6]); cost = float(parts[7])
        except ValueError:
            continue
        tokens = inp + out + cread + cwrite
        cached = len(parts) > 10 and parts[10] == "1"
        calls.append({
            "time": epoch, "player": parts[1], "model": parts[2],
            "input": inp, "output": out, "cache_read": cread,
            "cache_write": cwrite, "tokens": tokens, "cost": round(cost, 6),
            "question": parts[8], "answer": parts[9],
            "off_topic": parts[9] == "__OFFTOPIC__",
            "cached": cached,
        })
        pp = per_player.setdefault(
            parts[1], {"player": parts[1], "chats": 0, "tokens": 0, "cost": 0.0})
        pp["chats"] += 1; pp["tokens"] += tokens; pp["cost"] += cost
        totals["chats"] += 1; totals["tokens"] += tokens; totals["cost"] += cost
        if cached:
            totals["cached"] += 1

    players = sorted(per_player.values(), key=lambda p: -p["cost"])
    for p in players:
        p["cost"] = round(p["cost"], 6)
    totals["cost"] = round(totals["cost"], 6)

    try:
        state = oracle._load_state()
    except Exception:
        state = {}
    return {
        "enabled": _safe(lambda: oracle.is_enabled(), False),
        "spent_today": round(float(state.get("spent", 0.0)), 6) if state else 0.0,
        "daily_cap": _safe(lambda: oracle._daily_cap_usd(), 0.0),
        "totals": totals,
        "per_player": players,
        "calls": calls[-limit:][::-1],
    }


def _safe(fn, default):
    try:
        return fn()
    except Exception:
        return default


# HUNTING in game reads area/hunting.txt, which this writes from the
# leveling guide (webadmin/hunting.py): at start, then whenever the balance
# feed or the world parser has changed, looked at every ten minutes.
HUNTING_POLL_SECONDS = 600


def write_hunting() -> bool:
    """Every mortal level's HUNTING suggestions, from one load of the feed,
    written beside the game's queue (its working directory)."""
    try:
        bal = balance.load(PROGRESS_LOG)
    except Exception:
        bal = {"mobs": {}, "summary": None}
    by_level = {lv: hunting.pick(leveling_guide(lv, 500, bal)["mobs"])
                for lv in hunting.HUNTING_LEVELS}
    return hunting.write(QUEUE_PATH.parent / hunting.HUNTING_FILE, hunting.render(by_level))


async def _hunting_loop():
    last = None
    while True:
        try:
            stamp = "%s|%d" % (balance.version(PROGRESS_LOG), id(parser))
            target = QUEUE_PATH.parent / hunting.HUNTING_FILE
            if stamp != last or not target.exists():
                await asyncio.to_thread(write_hunting)
                last = stamp
        except asyncio.CancelledError:
            raise
        except Exception:
            pass
        await asyncio.sleep(HUNTING_POLL_SECONDS)


async def _newplayer_notify_loop():
    """Send the game's new-player notices (area/notify/) by email or webhook.

    Dormant until /etc/toc/web.env names somewhere to send them
    (webadmin/newplayer_notify.py); never raises out.
    """
    spool = QUEUE_PATH.parent / "notify"
    while True:
        try:
            await asyncio.to_thread(newplayer_notify.poll_once, spool)
        except asyncio.CancelledError:
            raise
        except Exception:
            pass
        await asyncio.sleep(newplayer_notify.POLL_SECONDS)


ACCOUNTS_BACKUP_KEEP = 14


def backup_accounts_db() -> Optional[Path]:
    """Today's copy of the website accounts database in the backup folder
    (BACKUP_PATH, /var/backups/toc on the host), keeping two weeks. It
    holds emails and password hashes, so it is written 0600 and never sits
    anywhere the state sync carries to GitHub. None when there is nothing
    to copy yet or nowhere to put it."""
    if not account_store.db_path.is_file() or not BACKUP_PATH.is_dir():
        return None
    target = BACKUP_PATH / time.strftime("accounts-%Y%m%d.db", time.gmtime())
    account_store.backup_to(target)
    for old in sorted(BACKUP_PATH.glob("accounts-*.db"))[:-ACCOUNTS_BACKUP_KEEP]:
        old.unlink(missing_ok=True)
    return target


async def _accounts_backup_loop() -> None:
    while True:
        try:
            await asyncio.to_thread(backup_accounts_db)
        except Exception as exc:  # a failed copy must not stop the dashboard
            print(f"accounts backup failed: {exc.__class__.__name__}", flush=True)
        await asyncio.sleep(6 * 3600)


@asynccontextmanager
async def lifespan(app: FastAPI):
    global AREA_HEALTH_CACHE, parser, queue_writer
    queue_writer = QueueWriter(QUEUE_PATH)
    parser = await asyncio.to_thread(load_area_parser, AREA_PATH)
    AREA_MAP_CACHE.clear()
    AREA_HEALTH_CACHE = None
    # Co-locate the Oracle usage log with the transcript, in the game's log dir,
    # unless the host overrides it. The worker (same process) reads this env.
    os.environ.setdefault(
        "ORACLE_USAGE", str(QUEUE_PATH.parent.parent / "log" / "oracle_usage.tsv"))
    oracle_task = asyncio.create_task(_oracle_poll_loop())
    hunting_task = asyncio.create_task(_hunting_loop())
    notify_task = asyncio.create_task(_newplayer_notify_loop())
    accounts_backup_task = asyncio.create_task(_accounts_backup_loop())
    try:
        yield
    finally:
        accounts_backup_task.cancel()
        try:
            await accounts_backup_task
        except asyncio.CancelledError:
            pass
        notify_task.cancel()
        try:
            await notify_task
        except asyncio.CancelledError:
            pass
        hunting_task.cancel()
        try:
            await hunting_task
        except asyncio.CancelledError:
            pass
        oracle_task.cancel()
        try:
            await oracle_task
        except asyncio.CancelledError:
            pass
        queue_writer = None


def character_info(name: str) -> Optional[Dict[str, Any]]:
    """What an account link checks against: the fingerprint of the
    character's saved password hash, its level, and its staff rank
    (accounts.staff_rank_from_save). None if no such file."""
    path = resolve_player_path(name)
    if path is None:
        return None
    stored = mudpass.read_pass_hash(path)
    level = trust = 0
    creator = False
    try:
        with path.open(encoding="latin-1") as handle:
            for raw in handle:
                line = raw.strip()
                if line == "End":
                    break
                key, _, rest = line.partition(" ")
                value = rest.strip()
                if key == "Levl":
                    level = int(value.split()[0])
                elif key == "Tru":
                    trust = int(value.split()[0])
                elif key == "Creator":
                    creator = value.split()[0] != "0"
    except (OSError, ValueError, IndexError):
        pass
    return {"fp": mudpass.pass_fingerprint(stored), "level": level,
            "rank": accounts.staff_rank_from_save(path.name, level, trust, creator)}


account_store: accounts.AccountStore = accounts.AccountStore(
    character_info=lambda name: character_info(name))
auth_rate_limiter: accounts.RateLimiter = accounts.RateLimiter()
play_tickets: portal_api.PlayTicketRegistry = portal_api.PlayTicketRegistry()


def get_authenticated_user(connection: HTTPConnection) -> Optional[Dict[str, Any]]:
    """The signed-in website account, from its HttpOnly session cookie."""
    raw = connection.cookies.get(accounts.USER_SESSION_COOKIE, "")
    if not raw:
        return None
    return account_store.get_user_by_session(raw)


def is_token_or_local_admin(request: Request, x_admin_token: str = "") -> bool:
    """The shared admin token, or the loopback admin cookie."""
    if _WEB_ADMIN_TOKEN and x_admin_token and secrets.compare_digest(x_admin_token, _WEB_ADMIN_TOKEN):
        return True
    if local_admin_request_allowed(request):
        supplied = request.cookies.get(LOCAL_ADMIN_COOKIE, "")
        expected = local_admin_session_value()
        return bool(supplied and expected and secrets.compare_digest(supplied, expected))
    return False


def user_websocket_rank(websocket: WebSocket) -> int:
    """A same-origin WebSocket's website account's staff rank, else 0."""
    origin = websocket.headers.get("origin", "").strip().rstrip("/")
    host = websocket.headers.get("host", "").strip()
    scheme = "https" if websocket.url.scheme in ("wss", "https") else "http"
    if not origin or not host or origin != f"{scheme}://{host}":
        return 0
    user = get_authenticated_user(websocket)
    return int(user.get("staff_rank") or 0) if user else 0


def user_admin_websocket_authenticated(websocket: WebSocket) -> bool:
    return user_websocket_rank(websocket) >= 60


app = FastAPI(
    title="ToC Web Admin",
    version="2.1",
    lifespan=lifespan,
    docs_url=None,
    redoc_url=None,
)
app.mount("/static", StaticFiles(directory=STATIC_PATH), name="static")


# Compress answers of GZIP_MINIMUM_SIZE bytes or more for a browser that
# asks (Accept-Encoding: gzip): the catalogues and maps are JSON in the
# megabytes. Caddy (deploy/windows-vm/Caddyfile) has no `encode`, so
# nothing compressed them before; were one added, Caddy leaves a response
# that already has a Content-Encoding alone. Starlette's middleware only
# touches "http" scopes, so the WebSockets (/ws, /ws/logs, /ws/events) pass
# straight through, and it never compresses text/event-stream; the site
# has no Server-Sent Events or other streamed answers anyway. The level is
# 5, not Starlette's 9: compression runs on the event loop, and 5 is most
# of the saving for a fraction of the time on a large JSON. Added before
# add_security_headers so it sits inside it: that BaseHTTPMiddleware hands
# every body on as a stream, and outside it GZip saw a stream and
# compressed even a 20-byte answer, ignoring minimum_size.
GZIP_MINIMUM_SIZE = 1000
GZIP_LEVEL = 5
app.add_middleware(GZipMiddleware, minimum_size=GZIP_MINIMUM_SIZE,
                   compresslevel=GZIP_LEVEL)


@app.middleware("http")
async def add_security_headers(request, call_next):
    response = await call_next(request)
    response.headers["Content-Security-Policy"] = (
        "default-src 'self'; "
        "script-src 'self'; "
        "style-src 'self' 'unsafe-inline'; "
        "img-src 'self' data:; "
        "connect-src 'self' ws: wss:; "
        "object-src 'none'; base-uri 'none'; frame-ancestors 'none'; "
        "form-action 'self'"
    )
    response.headers["Referrer-Policy"] = "no-referrer"
    response.headers["X-Content-Type-Options"] = "nosniff"
    response.headers["X-Frame-Options"] = "DENY"
    return response


# Added last, so it is the outermost layer: everything inside, routes and
# WebSockets alike, sees the client and scheme it settles.
app.add_middleware(ForwardedPeerMiddleware)


class CommandRequest(BaseModel):
    command: str


class AnnounceRequest(BaseModel):
    message: str


class WizinfoRequest(BaseModel):
    message: str
    level: Optional[int] = None


# Typographic punctuation an operator pastes, in the ASCII the game
# writes instead. Clients are told ISO-8859-1, so the UTF-8 bytes of an
# em dash reached players as three Latin-1 characters.
QUEUE_ASCII_REPLACEMENTS = {
    "\u2014": "--", "\u2013": "-", "\u2012": "-", "\u2010": "-", "\u2011": "-",
    "\u2018": "'", "\u2019": "'", "\u201a": "'", "\u201b": "'",
    "\u201c": '"', "\u201d": '"', "\u201e": '"',
    "\u2026": "...", "\u00a0": " ", "\u2022": "*",
}


def validated_queue_payload(value: str, label: str, max_length: int) -> str:
    """Validate one payload field for the line-oriented queue protocol."""
    for fancy, plain in QUEUE_ASCII_REPLACEMENTS.items():
        value = value.replace(fancy, plain)
    value = value.strip()
    if not value:
        raise HTTPException(status_code=400, detail=f"{label} cannot be empty")
    if len(value) > max_length:
        raise HTTPException(
            status_code=400,
            detail=f"{label} cannot exceed {max_length} characters",
        )
    if "|" in value or any(ord(char) < 32 or ord(char) == 127 for char in value):
        raise HTTPException(
            status_code=400,
            detail=f"{label} contains unsupported control characters",
        )
    if not value.isascii():
        raise HTTPException(
            status_code=400,
            detail=f"{label} must be plain ASCII: the game sends only ASCII",
        )
    return value


def append_queue_action(line: str) -> None:
    """Append a validated action and translate filesystem errors for the API."""
    try:
        require_queue_writer().append(line)
    except ValueError as exc:
        raise HTTPException(status_code=400, detail=str(exc)) from exc
    except OSError as exc:
        raise HTTPException(status_code=503, detail="Command queue unavailable") from exc


def telnet_negotiation_responses(data: bytes) -> bytes:
    """Build minimal Telnet replies for the browser-to-MUD bridge."""
    replies = bytearray()
    index = 0
    while index + 2 < len(data):
        if data[index] != TELNET_IAC:
            index += 1
            continue
        command = data[index + 1]
        option = data[index + 2]
        if command == TELNET_WILL:
            reply = TELNET_DO if option in TELNET_SUPPORTED_SERVER_OPTIONS else TELNET_DONT
        elif command == TELNET_WONT:
            reply = TELNET_DONT
        elif command in (TELNET_DO, TELNET_DONT):
            reply = TELNET_WONT
        else:
            index += 2
            continue
        replies.extend((TELNET_IAC, reply, option))
        index += 3
    return bytes(replies)


def websocket_origin_allowed(websocket: WebSocket) -> bool:
    """Allow native clients and same-origin browsers, plus explicit origins."""
    origin = websocket.headers.get("origin")
    if not origin:
        return True
    normalized_origin = origin.rstrip("/").lower()
    if normalized_origin in WEB_ALLOWED_ORIGINS:
        return True
    parsed = urlparse(origin)
    request_host = websocket.headers.get("host", "").lower()
    return parsed.scheme in {"http", "https"} and parsed.netloc.lower() == request_host


# Class stat weights for Best Gear scoring.
#
# These are DAMAGE-FORWARD on purpose: a recommendation should rank an item
# above another mainly because it makes you hit harder, not because it pads
# your hit points.  The one trap to design around is MAGNITUDE.  Hit points
# and mana roll onto gear in large numbers -- tens to hundreds -- while
# hitroll, damroll and the six stats roll in single digits.  Score each by a
# flat per-point weight and a fat +60 hp roll (60 x anything) buries a real
# +6 damroll upgrade every time, which is exactly the "it keeps recommending
# HP" complaint.
#
# So the survivability stats carry deliberately small per-point weights, and
# the damage stats -- hitroll, damroll, and each class's prime
# fighting/casting stat -- carry large ones.  The arithmetic then lands where
# it should: an ordinary damage upgrade outranks an ordinary hp roll, but a
# genuinely huge hp bump (say +150) still wins over a marginal damage gain.
# Constitution only feeds hp for every class (the monk's fists scale with
# level and skill, not CON), so it is weighted like hp.  A caster's spell
# damage is set by level, not INT: gear buys a caster more casts (mana, and
# INT/WIS for mana and practices at each level), not harder ones.  Backstab
# multiplies the weapon's dice, never damroll.  (wiki/gear-guide.md has the
# formulas; corrected 2026-12-02.)  Weapon dice are scaled by the class's
# melee weight below, so a weapon matters to a fighter and barely moves a
# caster.

CLASS_WEIGHTS = {
    "mage": {
        # Pure caster: damage is set by level, so gear buys more casts.
        "intelligence": 1.6,      # Prime: mana at each level, learning
        "wisdom": 1.0,            # Practices and some mana at each level
        "mana": 0.6,              # More casts; large magnitude -> modest per-point
        "save vs spell": 0.8,     # Resist enemy spells
        "dexterity": 0.4,         # AC
        "constitution": 0.35,     # Fewest hp of any class: hp matter
        "hit points": 0.18,       # Large magnitude -> small per-point
        "hitroll": 0.1,           # Spells use neither
        "damroll": 0.1,           # Spells use neither
        "strength": 0.1,          # Carry capacity only
    },
    "cleric": {
        # Half caster, half mace: WIS, then mana, then the mace.
        "wisdom": 2.5,            # Prime: practices, mana at each level
        "hitroll": 1.5,           # Mace blows land
        "damroll": 1.5,           # Every landed mace blow
        "strength": 0.8,          # Bonus hit/dam
        "save vs spell": 0.8,     # Resist debuffs
        "mana": 0.5,              # More casts; large magnitude
        "dexterity": 0.3,         # AC benefit
        "intelligence": 0.3,      # Minor mana benefit
        "constitution": 0.25,     # Survivability (hp) only
        "hit points": 0.15,       # Large magnitude -> small per-point
    },
    "thief": {
        # Melee DPS: backstab multiplies the weapon's DICE, never damroll.
        "hitroll": 4.0,           # Critical for backstab to land
        "damroll": 3.0,           # Every other blow (not the stab's multiplier)
        "dexterity": 3.0,         # Prime: AC, item count, resisting bash/trip
        "strength": 1.8,          # Bonus hit/dam
        "save vs spell": 0.4,     # Some spell resist
        "constitution": 0.3,      # Survivability (hp) only
        "hit points": 0.2,        # Large magnitude -> small per-point
        "intelligence": 0.2,      # Minor
        "wisdom": 0.2,            # Minor
        "mana": 0.0,              # Thieves don't cast
    },
    "warrior": {
        # Pure melee: damage first, hp is a tie-breaker.
        "hitroll": 4.0,           # Must hit to deal damage
        "damroll": 4.0,           # Direct damage boost
        "strength": 2.5,          # Bonus hit/dam via str_app
        "dexterity": 1.0,         # AC, parry
        "save vs spell": 0.4,     # Some magic resist
        "constitution": 0.3,      # Survivability (hp) only
        "hit points": 0.2,        # Large magnitude -> small per-point
        "wisdom": 0.1,            # Useless
        "intelligence": 0.1,      # Useless
        "mana": 0.0,              # Warriors don't cast
    },
    "monk": {
        # Unarmed fighter: fists scale with level and skill, not CON.
        "hitroll": 4.0,           # Need to hit
        "damroll": 4.0,           # Every fist blow
        "dexterity": 2.0,         # Keeps blows off you: AC and dodge
        "strength": 1.8,          # Bonus hit/dam
        "constitution": 0.4,      # Prime stat, but it feeds hp, not fists
        "save vs spell": 0.4,     # Magic resist
        "hit points": 0.2,        # Large magnitude -> small per-point
        "mana": 0.2,              # Iron skin and steel fist
        "wisdom": 0.3,            # Minor
        "intelligence": 0.2,      # Minor
    },
    "necromancer": {
        # Dark caster: damage is set by level; no melee skills; undead fight
        # with their own figures, so gear buys casts and survival.
        "intelligence": 1.6,      # Prime: mana at each level, learning
        "wisdom": 1.0,            # Practices and some mana at each level
        "mana": 0.6,              # More casts
        "save vs spell": 0.8,     # Resist enemy magic
        "dexterity": 0.4,         # AC
        "constitution": 0.35,     # Few hp: hp matter
        "hit points": 0.18,       # Large magnitude -> small per-point
        "hitroll": 0.1,           # No melee skills
        "damroll": 0.1,           # No melee skills
        "strength": 0.1,          # Minor
    },
}

# Race flag mapping
RACE_FLAGS = {
    "human": "human-only",
    "elf": "elf-only",
    "dwarf": "dwarf-only",
    "hobbit": "halfling-only",
    "saurian": "saurian-only",
}

CLASS_NAMES = ["mage", "cleric", "thief", "warrior", "monk", "necromancer"]
GUILD_NAMES = ["mage", "cleric", "thief", "warrior", "monk", "necromancer",
               "?", "?", "?", "?", "any", "none"]
RACE_NAMES  = ["human", "elf", "dwarf", "hobbit", "saurian"]
WEAR_SLOT_NAMES = {
    0:  "Light",       1:  "Left Finger",  2:  "Right Finger",
    3:  "Neck (1st)",  4:  "Neck (2nd)",   5:  "Body",
    6:  "Head",        7:  "Legs",         8:  "Feet",
    9:  "Hands",       10: "Arms",         11: "Shield",
    12: "About Body",  13: "Waist",        14: "Left Wrist",
    15: "Right Wrist", 16: "Wielded",      17: "Held",
}

# The gear finder's slots: every place the game equips, in wear-location
# order (WEAR_LIGHT .. WEAR_HOLD), each with the wear flag that lets an
# item go there. Rings, necks and wrists are pairs: the second of each is
# ranked without the first one's top pick, so the best two differ.
GEAR_FINDER_SLOTS = [
    ("light",  "Light"),
    ("finger", "Left Finger"),
    ("finger", "Right Finger"),
    ("neck",   "Neck (1st)"),
    ("neck",   "Neck (2nd)"),
    ("body",   "Body"),
    ("head",   "Head"),
    ("legs",   "Legs"),
    ("feet",   "Feet"),
    ("hands",  "Hands"),
    ("arms",   "Arms"),
    ("shield", "Shield"),
    ("about",  "About Body"),
    ("waist",  "Waist"),
    ("wrist",  "Left Wrist"),
    ("wrist",  "Right Wrist"),
    ("wield",  "Wielded"),
    ("hold",   "Held"),
]
# apply_ac() in handler.c: armour counts three times on the body, twice on
# the head, the legs and about the body, and once anywhere else.
GEAR_AC_MULTIPLIER = {"body": 3, "head": 2, "legs": 2, "about": 2}
ITEM_TYPE_LIGHT = 1
ITEM_TYPE_WEAPON = 5
ITEM_TYPE_ARMOR = 9

SEX_NAMES = ["neutral", "male", "female"]
PLAYER_NAME_RE = re.compile(r"^[A-Za-z]{1,20}$")
ALIGN_NAMES = [
    (-1000, -700, "Diabolic"),
    (-700,  -350, "Evil"),
    (-350,  -100, "Mean"),
    (-100,   100, "Neutral"),
    ( 100,   350, "Kind"),
    ( 350,   700, "Good"),
    ( 700,  1000, "Angelic"),
]

def align_str(alig: int) -> str:
    for lo, hi, label in ALIGN_NAMES:
        if lo <= alig < hi:
            return label
    return "Angelic" if alig >= 700 else "Diabolic"


# Characters not seen in two years, moved here by the game at boot
# (src/save.c, PLAYER_ARCHIVE_DIR); a login moves one back. The website's
# player search finds them too, marked archived (owner, 2026-11-24).
PLAYER_ARCHIVE_SUBDIR = "archive"


def _player_names_in(folder: Path) -> list[str]:
    try:
        return [
            p.name for p in folder.iterdir()
            if PLAYER_NAME_RE.fullmatch(p.name) and p.is_file() and not p.is_symlink()
        ]
    except OSError:
        return []


def resolve_player_path(name: str) -> Path | None:
    """Resolve a valid player name without changing its filename casing:
    the live file, or else the archived one."""
    if not PLAYER_NAME_RE.fullmatch(name):
        return None
    for folder in (PLAYER_PATH, PLAYER_PATH / PLAYER_ARCHIVE_SUBDIR):
        found = _resolve_player_in(folder, name)
        if found is not None:
            return found
    return None


def _resolve_player_in(folder: Path, name: str) -> Path | None:
    try:
        direct = folder / name
        if direct.is_file() and not direct.is_symlink():
            return direct
        folded = name.casefold()
        for candidate in folder.iterdir():
            if (
                candidate.name.casefold() == folded
                and PLAYER_NAME_RE.fullmatch(candidate.name)
                and candidate.is_file()
                and not candidate.is_symlink()
            ):
                return candidate
    except OSError:
        return None
    return None


def parse_player_file(name: str) -> dict | None:
    """Parse a MUD player file and return a structured dict."""
    path = resolve_player_path(name)
    if path is None:
        return None
    cname = path.name

    data: dict = {
        "name": cname, "race": "human", "sex": 1,
        "archived": path.parent.name == PLAYER_ARCHIVE_SUBDIR and path.parent.parent == PLAYER_PATH,
        "class_num": 0, "class_name": "mage",
        "guild_num": 11, "guild_name": "none",
        "level": 1,
        "hp_cur": 0, "hp_max": 0,
        "mana_cur": 0, "mana_max": 0,
        "mv_cur": 0, "mv_max": 0,
        "str_base": 13, "int_base": 13, "wis_base": 13, "dex_base": 13, "con_base": 13,
        "lck_base": 10,
        "str_mod": 0,  "int_mod": 0,  "wis_mod": 0,  "dex_mod": 0,  "con_mod": 0,
        "lck_mod": 0,
        "ac_pierce": 0, "ac_slash": 0, "ac_bash": 0, "ac_exotic": 0,
        "hitroll": 0, "damroll": 0, "exp": 0,
        "practices": 0, "trains": 0, "quest_points": 0,
        "alignment": 0, "title": "", "description": "",
        "gold": 0, "platinum": 0, "num_remorts": 0,
        "skills": [], "affects": [],
        "equipment": [],  # worn items (Wear >= 0)
        "inventory": [],  # carried items (Wear == -1)
        "stash": [],      # the objects after #STASH
    }

    try:
        text = path.read_text(encoding="latin-1")
    except Exception:
        return None

    # The file is sections, in save.c's order: #PLAYER ... End, the
    # carried objects (#O ... End), the pet (#PET ... End), #STASH and the
    # stash's objects, #END. Each section is tracked on its own: the player
    # block used to stay open until an #O happened to close it, so a
    # character carrying nothing read their pet's Name, HMV and Attr as
    # their own (audit, 2026-10-21).
    in_player = False
    in_object = False
    in_stash = False
    cur_obj: dict[str, Any] = {}
    collecting_desc = False
    desc_lines: list[str] = []

    def file_object(obj: dict) -> None:
        if in_stash:
            data["stash"].append(obj)
        elif obj.get("wear", -1) >= 0:
            data["equipment"].append(obj)
        else:
            data["inventory"].append(obj)

    for line in text.splitlines():
        ls = line.strip()

        if collecting_desc and in_player:
            pass                     # a description line, whatever it holds
        elif ls == "#PLAYER":
            in_player = True
            in_object = False
            continue
        elif ls == "#END":
            if in_object and cur_obj:
                file_object(cur_obj)
            break
        elif ls == "#O":
            if in_object and cur_obj:
                file_object(cur_obj)
            cur_obj = {}
            in_object = True
            in_player = False
            continue
        elif ls.startswith("#") and not in_object:
            # #PET, #STASH or anything newer: not the player's own fields.
            in_player = False
            if ls == "#STASH":
                in_stash = True
            continue
        elif in_player and ls == "End":
            in_player = False
            continue

        if in_object:
            parts = ls.split()
            if not parts:
                continue
            k = parts[0]
            if k == "Vnum"   and len(parts) >= 2: cur_obj["vnum"] = int(parts[1])
            elif k == "Wear" and len(parts) >= 2: cur_obj["wear"] = int(parts[1])
            elif k == "Lev"  and len(parts) >= 2: cur_obj["level"] = int(parts[1])
            elif k == "End":
                if cur_obj:
                    file_object(cur_obj)
                cur_obj = {}
                in_object = False
            continue

        if in_player:
            if collecting_desc:
                if ls.endswith("~"):
                    # Don't append the terminator line; just strip trailing ~
                    tail = line.rstrip()
                    if tail.rstrip("~").strip():  # non-empty content before ~
                        desc_lines.append(tail.rstrip().rstrip("~"))
                    # Strip trailing blank lines caused by bare \r in CRLF files
                    while desc_lines and not desc_lines[-1].strip():
                        desc_lines.pop()
                    data["description"] = "\n".join(desc_lines)
                    collecting_desc = False
                    desc_lines = []
                else:
                    desc_lines.append(line.rstrip())
                continue

            parts = ls.split()
            if not parts:
                continue
            k = parts[0]

            try:
                if   k == "Name"      and len(parts) >= 2: data["name"] = parts[1].rstrip("~")
                elif k == "Race"      and len(parts) >= 2: data["race"] = parts[1].rstrip("~").lower()
                elif k == "Sex"       and len(parts) >= 2: data["sex"] = int(parts[1])
                elif k == "Cla"       and len(parts) >= 2:
                    cn = int(parts[1])
                    data["class_num"] = cn
                    data["class_name"] = CLASS_NAMES[cn] if 0 <= cn < len(CLASS_NAMES) else "unknown"
                elif k == "Gui"       and len(parts) >= 2:
                    gn = int(parts[1])
                    data["guild_num"] = gn
                    data["guild_name"] = GUILD_NAMES[gn] if 0 <= gn < len(GUILD_NAMES) else "unknown"
                elif k == "Levl"      and len(parts) >= 2: data["level"] = int(parts[1])
                elif k == "HMV"       and len(parts) >= 7:
                    data["hp_cur"]   = int(parts[1]); data["hp_max"]   = int(parts[2])
                    data["mana_cur"] = int(parts[3]); data["mana_max"] = int(parts[4])
                    data["mv_cur"]   = int(parts[5]); data["mv_max"]   = int(parts[6])
                elif k == "Attr"      and len(parts) >= 6:
                    data["str_base"] = int(parts[1]); data["int_base"] = int(parts[2])
                    data["wis_base"] = int(parts[3]); data["dex_base"] = int(parts[4])
                    data["con_base"] = int(parts[5])
                    # Luck, the sixth (2026-12-03); older files have five
                    # and load at the neutral 10.
                    if len(parts) >= 7: data["lck_base"] = int(parts[6])
                elif k == "AMod"      and len(parts) >= 6:
                    data["str_mod"]  = int(parts[1]); data["int_mod"]  = int(parts[2])
                    data["wis_mod"]  = int(parts[3]); data["dex_mod"]  = int(parts[4])
                    data["con_mod"]  = int(parts[5])
                    if len(parts) >= 7: data["lck_mod"] = int(parts[6])
                elif k == "ACs"       and len(parts) >= 5:
                    data["ac_pierce"] = int(parts[1]); data["ac_slash"]  = int(parts[2])
                    data["ac_bash"]   = int(parts[3]); data["ac_exotic"] = int(parts[4])
                elif k == "Hit"       and len(parts) >= 2: data["hitroll"]     = int(parts[1])
                elif k == "Dam"       and len(parts) >= 2: data["damroll"]     = int(parts[1])
                elif k == "Exp"       and len(parts) >= 2: data["exp"]         = int(parts[1])
                elif k == "Prac"      and len(parts) >= 2: data["practices"]   = int(parts[1])
                elif k == "Trai"      and len(parts) >= 2: data["trains"]      = int(parts[1])
                elif k == "QuestPnts" and len(parts) >= 2: data["quest_points"] = int(parts[1])
                elif k == "Alig"      and len(parts) >= 2: data["alignment"]   = int(parts[1])
                elif k == "NewGold"   and len(parts) >= 2: data["gold"]       = int(parts[1])
                elif k == "NewPlat"   and len(parts) >= 2: data["platinum"]   = int(parts[1])
                elif k == "NumRemorts" and len(parts) >= 2: data["num_remorts"] = int(parts[1])
                elif k == "Titl":
                    data["title"] = ls[5:].strip().rstrip("~")
                elif k == "Desc":
                    rest = ls[5:].strip()
                    if rest.endswith("~"):
                        data["description"] = rest[:-1]
                    elif rest:
                        desc_lines = [line[5:].rstrip()]  # preserve original indentation
                        collecting_desc = True
                    else:
                        desc_lines = []
                        collecting_desc = True
                elif k == "Sk" and len(parts) >= 3:
                    skill_pct = int(parts[1])
                    skill_name = " ".join(parts[2:]).strip("'")
                    data["skills"].append({"name": skill_name, "pct": skill_pct})
                elif k == "AffD":
                    aff_line = ls[5:].strip()
                    if aff_line.startswith("'"):
                        end_q = aff_line.find("'", 1)
                        spell_name = aff_line[1:end_q] if end_q > 0 else aff_line
                        rest_parts = aff_line[end_q+2:].split() if end_q > 0 else []
                    else:
                        sp = aff_line.split()
                        spell_name = sp[0] if sp else ""
                        rest_parts = sp[1:]
                    # save.c format: 'name' level duration modifier location bitvec bitvec2
                    # rest_parts[0]=level  [1]=duration  [2]=modifier  [3]=location
                    aff: dict[str, Any] = {"spell": spell_name}
                    if len(rest_parts) >= 4:
                        aff["level"]    = int(rest_parts[0])
                        aff["duration"] = int(rest_parts[1])
                        aff["modifier"] = int(rest_parts[2])
                        loc_id = int(rest_parts[3])
                        aff["location"] = APPLY_LOCATIONS.get(loc_id, str(loc_id))
                    data["affects"].append(aff)
            except (ValueError, IndexError):
                pass  # Silently skip malformed lines

    # Compute totals
    data["str_total"] = data["str_base"] + data["str_mod"]
    data["int_total"] = data["int_base"] + data["int_mod"]
    data["wis_total"] = data["wis_base"] + data["wis_mod"]
    data["dex_total"] = data["dex_base"] + data["dex_mod"]
    data["con_total"] = data["con_base"] + data["con_mod"]
    data["lck_total"] = data["lck_base"] + data["lck_mod"]

    # Enrich equipment items with area parser data
    for item in data["equipment"]:
        vnum = item.get("vnum", 0)
        item["wear_slot"] = WEAR_SLOT_NAMES.get(item.get("wear", -1), "Unknown")
        obj = parser.objects.get(vnum)
        if obj:
            item["name"]      = obj.short_desc
            item["item_type"] = obj.item_type
            item["area"]      = obj.area_name
            item["affects"]   = decode_applies(obj.affects)
        else:
            item["name"]      = f"Unknown Item #{vnum}"
            item["item_type"] = "?"
            item["area"]      = "Unknown"
            item["affects"]   = []

    # Don't expose inventory — can be 500+ items and is not used by the UI
    del data["inventory"]
    del data["stash"]

    return data


def load_area_parser(area_path: Path) -> AreaParser:
    """Create and populate an AreaParser for the configured area directory."""
    loaded_parser = AreaParser(area_path)
    try:
        loaded_parser.parse_all()
    except Exception as e:
        print(f"Warning: Failed to parse areas from {area_path}: {e}")
    return loaded_parser


# The lifespan loads this parser once startup arguments and environment values
# are final. Keeping import side effects light also makes tests and tooling fast.
parser = AreaParser(AREA_PATH)
AREA_MAP_CACHE: Dict[str, Dict[str, Any]] = {}
AREA_HEALTH_CACHE: Optional[Dict[str, Any]] = None


def current_area_health() -> Dict[str, Any]:
    global AREA_HEALTH_CACHE
    if AREA_HEALTH_CACHE is None:
        AREA_HEALTH_CACHE = build_area_health(parser, AREA_PATH)
    return AREA_HEALTH_CACHE


# Area-health findings the website does not list (owner, 2026-12-04): rooms
# cut off from the rest of their area and exits with no destination are
# known and deliberate in the old areas. scripts/area_lint.py and
# validate.sh still report them; only the page and its counts leave them out.
# Owner, 2026-12-04: the website's area warnings leave out everything
# about rooms and items (area_lint still reports them all).
WEB_HIDDEN_AREA_ISSUES = frozenset({
    # Rooms and their exits.
    "disconnected-area-rooms",
    "restricted-isolated-rooms",
    "exit-placeholder",
    "exit-target-missing",
    "exit-target-invalid",
    "one-way-exit",
    "area-has-no-rooms",
    # Items.
    "object-has-no-source",
})
# A vnum defined twice is hidden too when it is a room's or an item's.
WEB_HIDDEN_DUPLICATE_SECTIONS = frozenset({"rooms", "objects"})


def web_hides_area_issue(issue: Dict[str, Any]) -> bool:
    if issue.get("code") in WEB_HIDDEN_AREA_ISSUES:
        return True
    if issue.get("code") == "duplicate-vnum":
        section = str((issue.get("detail") or {}).get("section", "")).strip("#").lower()
        return section in WEB_HIDDEN_DUPLICATE_SECTIONS
    return False


def web_area_health(report: Dict[str, Any]) -> Dict[str, Any]:
    """The area-health report as the website shows it, without the hidden codes."""
    issues = [issue for issue in report.get("issues", [])
              if not web_hides_area_issue(issue)]
    severities = {"critical": 0, "warning": 0, "info": 0}
    for issue in issues:
        if issue.get("severity") in severities:
            severities[issue["severity"]] += 1
    summary = dict(report.get("summary", {}))
    summary["issues"] = len(issues)
    summary["by_severity"] = severities
    return {"summary": summary, "issues": issues}


# Telnet bytes needed to ask the game for MSSP. The game sends WILL MSSP
# on connect and answers a DO with its status block.
_IAC, _SE, _SB, _DO = 255, 240, 250, 253
_TELOPT_MSSP = 70
_MSSP_VAR, _MSSP_VAL = 1, 2

# One short loopback probe answers both "is the game up" and "how many are
# playing", and the status endpoint asks both. Hold the answer briefly so
# a five-second dashboard poll does not open two connections each time.
_GAME_PROBE_TTL = 2.0
_GAME_PROBE_CACHE: tuple[float, bool, Optional[int]] | None = None


def _parse_mssp(payload: bytes) -> Dict[str, str]:
    """Decode an MSSP subnegotiation body into a plain dict."""
    out: Dict[str, str] = {}
    for chunk in payload.split(bytes([_MSSP_VAR])):
        if not chunk or bytes([_MSSP_VAL]) not in chunk:
            continue
        name, _, value = chunk.partition(bytes([_MSSP_VAL]))
        out[name.decode("latin-1", "replace")] = value.decode("latin-1", "replace")
    return out


def probe_game(timeout: float = 1.0) -> tuple[bool, Optional[int]]:
    """(reachable, players) from one connection to the game port.

    players is the game's own count of descriptors in CON_PLAYING, or None
    if it did not answer in time. Never raises.
    """
    global _GAME_PROBE_CACHE

    now = time.monotonic()
    if _GAME_PROBE_CACHE is not None and now - _GAME_PROBE_CACHE[0] < _GAME_PROBE_TTL:
        return _GAME_PROBE_CACHE[1], _GAME_PROBE_CACHE[2]

    reachable = False
    players: Optional[int] = None
    try:
        with socket.create_connection((MUD_HOST, MUD_PORT), timeout=timeout) as sock:
            reachable = True
            sock.sendall(bytes([_IAC, _DO, _TELOPT_MSSP]))
            sock.settimeout(timeout)

            deadline = time.monotonic() + timeout
            buf = b""
            marker = bytes([_IAC, _SB, _TELOPT_MSSP])
            end = bytes([_IAC, _SE])
            while time.monotonic() < deadline and len(buf) < 65536:
                try:
                    chunk = sock.recv(4096)
                except OSError:
                    break
                if not chunk:
                    break
                buf += chunk
                start = buf.find(marker)
                if start < 0:
                    continue
                stop = buf.find(end, start + len(marker))
                if stop < 0:
                    continue
                fields = _parse_mssp(buf[start + len(marker):stop])
                raw = fields.get("PLAYERS", "")
                if raw.strip().lstrip("-").isdigit():
                    players = max(0, int(raw.strip()))
                break
    except OSError:
        reachable = False

    _GAME_PROBE_CACHE = (now, reachable, players)
    return reachable, players


def read_process_health() -> dict[str, bool]:
    """Return runtime reachability without probing the dashboard itself."""
    mud_online, _players = probe_game(timeout=0.5)
    return {
        "merc": mud_online,
        # Serving this request proves the web process is available. Probing a
        # separately configured port gave false negatives for --port launches.
        "webadmin": True,
    }


def game_process_uptime() -> float | None:
    """Seconds the game process has been running, or None if not found.

    The host's uptime says when the Pi last rebooted, which is a different
    question: the game restarts on every deploy and the hardware does not.
    """
    try:
        for entry in Path("/proc").iterdir():
            if not entry.name.isdigit():
                continue
            try:
                command = (entry / "comm").read_text(encoding="ascii").strip()
            except OSError:
                continue
            if command not in ("merc", "rom"):
                continue
            started = entry.stat().st_mtime
            return max(0.0, time.time() - started)
    except OSError:
        pass
    return None


def players_online() -> Dict[str, Any]:
    """Who the journal thinks is connected, bounded by the game's own count.

    A session that ends without a recorded close leaves a stale connect in
    the journal, so the names alone over-report -- only ever upward. The
    game counts descriptors in CON_PLAYING and publishes that over MSSP,
    and that number is the authority on how many; the names explain who.

    `source` says which it is: "game" when the count came from the game,
    "journal" when the game could not be asked and the names are all there
    is. A deploy gate wants "game", and should treat "journal" as an
    upper bound rather than a reading.
    """
    names: list[str] = []
    try:
        rows = parse_login_journal(LOGIN_JOURNAL)
    except OSError:
        rows = []

    # parse_login_journal yields file order, oldest first, so the last row
    # seen for a name is its most recent event, and later rows are the more
    # recent sessions.
    latest: Dict[str, str] = {}
    order: list[str] = []
    for row in rows:
        name = row.get("name")
        event = row.get("event")
        if name and event:
            if name not in latest:
                order.append(name)
            latest[name] = event
    open_names = [name for name in order
                  if latest[name] in ("connect", "new", "reconnect")]

    _reachable, playing = probe_game()

    if playing is None:
        return {"names": sorted(open_names), "count": len(open_names),
                "source": "journal"}

    # The game is the authority. Where the journal has kept more names than
    # there are players, the stale ones are the older sessions, so trust
    # the most recent few; where it has fewer, the names simply cannot say
    # who the rest are.
    if playing < len(open_names):
        open_names = open_names[len(open_names) - playing:]

    return {"names": sorted(open_names), "count": playing, "source": "game"}


def file_status(path: Path) -> Dict[str, Any]:
    """Return non-sensitive metadata for an operator-visible runtime file."""
    try:
        stat = path.stat()
    except OSError:
        return {"exists": False, "size_bytes": 0, "modified": None}
    return {
        "exists": path.is_file(),
        "size_bytes": stat.st_size,
        "modified": stat.st_mtime,
    }


def pending_queue_status(path: Path, max_bytes: int = 1024 * 1024) -> Dict[str, Any]:
    """Count queued actions without exposing their privileged payloads."""
    metadata = file_status(path)
    if not metadata["exists"]:
        return {**metadata, "pending_actions": 0, "truncated": False, "readable": True}

    try:
        with path.open("rb") as queue_file:
            payload = queue_file.read(max_bytes + 1)
    except OSError:
        return {**metadata, "pending_actions": 0, "truncated": False, "readable": False}

    truncated = len(payload) > max_bytes
    visible = payload[:max_bytes]
    pending = sum(1 for line in visible.splitlines() if line.strip())
    return {
        **metadata,
        "pending_actions": pending,
        "truncated": truncated,
        "readable": True,
    }


def backup_records() -> list[Dict[str, Any]]:
    if not BACKUP_PATH.is_dir():
        return []

    backups: list[Dict[str, Any]] = []
    for path in BACKUP_PATH.glob("*.tar.gz"):
        try:
            if path.is_symlink() or not path.is_file():
                continue
            stat = path.stat()
        except OSError:
            # A backup can be pruned between directory enumeration and stat.
            continue
        backups.append(
            {
                "name": path.name,
                "size_bytes": stat.st_size,
                "modified": stat.st_mtime,
            }
        )

    backups.sort(key=lambda item: item["modified"], reverse=True)
    return backups


def player_save_summary(limit: int = 8) -> Dict[str, Any]:
    players: list[Dict[str, Any]] = []
    try:
        candidates = PLAYER_PATH.iterdir()
        for path in candidates:
            try:
                if (
                    not PLAYER_NAME_RE.fullmatch(path.name)
                    or path.is_symlink()
                    or not path.is_file()
                ):
                    continue
                stat = path.stat()
            except OSError:
                continue
            players.append({"name": path.name, "modified": stat.st_mtime})
    except OSError:
        return {"count": 0, "recent": []}

    players.sort(key=lambda item: item["modified"], reverse=True)
    return {"count": len(players), "recent": players[:limit]}


def admin_status_snapshot() -> Dict[str, Any]:
    backups = backup_records()
    return {
        "generated": time.time(),
        "runtime": read_process_health(),
        "online": players_online(),
        "game_uptime_seconds": game_process_uptime(),
        "queue": pending_queue_status(QUEUE_PATH),
        "backups": {
            "count": len(backups),
            "latest": backups[0] if backups else None,
        },
        "players": player_save_summary(),
        "activity": {
            "log": file_status(DEFAULT_LOG),
            "events": file_status(EVENT_LOG),
        },
    }


def safe_host_text(value: Any, limit: int = 1200) -> str:
    """Return bounded printable text suitable for the host-status response."""
    text = str(value or "")
    printable = "".join(
        character if character in "\t\n" or ord(character) >= 32 else " "
        for character in text
    )
    return printable[:limit]


def run_host_command(
    arguments: tuple[str, ...], timeout: float = 4.0
) -> Optional[subprocess.CompletedProcess[str]]:
    """Run one fixed telemetry command without a shell or caller-controlled arguments."""
    if not arguments or arguments[0] not in HOST_COMMANDS:
        return None
    executable = shutil.which(arguments[0])
    if not executable:
        return None
    environment = os.environ.copy()
    environment.update({"LANG": "C", "LC_ALL": "C"})
    try:
        result = subprocess.run(
            (executable, *arguments[1:]),
            cwd=REPOSITORY_ROOT if arguments[0] == "git" else None,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            timeout=timeout,
            check=False,
            env=environment,
        )
    except (OSError, subprocess.SubprocessError):
        return None
    if len(result.stdout) > HOST_COMMAND_OUTPUT_LIMIT:
        result.stdout = result.stdout[:HOST_COMMAND_OUTPUT_LIMIT]
    return result


def parse_systemctl_records(output: str) -> Dict[str, Dict[str, str]]:
    records: Dict[str, Dict[str, str]] = {}
    for block in re.split(r"\n\s*\n", output.strip()):
        values: Dict[str, str] = {}
        for line in block.splitlines():
            key, separator, value = line.partition("=")
            if separator and key:
                values[key] = safe_host_text(value, 500)
        unit_id = values.get("Id", "")
        if unit_id:
            records[unit_id] = values
    return records


def systemd_unit_status(
    units: tuple[str, ...], timer: bool = False
) -> Optional[list[Dict[str, Any]]]:
    properties = (
        "Id,Description,LoadState,ActiveState,SubState,Result,LastTriggerUSec,NextElapseUSecRealtime"
        if timer
        else "Id,Description,LoadState,ActiveState,SubState,Result,MainPID,NRestarts,ActiveEnterTimestamp,ExecMainStatus"
    )
    result = run_host_command((
        "systemctl", "show", *units, "--no-pager", f"--property={properties}",
    ))
    if result is None or (result.returncode != 0 and not result.stdout.strip()):
        return None
    records = parse_systemctl_records(result.stdout)
    statuses: list[Dict[str, Any]] = []
    for unit in units:
        values = records.get(unit, {})
        status: Dict[str, Any] = {
            "unit": unit,
            "description": values.get("Description", ""),
            "load_state": values.get("LoadState", "not-found"),
            "active_state": values.get("ActiveState", "unknown"),
            "sub_state": values.get("SubState", "unknown"),
            "result": values.get("Result", ""),
        }
        if timer:
            status.update({
                "last_trigger": values.get("LastTriggerUSec", ""),
                "next_trigger": values.get("NextElapseUSecRealtime", ""),
            })
        else:
            status.update({
                "pid": int(values.get("MainPID", "0")) if values.get("MainPID", "0").isdigit() else 0,
                "restarts": int(values.get("NRestarts", "0")) if values.get("NRestarts", "0").isdigit() else 0,
                "since": values.get("ActiveEnterTimestamp", ""),
                "exit_status": values.get("ExecMainStatus", ""),
            })
        statuses.append(status)
    return statuses


def parse_journal_output(output: str, default_source: str = "") -> list[Dict[str, Any]]:
    entries: list[Dict[str, Any]] = []
    for line in output.splitlines():
        try:
            record = json.loads(line)
        except (TypeError, ValueError):
            continue
        if not isinstance(record, dict):
            continue
        message = record.get("MESSAGE", "")
        if isinstance(message, list):
            message = " ".join(str(part) for part in message)
        timestamp_text = str(record.get("__REALTIME_TIMESTAMP", ""))
        timestamp = int(timestamp_text) / 1_000_000 if timestamp_text.isdigit() else 0
        source = default_source or record.get("_SYSTEMD_UNIT") or record.get("SYSLOG_IDENTIFIER")
        entries.append({
            "timestamp": timestamp,
            "source": safe_host_text(source, 100),
            "priority": safe_host_text(record.get("PRIORITY", ""), 10),
            "message": safe_host_text(message),
            "boot_id": safe_host_text(record.get("_BOOT_ID", ""), 40)[:12],
        })
    return entries


def host_journal_status() -> Optional[list[Dict[str, Any]]]:
    arguments = [
        "journalctl", "--output=json", "--no-pager", "--lines=160", "--since=-7 days",
    ]
    for unit in HOST_JOURNAL_UNITS:
        arguments.extend(("--unit", unit))
    result = run_host_command(tuple(arguments), timeout=6.0)
    if result is None or result.returncode != 0:
        return None
    entries = parse_journal_output(result.stdout)

    shutdowns = run_host_command((
        "journalctl", "--identifier=systemd-shutdown", "--output=json", "--no-pager",
        "--lines=20", "--since=-30 days",
    ))
    if shutdowns is not None and shutdowns.returncode == 0:
        entries.extend(parse_journal_output(shutdowns.stdout, "systemd-shutdown"))
    entries.sort(key=lambda item: item["timestamp"])
    return entries[-180:]


def boot_history_status() -> Optional[list[Dict[str, str]]]:
    result = run_host_command(("journalctl", "--list-boots", "--no-pager", "--lines=8"))
    if result is None or result.returncode != 0:
        return None
    boots: list[Dict[str, str]] = []
    for line in result.stdout.splitlines():
        parts = line.strip().split(None, 2)
        if len(parts) != 3 or not re.fullmatch(r"-?\d+", parts[0]):
            continue
        boots.append({
            "index": parts[0],
            "boot_id": safe_host_text(parts[1], 40)[:12],
            "range": safe_host_text(parts[2], 240),
        })
    return boots


def repository_status() -> Dict[str, Any]:
    def git_output(*arguments: str, limit: int = 200) -> str:
        result = run_host_command(("git", "-C", str(REPOSITORY_ROOT), *arguments))
        if result is None or result.returncode != 0:
            return ""
        return safe_host_text(result.stdout.strip(), limit)

    head = git_output("rev-parse", "--short=12", "HEAD")
    known_remote = git_output("rev-parse", "--short=12", "origin/main")
    divergence = git_output("rev-list", "--left-right", "--count", "HEAD...origin/main")
    dirty = git_output(
        "status", "--porcelain", "--untracked-files=no",
        limit=HOST_COMMAND_OUTPUT_LIMIT,
    )
    ahead = behind = None
    divergence_parts = divergence.split()
    if len(divergence_parts) == 2 and all(part.isdigit() for part in divergence_parts):
        ahead, behind = (int(part) for part in divergence_parts)
    deployed = ""
    try:
        deployed = safe_host_text(DEPLOYED_COMMIT_FILE.read_text(encoding="ascii").strip(), 40)
    except (OSError, UnicodeError):
        pass
    return {
        "head": head,
        "known_origin_main": known_remote,
        "deployed": deployed[:12],
        "tracked_changes": len(dirty.splitlines()) if dirty else 0,
        "ahead": ahead,
        "behind": behind,
        "matches_known_origin": bool(head and known_remote and head == known_remote),
    }


def parse_cpu_counters(text: str) -> Optional[tuple[int, int]]:
    for line in text.splitlines():
        fields = line.split()
        if not fields or fields[0] != "cpu" or len(fields) < 5:
            continue
        try:
            values = [int(value) for value in fields[1:9]]
        except ValueError:
            return None
        total = sum(values)
        idle = values[3] + (values[4] if len(values) > 4 else 0)
        return total, idle
    return None


def parse_network_counters(text: str) -> tuple[int, int]:
    received = transmitted = 0
    for line in text.splitlines():
        interface, separator, values_text = line.partition(":")
        if not separator or interface.strip() == "lo":
            continue
        values = values_text.split()
        if len(values) < 9:
            continue
        try:
            received += int(values[0])
            transmitted += int(values[8])
        except ValueError:
            continue
    return received, transmitted


def host_rate_status() -> Dict[str, Optional[float]]:
    global _HOST_RESOURCE_SAMPLE, _HOST_RESOURCE_RATES
    try:
        cpu_text = Path("/proc/stat").read_text(encoding="ascii")
        network_text = Path("/proc/net/dev").read_text(encoding="ascii")
    except OSError:
        return dict(_HOST_RESOURCE_RATES)
    cpu = parse_cpu_counters(cpu_text)
    if cpu is None:
        return dict(_HOST_RESOURCE_RATES)
    received, transmitted = parse_network_counters(network_text)
    now = time.monotonic()
    current = {
        "time": now,
        "cpu_total": float(cpu[0]),
        "cpu_idle": float(cpu[1]),
        "received": float(received),
        "transmitted": float(transmitted),
    }
    with _HOST_RESOURCE_LOCK:
        previous = _HOST_RESOURCE_SAMPLE
        elapsed = now - previous["time"] if previous else 0
        if previous and elapsed >= HOST_RESOURCE_SAMPLE_MIN_INTERVAL:
            total_delta = current["cpu_total"] - previous["cpu_total"]
            idle_delta = current["cpu_idle"] - previous["cpu_idle"]
            cpu_percent = None
            if total_delta > 0:
                cpu_percent = max(0.0, min(100.0, (total_delta - idle_delta) * 100 / total_delta))
            _HOST_RESOURCE_RATES = {
                "cpu_percent": cpu_percent,
                "receive_bytes_per_second": max(0.0, current["received"] - previous["received"]) / elapsed,
                "transmit_bytes_per_second": max(0.0, current["transmitted"] - previous["transmitted"]) / elapsed,
            }
            _HOST_RESOURCE_SAMPLE = current
        elif previous is None:
            _HOST_RESOURCE_SAMPLE = current
        return dict(_HOST_RESOURCE_RATES)


def host_resource_status() -> Dict[str, Any]:
    uptime = 0.0
    boot_id = ""
    temperature = None
    memory: Dict[str, int] = {}
    try:
        uptime = float(Path("/proc/uptime").read_text(encoding="ascii").split()[0])
    except (OSError, ValueError, IndexError):
        pass
    try:
        boot_id = safe_host_text(Path("/proc/sys/kernel/random/boot_id").read_text(encoding="ascii").strip(), 40)[:12]
    except OSError:
        pass
    try:
        temperature = int(Path("/sys/class/thermal/thermal_zone0/temp").read_text(encoding="ascii").strip()) / 1000
    except (OSError, ValueError):
        pass
    try:
        for line in Path("/proc/meminfo").read_text(encoding="ascii").splitlines():
            key, separator, value = line.partition(":")
            if separator:
                fields = value.split()
                if fields and fields[0].isdigit():
                    memory[key] = int(fields[0]) * 1024
    except OSError:
        pass
    try:
        disk = shutil.disk_usage("/")
        root_filesystem = {
            "total_bytes": disk.total,
            "used_bytes": disk.used,
            "free_bytes": disk.free,
        }
    except OSError:
        root_filesystem = {"total_bytes": 0, "used_bytes": 0, "free_bytes": 0}
    total_memory = memory.get("MemTotal", 0)
    available_memory = memory.get("MemAvailable", 0)
    total_swap = memory.get("SwapTotal", 0)
    free_swap = memory.get("SwapFree", 0)
    try:
        load_average = list(os.getloadavg())
    except OSError:
        load_average = []
    resources = {
        "hostname": safe_host_text(socket.gethostname(), 255),
        "boot_id": boot_id,
        "uptime_seconds": uptime,
        "cpu_count": os.cpu_count() or 0,
        "load_average": load_average,
        "temperature_c": temperature,
        "memory": {
            "total_bytes": total_memory,
            "available_bytes": available_memory,
            "used_bytes": max(0, total_memory - available_memory),
        },
        "swap": {
            "total_bytes": total_swap,
            "free_bytes": free_swap,
            "used_bytes": max(0, total_swap - free_swap),
        },
        "root_filesystem": root_filesystem,
    }
    resources.update(host_rate_status())
    resources["network"] = {
        "receive_bytes_per_second": resources.pop("receive_bytes_per_second"),
        "transmit_bytes_per_second": resources.pop("transmit_bytes_per_second"),
    }
    return resources


def host_resource_snapshot() -> Dict[str, Any]:
    return {
        "generated": time.time(),
        "read_only": True,
        "host": host_resource_status(),
    }


def host_status_snapshot() -> Dict[str, Any]:
    errors: list[str] = []
    services = systemd_unit_status(HOST_SERVICE_UNITS)
    timers = systemd_unit_status(HOST_TIMER_UNITS, timer=True)
    boots = boot_history_status()
    journal = host_journal_status()
    if services is None:
        services = []
        errors.append("Service status is unavailable.")
    if timers is None:
        timers = []
        errors.append("Timer status is unavailable.")
    if boots is None:
        boots = []
        errors.append("Boot history is unavailable.")
    if journal is None:
        journal = []
        errors.append("Operational journal history is unavailable.")
    return {
        "generated": time.time(),
        "read_only": True,
        # The Host tab used to take this from /api/admin/status and showed
        # "Locked" whenever that call was not available to it, sitting next
        # to a host uptime that was working. It is host telemetry; it
        # belongs here.
        "game_uptime_seconds": game_process_uptime(),
        "host": host_resource_status(),
        "repository": repository_status(),
        "services": services,
        "timers": timers,
        "boots": boots,
        "journal": journal,
        "errors": errors,
    }


@app.get("/", response_class=FileResponse, include_in_schema=False)
async def index() -> FileResponse:
    return FileResponse(STATIC_PATH / "index.html")


@app.get("/client", response_class=FileResponse, include_in_schema=False)
@app.get("/client/", response_class=FileResponse, include_in_schema=False)
async def game_client() -> FileResponse:
    return FileResponse(STATIC_PATH / "client.html")


# --------------------------------------------------------------------------
# Player help, read out of the area files.
#
# The game serves this same text to HELP, so reading the area files rather
# than keeping a copy means the website cannot drift out of step with it.
# --------------------------------------------------------------------------

# Above this level an entry is staff documentation and stays off the public
# page. This filter is the whole security model, so it runs at parse time.
HELP_PUBLIC_MAX_LEVEL = 0

_HELP_CACHE: tuple[float, Any] = (0.0, None)
_HELP_TTL = 60.0


def _help_record(entry: "help_index.HelpEntry", ask: str) -> Dict[str, Any]:
    return {
        "level": entry.level,
        "keywords": list(entry.words),
        "title": entry.title,
        "ask": ask,
        "body": entry.text.strip("\n"),
        "order": entry.order,
    }


def _load_help_entries() -> tuple[list, list[Dict[str, Any]]]:
    """The game's whole help list, and the public records.

    Read as the game reads it (help_index: area.lst order, Latin-1,
    fread_string tokens, quoted phrases kept whole), so the website cannot
    pick a different page than HELP does.  A public record is a page a
    player can read (level 0 or below) that some keyword still reaches --
    a page every keyword of which lands on an earlier one first is one the
    game never shows, and neither does the website."""
    global _HELP_CACHE

    cached_at, cached = _HELP_CACHE
    now = time.monotonic()
    if cached and now - cached_at < _HELP_TTL:
        return cached

    try:
        entries = help_index.load_helps(AREA_PATH)
    except OSError:
        entries = []
    public: list[Dict[str, Any]] = []
    for entry in entries:
        if entry.level > HELP_PUBLIC_MAX_LEVEL or not entry.words:
            continue
        ask = help_index.reachable_by(entries, entry, HELP_PUBLIC_MAX_LEVEL)
        if ask is None:
            continue
        public.append(_help_record(entry, ask))
    _HELP_CACHE = (now, (entries, public))
    return _HELP_CACHE[1]


def load_player_help() -> list[Dict[str, Any]]:
    """Every player-visible help entry, in the game's order, cached briefly."""
    return _load_help_entries()[1]


def lookup_player_help(topic: str) -> Optional[Dict[str, Any]]:
    """What HELP <topic> shows a player: the game's exact-then-prefix
    lookup over the game's list, never above public level."""
    entries, public = _load_help_entries()
    found = help_index.lookup(entries, topic, HELP_PUBLIC_MAX_LEVEL)
    if found is None:
        found = help_index.first_word_fallback(entries, topic, HELP_PUBLIC_MAX_LEVEL)
    if found is None:
        return None
    for record in public:
        if record["order"] == found.order:
            return record
    return _help_record(found, topic)


_DIRECTIONS_PATH = Path(__file__).resolve().parent / "directions.json"
_DIRECTIONS_CACHE: Tuple[float, Dict[str, Any]] | None = None


def load_directions() -> Dict[str, Any]:
    """The route list, rebuilt from the area files by tools/build_directions.

    Cached on the file's mtime: it changes when somebody regenerates it, not
    on a timer, and it is read on every open of the Routes tab.
    """
    global _DIRECTIONS_CACHE

    try:
        stamp = _DIRECTIONS_PATH.stat().st_mtime
    except OSError:
        return {"start": {}, "counts": {}, "routes": []}

    if _DIRECTIONS_CACHE is not None and _DIRECTIONS_CACHE[0] == stamp:
        return _DIRECTIONS_CACHE[1]

    try:
        data = json.loads(_DIRECTIONS_PATH.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {"start": {}, "counts": {}, "routes": []}

    _DIRECTIONS_CACHE = (stamp, data)
    return data


@app.get("/api/directions")
async def directions_index() -> Dict[str, Any]:
    """Travel routes from the Oak Tree Square. Public, like the help text."""
    return await asyncio.to_thread(load_directions)


@app.get("/api/help")
async def help_topics() -> Dict[str, Any]:
    """Player help topics. Deliberately unauthenticated: it is public text."""
    entries = await asyncio.to_thread(load_player_help)
    return {
        "topics": [
            {
                "title": entry["title"],
                "keywords": entry["keywords"],
                "ask": entry["ask"],
                "summary": next(
                    (line.strip() for line in entry["body"].splitlines()
                     if line.strip()), ""),
            }
            for entry in sorted(entries, key=lambda item: item["title"].lower())
        ],
        "total": len(entries),
    }


@app.get("/api/help/{topic}")
async def help_topic(topic: str) -> Dict[str, Any]:
    entry = await asyncio.to_thread(lookup_player_help, topic)
    if entry is None:
        raise HTTPException(status_code=404, detail="No help on that topic.")
    return {
        "title": entry["title"],
        "keywords": entry["keywords"],
        "body": entry["body"],
    }


_CHANGES_CACHE: Dict[str, Any] = {"stamp": None, "entries": []}


def load_changes() -> list[Dict[str, Any]]:
    """area/changes.dat as entries, cached on the file's mtime: it changes
    with a deploy, not on a timer."""
    path = AREA_PATH / "changes.dat"
    try:
        stamp = path.stat().st_mtime
    except OSError:
        return []
    if _CHANGES_CACHE["stamp"] != stamp:
        _CHANGES_CACHE["entries"] = changes_index.read_changes(path)
        _CHANGES_CACHE["stamp"] = stamp
    return _CHANGES_CACHE["entries"]


async def request_is_staff(request: Request, x_admin_token: str) -> bool:
    """Whether the request carries what a protected route would accept,
    without refusing one that does not."""
    try:
        await verify_token(request, x_admin_token)
    except HTTPException:
        return False
    return True


@app.get("/api/changes")
async def changes_list(request: Request, x_admin_token: str = Header(default="")) -> Dict[str, Any]:
    """The game's CHANGES list, newest first. Public: the entries players
    see in game with CHANGES ALL. Entries headed `staff` are shown in game
    to staff alone, so they are included only for a request the admin
    token (or the local staff session) authenticates."""
    staff = await request_is_staff(request, x_admin_token)
    entries = changes_index.visible_changes(await asyncio.to_thread(load_changes), staff)
    return {"changes": entries, "total": len(entries), "staff": staff}


@app.api_route("/api/health", methods=["GET", "HEAD"])
async def health() -> dict[str, bool | str]:
    status = await asyncio.to_thread(read_process_health)
    return {"status": "ok", **status}


@app.api_route("/api/ready", methods=["GET", "HEAD"])
async def ready() -> JSONResponse:
    """200 only while the game's loop answers; 503 otherwise. Public, for a
    monitor off the host (webadmin/ops_status.py). HEAD is answered too:
    UptimeRobot and most uptime services send HEAD, and a 405 reads as an
    outage (2026-11-23)."""
    code, body = await asyncio.to_thread(
        ops_status.readiness, lambda: probe_game(timeout=1.5))
    return JSONResponse(body, status_code=code, headers={"Cache-Control": "no-store"})


@app.api_route("/api/ops-summary", methods=["GET", "HEAD"])
async def ops_summary_route(only: Optional[str] = Query(None, max_length=200)) -> JSONResponse:
    """toc-ops-summary's redacted verdict: 200 when "ok" and fresh, 503
    otherwise; ?only=public_sync,disk judges just those checks (400 for a
    name the summary does not have). Public: the same file reaches the
    public repository. HEAD is answered too, for monitors that use it."""
    names, error = ops_status.parse_only(only)
    if error:
        return JSONResponse({"error": error, "checks": list(ops_status.CHECK_NAMES)},
                            status_code=400, headers={"Cache-Control": "no-store"})
    code, body = await asyncio.to_thread(ops_status.ops_summary, OPS_SUMMARY_PATH,
                                         only=names)
    return JSONResponse(body, status_code=code, headers={"Cache-Control": "no-store"})


@app.get("/api/admin/status")
async def admin_status(_: None = Depends(verify_token)) -> Dict[str, Any]:
    return await asyncio.to_thread(admin_status_snapshot)


@app.get("/api/host/status")
async def host_status(_: None = Depends(require_rank(RANK_CREATOR))) -> Dict[str, Any]:
    if not HOST_STATUS_ENABLED:
        raise HTTPException(status_code=503, detail="Host status is not enabled")
    return await asyncio.to_thread(host_status_snapshot)


class HostActionRequest(BaseModel):
    action: str
    confirm: str = ""


# Maintenance actions (webadmin/host_actions.py): the dashboard asks the
# root helper toc-host-action for one of a fixed list and reads its result;
# it never runs a command itself. Both routes need the admin token.
@app.get("/api/host/actions")
async def host_actions_status(_: None = Depends(require_rank(RANK_CREATOR))) -> Dict[str, Any]:
    return await asyncio.to_thread(host_actions.snapshot)


@app.post("/api/host/actions")
async def host_action_request(
    body: HostActionRequest, _: None = Depends(require_rank(RANK_CREATOR))
) -> Dict[str, Any]:
    try:
        return await asyncio.to_thread(host_actions.submit, body.action, body.confirm)
    except host_actions.HostActionError as exc:
        raise HTTPException(status_code=exc.status, detail=exc.message) from None


@app.get("/api/host/resources")
async def host_resources(_: None = Depends(require_rank(RANK_CREATOR))) -> Dict[str, Any]:
    if not HOST_STATUS_ENABLED:
        raise HTTPException(status_code=503, detail="Host status is not enabled")
    return await asyncio.to_thread(host_resource_snapshot)


@app.get("/api/config")
async def get_config(request: Request) -> Dict[str, Any]:
    # A cold cache resolves MUD_PUBLIC_HOST, which blocks; off the loop, so
    # a slow resolver does not stall every other socket the dashboard holds.
    game_host = await asyncio.to_thread(public_game_host)
    return {
        "version": app.version,
        "admin_token_configured": bool(_WEB_ADMIN_TOKEN),
        "local_admin_unlock": local_admin_request_allowed(request),
        "mud_endpoint": f"{game_host}:{MUD_PUBLIC_PORT}",
        "mud_endpoint_host": MUD_PUBLIC_HOST,
        "client_path": "/client",
        "game_websocket_auth": "same-origin",
        "player_data_protected": True,
        "log_websocket_auth": "cookie-or-first-message",
        "event_websocket_auth": "cookie-or-first-message",
        "host_status_available": HOST_STATUS_ENABLED,
        "accounts_enabled": True,
        "smtp_configured": mailer.smtp_configured(),
    }


@app.post("/api/auth/local")
async def start_local_admin_session(request: Request, response: Response) -> Dict[str, str | bool]:
    if not _WEB_ADMIN_TOKEN:
        raise HTTPException(
            status_code=503,
            detail="Admin API disabled: configure WEB_ADMIN_TOKEN",
        )
    if not local_admin_request_allowed(request):
        raise HTTPException(status_code=403, detail="Local admin unlock is unavailable")
    response.set_cookie(
        key=LOCAL_ADMIN_COOKIE,
        value=local_admin_session_value(),
        httponly=True,
        secure=request.url.scheme == "https",
        samesite="strict",
        path="/",
    )
    return {"authenticated": True, "mode": "local"}


@app.post("/api/auth/logout")
async def end_local_admin_session(request: Request, response: Response) -> Dict[str, bool]:
    raw_user_session = request.cookies.get(accounts.USER_SESSION_COOKIE, "")
    if raw_user_session:
        await asyncio.to_thread(account_store.delete_session, raw_user_session)
    response.delete_cookie(key=LOCAL_ADMIN_COOKIE, path="/")
    response.delete_cookie(key=accounts.USER_SESSION_COOKIE, path="/")
    return {"authenticated": False}


app.include_router(
    accounts_api.build_accounts_router(
        get_store=lambda: account_store,
        get_rate_limiter=lambda: auth_rate_limiter,
        same_origin_check=same_origin_request,
        # Website accounts are the creator's to manage (STAFF_PERMISSIONS).
        verify_admin=require_rank(RANK_CREATOR),
        get_session_user=get_authenticated_user,
        resolve_player_path=lambda name: resolve_player_path(name),
        request_is_staff=lambda request, token: request_is_staff(request, token),
        is_token_or_local_admin=is_token_or_local_admin,
        get_staff_rank=lambda request, token: staff_rank(request, token),
        permissions_for=staff_permissions,
    )
)


@app.get("/api/logins")
async def logins(
    limit: int = Query(default=500, ge=1, le=100000),
    offset: int = Query(default=0, ge=0),
    _: None = Depends(require_rank(RANK_LASTLOG)),
) -> Dict[str, Any]:
    """Login history and playtime. Token-gated: the rows carry player IPs.

    Pairing has to run over the whole journal before any window is taken, or
    a session whose start and end straddle the page boundary loses its
    duration. So read everything, pair it, then slice.

    In a thread: the journal and every save file are read from disk, and on
    the event loop that held up the /client WebSocket.
    """
    return await asyncio.to_thread(login_history, limit, offset)


def login_history(limit: int, offset: int) -> Dict[str, Any]:
    """/api/logins's body; blocking disk reads, so run it in a thread."""
    rows = parse_login_journal(LOGIN_JOURNAL)
    sessions = pair_login_sessions(rows)
    if any(s["ended"] is None and s["login"] is not None for s in sessions):
        _reachable, playing = probe_game()
        if playing is not None:
            sessions = pair_login_sessions(rows, live_count=playing)
    window = sessions[offset:offset + limit]
    return {
        "generated": time.time(),
        "journal_present": LOGIN_JOURNAL.exists(),
        "sessions": window,
        "total": len(sessions),
        "offset": offset,
        "limit": limit,
        "has_more": offset + len(window) < len(sessions),
        "players": player_playtime_totals(),
    }


# Questor Thews's patter: what src/quest.c has the questmaster say, as its
# printf formats (tests/test_webadmin_api.py checks this list against
# quest.c). The game stopped journaling a questmaster's says on 2026-11-24;
# the rows from before are hidden here, and only these -- an immortal
# switched into Questor is journaled by the game and shown (review,
# 2026-11-24: every "say" under the name was hidden, theirs too). The
# journal has no column saying which it was, so a switched immortal who
# typed one of these lines word for word is hidden with the patter.
QUESTOR_SPEAKER = "questor thews"
QUESTOR_PATTER_FORMATS = (
    'Ah, a brave soul! Well met, %s.',
    "Come back when you're ready. The work won't do itself.",
    'Excellent work! The realm is in your debt!',
    'Finish the quest you have first, %s.',
    'Fortune favors the bold - good luck!',
    "Here's your %s - well earned!",
    "I don't have that item, %s.",
    "I'm afraid we're out of trophies right now, %s.",
    'Keepsakes are only for legendary heroes, %s.',
    'May the gods guide your blade!',
    'May your next quest go better!',
    'Perhaps fortune will favor you more next time.',
    'Rush contract fulfilled - your double reward is well earned!',
    'Sorry %s you need to be level 50 to buy that.',
    "Sorry, %s, but you don't have enough quest points for that.",
    "Splendid - you've returned victorious!",
    'Streak of %d in a row! A +%d%% bonus has been added!',
    'Thank you for answering the call, brave %s!',
    'That cache is sealed to all but the greatest heroes, %s.',
    'That favor is reserved for heroes, %s.',
    'That reward is temporarily unavailable.',
    "That's all three for today - day %d of your streak, a point extra!",
    "That's daily task %d of %d. You have %d minutes.",
    'The realm is counting on you!',
    'This cannot wait - it is an EMERGENCY, and I will pay five times over for it!',
    "This is a RUSH CONTRACT - finish fast and I'll double your reward!",
    'Very well, %s. Your quest obligation is lifted.',
    'Welcome, %s. The realm needs someone of your skill.',
    'Well done! I knew you were right for the job.',
    'You answered the emergency in time - the realm will not forget this!',
    'You cannot retain any more practices.',
    'You cannot retain the practices included in that boon.',
    'You gave the last one up, %s. Come back in %ld minute%s.',
    'You had a streak of %d in a row - all gone now!',
    'You have %d minutes to complete this quest.',
    'You have %d minutes. Go now!',
    'You have no active quest, %s. Try AQUEST REQUEST first.',
    'You have no quest to abandon, %s.',
    "You have only %d minutes. Don't waste a second!",
    "You haven't finished the quest, but there is still time!",
    "You're already on a quest, %s! Finish it first.",
    "You've done your three for today. Come back tomorrow!",
    "You've earned a rest, %s. Return in %d minute%s.",
    'Your daily task is done. Well worked!',
    'Your purse can hold no more coin - but here are %d daily point%s.',
    'Your purse can hold no more coin - but the points are yours.',
    'Your timing is perfect, %s. I have just the task for you.',
)


def _printf_regex(fmt: str) -> "re.Pattern[str]":
    parts = re.split(r"(%%|%l?d|%s)", fmt)
    out = []
    for part in parts:
        if part == "%%":
            out.append("%")
        elif part in ("%d", "%ld"):
            out.append(r"-?\d+")
        elif part == "%s":
            out.append(r".*?")
        else:
            out.append(re.escape(part))
    return re.compile("".join(out) + r"\Z")


QUESTOR_PATTER = tuple(_printf_regex(f) for f in QUESTOR_PATTER_FORMATS)


def is_questor_patter(speaker: str, said: str) -> bool:
    """A historical journal row that is the questmaster's own patter."""
    return speaker.strip().lower() == QUESTOR_SPEAKER and any(
        p.match(said.strip()) for p in QUESTOR_PATTER)


def parse_channel_journal(
    path: Path, limit: int = 500, channel: str = "", search: str = ""
) -> tuple[list[Dict[str, Any]], list[str]]:
    """Read the channel journal newest-first, with the channels it holds.

    The channel list is built from the whole file rather than from the
    window, or filtering to a quiet channel would remove it from its own
    dropdown. Malformed rows are skipped rather than raising: this file
    is appended to by a live game and a read can land mid-write.
    """
    rows: list[Dict[str, Any]] = []
    channels: set[str] = set()
    wanted = channel.strip().lower()
    needle = search.strip().lower()

    try:
        text = path.read_text(encoding="latin-1", errors="replace")
    except OSError:
        return [], []

    for line in text.splitlines():
        parts = line.split("\t")
        if len(parts) < 4:
            continue
        when, name, said = parts[0], parts[2], "\t".join(parts[3:])
        chan = parts[1]
        # Questor Thews's quest patter, from before the game stopped
        # journaling a questmaster's says (owner, 2026-11-24).
        if chan == "say" and is_questor_patter(name, said):
            continue
        channels.add(chan)
        if wanted and chan.lower() != wanted:
            continue
        if needle and needle not in said.lower() and needle not in name.lower():
            continue
        try:
            stamp = float(when)
        except ValueError:
            continue
        rows.append(
            {"when": stamp, "channel": chan, "speaker": name, "text": said}
        )

    rows.reverse()
    return rows[:limit], sorted(channels)


@app.get("/api/channels")
async def channels(
    limit: int = Query(default=200, ge=1, le=2000),
    channel: str = Query(default=""),
    search: str = Query(default=""),
    _: None = Depends(verify_token),
) -> Dict[str, Any]:
    """Shared-channel history. Token-gated, like the other player views.

    The in-game HISTORY command reads memory and forgets on a reboot;
    this reads the journal the game writes beside it, so the dashboard
    can answer the same question after a restart. Tells are not in it.
    """
    rows, names = parse_channel_journal(
        CHANNEL_JOURNAL, limit=limit, channel=channel, search=search
    )
    return {
        "generated": time.time(),
        "journal_present": CHANNEL_JOURNAL.exists(),
        "lines": rows,
        "channels": names,
        "limit": limit,
    }


@app.get("/api/oracle")
async def oracle_usage(
    limit: int = Query(default=50, ge=1, le=500),
    _: None = Depends(verify_token),
) -> Dict[str, Any]:
    """Oracle usage: recent Q&A with tokens and cost, per-player and grand
    totals, and today's spend. Token-gated, like the other player views."""
    return await asyncio.to_thread(oracle_report, limit)


# --------------------------------------------------------------- dungeons
# Dungeons phase 3b: the staff page. Read-only, behind the admin token like
# every protected view. Players appear by serial only, as the dungeon logs
# and the run journal keep them (the game writes no names there, and nothing
# here looks one up). Sources: area/dungeon_switch.txt, area/dungeon_runs.txt
# (the open runs' journal), area/dungeon/tuning.dat and tuning.live.dat, and
# log/dungeons.tsv; the report is tools/dungeon_report.py's own reading of
# log/dungeons.tsv and the host-only log/dungeons/ run files.
DUNGEON_SUMMARY_LINES = 4000
DUNGEON_REPORT_BYTES = 64 * 1024 * 1024
DUNGEON_EVENT_KINDS = {"switch", "tune", "reload"}


def _dungeon_log_dir() -> Path:
    return Path(os.getenv("DUNGEON_LOG_DIR") or DEFAULT_LOG.parent)


def _dungeon_read(path: Path, limit: int = 1024 * 1024) -> str:
    try:
        with path.open("rb") as fh:
            return fh.read(limit).decode("latin-1")
    except OSError:
        return ""


def _dungeon_fields(text: str) -> Dict[str, str]:
    """key=value words of a dungeons.tsv row; `party=`/`name=` as written."""
    out: Dict[str, str] = {}
    for word in (text or "").split():
        key, eq, value = word.partition("=")
        if eq and re.fullmatch(r"[a-z_.]{1,24}", key):
            out[key] = value[:400]
    return out


# A Nightmare tier's bounds (src/dungeon_tiers_rules.h DTIER_MAX_CAP).
DUNGEON_TIER_MAX = 25


def dungeon_journal(area: Path) -> Dict[str, Any]:
    """The open runs, the next run id and the runs a crash closed. A run
    at a Nightmare tier has a "tier <id> <n>" line after its "mode" line
    (src/dungeon_tiers.c dungeon_tier_journal); its "tier" is that n, and
    0 for any other run."""
    runs: Dict[int, Dict[str, Any]] = {}
    tiers: Dict[int, int] = {}
    crashed = []
    next_id = None
    for line in _dungeon_read(area / "dungeon_runs.txt").splitlines():
        words = line.split()
        if not words:
            continue
        try:
            if words[0] == "next" and len(words) >= 2:
                next_id = int(words[1])
            elif words[0] == "open" and len(words) >= 7:
                rid = int(words[1])
                runs[rid] = {
                    "run": rid, "started": int(words[2]), "seed": int(words[3]),
                    "test": words[4] == "1", "level": int(words[5]), "floors": int(words[6]),
                    "members": [int(w) for w in words[7:11] if w.isdigit()],
                    "mode": "", "theme": "", "tier": 0,
                }
            elif words[0] == "mode" and len(words) >= 4 and int(words[1]) in runs:
                runs[int(words[1])].update(mode=words[2][:16], theme=words[3][:16])
            elif words[0] == "tier" and len(words) >= 3:
                tier = int(words[2])
                if 1 <= tier <= DUNGEON_TIER_MAX:
                    tiers[int(words[1])] = tier
            elif words[0] == "crashed" and len(words) >= 3:
                crashed.append({"run": int(words[1]), "time": int(words[2])})
        except ValueError:
            continue
    for rid, tier in tiers.items():
        if rid in runs:
            runs[rid]["tier"] = tier
    return {"open": sorted(runs.values(), key=lambda r: r["run"]), "next": next_id,
            "crashed": crashed[-20:]}


def dungeon_tuning_rows(path: Path) -> Tuple[str, Dict[str, str]]:
    """A tuning file's version and its rows, key -> the rest of the line."""
    version, rows = "", {}
    for line in _dungeon_read(path).splitlines():
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        key, _, rest = line.partition(" ")
        if key == "version":
            version = rest.strip()[:32]
        elif re.fullmatch(r"[a-z][a-z0-9_.]{0,47}", key):
            rows[key] = " ".join(rest.split())[:400]
    return version, rows


# The last /api/dungeons and /api/dungeons/report answers, each with the
# key it was built for. Both are replaced whole, never changed in place, so
# the to_thread workers read them unlocked; the lock only orders writers.
_DUNGEON_OVERVIEW_CACHE: Optional[Tuple[Any, Dict[str, Any]]] = None
_DUNGEON_REPORT_CACHE: Optional[Tuple[Any, Dict[str, Any]]] = None
_DUNGEON_CACHE_LOCK = threading.Lock()


def _dungeon_overview_key(limit: int) -> Tuple[Any, ...]:
    """Everything dungeon_overview's answer depends on: its inputs' paths
    and (mtime_ns, size) stamps (None for a missing file), the limit, and
    the UTC day the "today" counts are for."""
    area = AREA_PATH
    summary = _dungeon_log_dir() / "dungeons.tsv"
    files = (area / "dungeon_switch.txt", area / "dungeon" / "tuning.dat",
             area / "dungeon" / "tuning.live.dat", area / "dungeon_runs.txt",
             area / "dungeon_top.txt", summary)
    return (limit, int(time.time()) // 86400,
            tuple((str(f), file_stamp(f)) for f in files))


def dungeon_overview(limit: int = 30) -> Dict[str, Any]:
    """The staff Dungeons page, rebuilt only when one of its files changes
    (or the day turns over); the answer is shared, so never change it."""
    global _DUNGEON_OVERVIEW_CACHE
    key = _dungeon_overview_key(limit)
    cached = _DUNGEON_OVERVIEW_CACHE
    if cached is not None and cached[0] == key:
        return cached[1]
    result = _build_dungeon_overview(limit)
    with _DUNGEON_CACHE_LOCK:
        _DUNGEON_OVERVIEW_CACHE = (key, result)
    return result


def _build_dungeon_overview(limit: int) -> Dict[str, Any]:
    area = AREA_PATH
    switch_text = _dungeon_read(area / "dungeon_switch.txt", 4096)
    default_version, defaults = dungeon_tuning_rows(area / "dungeon" / "tuning.dat")
    live_path = area / "dungeon" / "tuning.live.dat"
    live_version, live = dungeon_tuning_rows(live_path)
    tuning = [{"key": k, "default": v, "live": live.get(k)} for k, v in defaults.items()]
    tuning += [{"key": k, "default": None, "live": v, "unknown": True}
               for k, v in live.items() if k not in defaults]

    summary = _dungeon_log_dir() / "dungeons.tsv"
    ends, events = [], []
    today = int(time.time()) // 86400
    counts = {"starts_today": 0, "ends_today": 0, "reasons_today": {}}
    try:
        text = tail_log_file(summary, DUNGEON_SUMMARY_LINES) if summary.exists() else ""
    except OSError:
        text = ""
    for line in text.splitlines():
        parts = line.split("\t")
        if len(parts) < 4 or not parts[0].isdigit():
            continue
        when, kind = int(parts[0]), parts[1][:16]
        rid = parts[2].partition("=")[2]
        fields = _dungeon_fields(parts[3])
        if kind == "start" and when // 86400 == today:
            counts["starts_today"] += 1
        if kind == "end":
            if when // 86400 == today:
                counts["ends_today"] += 1
                reason = fields.get("reason", "?")
                counts["reasons_today"][reason] = counts["reasons_today"].get(reason, 0) + 1
            ends.append({"time": when, "run": rid, **{k: fields.get(k, "") for k in (
                "reason", "mode", "tier", "theme", "affixes", "level", "floors", "secs", "xp",
                "qp", "levels", "party", "tuning", "overrides")}})
        elif kind in DUNGEON_EVENT_KINDS:
            events.append({"time": when, "kind": kind, "run": rid,
                           "fields": parts[3][:300]})
    return {
        "switch": {"open": switch_text.startswith("open"),
                   "file": (area / "dungeon_switch.txt").exists()},
        "journal": dungeon_journal(area),
        "recent": ends[::-1][:limit],
        "events": events[::-1][:20],
        "today": counts,
        "tuning": {"version": default_version, "live_version": live_version or None,
                   "live_file": live_path.exists(),
                   "overrides": sum(1 for r in tuning if r["live"] is not None),
                   "rows": tuning},
        "leaderboards": dungeon_leaderboards(area, names=True)["boards"],
    }


# The leaderboards (DUNGEON TOP; src/dungeon_top.c): area/dungeon_top.txt,
# "<board> <name> <class> <level> <secs> <tier> <when>" a line. Names are
# public in game (as WHO's are), but the public site names no player -- it
# has no who-list -- so the public view (/api/dungeons/top) leaves them out
# unless the request is staff's; the staff Dungeons page shows them.
DUNGEON_TOP_KEEP = 20
DUNGEON_TOP_SHOW = 10


def _dungeon_top_order(key: str):
    if key == "nightmare":
        return lambda e: (-e["tier"], e["secs"], e["when"])
    return lambda e: (e["secs"], e["when"])


def _dungeon_top_title(key: str) -> str:
    if key == "nightmare":
        return "Nightmare: the deepest tier cleared"
    if key == "hard":
        return "Hard: the fastest clears"
    return "Normal %s: the fastest clears" % key


def dungeon_leaderboards(area: Path, names: bool) -> Dict[str, Any]:
    """The boards as the game reads them: a malformed line is skipped, a
    character's best entry kept, nightmare first, then hard, then themes."""
    boards: Dict[str, Dict[str, Dict[str, Any]]] = {}
    for line in _dungeon_read(area / "dungeon_top.txt").splitlines():
        if not line or line.startswith("#"):
            continue
        words = line.split()
        if len(words) != 7:
            continue
        key, name = words[0], words[1]
        if not (key in ("nightmare", "hard") or re.fullmatch(r"[a-z]{1,15}", key)):
            continue
        if not re.fullmatch(r"[A-Za-z]{1,12}", name):
            continue
        try:
            cls, level, secs, tier, when = (int(w) for w in words[2:])
        except ValueError:
            continue
        if not (0 <= cls < len(CLASS_NAMES)) or level < 1 or secs < 1 or tier < 0 or when < 0:
            continue
        entry = {"name": name, "class": CLASS_NAMES[cls], "level": level, "secs": secs,
                 "tier": tier, "when": when}
        board = boards.setdefault(key, {})
        old = board.get(name.lower())
        if old is None or _dungeon_top_order(key)(entry) < _dungeon_top_order(key)(old):
            board[name.lower()] = entry
    out = []
    for key in sorted(boards, key=lambda k: (k != "nightmare", k != "hard", k)):
        entries = sorted(boards[key].values(), key=_dungeon_top_order(key))
        entries = entries[:DUNGEON_TOP_KEEP if names else DUNGEON_TOP_SHOW]
        rows = []
        for place, e in enumerate(entries, 1):
            row = {"place": place, "class": e["class"], "level": e["level"], "secs": e["secs"],
                   "tier": e["tier"],
                   "date": time.strftime("%Y-%m-%d", time.gmtime(e["when"]))}
            if names:
                row["name"] = e["name"]
            rows.append(row)
        out.append({"key": key, "title": _dungeon_top_title(key), "entries": rows})
    return {"boards": out, "names": names}


def _dungeon_report_module():
    import importlib.util
    path = REPOSITORY_ROOT / "tools" / "dungeon_report.py"
    spec = importlib.util.spec_from_file_location("toc_dungeon_report", path)
    if spec is None or spec.loader is None:
        raise ImportError(str(path))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _dungeon_run_files(run_dir: Path) -> list:
    """log/dungeons/*.tsv as (path, stat), newest first; none at all if
    one cannot be stat'd (as the sort on st_mtime always did)."""
    if not run_dir.is_dir():
        return []
    try:
        found = [(f, f.stat()) for f in run_dir.glob("*.tsv")]
    except OSError:
        return []
    return sorted(found, key=lambda item: item[1].st_mtime, reverse=True)


def dungeon_report() -> Dict[str, Any]:
    """tools/dungeon_report.py's flags and drift, as it reads the logs.
    The run files are read newest first up to DUNGEON_REPORT_BYTES, so a
    full log/dungeons/ (300 MB) cannot stall the page.

    Cached on the (mtime_ns, size) of the tool, log/dungeons.tsv and every
    run file (a stat each, not a read): a repeat visit with nothing new
    re-reads none of the up to 64 MB. The answer is shared, so never
    change it; an unavailable answer is not kept."""
    global _DUNGEON_REPORT_CACHE
    folder = _dungeon_log_dir()
    files = _dungeon_run_files(folder / "dungeons")
    key = (str(folder), DUNGEON_REPORT_BYTES,
           file_stamp(REPOSITORY_ROOT / "tools" / "dungeon_report.py"),
           file_stamp(folder / "dungeons.tsv"),
           tuple((str(f), st.st_mtime_ns, st.st_size) for f, st in files))
    cached = _DUNGEON_REPORT_CACHE
    if cached is not None and cached[0] == key:
        return cached[1]
    result = _build_dungeon_report(folder, files)
    if result.get("available"):
        with _DUNGEON_CACHE_LOCK:
            _DUNGEON_REPORT_CACHE = (key, result)
    return result


def _build_dungeon_report(folder: Path, files: list) -> Dict[str, Any]:
    try:
        report = _dungeon_report_module()
    except Exception as exc:  # the tool missing or broken
        return {"available": False, "error": type(exc).__name__}
    summary = report.read_summary(folder / "dungeons.tsv")
    runs: Dict[str, list] = {}
    used, partial = 0, False
    for path, st in files:
        size = st.st_size
        if used + size > DUNGEON_REPORT_BYTES:
            partial = True
            break
        used += size
        rows = []
        for line in _dungeon_read(path, size).splitlines():
            parts = line.split("\t", 2)
            if len(parts) < 3:
                continue
            row = report.parse_fields(parts[2])
            row["_ms"] = int(parts[0]) if parts[0].lstrip("-").isdigit() else 0
            row["_kind"] = parts[1]
            rows.append(row)
        runs[path.stem.partition("-")[2]] = rows
    try:
        flags = report.flags(summary, runs)
        drift = report.drift(summary)
    except Exception as exc:
        return {"available": False, "error": type(exc).__name__}
    return {
        "available": True,
        "runs_read": len(runs), "partial": partial,
        "finished": sum(1 for r in summary if r.get("_kind") == "end"),
        "flags": flags[:200],
        "drift": [{"band": k[0], "class": k[1], "dungeon": round(v["dungeon"], 2),
                   "world": round(v["world"], 2), "drift": round(v["drift"], 4),
                   "days": len(v.get("days", []))} for k, v in sorted(drift.items())],
    }


@app.get("/api/dungeons")
async def dungeons_overview(
    limit: int = Query(default=30, ge=1, le=200),
    _: None = Depends(verify_token),
) -> Dict[str, Any]:
    """The dungeons for staff: the switch, the open runs (by serial), the
    last finished runs from log/dungeons.tsv and the tuning, defaults beside
    the live overrides. Read-only."""
    return await asyncio.to_thread(dungeon_overview, limit)


@app.get("/api/dungeons/top")
async def dungeons_top(request: Request, x_admin_token: str = Header(default="")) -> Dict[str, Any]:
    """The dungeon leaderboards (DUNGEON TOP), read-only. Public, like the
    help and CHANGES: class, level, time, tier and date for everyone; the
    characters' names only for a request the admin token (or the local
    staff session) authenticates, since the public site names no player."""
    staff = await request_is_staff(request, x_admin_token)
    return await asyncio.to_thread(dungeon_leaderboards, AREA_PATH, staff)


@app.get("/api/dungeons/report")
async def dungeons_report(_: None = Depends(verify_token)) -> Dict[str, Any]:
    """tools/dungeon_report.py's flags and drift over the dungeon logs."""
    return await asyncio.to_thread(dungeon_report)


@app.get("/api/auth/check")
async def check_auth(_: None = Depends(verify_token)) -> Dict[str, bool]:
    return {"authenticated": True}


LOGIN_EVENTS_START = {"connect", "new", "reconnect"}
LOGIN_EVENTS_END = {"quit", "linkdead", "shutdown"}


def file_stamp(path: Path) -> Optional[Tuple[int, int]]:
    """(st_mtime_ns, st_size) of a file, or None when it cannot be stat'd.

    The key the read caches below compare: a file the game appends to or
    rewrites changes one or the other, so an unchanged stamp means the
    parse from last time still holds.
    """
    try:
        st = path.stat()
    except OSError:
        return None
    return (st.st_mtime_ns, st.st_size)


# parse_login_journal's last parse: (str(path), stamp, rows). Replaced whole,
# never changed in place, so threads (asyncio.to_thread) read it unlocked;
# the lock only keeps two writers from interleaving.
_LOGIN_JOURNAL_CACHE: Optional[Tuple[str, Tuple[int, int], list]] = None
_LOGIN_JOURNAL_LOCK = threading.Lock()


def parse_login_journal(path: Path, limit: Optional[int] = None) -> list[Dict[str, Any]]:
    """Read the game's login journal into rows, in file order: oldest first.

    Written by the game as tab-separated `when, name, host, event` with a
    fifth `duration` column on the rows that end a session. Anything
    malformed is skipped rather than failing the whole listing: this is an
    append-only file a crash can truncate mid-row.

    Cached on the file's (mtime_ns, size): the Logins page and the status
    snapshot both read it, and it only changes when somebody logs in or
    out. The rows are shared between callers -- read them, never change
    them. The stamp is taken before the read, so a row appended during it
    leaves the cache one stamp behind and the next call reads again.
    """
    global _LOGIN_JOURNAL_CACHE
    stamp = file_stamp(path)
    if stamp is None:
        return []
    key = str(path)
    cached = _LOGIN_JOURNAL_CACHE
    if cached is not None and cached[0] == key and cached[1] == stamp:
        rows = cached[2]
        return rows[-limit:] if limit else list(rows)
    rows = _read_login_journal(path)
    if rows is None:  # unreadable: nothing, and nothing kept
        return []
    with _LOGIN_JOURNAL_LOCK:
        _LOGIN_JOURNAL_CACHE = (key, stamp, rows)
    return rows[-limit:] if limit else list(rows)


def _read_login_journal(path: Path) -> Optional[list[Dict[str, Any]]]:
    try:
        raw = path.read_text(encoding="latin-1", errors="replace")
    except (OSError, ValueError):
        return None

    rows: list[Dict[str, Any]] = []
    for line in raw.splitlines():
        parts = line.split("\t")
        if len(parts) < 4:
            continue
        try:
            when = int(parts[0])
        except ValueError:
            continue
        event = parts[3].strip().lower()
        duration: Optional[int] = None
        if len(parts) >= 5:
            try:
                duration = max(0, int(parts[4]))
            except ValueError:
                duration = None
        rows.append({
            "when": when,
            "name": parts[1].strip(),
            "host": parts[2].strip(),
            "event": event,
            "duration": duration,
        })

    rows.sort(key=lambda row: row["when"])
    return rows


def pair_login_sessions(
    rows: list[Dict[str, Any]],
    live_count: Optional[int] = None,
) -> list[Dict[str, Any]]:
    """Turn the flat journal into sessions, newest first.

    A start row opens a session for that character and the next end row for
    the same character closes it. If another start row arrives while an
    earlier session for the same character is still open (for example,
    disconnecting at the MOTD before CON_PLAYING, a `new` row immediately
    followed by `connect`, a reconnect without a linkdead row, or a hard
    restart), the earlier session is closed as `reconnected` or `no logout`
    with a null duration rather than lingering as "still connected".

    When `live_count` (the game's MSSP CON_PLAYING count) is given and more
    sessions remain open at EOF than players connected, the oldest excess
    open sessions are likewise marked `no logout`, matching `players_online()`.
    """
    open_by_name: Dict[str, Dict[str, Any]] = {}
    sessions: list[Dict[str, Any]] = []

    for row in rows:
        name = row["name"]
        key = name.lower()
        if row["event"] in LOGIN_EVENTS_START:
            prev = open_by_name.get(key)
            if prev is not None:
                prev["ended"] = (
                    "reconnected" if row["event"] == "reconnect" else "no logout"
                )
            session = {
                "name": name,
                "host": row["host"],
                "login": row["when"],
                "event": row["event"],
                "logout": None,
                "duration": None,
                "ended": None,
            }
            open_by_name[key] = session
            sessions.append(session)
        elif row["event"] in LOGIN_EVENTS_END:
            session = open_by_name.pop(key, None)
            if session is None:
                # An ending with no beginning: the journal was trimmed past
                # its start. Report it rather than dropping the playtime.
                sessions.append({
                    "name": name,
                    "host": row["host"],
                    "login": None,
                    "event": None,
                    "logout": row["when"],
                    "duration": row["duration"],
                    "ended": row["event"],
                })
                continue
            session["logout"] = row["when"]
            session["ended"] = row["event"]
            if row["duration"] is not None:
                session["duration"] = row["duration"]
            elif session["login"] is not None:
                session["duration"] = max(0, row["when"] - session["login"])

    if live_count is not None and len(open_by_name) > live_count:
        remaining = sorted(
            open_by_name.values(),
            key=lambda s: s["login"] or 0,
        )
        excess = len(remaining) - max(0, live_count)
        for stale in remaining[:excess]:
            stale["ended"] = "no logout"

    sessions.sort(key=lambda s: s["logout"] or s["login"] or 0, reverse=True)
    return sessions


def player_playtime_totals() -> Dict[str, Dict[str, Any]]:
    """Lifetime totals straight from the save files.

    The journal only knows about sessions it has seen; `Plyd` is the whole
    history of the character, and `SesDur` is the last completed session as
    the game itself recorded it.
    """
    global _PLAYTIME_CACHE
    totals: Dict[str, Dict[str, Any]] = {}
    try:
        entries = sorted(PLAYER_PATH.iterdir())
    except OSError:
        return totals

    previous = _PLAYTIME_CACHE
    kept: Dict[str, Tuple[Tuple[int, int], Dict[str, Any]]] = {}
    for entry in entries:
        if not PLAYER_NAME_RE.fullmatch(entry.name):
            continue
        try:
            st = entry.stat()
        except OSError:
            continue
        if not S_ISREG(st.st_mode):  # what entry.is_file() tested
            continue
        stamp = (st.st_mtime_ns, st.st_size)
        key = str(entry)
        hit = previous.get(key)
        if hit is not None and hit[0] == stamp:
            kept[key] = hit
            totals[entry.name] = dict(hit[1])
            continue
        record = _read_playtime_record(entry)
        if record is None:
            continue
        kept[key] = (stamp, record)
        totals[entry.name] = dict(record)
    # Replaced whole (files gone since are dropped), never changed in place.
    with _PLAYTIME_LOCK:
        _PLAYTIME_CACHE = kept
    return totals


# player_playtime_totals' per-file reads: str(path) -> ((mtime_ns, size),
# record). A save rewrites the file, so an unchanged stamp is the same
# record; the Logins page no longer opens every player file each time.
_PLAYTIME_CACHE: Dict[str, Tuple[Tuple[int, int], Dict[str, Any]]] = {}
_PLAYTIME_LOCK = threading.Lock()


def _read_playtime_record(entry: Path) -> Optional[Dict[str, Any]]:
    """One save file's playtime fields, or None when it cannot be read."""
    record: Dict[str, Any] = {"played": None, "last_session": None,
                              "last_login": None, "level": None}
    try:
        with entry.open("r", encoding="latin-1", errors="replace") as handle:
            for index, line in enumerate(handle):
                # The character's own fields run to the first object; every
                # #O section after it carries its own Levl and Room.
                if index and line.startswith("#"):
                    break
                key, _, value = line.partition(" ")
                # "SesDur" is written with padding, so split on the first
                # space and strip rather than assuming one separator.
                value = value.strip()
                try:
                    if key == "Plyd":
                        record["played"] = int(value)
                    elif key == "SesDur":
                        record["last_session"] = int(value)
                    elif key == "SesLogin":
                        record["last_login"] = int(value)
                    elif key == "Levl":
                        record["level"] = int(value)
                    elif key == "LogO":
                        record["logout"] = int(value)
                except ValueError:
                    continue
    except OSError:
        return None
    return record


def read_tail_block(handle: Any, lines: int) -> tuple[bytes, int]:
    """The end of an open file holding at least `lines` lines, and where it ends.

    Reads backwards in blocks, so a large log is never loaded whole. The
    first line of what comes back may be partial; callers keep the last
    lines they need.
    """
    block_size = 64 * 1024
    handle.seek(0, os.SEEK_END)
    end_position = handle.tell()
    position = end_position
    chunks: deque[bytes] = deque()
    newline_count = 0
    while position > 0 and newline_count <= lines:
        size = min(block_size, position)
        position -= size
        handle.seek(position)
        chunk = handle.read(size)
        chunks.appendleft(chunk)
        newline_count += chunk.count(b"\n")
    return b"".join(chunks), end_position


def last_lines(text: str, lines: int) -> str:
    return "".join(text.splitlines(keepends=True)[-lines:])


def tail_log_file(path: Path, lines: int) -> str:
    """Read a bounded number of trailing lines without loading a large log."""
    with path.open("rb") as log_file:
        data, _ = read_tail_block(log_file, lines)
    return last_lines(data.decode("utf-8", errors="replace"), lines)


class FollowedFile:
    """A live feed's place in a log: which file it is reading, and how far.

    The followers used to keep only an offset and called a file rotated
    when it got smaller than that. A replacement the same size as what had
    been read then sent nothing, and a larger one had its first part
    skipped as though it had been sent. The device and inode say which
    file it is; the offset only says how far into it.

    poll() returns the text appended since the last call, or None when the
    file is no longer the one being followed -- replaced, truncated, or
    gone and back -- and the caller should take a fresh snapshot(). A file
    that is missing is simply nothing new until it reappears.

    With whole_lines, poll() returns complete lines only and carries a
    record with no newline yet over to the next call, so a record caught
    half written is not parsed as two. Either way a UTF-8 character split
    between two reads is decoded whole.
    """

    def __init__(self, path: Path, *, whole_lines: bool = False) -> None:
        self.path = path
        self.whole_lines = whole_lines
        self.identity: Optional[tuple[int, int]] = None
        self.position = 0
        self.carry = b""
        self.decoder = codecs.getincrementaldecoder("utf-8")(errors="replace")

    def _forget(self) -> None:
        self.identity = None
        self.position = 0
        self.carry = b""
        self.decoder.reset()

    def _text(self, data: bytes) -> str:
        if self.whole_lines:
            data = self.carry + data
            cut = data.rfind(b"\n") + 1
            self.carry = data[cut:]
            return data[:cut].decode("utf-8", errors="replace")
        return self.decoder.decode(data)

    def snapshot(self, lines: int) -> str:
        """Start over on the file as it is now; returns its trailing text."""
        self._forget()
        try:
            with self.path.open("rb") as handle:
                info = os.fstat(handle.fileno())
                data, end_position = read_tail_block(handle, lines)
        except FileNotFoundError:
            return ""
        self.identity = (info.st_dev, info.st_ino)
        self.position = end_position
        return self._text(data)

    def poll(self) -> Optional[str]:
        try:
            handle = self.path.open("rb")
        except FileNotFoundError:
            self._forget()
            return ""
        with handle:
            info = os.fstat(handle.fileno())
            if (info.st_dev, info.st_ino) != self.identity or info.st_size < self.position:
                return None
            if info.st_size == self.position:
                return ""
            handle.seek(self.position)
            data = handle.read(info.st_size - self.position)
        self.position += len(data)
        return self._text(data)


def parse_server_event_line(line: str) -> Optional[Dict[str, Any]]:
    """Parse one tab-separated event emitted by the game process."""
    parts = line.rstrip("\r\n").split("\t", 3)
    if len(parts) != 4:
        return None
    timestamp_text, channel, level_text, message = parts
    if channel not in {"info", "wizinfo"} or not message:
        return None
    try:
        timestamp = int(timestamp_text)
        level = int(level_text)
    except ValueError:
        return None
    if timestamp <= 0 or level < 0 or level > 70:
        return None
    return {
        "timestamp": timestamp,
        "channel": channel,
        "level": level if channel == "wizinfo" else None,
        "message": message,
    }


def parse_server_events(text: str, limit: int) -> list[Dict[str, Any]]:
    events = [parse_server_event_line(line) for line in text.splitlines()]
    return [event for event in events if event is not None][-limit:]


def snapshot_server_events(path: Path, limit: int) -> tuple[list[Dict[str, Any]], int]:
    """Read a bounded snapshot and the exact file position it represents."""
    try:
        with path.open("rb") as event_file:
            data, end_position = read_tail_block(event_file, limit)
    except FileNotFoundError:
        return [], 0
    return parse_server_events(data.decode("utf-8", errors="replace"), limit), end_position


def tail_server_events(path: Path, limit: int) -> list[Dict[str, Any]]:
    return snapshot_server_events(path, limit)[0]


@app.get("/api/logs")
async def tail_logs(lines: int = 200, _: None = Depends(require_rank(RANK_CREATOR))) -> PlainTextResponse:
    lines = max(1, min(lines, 5000))
    if not DEFAULT_LOG.exists():
        return PlainTextResponse("Log file not found.", status_code=404)
    try:
        return PlainTextResponse(await asyncio.to_thread(tail_log_file, DEFAULT_LOG, lines))
    except OSError:
        return PlainTextResponse("Error reading log file.", status_code=500)


@app.get("/api/logs/page")
async def log_page(
    limit: int = Query(default=50, ge=1, le=1000),
    offset: int = Query(default=0, ge=0),
    _: None = Depends(require_rank(RANK_CREATOR)),
) -> Dict[str, Any]:
    """One page of the game log, counted back from the newest line.

    The plain /api/logs tail caps how far back you can see; this pages
    instead, so an old entry is reachable rather than merely beyond the
    ceiling. Offset 0 is the newest page.
    """
    if not DEFAULT_LOG.exists():
        return {
            "present": False, "lines": [], "total": 0,
            "offset": offset, "limit": limit, "has_more": False,
        }

    def read() -> list[str]:
        with DEFAULT_LOG.open("r", encoding="utf-8", errors="replace") as handle:
            return handle.read().splitlines()

    try:
        every = await asyncio.to_thread(read)
    except OSError:
        raise HTTPException(status_code=500, detail="Error reading log file")

    # Newest first, so paging forward walks backwards through history.
    every.reverse()
    window = every[offset:offset + limit]
    return {
        "present": True,
        "lines": window,
        "total": len(every),
        "offset": offset,
        "limit": limit,
        "has_more": offset + len(window) < len(every),
    }


@app.get("/api/events")
async def server_events(
    limit: int = Query(default=200, ge=1, le=MAX_EVENT_HISTORY),
    offset: int = Query(default=0, ge=0),
    paged: bool = Query(default=False),
    rank: int = Depends(require_rank(RANK_IMMORTAL)),
) -> Any:
    """Server activity, newest first: WIZINFO only up to your rank, as the
    game sends it (comm.c, wizinfo_send).

    Returns a bare list by default because that is what the existing
    callers expect; `paged=1` asks for the envelope with a total, which is
    what the dashboard needs to show "page 2 of 9" rather than guessing.
    """
    try:
        every = await asyncio.to_thread(
            tail_server_events, EVENT_LOG, MAX_EVENT_HISTORY)
    except OSError:
        raise HTTPException(status_code=500, detail="Error reading server activity")
    every = [event for event in every if event_visible(event, rank)]

    # snapshot_server_events returns file order, oldest first. The bare-list
    # callers expect the newest `limit` in that order, so preserve it.
    if not paged:
        return every[-limit:]

    # Paging counts back from the newest, so offset 0 is the current page.
    newest_first = list(reversed(every))
    window = newest_first[offset:offset + limit]
    return {
        "events": window,
        "total": len(every),
        "offset": offset,
        "limit": limit,
        "has_more": offset + len(window) < len(every),
    }


def event_visible(event: Dict[str, Any], rank: int) -> bool:
    level = event.get("level")
    return level is None or int(level) <= rank


async def accept_admin_websocket(websocket: WebSocket, need: int = RANK_IMMORTAL) -> int:
    """Accept a protected WebSocket and give the rank it acts at: the
    creator's for a local session or the shared token, a website account's
    own staff rank for its session. 0, closed, when below `need`."""
    rank = 0
    if local_admin_websocket_authenticated(websocket):
        rank = RANK_CREATOR
    else:
        rank = await asyncio.to_thread(user_websocket_rank, websocket)
    await websocket.accept()
    if rank >= need:
        return rank
    try:
        auth_message = await asyncio.wait_for(websocket.receive_text(), timeout=5)
        auth_payload = json.loads(auth_message)
        supplied_token = auth_payload.get("token", "") if isinstance(auth_payload, dict) else ""
        if (
            not isinstance(auth_payload, dict)
            or auth_payload.get("type") != "auth"
            or not _WEB_ADMIN_TOKEN
            or not secrets.compare_digest(str(supplied_token), _WEB_ADMIN_TOKEN)
        ):
            await websocket.close(code=4003)
            return 0
    except (asyncio.TimeoutError, json.JSONDecodeError, WebSocketDisconnect):
        try:
            await websocket.close(code=4003)
        except RuntimeError:
            pass
        return 0
    return RANK_CREATOR


async def follow_log(websocket: Any, path: Path, interval: float = 1.0) -> None:
    """Send the log's last lines, then whatever is appended, until cancelled.

    A replaced or truncated log is sent again from its last lines.
    """
    cursor = FollowedFile(path)
    initial = await asyncio.to_thread(cursor.snapshot, 200)
    await websocket.send_text(last_lines(initial, 200))

    while True:
        await asyncio.sleep(interval)
        new_text = await asyncio.to_thread(cursor.poll)
        if new_text is None:
            rotated = last_lines(await asyncio.to_thread(cursor.snapshot, 200), 200)
            if rotated:
                await websocket.send_text(rotated)
        elif new_text:
            await websocket.send_text(new_text)


async def follow_events(websocket: Any, path: Path, interval: float = 1.0,
                        rank: int = RANK_CREATOR) -> None:
    """Send a snapshot of server events, then each new one, until cancelled.
    WIZINFO only up to `rank` (event_visible).

    A replaced or truncated file is sent as a fresh snapshot.
    """
    limit = min(300, MAX_EVENT_HISTORY)
    cursor = FollowedFile(path, whole_lines=True)

    def visible(events: list) -> list:
        return [event for event in events if event_visible(event, rank)]

    initial = await asyncio.to_thread(cursor.snapshot, limit)
    await websocket.send_json({"type": "snapshot", "events": visible(parse_server_events(initial, limit))})

    while True:
        await asyncio.sleep(interval)
        new_text = await asyncio.to_thread(cursor.poll)
        if new_text is None:
            rotated = await asyncio.to_thread(cursor.snapshot, limit)
            await websocket.send_json(
                {"type": "snapshot", "events": visible(parse_server_events(rotated, limit))})
        elif new_text:
            parsed = visible(parse_server_events(new_text, MAX_EVENT_HISTORY))
            if parsed:
                await websocket.send_json({"type": "events", "events": parsed})


@app.websocket("/ws/logs")
async def websocket_logs(websocket: WebSocket) -> None:
    if not websocket_origin_allowed(websocket):
        await websocket.close(code=1008)
        return
    if not await accept_admin_websocket(websocket, RANK_CREATOR):
        return

    async def watch_disconnect() -> None:
        while True:
            message = await websocket.receive()
            if message["type"] == "websocket.disconnect":
                return
            if message.get("text"):
                try:
                    payload = json.loads(message["text"])
                except json.JSONDecodeError:
                    continue
                if isinstance(payload, dict) and payload.get("type") == "close":
                    return

    tasks = {
        asyncio.create_task(watch_disconnect()),
        asyncio.create_task(follow_log(websocket, DEFAULT_LOG)),
    }
    try:
        await asyncio.wait(tasks, return_when=asyncio.FIRST_COMPLETED)
    except asyncio.CancelledError:
        # Test clients and ASGI servers can cancel the endpoint instead of
        # delivering a final disconnect frame. Treat that as a normal close.
        pass
    finally:
        for task in tasks:
            task.cancel()
        results = await asyncio.gather(*tasks, return_exceptions=True)
        for result in results:
            if isinstance(result, OSError):
                print(f"Log WebSocket error: {result}")
        try:
            await websocket.close()
        except (RuntimeError, WebSocketDisconnect, OSError):
            # Closing a socket the browser already dropped raises one of
            # these (uvicorn's ClientDisconnected is an OSError); it is
            # gone either way, and a traceback per dropped tab was noise.
            pass


@app.websocket("/ws/events")
async def websocket_events(websocket: WebSocket) -> None:
    if not websocket_origin_allowed(websocket):
        await websocket.close(code=1008)
        return
    rank = await accept_admin_websocket(websocket)
    if not rank:
        return

    async def watch_disconnect() -> None:
        while True:
            message = await websocket.receive()
            if message["type"] == "websocket.disconnect":
                return
            if message.get("text"):
                try:
                    payload = json.loads(message["text"])
                except json.JSONDecodeError:
                    continue
                if isinstance(payload, dict) and payload.get("type") == "close":
                    return

    tasks = {
        asyncio.create_task(watch_disconnect()),
        asyncio.create_task(follow_events(websocket, EVENT_LOG, rank=rank)),
    }
    try:
        await asyncio.wait(tasks, return_when=asyncio.FIRST_COMPLETED)
    except asyncio.CancelledError:
        pass
    finally:
        for task in tasks:
            task.cancel()
        results = await asyncio.gather(*tasks, return_exceptions=True)
        for result in results:
            if isinstance(result, OSError):
                print(f"Event WebSocket error: {result}")
        try:
            await websocket.close()
        except (RuntimeError, WebSocketDisconnect, OSError):
            # Closing a socket the browser already dropped raises one of
            # these (uvicorn's ClientDisconnected is an OSError); it is
            # gone either way, and a traceback per dropped tab was noise.
            pass


@app.post("/api/announce")
async def send_announcement(
    request: AnnounceRequest, _: None = Depends(require_rank(RANK_ANNOUNCE))
) -> str:
    """Send a framed message to every player who is online.

    Distinct from /api/wizinfo, which only reaches immortals at or above a
    level -- an operator sending one of those sees nothing happen and
    reasonably concludes the dashboard is broken.
    """
    message = validated_queue_payload(request.message, "Announcement", 400)
    append_queue_action(f"announce|{message}")
    return "queued"


@app.post("/api/wizinfo")
async def send_wizinfo(request: WizinfoRequest,
                       rank: int = Depends(require_rank(RANK_IMMORTAL))) -> str:
    message = validated_queue_payload(request.message, "Message", 4000)
    level = request.level if request.level is not None else 62
    if level < 1 or level > 70:
        raise HTTPException(status_code=400, detail="Level must be between 1 and 70")
    if level > rank:
        raise HTTPException(status_code=403, detail=f"You can send WIZINFO up to level {rank}.")
    append_queue_action(f"wizinfo|{level}|{message}")
    return "queued"


@app.post("/api/command")
async def run_command(body: CommandRequest, request: Request,
                      x_admin_token: str = Header(default="")) -> Dict[str, Any]:
    """Run a game command as your linked character, at its rank (comm.c,
    run_web_command): what it could do in game, and no more. The game
    writes what it printed to area/webcmd/<id>.txt; GET
    /api/command/<id> fetches it."""
    rank = await require_rank(RANK_IMMORTAL)(request, x_admin_token)
    command = validated_queue_payload(body.command, "Command", COMMAND_MAX_LENGTH)
    user = await asyncio.to_thread(get_authenticated_user, request)
    if rank >= RANK_CREATOR and (user is None or not user.get("staff_rank")):
        label = "WebAdmin"
    else:
        label = f"{user['username']}/{user['staff_character']}" if user else "WebAdmin"
        label = re.sub(r"[^A-Za-z0-9_./-]", "", label)[:48] or "WebAdmin"
    result_id = secrets.token_hex(16)
    WEB_COMMAND_OWNERS[result_id] = (user["id"] if user else 0, time.time())
    append_queue_action(f"command_as|{result_id}|{label}|{rank}|{command}")
    return {"queued": True, "id": result_id, "rank": rank,
            "character": user.get("staff_character") if user else "WebAdmin"}


WEB_COMMAND_DIR_NAME = "webcmd"
WEB_COMMAND_OWNERS: Dict[str, tuple] = {}


@app.get("/api/command/{result_id}")
async def command_result(result_id: str, request: Request,
                         x_admin_token: str = Header(default="")) -> Dict[str, Any]:
    """What a queued command printed, once the game has run it (it reads
    the queue each second). Only to whoever sent it; read once."""
    await require_rank(RANK_IMMORTAL)(request, x_admin_token)
    if not re.fullmatch(r"[0-9a-f]{32}", result_id):
        raise HTTPException(status_code=404, detail="No such command")
    owner = WEB_COMMAND_OWNERS.get(result_id)
    user = await asyncio.to_thread(get_authenticated_user, request)
    if owner is None or owner[0] != (user["id"] if user else 0):
        raise HTTPException(status_code=404, detail="No such command")
    path = AREA_PATH / WEB_COMMAND_DIR_NAME / f"{result_id}.txt"
    try:
        text = await asyncio.to_thread(path.read_text, encoding="latin-1")
    except FileNotFoundError:
        if time.time() - owner[1] > 30:
            WEB_COMMAND_OWNERS.pop(result_id, None)
            return {"done": True, "output": "", "note": "The game did not answer in time."}
        return {"done": False}
    WEB_COMMAND_OWNERS.pop(result_id, None)
    try:
        path.unlink()
    except OSError:
        pass
    # Drop the bookkeeping of commands nobody came back for.
    cutoff = time.time() - 600
    for key in [k for k, v in WEB_COMMAND_OWNERS.items() if v[1] < cutoff]:
        WEB_COMMAND_OWNERS.pop(key, None)
    return {"done": True, "output": text}


@app.post("/api/backup")
async def run_backup(_: None = Depends(require_rank(RANK_BACKUP))) -> str:
    append_queue_action("backup")
    return "queued"


@app.get("/api/backups")
async def list_backups(_: None = Depends(require_rank(RANK_BACKUP))) -> list[Dict[str, Any]]:
    return (await asyncio.to_thread(backup_records))[:100]


@app.post("/api/shutdown")
async def run_shutdown(_: None = Depends(require_rank(RANK_CREATOR))) -> str:
    append_queue_action("shutdown")
    return "queued"


@app.post("/api/reload")
async def reload_areas(_: None = Depends(verify_token)) -> Dict[str, Any]:
    """Refresh the dashboard's area snapshot without changing the game state."""
    global AREA_HEALTH_CACHE, parser

    def build_snapshot() -> tuple[AreaParser, Dict[str, Any]]:
        candidate = AreaParser(AREA_PATH)
        candidate.parse_all()
        return candidate, build_area_health(candidate, AREA_PATH)

    try:
        new_parser, health = await asyncio.to_thread(build_snapshot)
    except Exception as e:
        raise HTTPException(status_code=500, detail=f"Reload failed: {e}")

    critical_issues = [
        issue
        for issue in health["issues"]
        if issue.get("severity") == "critical"
    ]
    if critical_issues:
        raise HTTPException(
            status_code=422,
            detail={
                "message": "Reload rejected; the current area data remains active",
                "summary": health["summary"],
                "issues": critical_issues[:100],
            },
        )

    # A single assignment preserves the last known-good parser until validation
    # succeeds and includes resets/errors as well as the primary dictionaries.
    parser = new_parser
    AREA_HEALTH_CACHE = health
    AREA_MAP_CACHE.clear()
    return {
        "status": "ok",
        "areas": len(parser.areas),
        "mobiles": len(parser.mobiles),
        "objects": len(parser.objects),
        "rooms": len(parser.rooms),
        "parse_errors": parser.errors,
    }


@app.get("/api/objects/{vnum}")
async def get_object(vnum: int) -> Dict[str, Any]:
    obj = parser.objects.get(vnum)
    if not obj:
        raise HTTPException(status_code=404, detail="Object not found")

    carried_by_with_rates = []
    for mob_vnum in obj.carried_by:
        mob = parser.mobiles.get(mob_vnum)
        if mob:
            carried_by_with_rates.append({
                "vnum": mob.vnum,
                "name": mob.short_desc,
                "level": mob.level,
                "area": mob.area_name,
                "drop_rate": 0
            })
    
    # Decode affects to human-readable format
    decoded_affects = decode_applies(obj.affects)
    item_type_num = int(obj.item_type) if obj.item_type.isdigit() else 0
    decoded_item_type = ITEM_TYPES.get(item_type_num, obj.item_type)
    decoded_extra_flags = decode_flags(obj.extra_flags, ITEM_FLAGS)
    decoded_extra_flags2 = decode_flags(obj.extra_flags2, ITEM_FLAGS2)
    decoded_wear_flags = decode_flags(obj.wear_flags, WEAR_FLAGS)
    
    # Interpret values
    values_interpreted = interpret_values(item_type_num, obj.values, obj.level)
    
    return {
        "vnum": obj.vnum,
        "keywords": obj.keywords,
        "short_desc": obj.short_desc,
        "long_desc": obj.long_desc,
        "material": obj.material,
        "item_type": decoded_item_type,
        "item_type_raw": obj.item_type,
        "level": obj.level,
        "weight": obj.weight,
        "cost": obj.cost,
        "condition": obj.condition,
        "extra_flags": decoded_extra_flags + decoded_extra_flags2,
        "extra_flags_raw": obj.extra_flags,
        "wear_flags": decoded_wear_flags,
        "wear_flags_raw": obj.wear_flags,
        "values": obj.values,
        "values_interpreted": values_interpreted,
        "affects": decoded_affects,
        "affects_raw": obj.affects,
        "extra_descr": obj.extra_descr,
        "area": obj.area_name,
        "area_file": obj.area_file,
        "carried_by": carried_by_with_rates
    }


@app.get("/api/stats")
async def get_stats() -> Dict[str, int]:
    return {
        "mobiles": len(parser.mobiles),
        "objects": len(parser.objects),
        "rooms": len(parser.rooms),
        "areas": len(parser.areas)
    }


@app.get("/api/area_health")
async def get_area_health(include_issues: bool = True) -> Dict[str, Any]:
    report = web_area_health(await asyncio.to_thread(current_area_health))
    if include_issues:
        return report
    return {"summary": report["summary"]}


@app.get("/api/players")
async def list_players(_: None = Depends(verify_token)) -> list[str]:
    """Return sorted list of all player names (extension-less files only),
    the archived ones too: opening one says it is archived."""
    return await asyncio.to_thread(player_names)


def player_names() -> list[str]:
    """/api/players's body: a stat of every player file, so in a thread."""
    live = _player_names_in(PLAYER_PATH)
    known = {n.casefold() for n in live}
    archived = [n for n in _player_names_in(PLAYER_PATH / PLAYER_ARCHIVE_SUBDIR)
                if n.casefold() not in known]
    return sorted(live + archived, key=str.lower)


@app.get("/api/player/{name}")
async def get_player(name: str, _: None = Depends(require_rank(RANK_PLAYER_FILE))) -> Dict[str, Any]:
    """Return full parsed player profile."""
    if not PLAYER_NAME_RE.fullmatch(name):
        raise HTTPException(status_code=400, detail="Invalid player name")
    data = await asyncio.to_thread(parse_player_file, name)
    if data is None:
        raise HTTPException(status_code=404, detail=f"Player '{name}' not found")
    return data


@app.get("/api/mobs")
async def get_mobs(
    response: Response,
    limit: int = 10000,
    offset: int = 0,
    q: Optional[str] = None,
) -> list:
    limit = max(1, min(limit, 50000))
    offset = max(0, offset)
    query = (q or "").strip().casefold()
    matching = [
        mob
        for _, mob in sorted(parser.mobiles.items())
        if not query
        or query in str(mob.vnum)
        or query in mob.short_desc.casefold()
        or query in mob.keywords.casefold()
        or query in mob.race.casefold()
        or query in mob.area_name.casefold()
    ]
    response.headers["X-Total-Count"] = str(len(matching))
    result = []
    for mob in matching[offset:offset + limit]:
        result.append({
            "vnum": mob.vnum,
            "short_desc": mob.short_desc,
            "long_desc": mob.long_desc,
            "level": mob.level,
            "race": mob.race,
            "keywords": mob.keywords,
            "area": mob.area_name,
            "area_file": mob.area_file
        })
    return result


@app.get("/api/rooms")
async def get_rooms(
    response: Response,
    limit: int = 10000,
    offset: int = 0,
    q: Optional[str] = None,
) -> list:
    limit = max(1, min(limit, 50000))
    offset = max(0, offset)
    query = (q or "").strip().casefold()
    matching = [
        room
        for _, room in sorted(parser.rooms.items())
        if not query
        or query in str(room.vnum)
        or query in room.name.casefold()
        or query in room.description.casefold()
        or query in room.area_name.casefold()
    ]
    response.headers["X-Total-Count"] = str(len(matching))
    result = []
    for room in matching[offset:offset + limit]:
        # Decode room flags
        decoded_flags = decode_flags(room.room_flags, ROOM_FLAGS)
        
        # Decode sector type
        sector_num = int(room.sector_type) if room.sector_type.isdigit() else 0
        decoded_sector = SECTOR_TYPES.get(sector_num, room.sector_type)
        
        result.append({
            "vnum": room.vnum,
            "name": room.name,
            "description": room.description,
            "sector_type": decoded_sector,
            "sector_type_raw": room.sector_type,
            "room_flags": decoded_flags,
            "room_flags_raw": room.room_flags,
            "area": room.area_name,
            "area_file": room.area_file,
            "exits_count": len(room.exits),
            "mob_count": len(room.mobs),
            "obj_count": len(room.objects)
        })
    return result


# Help/documentation area files that should be hidden from the database view
HELP_AREA_FILES = {'commands.are', 'skills.are', 'spells.are', 'masters.are', 'toc.are', 'help.are', 'social.are'}

@app.get("/api/areas")
async def get_areas() -> list:
    result = []
    try:
        for area in parser.areas.values():
            # Skip help/documentation files
            if area.filename in HELP_AREA_FILES:
                continue
            
            # Parse area name: "Builder    Area Name" -> separate fields
            full_name = area.name
            parts = full_name.split(None, 1)  # Split on first whitespace
            if len(parts) == 2:
                builder = parts[0].strip()
                area_name = parts[1].strip()
            else:
                builder = ""
                area_name = full_name.strip()
            
            result.append({
                "name": area_name,
                "full_name": full_name,
                "builder": builder,
                "filename": area.filename,
                "builders": area.builders,
                "vnums": getattr(area, "vnums", "")
            })
    except Exception as e:
        print(f"Error in get_areas: {e}")
        # Return partial result or empty list instead of 500
        return result
    # Sort by area name (case-insensitive)
    result.sort(key=lambda a: a["name"].lower())
    return result


@app.get("/api/areas/{filename}/map")
async def get_area_map(filename: str) -> Dict[str, Any]:
    """Generate map data for an area with room positions calculated using BFS layout."""
    cached = AREA_MAP_CACHE.get(filename)
    if cached is not None:
        return cached
    
    # Find the area
    area = parser.areas.get(filename)
    if not area:
        raise HTTPException(status_code=404, detail="Area not found")
    
    # Get all rooms in this area
    area_rooms = [r for r in parser.rooms.values() if r.area_file == filename]
    if not area_rooms:
        raise HTTPException(status_code=404, detail="No rooms found in area")
    
    # Room squares: a walk of the exits, or for Hyrule its known plan
    # (webadmin/area_layout.py).
    layout = area_layout.layout_area(filename, area_rooms)
    positions = layout["positions"]

    # Build result
    result_rooms = []
    for room in area_rooms:
        pos = positions.get(room.vnum, (0, 0))
        
        # Get mob/object info
        mob_names = []
        for mob_vnum in room.mobs:
            mob = parser.mobiles.get(mob_vnum)
            if mob:
                mob_names.append(mob.short_desc)
        
        obj_names = []
        for obj_vnum in room.objects:
            obj = parser.objects.get(obj_vnum)
            if obj:
                obj_names.append(obj.short_desc)
        
        result_rooms.append({
            "vnum": room.vnum,
            "name": room.name,
            "description": room.description,
            "x": pos[0],
            "y": pos[1],
            # "far": an exit the map does not draw -- between two blocks of
            # a plan (a dungeon's door on Hyrule's overworld) or a warp
            # across it (area_layout.far_exit).
            "exits": [{"direction": ex.direction, "to_room": ex.to_room, "keyword": ex.keyword,
                       "far": area_layout.far_exit(layout, room.vnum, ex.to_room)}
                      for ex in room.exits],
            "mob_count": len(room.mobs),
            "obj_count": len(room.objects),
            "mob_names": mob_names[:3],  # Limit to first 3
            "obj_names": obj_names[:3],
        })
    
    map_result = {
        "area_name": area.name,
        "filename": filename,
        "rooms": result_rooms,
        "labels": layout["labels"],
    }

    AREA_MAP_CACHE[filename] = map_result
    return map_result


_STAT_FILTER_RE = re.compile(r"^\s*([a-z][a-z _]*?)\s*(>=|<=|==|!=|>|<|=)\s*([+-]?\d{1,10})\s*$")


def _parse_stat_filter(text: Optional[str]) -> Optional[Tuple[str, int]]:
    """stat_filter as (stat words, threshold) -- "hitroll>5", "hit points>20",
    "save_vs_spell>-3" -- or None when there is none. Checked once, before
    the objects are walked: a filter that cannot be read used to be dropped
    without a word, and every object came back as though it had matched
    (review, 2026-11-12). Only ">" is supported, and the words must name
    part of an apply location (APPLY_LOCATIONS), as the match below reads
    them. Anything else is a 400 that says why."""
    if text is None or not text.strip():
        return None
    if len(text) > 64:
        raise HTTPException(status_code=400, detail="stat_filter is too long (64 characters at most)")
    found = _STAT_FILTER_RE.match(text.lower())
    if not found:
        raise HTTPException(status_code=400, detail=(
            "stat_filter must be <stat>><number>, e.g. hitroll>5"))
    words, op, number = found.groups()
    if op != ">":
        raise HTTPException(status_code=400, detail=(
            "stat_filter supports only '>' (e.g. hitroll>5), not '%s'" % op))
    words = " ".join(words.replace("_", " ").split())
    if not any(words in name.lower() for name in APPLY_LOCATIONS.values()):
        raise HTTPException(status_code=400, detail=(
            "stat_filter names no stat an object can raise: %s (try one of: %s)"
            % (words, ", ".join(sorted(set(APPLY_LOCATIONS.values()))))))
    value = int(number)
    if abs(value) > 1_000_000_000:
        raise HTTPException(status_code=400, detail="stat_filter's number is out of range")
    return words, value


@app.get("/api/objects")
async def get_objects(
    response: Response,
    limit: int = 10000,
    offset: int = 0,
    name: Optional[str] = None,
    min_level: Optional[int] = None,
    max_level: Optional[int] = None,
    item_type: Optional[str] = None,
    wear_flag: Optional[str] = None,
    extra_flags: Optional[str] = None,
    stat_filter: Optional[str] = None
) -> list:
    limit = max(1, min(limit, 50000))
    offset = max(0, offset)
    stat_wanted = _parse_stat_filter(stat_filter)
    result = []
    total = 0
    
    for _, obj in sorted(parser.objects.items()):
        # Filters
        if name and name.lower() not in obj.short_desc.lower() and name.lower() not in obj.keywords.lower():
            continue
        if min_level is not None and obj.level < min_level:
            continue
        if max_level is not None and obj.level > max_level:
            continue
            
        # Get item type number and name
        try:
            item_type_num = int(obj.item_type) if obj.item_type.isdigit() else 0
        except:
            item_type_num = 0
            
        item_type_name = ITEM_TYPES.get(item_type_num, obj.item_type)
        
        if item_type and item_type.lower() not in item_type_name.lower():
            continue
            
        # Decode flags
        flags_decoded = decode_flags(obj.extra_flags, ITEM_FLAGS)
        flags2_decoded = decode_flags(obj.extra_flags2, ITEM_FLAGS2)
        wear_decoded = decode_flags(obj.wear_flags, WEAR_FLAGS)
        
        if wear_flag:
            found_wear = False
            for flag in wear_decoded:
                if wear_flag.lower() in flag.lower():
                    found_wear = True
                    break
            if not found_wear:
                continue

        if extra_flags:
            # Expect comma-separated list of required flags
            req_flags = [f.strip().lower() for f in extra_flags.split(',')]
            all_obj_flags = [f.lower() for f in flags_decoded + flags2_decoded]
            if not all(rf in all_obj_flags for rf in req_flags):
                continue
        
        # Stat filter (e.g. "hitroll>5"), read once above.
        if stat_wanted is not None:
            s_name, s_val = stat_wanted
            found_stat = False
            for aff in obj.affects:
                loc_name = APPLY_LOCATIONS.get(aff.get('location', 0), '').lower()
                try:
                    modifier = int(aff.get('modifier', 0))
                except (TypeError, ValueError):
                    continue
                if s_name in loc_name and modifier > s_val:
                    found_stat = True
                    break
            if not found_stat:
                continue

        total += 1
        if total <= offset or len(result) >= limit:
            continue

        affects_decoded = decode_applies(obj.affects)
        
        # Interpret values based on item type
        values_interpreted = interpret_values(item_type_num, obj.values, obj.level)
        
        # Get mobs that carry this object
        carriers = []
        for mob_vnum in obj.carried_by:
            if mob_vnum in parser.mobiles:
                mob = parser.mobiles[mob_vnum]
                carriers.append({
                    "vnum": mob.vnum,
                    "name": mob.short_desc,
                    "level": mob.level,
                    "area": mob.area_name
                })
        
        result.append({
            "vnum": obj.vnum,
            "keywords": obj.keywords,
            "short_desc": obj.short_desc,
            "long_desc": obj.long_desc,
            "material": obj.material,
            "item_type": item_type_name,
            "item_type_num": item_type_num,
            "level": obj.level,
            "weight": obj.weight,
            "cost": obj.cost,
            "condition": obj.condition,
            "flags": flags_decoded,
            "flags2": flags2_decoded,
            "wear_locations": wear_decoded,
            "affects": affects_decoded,
            "affects_raw": obj.affects,
            "values": obj.values,
            "values_interpreted": values_interpreted,
            "extra_descriptions": obj.extra_descr,
            "carried_by": carriers,
            "area": obj.area_name,
            "area_file": obj.area_file
        })
    response.headers["X-Total-Count"] = str(total)
    return result


@app.get("/api/rooms/{vnum}")
async def get_room(vnum: int) -> Dict[str, Any]:
    room = parser.rooms.get(vnum)
    if not room:
        raise HTTPException(status_code=404, detail="Room not found")

    # Resolve mobs
    mobs_in_room = []
    for mob_vnum in room.mobs:
        mob = parser.mobiles.get(mob_vnum)
        if mob:
            mobs_in_room.append({
                "vnum": mob.vnum,
                "name": mob.short_desc,
                "level": mob.level,
                "race": mob.race
            })

    # Resolve objects
    objects_in_room = []
    for obj_vnum in room.objects:
        obj = parser.objects.get(obj_vnum)
        if obj:
            objects_in_room.append({
                "vnum": obj.vnum,
                "name": obj.short_desc,
                "level": obj.level,
                "item_type": ITEM_TYPES.get(int(obj.item_type) if obj.item_type.isdigit() else 0, obj.item_type)
            })

    # Resolve exits
    exits_data = []
    for ex in room.exits:
        to_room_name = "Unknown"
        to_room = parser.rooms.get(ex.to_room)
        if to_room:
            to_room_name = to_room.name
            
        exits_data.append({
            "direction": parser.DIRECTIONS[ex.direction] if 0 <= ex.direction < len(parser.DIRECTIONS) else str(ex.direction),
            "to_room": ex.to_room,
            "to_room_name": to_room_name,
            "keyword": ex.keyword,
            "locks": ex.locks,
            "key_vnum": ex.key_vnum
        })

    # Decode room flags
    decoded_flags = decode_flags(room.room_flags, ROOM_FLAGS)
    
    # Decode sector type
    sector_num = int(room.sector_type) if room.sector_type.isdigit() else 0
    decoded_sector = SECTOR_TYPES.get(sector_num, room.sector_type)

    return {
        "vnum": room.vnum,
        "name": room.name,
        "description": room.description,
        "area": room.area_name,
        "area_file": room.area_file,
        "room_flags": decoded_flags,
        "room_flags_raw": room.room_flags,
        "sector_type": decoded_sector,
        "sector_type_raw": room.sector_type,
        "exits": exits_data,
        "extra_descr": room.extra_descr,
        "mobs": mobs_in_room,
        "objects": objects_in_room
    }


@app.get("/api/mobs/{vnum}")
async def get_mob(vnum: int) -> Dict[str, Any]:
    if vnum not in parser.mobiles:
        raise HTTPException(status_code=404, detail="Mobile not found")
    
    mob = parser.mobiles[vnum]
    
    # Interpret values
    values_interpreted = interpret_mob_values(mob)
    
    # Get drops
    drops = []
    for obj_vnum in mob.drops:
        if obj_vnum in parser.objects:
            obj = parser.objects[obj_vnum]
            drops.append({
                "vnum": obj.vnum,
                "name": obj.short_desc,
                "level": obj.level,
                "chance": 100,
                "item_type": ITEM_TYPES.get(int(obj.item_type) if obj.item_type.isdigit() else 0, obj.item_type)
            })
    
    # Get spawn rooms
    spawn_rooms = []
    for room_vnum in mob.spawn_rooms:
        if room_vnum in parser.rooms:
            room = parser.rooms[room_vnum]
            spawn_rooms.append({
                "vnum": room.vnum,
                "name": room.name,
                "area": room.area_name
            })
    
    # Decode flags
    act_decoded = decode_flags(mob.act_flags, ACT_FLAGS)
    off_decoded = decode_flags(mob.off_flags, OFF_FLAGS)
    imm_decoded = decode_flags(mob.imm_flags, IMM_FLAGS)
    res_decoded = decode_flags(mob.res_flags, RES_FLAGS)
    vuln_decoded = decode_flags(mob.vuln_flags, VULN_FLAGS)
    form_decoded = decode_flags(mob.form, FORM_FLAGS)
    parts_decoded = decode_flags(mob.parts, PART_FLAGS)
    affected_decoded = decode_flags(mob.affected_by, AFFECTED_FLAGS)

    return {
        "vnum": mob.vnum,
        "keywords": mob.keywords,
        "short_desc": mob.short_desc,
        "long_desc": mob.long_desc,
        "description": mob.description,
        "race": mob.race,
        "level": mob.level,
        "alignment": mob.alignment,
        "hitroll": mob.hitroll,
        "ac": mob.ac,
        "hitp_dice": mob.hitp_dice,
        "mana_dice": mob.mana_dice,
        "dam_dice": mob.dam_dice,
        "dam_type": mob.dam_type,
        "start_pos": mob.start_pos,
        "default_pos": mob.default_pos,
        "sex": mob.sex,
        "wealth": mob.wealth,
        "form": form_decoded,
        "parts": parts_decoded,
        "size": mob.size,
        "material": mob.material,
        "act_flags": act_decoded,
        "act_flags_raw": mob.act_flags,
        "affected_by": affected_decoded,
        "affected_by_raw": mob.affected_by,
        "off_flags": off_decoded,
        "off_flags_raw": mob.off_flags,
        "imm_flags": imm_decoded,
        "imm_flags_raw": mob.imm_flags,
        "res_flags": res_decoded,
        "res_flags_raw": mob.res_flags,
        "vuln_flags": vuln_decoded,
        "vuln_flags_raw": mob.vuln_flags,
        "form_flags": form_decoded,
        "parts_flags": parts_decoded,
        "values_interpreted": values_interpreted,
        "area": mob.area_name,
        "area_file": mob.area_file,
        "drops": drops,
        "spawn_rooms": spawn_rooms
    }


# create_object's dice for a level -1 weapon (dice_thrown / dice_size in
# src/db.c): the commonest of its three rolls.
_DICE_THROWN = [
    2,3,3,3,3,4,4,4,3,3,3,4,4,4,4,4,4,4,4,4,5,5,4,4,5,7,4,6,6,5,5,5,
    6,6,6,6,6,6,7,7,7,5,5,5,6,7,8,8,6,6,6,6,7,8,8,8,8,8,8,8,8,8,8,8]
_DICE_SIZE = [
    4,3,3,3,4,3,3,3,5,6,6,4,4,5,5,5,5,6,6,6,5,5,7,7,6,4,8,5,5,7,7,7,
    6,6,6,7,7,7,6,6,6,9,9,9,8,7,6,6,9,9,9,9,8,7,7,7,7,7,7,7,7,7,7,7]

# wear_obj tries the wear flags in this order and uses the first that
# fits, so an item goes to exactly one kind of slot. A light is a light
# whatever its flags say.
GEAR_WEAR_ORDER = ["finger", "neck", "body", "head", "legs", "feet", "hands",
                   "arms", "about", "waist", "wrist", "shield", "wield", "hold"]
GEAR_RACE_ONLY = ("human-only", "elf-only", "dwarf-only", "halfling-only",
                  "saurian-only")


# The level each class can first have "dual wield" (skill_table in const.c;
# the Assassin guildmaster teaches it to thieves). No other class reaches
# it below immortal level.
DUAL_WIELD_LEVEL = {"thief": 17}


def _gear_two_handed(values) -> bool:
    """WEAPON_TWO_HANDS (F) in a weapon's flags, value[4]: SECONDARY
    refuses one."""
    try:
        return bool(parse_flag_value(str(values[4])) & flag_bit("F"))
    except (IndexError, TypeError, ValueError):
        return False


def _gear_today():
    """The date the holidays are judged by: the host's, as the game's
    calendar (holiday.c) reads the host's local clock. Tests patch it."""
    import datetime
    return datetime.date.today()


def _gear_natural_slot(obj, item_type: int) -> Optional[str]:
    """The one slot WEAR would put this in, or None."""
    if item_type == ITEM_TYPE_LIGHT:
        return "light"
    worn = set(decode_flags(obj.wear_flags, WEAR_FLAGS))
    for slot in GEAR_WEAR_ORDER:
        if slot in worn:
            return slot
    return None


def _gear_race_ok(obj, race_flag: Optional[str]) -> bool:
    """wear_requirements_met's rule: when the race-restricted flag is set,
    the race flags name everyone it suits."""
    if "race-restricted" not in decode_flags(obj.extra_flags, ITEM_FLAGS):
        return True
    allowed = [f for f in decode_flags(obj.extra_flags2, ITEM_FLAGS2)
               if f in GEAR_RACE_ONLY]
    return not allowed or race_flag in allowed


_GEAR_REACHABLE: Dict[str, Any] = {"key": None, "rooms": None}


def _gear_reachable_rooms():
    """Every room a player can reach from the Oak Tree Square, by the same
    walk tools/build_directions.py makes for the published routes: exits,
    portals, handholds and teleport rooms. Cached per parsed world; None if
    the walk cannot be made, which turns the check off rather than hiding
    everything."""
    key = id(parser)
    if _GEAR_REACHABLE["key"] == key:
        return _GEAR_REACHABLE["rooms"]
    rooms = None
    try:
        import importlib.util
        spec = importlib.util.spec_from_file_location(
            "build_directions", Path(__file__).resolve().parents[1] / "tools" / "build_directions.py")
        bd = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(bd)
        world = bd.load_world()
        portals = bd.load_portals()
        for room, edges in bd.load_teleports().items():
            portals.setdefault(room, []).extend(edges)
        for vnum in bd.load_ejectors():
            world.pop(vnum, None)
        rooms = set(bd.shortest_paths(world, bd.START, portals))
    except Exception:
        rooms = None
    _GEAR_REACHABLE["key"] = key
    _GEAR_REACHABLE["rooms"] = rooms
    return rooms


# merc.h's LEVEL_NEWBIE: a ROOM_NEWBIES_ONLY room turns away anyone past it
# (newbie_room_refuses in handler.c). 5 here and in can_see_room, 10 in the
# rest of the game, until 2026-11-12.
LEVEL_NEWBIE = 10


def _gear_room_open(room, level: int) -> bool:
    """A room a player of this level may stand in: not staff-only, and not
    Mud School past newbie level."""
    # Somewhere you can actually walk to. Kerofk's Void holds a chest of
    # test kit ("an amulet of XXXXX") that no exit leads to, and Limbo is
    # the staff's workshop.
    reachable = _gear_reachable_rooms()
    if reachable is not None and getattr(room, "vnum", None) not in reachable:
        return False
    flags = decode_flags(room.room_flags, ROOM_FLAGS)
    return not ("imp_only" in flags or "gods_only" in flags
                or ("newbies_only" in flags and level > LEVEL_NEWBIE))


def _gear_obtainable_key(key_vnum: int, level: int, depth: int = 0) -> bool:
    """Whether a key can be had: carried by a mobile, lying in an open room,
    or inside a container that is itself obtainable."""
    key = getattr(parser, "objects", {}).get(key_vnum)
    if key is None or depth > 3:
        return False
    if key.carried_by:
        return True
    # A Hyrule guardian's key is handed out at the guardian's death to each
    # player the kill credits (hyrule_guardian_slain), and no reset places
    # it since 2026-11-10: IS_HYRULE_BOSS_KEY in src/merc.h.
    if 30630 <= key_vnum <= 30637 or key_vnum == 30243:
        return True
    for room in getattr(parser, "rooms", {}).values():
        if key_vnum in getattr(room, "objects", []) and _gear_room_open(room, level):
            return True
    return any(_gear_container_reachable(c, level, depth + 1)
               for c in getattr(key, "contained_by", []) or [])


def _gear_container_reachable(cont_vnum: int, level: int, depth: int = 0):
    """Where a container can be reached, as a label, or None. A locked
    container counts only when its key can be had too -- a chest nobody can
    open is staff storage, not loot."""
    objects = getattr(parser, "objects", {})
    cont = objects.get(cont_vnum)
    if cont is None or depth > 3:
        return None
    locked = False
    try:
        locked = bool(parse_flag_value(cont.values[1]) & flag_bit("D"))
        key_vnum = int(cont.values[2])
    except (IndexError, TypeError, ValueError):
        key_vnum = 0
    if locked and key_vnum > 0 and not _gear_obtainable_key(key_vnum, level, depth):
        return None
    # Locked with no key and pickproof: UNLOCK wants a key and PICK refuses
    # it, so nothing a player does opens it (audit, 2026-10-21).
    try:
        pickproof = bool(parse_flag_value(cont.values[1]) & flag_bit("B"))
    except (IndexError, TypeError, ValueError):
        pickproof = False
    if locked and key_vnum <= 0 and pickproof:
        return None
    for room in getattr(parser, "rooms", {}).values():
        if cont_vnum in getattr(room, "objects", []) and _gear_room_open(room, level):
            return f"in {cont.short_desc} in {room.name}"
    mobiles = getattr(parser, "mobiles", {})
    for mob_vnum in cont.carried_by or []:
        mob = mobiles.get(mob_vnum)
        if mob is not None:
            return f"in {cont.short_desc} carried by {mob.short_desc}"
    return None


def _gear_sources(obj, item_type: int, level: int):
    """Each way a player can take this: (label, item_level, values, rank),
    where rank orders equal finds (the weaker carrier first).

    Mobiles that carry, wear or sell it, and containers that hold it --
    the boss chests of Hyrule, which hold the Master Sword.

    reset_area hands a level -1 prototype the carrier's level less two (a
    shopkeeper's by item type), never above 52, and create_object rolls
    its weapon dice or armour from that level. Rot-death gear crumbles
    after its carrier dies and inventory-flagged gear on anyone but a
    shopkeeper goes with the corpse. Staff rooms are not the world, and
    Mud School turns away anyone past LEVEL_NEWBIE (10)."""
    extra = decode_flags(obj.extra_flags, ITEM_FLAGS)
    if "rot-death" in extra:
        return
    shops = getattr(parser, "shopkeepers", set())
    mobiles = getattr(parser, "mobiles", {})
    rooms_by_vnum = getattr(parser, "rooms", {})
    for mob_vnum in obj.carried_by:
        mob = mobiles.get(mob_vnum)
        if mob is None:
            # A carrier the parser holds no record of: the reset names it,
            # so take the prototype as it stands.
            if obj.level != -1:
                yield "", obj.level, list(obj.values), 999
            continue
        shop = mob_vnum in shops
        if "inventory" in extra and not shop:
            continue
        rooms = [rooms_by_vnum.get(r) for r in mob.spawn_rooms]
        rooms = [r for r in rooms if r is not None]
        if rooms and not any(_gear_room_open(r, level) for r in rooms):
            continue
        values = list(obj.values)
        item_level = obj.level
        if item_level == -1:
            if shop:
                item_level = 10 if item_type in (ITEM_TYPE_WEAPON, ITEM_TYPE_ARMOR) else 0
            else:
                item_level = max(0, min(int(mob.level or 0) - 2, 52))
            item_level = min(item_level, 52)
            if item_type == ITEM_TYPE_WEAPON and len(values) > 2:
                values[1] = str(_DICE_THROWN[item_level])
                values[2] = str(_DICE_SIZE[item_level])
            elif item_type == ITEM_TYPE_ARMOR and len(values) > 2:
                for i in range(3):
                    values[i] = str(item_level // 5 + 3)
        label = ("sold by " if shop else "from ") + (mob.short_desc or "someone")
        yield label, item_level, values, int(mob.level or 0)

    # Containers. A level -1 prototype in a chest is skipped: its level
    # comes from whatever loaded the chest, which the parser cannot see.
    if obj.level != -1:
        for cont_vnum in getattr(obj, "contained_by", []) or []:
            where = _gear_container_reachable(cont_vnum, level)
            if where:
                yield where, obj.level, list(obj.values), 500



@app.get("/api/best_gear")
async def get_best_gear(
    class_name: str = Query(..., description="Class name (mage, cleric, thief, warrior, monk, necromancer)"),
    race_name: str = Query("human", description="Race name"),
    level: int = Query(50, description="Player level"),
    limit: int = Query(5, description="Items per slot")
):
    class_name = class_name.lower()
    race_name = race_name.lower()
    
    if class_name not in CLASS_WEIGHTS:
        raise HTTPException(status_code=400, detail=f"Unknown class: {class_name}")
    if race_name not in RACE_FLAGS:
        raise HTTPException(status_code=400, detail=f"Unknown race: {race_name}")
    if level < 1 or level > 70:
        raise HTTPException(status_code=400, detail="Level must be between 1 and 70")
    limit = max(1, min(limit, 50))
        
    weights = CLASS_WEIGHTS[class_name]
    race_flag = RACE_FLAGS.get(race_name)
    
    # Every slot the game equips, in the order it lists them, and an
    # entry for each even when nothing fits -- so a blank slot reads as
    # "nothing at this level" rather than as a slot the finder forgot.
    best_items: dict[str, list] = {key: [] for key, _label in GEAR_FINDER_SLOTS}
    # The feed is parsed off the event loop (balance.load_async): a full
    # parse of a long one takes a while, and other routes answer meanwhile.
    try:
        seen_counts = balance.seen_drops(await balance.load_async(PROGRESS_LOG))
    except Exception:
        seen_counts = {}
    # What the game makes when something dies, which no reset shows: a
    # Hyrule guardian's drop table, a holiday boss in its season, ...
    drops = gear_drops.dynamic_sources(parser, _gear_today())

    for vnum, obj in parser.objects.items():
        # Obtainable only: something a mobile carries or wears (G and E
        # resets) that a player can actually take and keep, or that a
        # death makes (gear_drops).
        dropped = drops.get(vnum) if gear_drops.offered(drops.get(vnum)) else None
        if not (getattr(obj, "carried_by", None) or getattr(obj, "contained_by", None)
                or dropped):
            continue
        if not _gear_race_ok(obj, race_flag):
            continue

        try:
            item_type_num = int(obj.item_type) if obj.item_type.isdigit() else 0
        except (TypeError, ValueError):
            item_type_num = 0

        slot = _gear_natural_slot(obj, item_type_num)
        if slot is None or slot not in best_items:
            continue
        # Only weapons are wielded, and a weapon goes nowhere else.
        if (slot == "wield") != (item_type_num == ITEM_TYPE_WEAPON):
            continue

        # The best version of it this level can use: a level -1 item is
        # stronger off a stronger carrier.
        source = None
        for label, item_level, values, rank in _gear_sources(obj, item_type_num, level):
            if item_level > level:
                continue
            if source is None or item_level > source[1] or (
                    item_level == source[1] and rank < source[3]):
                source = (label, item_level, values, rank)
        if source is not None:
            dropped = None          # a reset is the surer way to it
        elif dropped and 0 <= int(obj.level) <= level:
            source = (gear_drops.source_label(dropped), int(obj.level), list(obj.values), 0)
        if source is None:
            continue
        source_label, item_level, values, _rank = source
        score, breakdown = gear_item_score(obj, item_type_num, slot, values, weights)
        affects_decoded = decode_applies(obj.affects)

        entry = {
            "score": round(score, 2),
            "score_breakdown": breakdown,
            "vnum": obj.vnum,
            "name": obj.short_desc,
            "level": item_level,
            "affects": affects_decoded,
            "area": obj.area_name,
            "source": source_label,
            # How often players' kills have dropped it (balance.py): the
            # finder ranks by what an item does, and this says whether
            # anybody actually gets it.
            "seen_drops": int(seen_counts.get(int(obj.vnum), 0)),
        }
        if dropped:
            # Each way it is made: who, where, the chance a kill, what the
            # way there asks for, and the holiday if it has one.
            entry["drop_sources"] = dropped
        best_items[slot].append(entry)

        # A class that dual wields holds its second weapon in the shield
        # slot (SECONDARY, do_secondary in act_obj.c), any weapon that is
        # not two-handed -- so its shield slot ranks weapons too. Missing
        # this was Alaric's report, 2026-10-07: no dual-wield weapons for
        # thieves.
        if (slot == "wield" and level >= DUAL_WIELD_LEVEL.get(class_name, 999)
                and not _gear_two_handed(values)):
            second = dict(entry)
            second["source"] = (source_label + "; " if source_label else "") + \
                "as a second weapon (SECONDARY)"
            second["second_weapon"] = True
            best_items["shield"].append(second)

    # Sort and limit. Ties go to the higher-level item, then the vnum, so
    # the same question always gets the same answer.
    for items in best_items.values():
        items.sort(key=lambda x: (-x['score'], -x['level'], x['vnum']))

    result = {}
    taken: dict[str, int] = {}
    for key, label in GEAR_FINDER_SLOTS:
        items = best_items[key]
        if key == "shield":
            # Dual wielding means a one-handed weapon in the main hand,
            # and the best of those is already there: the second weapon
            # is the next best one-handed, as with a pair of rings.
            first = next((i for i in items if i.get("second_weapon")), None)
            items = [i for i in items if i is not first]
        if key in taken:
            # The second of a pair: whatever topped the first is already
            # worn there, so this one starts from the next best.
            items = [i for i in items if i["vnum"] != taken[key]]
        elif items:
            taken[key] = items[0]["vnum"]
        result[label] = items[:limit]

    return result


def gear_item_score(obj, item_type_num: int, slot: str, values, weights) -> tuple[float, list]:
    """One item's Gear Finder score and how it was reached: damage first,
    toughness after, by the class's weights. Also what
    tests/test_hyrule_boss_drops.py measures Hyrule's drop tables with, so
    the drops are judged exactly as the finder judges everything else."""
    score = 0.0
    breakdown = []

    for aff in obj.affects:
        loc_id = aff.get('location', 0)
        val = aff.get('modifier', 0)
        loc_name = APPLY_LOCATIONS.get(loc_id, '').lower()

        if loc_name.startswith("save vs") and "save vs spell" in weights:
            # A save is better the lower it goes -- saves_spell()
            # subtracts saving_throw -- so a positive one is a penalty.
            # All five saves move the one saving_throw in affect_modify,
            # so they share a weight.
            w = weights["save vs spell"]
            s_ = val * -w
            score += s_
            breakdown.append(f"{loc_name.title()}: {val} x -{w} = {s_:.1f}")
        elif loc_name in weights:
            w = weights[loc_name]
            s_ = val * w
            score += s_
            breakdown.append(f"{loc_name.title()}: {val} x {w} = {s_:.1f}")
        elif loc_name == 'armor class':
            # Negative AC is good in ROM.
            s_ = val * -1.0
            score += s_
            breakdown.append(f"AC: {val} x -1 = {s_:.1f}")

    if item_type_num == ITEM_TYPE_WEAPON:
        try:
            d_num = int(values[1])
            d_size = int(values[2])
            avg_dam = d_num * (d_size + 1) / 2.0
            # A weapon's own damage, scaled by how much this class
            # fights in melee (its damroll weight): it dominates a
            # fighter's score and barely moves a caster's.
            wdw = weights.get("damroll", 1.0) * 0.5
            s_ = avg_dam * wdw
            score += s_
            breakdown.append(
                f"Dmg: {d_num}d{d_size} (avg {avg_dam:.1f}) x {wdw:g} = {s_:.1f}")
        except (IndexError, TypeError, ValueError):
            pass

    # Permanent affects from the object's F records -- the Master
    # Sword's haste, the Red Ring's sanctuary. Haste is a third swing
    # every round, worth roughly ten damroll to a fighter and scaled by
    # how much this class fights in melee; sanctuary halves every blow,
    # counted as two hundred hit points' worth of toughness.
    for bit in getattr(obj, "affect_bits", None) or []:
        if bit.get("where") != "A":
            continue
        granted = decode_flags(bit.get("bits", "0"), AFFECTED_FLAGS)
        if "haste" in granted:
            w = weights.get("damroll", 1.0) * 10
            score += w
            breakdown.append(f"Haste while worn: one more swing a round = {w:.1f}")
        if "sanctuary" in granted:
            w = weights.get("hit points", 0.15) * 200
            score += w
            breakdown.append(f"Sanctuary while worn: half damage taken = {w:.1f}")

    # An armour piece's own AC is values[0..3], counted the way
    # apply_ac() counts it in that slot.
    if item_type_num == ITEM_TYPE_ARMOR:
        try:
            armour = sum(int(v) for v in values[:4]) / 4.0
        except (TypeError, ValueError):
            armour = 0.0
        if armour:
            times = GEAR_AC_MULTIPLIER.get(slot, 1)
            score += armour * times
            breakdown.append(
                f"Armour: {armour:g} average x {times} on {slot} = {armour * times:g}")
    if not breakdown:
        breakdown.append("No bonuses: it fills the slot and nothing more")
    return score, breakdown


# --- Leveling advisor -------------------------------------------------
# The XP a kill is worth, straight from xp_compute() in src/fight.c: a
# table on level_range = mob_level - player_level + 3, flat +50 per level
# above the top of the table. Solo and neutral -- the group and alignment
# multipliers in the C only scale every mob the same way, so they do not
# change the ranking. Keep this in step with fight.c if that table moves.
_XP_BASE_TABLE = {-9: 1, -8: 2, -7: 5, -6: 10, -5: 15, -4: 25, -3: 35,
                  -2: 45, -1: 60, 0: 100, 1: 125, 2: 150, 3: 175, 4: 200}


def xp_for_kill(player_level: int, mob_level: int) -> int:
    rng = mob_level - player_level + 3
    if rng > 4:
        return 200 + 50 * (rng - 4)
    return _XP_BASE_TABLE.get(rng, 0)


def _dice_avg(spec: str) -> float:
    """Average of an 'XdY+Z' dice string, 0 on anything unparseable."""
    m = re.match(r"\s*(\d+)d(\d+)(?:\s*\+\s*(\d+))?", str(spec or ""))
    if not m:
        return 0.0
    n, size = int(m.group(1)), int(m.group(2))
    bonus = int(m.group(3)) if m.group(3) else 0
    return n * (size + 1) / 2.0 + bonus


# Town-service NPCs you grind only by mistake.
_LEVELING_SKIP_ACT = {"is-healer", "gain", "train", "practice"}
# Area resets are on a roughly uniform timer, so population -- how many of
# the mob stand in the world -- is the availability signal, not per-mob
# spawn speed. A quiet area refills a few times an hour.
_RESETS_PER_HOUR = 12


@app.get("/api/leveling")
async def get_leveling(
    level: int = Query(..., description="Player level to advise for"),
    limit: int = Query(20, description="How many mobs to return"),
):
    if level < 1 or level > 70:
        raise HTTPException(status_code=400, detail="Level must be between 1 and 70")
    limit = max(1, min(limit, 50))
    try:
        bal = await balance.load_async(PROGRESS_LOG)
    except Exception:
        bal = {"mobs": {}, "summary": None}
    return leveling_guide(level, limit, bal)


def leveling_guide(level: int, limit: int, bal: Dict[str, Any]) -> Dict[str, Any]:
    """The leveling guide for one level, from a loaded balance feed: what
    /api/leveling answers and what the game's HUNTING reads (write_hunting,
    below), so the two never differ."""
    # DPS a player of this level is assumed to do: the fallback model for
    # a mobile players have not killed enough to measure. Combat damage IS
    # logged (log/progress.tsv's reward and slain rows, read by
    # balance.py), and a measured mobile's kill time comes from there. The
    # assumed DPS does change the order: it sets the modelled kill time,
    # which is weighed against the world's supply (a mobile placed once
    # refills only so fast), so a slower model makes thin supply matter
    # less. It is calibrated against the measured mobiles below.
    player_dps = max(1.0, level * 3.0)
    player_hp = max(20.0, level * 20.0)

    # The same per-area routes the Directions tab shows, keyed by area so
    # each mob can carry the walk to its neighbourhood (from the Oak Tree
    # Square). Routes reach an area's entrance; the player finds the mob
    # from there.
    # Mob area names keep the builder field's padding ("Andi    The Astral
    # Plane") while the routes collapse it to single spaces, so match on a
    # whitespace-normalised key.
    def _area_key(name: str) -> str:
        return " ".join(str(name or "").split())

    directions = load_directions()
    routes_by_area: Dict[str, Dict[str, Any]] = {}
    for route in directions.get("routes", []):
        for key in (route.get("area"), route.get("area_display")):
            if key:
                routes_by_area.setdefault(_area_key(key), route)

    # What players' kills of each mobile actually took and cost
    # (balance.py, from log/progress.tsv). Where players within five
    # levels of this one have killed it enough, their median kill time
    # and their flee and death rate replace the model's; xp per kill
    # stays fight.c's, for this level. The rest rank by the model,
    # calibrated by the measured ones (below). `seen` is the all-levels
    # figure the row reports as "observed". Loaded once, off the event loop
    # (balance.load_async, by the caller), and every mobile below is read
    # from that load.
    seen = bal.get("mobs") or {}

    # Who is ordinary prey. A Hyrule guardian never is: its chamber asks
    # for a tool from an earlier dungeon and the dungeon for the piece
    # before it, and the late ones are fights for a group. Nor is a mobile
    # in an area nothing leads to (routes are walked from the Oak Tree
    # Square, which is in Dresden, so Dresden alone has none and is open).
    guardians = set(gear_drops.GUARDIAN_VNUMS)
    rooms = getattr(parser, "rooms", {}) or {}
    start = rooms.get(2401)
    start_area = _area_key(getattr(start, "area_name", "")) if start else ""

    def dungeon_level(mob) -> int:
        """The Hyrule dungeon (1-9) a mobile is placed in, or 0."""
        for rv in getattr(mob, "spawn_rooms", []) or []:
            found = re.match(r"Level (\d)", str(getattr(rooms.get(rv), "name", "")))
            if found:
                return int(found.group(1))
        return 0

    rows = []
    for vnum, mob in parser.mobiles.items():
        mob_level = int(mob.level or 0)
        if mob_level <= 0:
            continue
        # Killable band: you can punch above your weight, but a mob ten
        # levels up is a different game, and one far below is worth nothing.
        if mob_level > level + 8 or mob_level < level - 10:
            continue
        xp = xp_for_kill(level, mob_level)
        if xp <= 0:
            continue
        population = len(getattr(mob, "spawn_rooms", []) or [])
        if population <= 0:
            continue
        if _LEVELING_SKIP_ACT & set(decode_flags(mob.act_flags, ACT_FLAGS)):
            continue
        if int(mob.vnum) in guardians:
            continue
        route = routes_by_area.get(_area_key(mob.area_name))
        if route is None and _area_key(mob.area_name) != start_area:
            continue
        dungeon = dungeon_level(mob)
        needs = gear_drops.hyrule_needs(dungeon, getattr(parser, "objects", {}) or {}) \
            if dungeon else []

        hp = _dice_avg(mob.hitp_dice) or (mob_level * 10.0)
        dmg = _dice_avg(mob.dam_dice)
        kill_time = max(1.0, hp / player_dps)                 # seconds
        # Brutal mobs for their level rank lower -- dying is the slowest
        # way to level.
        safety = 1.0 / (1.0 + dmg / (player_hp / 4.0))
        obs = seen.get(int(mob.vnum))
        # Measured only from players near this level: a level 1 and a
        # level 20 do not take the same time over a goblin.
        try:
            close = balance.near(bal, int(mob.vnum), level)
        except Exception:
            close = None
        modelled_time = kill_time
        loop = None
        if close:
            kill_time = max(1.0, float(close["median_seconds"]))
            safety = max(0.05, 1.0 - float(close["risk"]))
            # The kill and the time to the next one -- resting, walking,
            # finding it -- as those players measured it.
            loop = max(kill_time, float(close.get("cycle_seconds") or 0.0))

        xp_hr = 0.0     # set below, once the model is calibrated
        rows.append({
            "vnum": mob.vnum,
            "name": mob.short_desc,
            "level": mob_level,
            "area": mob.area_name,
            "count": population,
            "hp": round(hp),
            "damage": round(dmg, 1),
            "xp_per_kill": xp,
            "kill_seconds": round(kill_time, 1),
            "xp_per_hour": round(xp_hr),
            "aggressive": "aggressive" in decode_flags(mob.off_flags, OFF_FLAGS)
                          or "aggressive" in decode_flags(mob.act_flags, ACT_FLAGS),
            "directions": route["commands"] if route else "",
            "rooms_away": route.get("rooms_away") if route else None,
            "basis": "measured" if close else "modelled",
            # How many characters the near-level measure is from: HUNTING
            # in game shows a measured row only from enough of them.
            "measured_characters": int(close["characters"]) if close else 0,
            "risk": round(float(close["risk"]), 3) if close else None,
            "area_file": getattr(mob, "area_file", ""),
            "needs": needs,
            "_modelled_time": modelled_time,
            "_loop": loop,
            "_safety": safety,
            "_supply": population * _RESETS_PER_HOUR,
            # Every level's evidence, with its sample, for the page and the
            # Oracle to show; "measured" above is only players near this one.
            "observed": ({
                "kills": obs["kills"],
                "characters": obs["characters"],
                "legacy_rows": obs["legacy"],
                "median_seconds": obs["median_seconds"],
                "p25_seconds": obs["p25_seconds"],
                "p75_seconds": obs["p75_seconds"],
                "cycle_seconds": obs["cycle_seconds"],
                "risk": round(obs["risk"], 3),
                "coin_per_kill": round(obs["coin_generated_per_kill"]),
                "coin_looted_per_kill": (None if obs["coin_looted_per_kill"] is None
                                         else round(obs["coin_looted_per_kill"])),
                "drop_rate": obs["drop_rate"],
                "gear_worth_per_kill": (None if obs["gear_looted_per_kill"] is None
                                        else round(obs["gear_looted_per_kill"])),
                "hp_lost_per_kill": round(obs["hp_lost_per_kill"]),
                "group_share": round(obs["group_share"], 2),
                "flags": obs.get("flags", []),
            } if obs and obs.get("trusted") else None),
        })

    # The model's kill times are calibrated by the measured ones: the
    # median ratio of measured to modelled among mobiles players near this
    # level have timed scales every modelled time, so a measured mobile
    # is not ranked below an untried one only because the model is
    # optimistic.
    # Downtime too: a measured mobile's hour is its kill plus the time to
    # the next (the loop), and the same median ratio of measured loop to
    # modelled kill time stretches every modelled one.
    ratios = [r["kill_seconds"] / r["_modelled_time"] for r in rows
              if r["basis"] == "measured" and r["_modelled_time"] > 0]
    loops = [r["_loop"] / r["_modelled_time"] for r in rows
             if r["basis"] == "measured" and r["_loop"] and r["_modelled_time"] > 0]
    calibration = statistics.median(ratios) if len(ratios) >= 3 else 1.0
    loop_calibration = statistics.median(loops) if len(loops) >= 3 else calibration
    for r in rows:
        if r["basis"] == "modelled":
            r["kill_seconds"] = round(max(1.0, r["_modelled_time"] * calibration), 1)
            loop = max(r["kill_seconds"], r["_modelled_time"] * loop_calibration)
        else:
            loop = r["_loop"] or r["kill_seconds"]
        kills_hr = min(3600.0 / max(1.0, loop), r["_supply"])
        r["xp_per_hour"] = round(r["xp_per_kill"] * kills_hr * r["_safety"])
        for k in ("_modelled_time", "_loop", "_safety", "_supply"):
            r.pop(k, None)

    rows.sort(key=lambda r: r["xp_per_hour"], reverse=True)
    return {
        "level": level,
        "calibration": round(calibration, 2),
        "loop_calibration": round(loop_calibration, 2),
        "measured_mobs": len(ratios),
        "player_dps_estimate": round(player_dps),
        "note": "xp/hour includes the time between kills. A mobile marked "
                "measured is timed from players within five levels of this "
                "one (median kill time, time to the next kill, flee and death "
                "rate; observed shows its sample); the rest are a model -- an "
                "assumed DPS against its hit points -- scaled by the measured "
                "ones, and are a fallback for mobiles too new or too seldom "
                "killed to measure. xp/kill and the band come from fight.c. "
                "Hyrule's guardians and areas nothing leads to are left out; "
                "a Hyrule dungeon's mobiles say what the way in needs.",
        "mobs": rows[:limit],
    }


def _armory_leveling(level: int) -> Dict[str, Any]:
    try:
        bal = balance.load(PROGRESS_LOG)
    except Exception:
        bal = {}
    return leveling_guide(level, 40, bal)


app.include_router(
    portal_api.build_portal_router(
        get_store=lambda: account_store,
        get_play_tickets=lambda: play_tickets,
        get_rate_limiter=lambda: auth_rate_limiter,
        same_origin_check=same_origin_request,
        verify_admin=verify_token,
        get_session_user=get_authenticated_user,
        request_is_staff=lambda request, token: request_is_staff(request, token),
        resolve_player_path=lambda name: resolve_player_path(name),
        parse_player_file=lambda name: parse_player_file(name),
        get_parser=lambda: parser,
        get_area_path=lambda: AREA_PATH,
        best_gear=lambda **kw: get_best_gear(**kw),
        leveling=_armory_leveling,
    )
)

app.include_router(
    char_api.build_char_router(
        get_store=lambda: account_store,
        get_rate_limiter=lambda: auth_rate_limiter,
        same_origin_check=same_origin_request,
        get_session_user=get_authenticated_user,
        client_key=accounts_api.client_key,
        resolve_player_path=lambda name: resolve_player_path(name),
        get_parser=lambda: parser,
        get_area_path=lambda: AREA_PATH,
        append_queue_action=append_queue_action,
    )
)


WEBLOGIN_SECRET_FILE = ".weblogin.secret"


def read_weblogin_secret() -> str:
    """The game's per-boot secret for password-free logins (comm.c writes
    area/.weblogin.secret, mode 0600, at every boot)."""
    try:
        value = (AREA_PATH / WEBLOGIN_SECRET_FILE).read_text(encoding="ascii").strip()
    except (OSError, UnicodeDecodeError):
        return ""
    return value if re.fullmatch(r"[0-9a-f]{64}", value) else ""


async def weblogin_character(websocket: WebSocket) -> Optional[str]:
    """The character a valid ?ticket= opens, checked once more against the
    save file: a link gone stale since the ticket was issued opens nothing."""
    raw = (websocket.query_params.get("ticket") or "").strip()
    if not raw:
        return None
    user = await asyncio.to_thread(get_authenticated_user, websocket)
    if user is None:
        return None
    name = play_tickets.consume(raw, user["id"])
    if not name:
        return None
    owned = await asyncio.to_thread(account_store.owned_character, user["id"], name)
    if owned is None or owned["stale"]:
        return None
    await asyncio.to_thread(account_store.record_character_launch, user["id"], owned["name"])
    return owned["name"]


def proxy_header_line(client: Optional[Address]) -> str:
    """The PROXY v1 line the bridge sends first, naming the real player.

    TCP4 for an IPv4 peer, TCP6 for an IPv6 one (the game folds an IPv6
    peer into a throttle key of its own; see proxy_header_accept in
    src/comm.c), and UNKNOWN when the peer is not an address at all, which
    the game consumes and ignores -- so the first line is always a header
    and never something a player typed.
    """
    host = client.host if client else ""
    port = (client.port or 0) if client else 0
    try:
        address = ipaddress.ip_address(host)
    except ValueError:
        return "PROXY UNKNOWN\r\n"
    if address.version == 4:
        return "PROXY TCP4 {} {} {} {}\r\n".format(address, MUD_HOST, port, MUD_PORT)
    return "PROXY TCP6 {} ::1 {} {}\r\n".format(address.compressed, port, MUD_PORT)


@app.websocket("/ws")
async def websocket_endpoint(websocket: WebSocket) -> None:
    if not websocket_origin_allowed(websocket):
        await websocket.close(code=1008)
        return
    weblogin_name = await weblogin_character(websocket)
    await websocket.accept()
    writer = None
    try:
        reader, writer = await asyncio.wait_for(
            asyncio.open_connection(MUD_HOST, MUD_PORT),
            timeout=5,
        )

        # Every web player reaches the game from 127.0.0.1, so without this
        # they are all recorded as "localhost" and all share one entry in the
        # login throttle, which skips loopback for exactly that reason.
        # A PROXY v1 header names the real client; the game accepts it only
        # over loopback, so a direct player cannot forge their address.
        #
        # Always send one, and first: the game reads a header only as the
        # very first line on a connection, so a bridged connection without
        # one would stay "loopback" -- unthrottled, and every such player
        # recorded as one address. IPv6 peers used to get none at all.
        header = proxy_header_line(websocket.client)
        if weblogin_name:
            # Right behind the header, as the next line: the game takes it at
            # the name prompt only on a connection that sent a header, and
            # only with this boot's secret.
            secret = await asyncio.to_thread(read_weblogin_secret)
            if secret:
                header += f"WEBLOGIN {secret} {weblogin_name}\r\n"
        writer.write(header.encode("latin-1"))
        await writer.drain()

        await websocket.send_text("\0TOC_CONNECTED")
        
        async def mud_to_ws() -> None:
            try:
                while True:
                    data = await reader.read(4096)
                    if not data:
                        break
                    negotiation = telnet_negotiation_responses(data)
                    if negotiation:
                        writer.write(negotiation)
                        await writer.drain()
                    await websocket.send_text(data.decode("latin-1", errors="replace"))
            except (ConnectionError, WebSocketDisconnect):
                pass

        async def ws_to_mud() -> None:
            try:
                while True:
                    message = await websocket.receive()
                    if message["type"] == "websocket.disconnect":
                        break
                    data = message.get("text")
                    if data is None:
                        await websocket.close(code=1003)
                        break
                    encoded = data.encode("latin-1", errors="replace")
                    if len(encoded) > MAX_GAME_FRAME_BYTES:
                        await websocket.close(code=1009)
                        break
                    writer.write(encoded)
                    await writer.drain()
            except (ConnectionError, WebSocketDisconnect):
                pass

        tasks = [asyncio.create_task(mud_to_ws()), asyncio.create_task(ws_to_mud())]
        _, pending = await asyncio.wait(
            tasks,
            return_when=asyncio.FIRST_COMPLETED,
        )
        for task in pending:
            task.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)
    except (asyncio.TimeoutError, ConnectionError, OSError):
        try:
            await websocket.send_text("\0TOC_ERROR:Game server is unavailable.")
        except (RuntimeError, WebSocketDisconnect):
            pass
    finally:
        if writer is not None:
            writer.close()
            try:
                await writer.wait_closed()
            except (ConnectionError, OSError):
                pass
        try:
            await websocket.close()
        except (RuntimeError, WebSocketDisconnect, OSError):
            # Closing a socket the browser already dropped raises one of
            # these (uvicorn's ClientDisconnected is an OSError); it is
            # gone either way, and a traceback per dropped tab was noise.
            pass
    

if __name__ == "__main__":
    import uvicorn
    
    arg_parser = argparse.ArgumentParser(description="ToC Web Admin Server")
    # The live unit binds what WEB_ADMIN_LISTEN says (127.0.0.1 behind the
    # reverse proxy); the default is unchanged for everybody else.
    arg_parser.add_argument(
        "--host",
        default=os.environ.get("WEB_ADMIN_LISTEN", "").strip() or "0.0.0.0",
        help="Host to bind to (default: WEB_ADMIN_LISTEN, else 0.0.0.0)",
    )
    arg_parser.add_argument("--port", type=int, default=WEB_ADMIN_PORT, help="Port to bind to")
    arg_parser.add_argument("--mud-host", default=MUD_HOST, help="Game server host for health and console connections")
    arg_parser.add_argument("--mud-port", type=int, default=MUD_PORT, help="Game server port for health and console connections")
    arg_parser.add_argument("--queue", type=Path, default=QUEUE_PATH, help="Path to command queue file")
    arg_parser.add_argument("--log-file", type=Path, default=DEFAULT_LOG, help="Path to log file")
    arg_parser.add_argument("--event-log-file", type=Path, default=EVENT_LOG, help="Path to server activity file")
    arg_parser.add_argument("--area-path", type=Path, default=AREA_PATH, help="Path to area files")
    arg_parser.add_argument("--backup-path", type=Path, default=BACKUP_PATH, help="Path to backup archive directory")
    arg_parser.add_argument("--player-path", type=Path, default=PLAYER_PATH, help="Path to player save files")
    arg_parser.add_argument(
        "--proxy-headers",
        action=argparse.BooleanOptionalAction,
        default=_PROXY_HEADERS,
        help="Believe X-Forwarded-For/-Proto from --forwarded-allow-ips "
             "(default: WEB_ADMIN_PROXY_HEADERS, else off)",
    )
    arg_parser.add_argument(
        "--forwarded-allow-ips",
        default=os.environ.get("WEB_ADMIN_FORWARDED_ALLOW_IPS", "127.0.0.1"),
        help="Comma-separated proxy addresses or CIDRs whose forwarding "
             "headers are believed (default: WEB_ADMIN_FORWARDED_ALLOW_IPS, "
             "else 127.0.0.1); never '*'",
    )

    args = arg_parser.parse_args()
    try:
        configure_proxy_headers(args.proxy_headers, args.forwarded_allow_ips)
    except ValueError as exc:
        arg_parser.error(str(exc))
    
    # Update globals
    QUEUE_PATH = args.queue
    DEFAULT_LOG = args.log_file
    if not os.getenv("TOC_DEPLOYED_COMMIT_FILE"):
        DEPLOYED_COMMIT_FILE = Path(args.log_file).parent / "deployed-commit"
    if not os.getenv("PROGRESS_LOG"):
        PROGRESS_LOG = Path(args.log_file).parent / "progress.tsv"
    EVENT_LOG = args.event_log_file
    AREA_PATH = args.area_path
    BACKUP_PATH = args.backup_path
    PLAYER_PATH = args.player_path
    MUD_HOST = args.mud_host
    MUD_PORT = args.mud_port
    WEB_ADMIN_PORT = args.port
    # The unlock gate has to know what was really bound, not what an
    # environment variable guessed.
    set_bind_address(args.host)
    if _LOCAL_ADMIN_UNLOCK_REQUESTED and _PROXY_HEADERS:
        print("Warning: WEB_ADMIN_LOCAL_UNLOCK is ignored in proxy mode "
              "(--proxy-headers); use the admin token.")

    # proxy_headers=False: uvicorn's own X-Forwarded-For handling is on by
    # default and trusts loopback, and it would rewrite the client before
    # ForwardedPeerMiddleware could record the true peer. That middleware
    # does the same job, under --proxy-headers, and keeps the peer.
    uvicorn.run(app, host=args.host, port=args.port, proxy_headers=False)
