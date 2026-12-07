"""Website accounts: users, sign-in sessions, email tokens, linked characters.

State lives in SQLite at $STATE_DIRECTORY/accounts.db (toc-web.service has
StateDirectory=toc, so /var/lib/toc/accounts.db on the host; outside
/srv/toc/current, so the state sync never carries it to GitHub), with
uploaded pictures under <state>/uploads/. Standard library only.

Linking a character proves the account knows that character's in-game
password once. The link remembers a fingerprint of the saved hash
(mudpass.pass_fingerprint), not the hash: when the in-game password
changes, or the website password is reset by email, the link goes "stale"
and nothing that acts as the character (Armory, password-free play,
website admin) works again until the password is typed again.
"""
from __future__ import annotations

import hashlib
import hmac
import os
import re
import secrets
import sqlite3
import threading
import time
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Tuple

USER_SESSION_COOKIE = "toc_user_session"
SESSION_TTL_SECONDS = 14 * 24 * 3600
# Website admin powers need a sign-in this recent (a stolen two-week cookie
# should not be a two-week admin session).
VERIFY_TOKEN_TTL_SECONDS = 24 * 3600
RESET_TOKEN_TTL_SECONDS = 30 * 60
LEVEL_IMMORTAL = 60  # src/merc.h: MAX_LEVEL - 10
MAX_LEVEL = 70       # src/merc.h
LEVEL_TRUST_MAX = 71  # src/merc.h: MAX_LEVEL + 1
LEVEL_CREATOR = 72   # src/merc.h: MAX_LEVEL + 2, the creator alone


def staff_rank_from_save(name: str, level: int, trust: int, creator: bool) -> int:
    """The rank a character holds on staff, as the game reckons it
    (handler.c: is_staff, staff_trust and get_trust): the creator 72; an
    immortal (level 60+) its trust, capped at 71, or else its level; 0 for
    anyone else, whatever trust a mortal was given."""
    if creator or name.casefold() == "killuminati":
        return LEVEL_CREATOR
    if level < LEVEL_IMMORTAL:
        return 0
    if trust:
        return min(trust, LEVEL_TRUST_MAX)
    return level

USERNAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.-]{2,23}$")
EMAIL_RE = re.compile(r"^[^@\s<>]{1,64}@[^@\s<>]{1,190}\.[^@\s<>]{2,63}$")
VALID_THEMES = frozenset({"dark", "light", "system"})
VALID_FLAIRS = frozenset({"LFG", "Trade", "Guides", "News"})
VALID_TICKET_STATUSES = frozenset({"Open", "In Progress", "Resolved"})
VALID_TICKET_CATEGORIES = frozenset({
    "Bug Report",
    "Gameplay Feedback",
    "Account / Character Help",
    "Typo / Area Issue",
})

MAX_AVATAR_BYTES = 2 * 1024 * 1024
MAX_ATTACHMENT_BYTES = 5 * 1024 * 1024

_SCRYPT_N = 1 << 14
_SCRYPT_R = 8
_SCRYPT_P = 1
_SCRYPT_DKLEN = 32

# name -> {"fp": pass fingerprint, "level": int}, or None if no such character.
CharacterInfo = Callable[[str], Optional[Dict[str, Any]]]


def hash_password(password: str) -> str:
    salt = secrets.token_bytes(16)
    dk = hashlib.scrypt(password.encode("utf-8"), salt=salt, n=_SCRYPT_N,
                        r=_SCRYPT_R, p=_SCRYPT_P, dklen=_SCRYPT_DKLEN)
    return f"scrypt${_SCRYPT_N}${_SCRYPT_R}${_SCRYPT_P}${salt.hex()}${dk.hex()}"


def verify_password(password: str, stored: str) -> bool:
    if not password or not stored or not stored.startswith("scrypt$"):
        return False
    parts = stored.split("$")
    if len(parts) != 6:
        return False
    try:
        n, r, p = int(parts[1]), int(parts[2]), int(parts[3])
        salt = bytes.fromhex(parts[4])
        expected = bytes.fromhex(parts[5])
    except ValueError:
        return False
    if n > (1 << 20) or r > 32 or p > 4:
        return False
    dk = hashlib.scrypt(password.encode("utf-8"), salt=salt, n=n, r=r, p=p,
                        dklen=len(expected))
    return hmac.compare_digest(dk, expected)


# Compared against when the name matches nobody, so a wrong username costs
# the same time as a wrong password and says nothing about which it was.
_DUMMY_HASH = hash_password(secrets.token_urlsafe(16))


def hash_token(raw_token: str) -> str:
    return hashlib.sha256(raw_token.encode("utf-8")).hexdigest()


def detect_image_type(data: bytes) -> Optional[Tuple[str, str]]:
    """(extension, content type) from the picture's own bytes, or None."""
    if len(data) < 12:
        return None
    if data.startswith(b"\x89PNG\r\n\x1a\n"):
        return (".png", "image/png")
    if data.startswith(b"\xff\xd8\xff"):
        return (".jpg", "image/jpeg")
    if data[:4] == b"RIFF" and data[8:12] == b"WEBP":
        return (".webp", "image/webp")
    return None


def default_state_dir() -> Path:
    env_dir = (os.environ.get("STATE_DIRECTORY") or "").strip()
    if env_dir:
        return Path(env_dir.split(":")[0])
    return Path(__file__).resolve().parent / ".state"


def default_db_path() -> Path:
    override = (os.environ.get("WEB_ACCOUNTS_DB") or "").strip()
    return Path(override) if override else default_state_dir() / "accounts.db"


def default_uploads_dir() -> Path:
    override = (os.environ.get("WEB_UPLOADS_DIR") or "").strip()
    return Path(override) if override else default_state_dir() / "uploads"


class RateLimiter:
    """Sliding-window counts kept in memory, per (bucket, key)."""

    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._events: Dict[Tuple[str, str], List[float]] = {}

    def allow(self, bucket: str, key: str, limit: int, window_seconds: int) -> bool:
        now = time.monotonic()
        cutoff = now - window_seconds
        k = (bucket, key)
        with self._lock:
            hits = [t for t in self._events.get(k, ()) if t > cutoff]
            if len(hits) >= limit:
                self._events[k] = hits
                return False
            hits.append(now)
            self._events[k] = hits
            if len(self._events) > 50000:
                self._events = {kk: v for kk, v in self._events.items() if v and v[-1] > cutoff}
            return True

    def clear(self) -> None:
        with self._lock:
            self._events.clear()


class AccountError(Exception):
    def __init__(self, message: str, status: int = 400) -> None:
        super().__init__(message)
        self.message = message
        self.status = status


class AccountStore:
    """SQLite store for accounts, sessions, links, board and tickets."""

    def __init__(self, db_path: Optional[Path] = None, uploads_dir: Optional[Path] = None,
                 character_info: Optional[CharacterInfo] = None) -> None:
        self.db_path = Path(db_path) if db_path is not None else default_db_path()
        self.uploads_dir = Path(uploads_dir) if uploads_dir is not None else default_uploads_dir()
        self.character_info: Optional[CharacterInfo] = character_info
        self._init_lock = threading.Lock()
        self._initialized = False

    def ensure_initialized(self) -> None:
        if self._initialized:
            return
        with self._init_lock:
            if self._initialized:
                return
            self.db_path.parent.mkdir(parents=True, exist_ok=True)
            (self.uploads_dir / "avatars").mkdir(parents=True, exist_ok=True)
            (self.uploads_dir / "tickets").mkdir(parents=True, exist_ok=True)
            with self._connect() as conn:
                conn.executescript(SCHEMA_SQL)
            try:
                os.chmod(self.db_path, 0o600)
            except OSError:
                pass
            self._initialized = True

    def _connect(self) -> sqlite3.Connection:
        conn = sqlite3.connect(str(self.db_path), timeout=10.0)
        conn.row_factory = sqlite3.Row
        conn.execute("PRAGMA foreign_keys = ON")
        conn.execute("PRAGMA journal_mode = WAL")
        return conn

    def connection(self) -> sqlite3.Connection:
        self.ensure_initialized()
        return self._connect()

    # ---------------------------------------------------------------- users

    def _character_state(self, name: str, pass_fp: str) -> Tuple[bool, int, int]:
        """(stale, level, staff rank) for one linked character, read from
        its save file."""
        info = self.character_info(name) if self.character_info else None
        if not info:
            return True, 0, 0
        level = int(info.get("level") or 0)
        rank = int(info.get("rank") or 0)
        stale = not pass_fp or not hmac.compare_digest(str(info.get("fp") or ""), pass_fp)
        return stale, level, rank

    def _serialize_user(self, conn: sqlite3.Connection, row: sqlite3.Row) -> Dict[str, Any]:
        chars = []
        for r in conn.execute(
            "SELECT char_name, pass_fp, verified_at, last_launched_at FROM linked_characters "
            "WHERE user_id = ? ORDER BY verified_at ASC, id ASC",
            (row["id"],),
        ).fetchall():
            stale, level, rank = self._character_state(r["char_name"], r["pass_fp"])
            chars.append({
                "name": r["char_name"],
                "level": level,
                "rank": rank,
                "stale": stale,
                "verified_at": r["verified_at"],
                "last_launched_at": r["last_launched_at"],
            })
        # Staff on the website follows the account's own characters (owner,
        # Dec 6, 2026): the highest rank among its current links, while the
        # account is confirmed and not blocked. No flag to tick.
        staff_rank, staff_character = 0, ""
        if row["email_verified"] and not row["is_blocked"]:
            for c in chars:
                if not c["stale"] and c["rank"] > staff_rank:
                    staff_rank, staff_character = c["rank"], c["name"]
        # is_admin keeps a copy, for the board's staff badges and News.
        if bool(row["is_admin"]) != (staff_rank >= LEVEL_IMMORTAL):
            conn.execute("UPDATE users SET is_admin = ? WHERE id = ?",
                         (int(staff_rank >= LEVEL_IMMORTAL), row["id"]))
        # Signed in as staff stays staff for the whole session (owner,
        # Dec 7, 2026: "i don't think once an admin has signed in there
        # should be a 12 hour drop of admin"); a stale link, a blocked
        # account or signing out still ends it.
        active_rank = staff_rank
        return {
            "id": row["id"],
            "username": row["username"],
            "email": row["email"],
            "email_verified": bool(row["email_verified"]),
            "is_admin": staff_rank >= LEVEL_IMMORTAL,
            "admin_active": active_rank >= LEVEL_IMMORTAL,
            "staff_rank": active_rank,
            "linked_rank": staff_rank,
            "staff_character": staff_character if staff_rank else "",
            "is_blocked": bool(row["is_blocked"]),
            "bio": row["bio"] or "",
            "theme": row["theme"] or "dark",
            "avatar_url": f"/api/uploads/avatars/{row['avatar_file']}" if row["avatar_file"] else None,
            "default_character": row["default_character"] or (chars[0]["name"] if chars else ""),
            "notify_board": bool(row["notify_board"]),
            "notify_tickets": bool(row["notify_tickets"]),
            "created_at": row["created_at"],
            "last_login_at": row["last_login_at"],
            "characters": chars,
        }

    def _user_row(self, conn: sqlite3.Connection, user_id: int) -> sqlite3.Row:
        row = conn.execute("SELECT * FROM users WHERE id = ?", (user_id,)).fetchone()
        if row is None:
            raise AccountError("Account not found.", 404)
        return row

    def _new_token(self, conn: sqlite3.Connection, user_id: int, purpose: str, ttl: int) -> str:
        raw = secrets.token_urlsafe(32)
        now = int(time.time())
        conn.execute(
            "DELETE FROM email_tokens WHERE user_id = ? AND purpose = ? AND used_at IS NULL",
            (user_id, purpose),
        )
        conn.execute(
            "INSERT INTO email_tokens (token_hash, user_id, purpose, created_at, expires_at) "
            "VALUES (?, ?, ?, ?, ?)",
            (hash_token(raw), user_id, purpose, now, now + ttl),
        )
        return raw

    def register_user(self, username: str, email: str, password: str) -> Tuple[Dict[str, Any], str]:
        """Create an account; returns (user, raw email-confirmation token)."""
        self.ensure_initialized()
        clean_user = username.strip()
        clean_email = email.strip().lower()
        if not USERNAME_RE.fullmatch(clean_user):
            raise AccountError(
                "Username must be 3-24 characters, start with a letter or number, "
                "and use only letters, numbers, '.', '_' or '-'.", 400)
        if not EMAIL_RE.fullmatch(clean_email):
            raise AccountError("Please enter a valid email address.", 400)
        if not isinstance(password, str) or not 8 <= len(password) <= 128:
            raise AccountError("Password must be between 8 and 128 characters.", 400)
        now = int(time.time())
        pw_hash = hash_password(password)
        with self._connect() as conn:
            existing = conn.execute(
                "SELECT username FROM users WHERE username = ? COLLATE NOCASE OR email = ? COLLATE NOCASE",
                (clean_user, clean_email),
            ).fetchone()
            if existing is not None:
                if existing["username"].casefold() == clean_user.casefold():
                    raise AccountError("That username is already taken.", 409)
                raise AccountError("An account with that email address already exists.", 409)
            cur = conn.execute(
                "INSERT INTO users (username, email, password_hash, email_verified, is_admin, "
                "is_blocked, bio, theme, notify_board, notify_tickets, created_at, updated_at) "
                "VALUES (?, ?, ?, 0, 0, 0, '', 'dark', 1, 1, ?, ?)",
                (clean_user, clean_email, pw_hash, now, now),
            )
            user_id = int(cur.lastrowid)
            raw = self._new_token(conn, user_id, "verify_email", VERIFY_TOKEN_TTL_SECONDS)
            return self._serialize_user(conn, self._user_row(conn, user_id)), raw

    def authenticate_user(self, identifier: str, password: str) -> Dict[str, Any]:
        self.ensure_initialized()
        ident = identifier.strip()
        if not ident or not password:
            raise AccountError("Username/email and password are required.", 400)
        with self._connect() as conn:
            row = conn.execute(
                "SELECT * FROM users WHERE username = ? COLLATE NOCASE OR email = ? COLLATE NOCASE",
                (ident, ident.lower()),
            ).fetchone()
            ok = verify_password(password, row["password_hash"] if row is not None else _DUMMY_HASH)
            if row is None or not ok:
                raise AccountError("Invalid username/email or password.", 401)
            if row["is_blocked"]:
                raise AccountError("This account has been blocked by an administrator.", 403)
            now = int(time.time())
            conn.execute("UPDATE users SET last_login_at = ?, updated_at = ? WHERE id = ?",
                         (now, now, row["id"]))
            return self._serialize_user(conn, self._user_row(conn, row["id"]))

    # -------------------------------------------------------------- sessions

    def create_session(self, user_id: int, *, ip: str = "", user_agent: str = "") -> str:
        self.ensure_initialized()
        raw = secrets.token_urlsafe(36)
        now = int(time.time())
        with self._connect() as conn:
            conn.execute("DELETE FROM sessions WHERE expires_at < ?", (now,))
            conn.execute(
                "INSERT INTO sessions (token_hash, user_id, created_at, expires_at, ip, user_agent) "
                "VALUES (?, ?, ?, ?, ?, ?)",
                (hash_token(raw), user_id, now, now + SESSION_TTL_SECONDS, ip[:64], user_agent[:200]),
            )
        return raw

    def get_user_by_session(self, raw_token: str) -> Optional[Dict[str, Any]]:
        if not raw_token or len(raw_token) > 200:
            return None
        self.ensure_initialized()
        now = int(time.time())
        with self._connect() as conn:
            row = conn.execute(
                "SELECT u.*, s.created_at AS session_created FROM sessions s "
                "JOIN users u ON u.id = s.user_id WHERE s.token_hash = ? AND s.expires_at > ?",
                (hash_token(raw_token), now),
            ).fetchone()
            if row is None or row["is_blocked"]:
                return None
            return self._serialize_user(conn, row)

    def delete_session(self, raw_token: str) -> None:
        if not raw_token:
            return
        self.ensure_initialized()
        with self._connect() as conn:
            conn.execute("DELETE FROM sessions WHERE token_hash = ?", (hash_token(raw_token),))

    def get_user_by_id(self, user_id: int) -> Optional[Dict[str, Any]]:
        self.ensure_initialized()
        with self._connect() as conn:
            row = conn.execute("SELECT * FROM users WHERE id = ?", (user_id,)).fetchone()
            return self._serialize_user(conn, row) if row is not None else None

    # ---------------------------------------------------------- email tokens

    def create_verification_token(self, user_id: int) -> Tuple[Dict[str, Any], str]:
        self.ensure_initialized()
        with self._connect() as conn:
            row = self._user_row(conn, user_id)
            raw = self._new_token(conn, user_id, "verify_email", VERIFY_TOKEN_TTL_SECONDS)
            return self._serialize_user(conn, row), raw

    def consume_verification_token(self, raw_token: str) -> Dict[str, Any]:
        self.ensure_initialized()
        now = int(time.time())
        with self._connect() as conn:
            tok = conn.execute(
                "SELECT * FROM email_tokens WHERE token_hash = ? AND purpose = 'verify_email' "
                "AND used_at IS NULL AND expires_at > ?",
                (hash_token(raw_token), now),
            ).fetchone()
            if tok is None:
                raise AccountError("Confirmation link is invalid or has expired.", 400)
            conn.execute("UPDATE email_tokens SET used_at = ? WHERE token_hash = ?", (now, tok["token_hash"]))
            conn.execute("UPDATE users SET email_verified = 1, updated_at = ? WHERE id = ?", (now, tok["user_id"]))
            return self._serialize_user(conn, self._user_row(conn, tok["user_id"]))

    def create_password_reset_token(self, email_or_user: str) -> Optional[Tuple[Dict[str, Any], str]]:
        """A reset token for the account named, or None if there is none."""
        self.ensure_initialized()
        ident = email_or_user.strip()
        if not ident:
            return None
        with self._connect() as conn:
            row = conn.execute(
                "SELECT * FROM users WHERE email = ? COLLATE NOCASE OR username = ? COLLATE NOCASE",
                (ident.lower(), ident),
            ).fetchone()
            if row is None or row["is_blocked"]:
                return None
            raw = self._new_token(conn, row["id"], "reset_password", RESET_TOKEN_TTL_SECONDS)
            return self._serialize_user(conn, row), raw

    def create_password_reset_for_user_id(self, user_id: int) -> Tuple[Dict[str, Any], str]:
        self.ensure_initialized()
        with self._connect() as conn:
            row = self._user_row(conn, user_id)
            raw = self._new_token(conn, user_id, "reset_password", RESET_TOKEN_TTL_SECONDS)
            return self._serialize_user(conn, row), raw

    def consume_password_reset(self, raw_token: str, new_password: str) -> Dict[str, Any]:
        """Set the new password, sign every session out, and mark every
        linked character stale: whoever reset the password by email has
        proved they read the mailbox, not that they know the characters."""
        self.ensure_initialized()
        if not isinstance(new_password, str) or not 8 <= len(new_password) <= 128:
            raise AccountError("New password must be between 8 and 128 characters.", 400)
        now = int(time.time())
        with self._connect() as conn:
            tok = conn.execute(
                "SELECT * FROM email_tokens WHERE token_hash = ? AND purpose = 'reset_password' "
                "AND used_at IS NULL AND expires_at > ?",
                (hash_token(raw_token), now),
            ).fetchone()
            if tok is None:
                raise AccountError("Password reset link is invalid or has expired.", 400)
            conn.execute("UPDATE email_tokens SET used_at = ? WHERE token_hash = ?", (now, tok["token_hash"]))
            conn.execute(
                "UPDATE users SET password_hash = ?, email_verified = 1, updated_at = ? WHERE id = ?",
                (hash_password(new_password), now, tok["user_id"]),
            )
            conn.execute("DELETE FROM sessions WHERE user_id = ?", (tok["user_id"],))
            conn.execute("UPDATE linked_characters SET pass_fp = '' WHERE user_id = ?", (tok["user_id"],))
            return self._serialize_user(conn, self._user_row(conn, tok["user_id"]))

    # ------------------------------------------------------ profile, uploads

    def update_profile(self, user_id: int, *, bio: Optional[str] = None, theme: Optional[str] = None,
                       default_character: Optional[str] = None, notify_board: Optional[bool] = None,
                       notify_tickets: Optional[bool] = None) -> Dict[str, Any]:
        self.ensure_initialized()
        updates: List[str] = []
        params: List[Any] = []
        if bio is not None:
            updates.append("bio = ?")
            params.append(bio.strip()[:500])
        if theme is not None:
            t = theme.strip().lower()
            if t not in VALID_THEMES:
                raise AccountError("Theme must be dark, light, or system.", 400)
            updates.append("theme = ?")
            params.append(t)
        if notify_board is not None:
            updates.append("notify_board = ?")
            params.append(int(bool(notify_board)))
        if notify_tickets is not None:
            updates.append("notify_tickets = ?")
            params.append(int(bool(notify_tickets)))
        with self._connect() as conn:
            self._user_row(conn, user_id)
            if default_character is not None:
                wanted = default_character.strip()
                if wanted and conn.execute(
                    "SELECT 1 FROM linked_characters WHERE user_id = ? AND char_name = ? COLLATE NOCASE",
                    (user_id, wanted),
                ).fetchone() is None:
                    raise AccountError("That character is not linked to your account.", 400)
                updates.append("default_character = ?")
                params.append(wanted[:40])
            if updates:
                updates.append("updated_at = ?")
                params.extend([int(time.time()), user_id])
                conn.execute(f"UPDATE users SET {', '.join(updates)} WHERE id = ?", params)
            return self._serialize_user(conn, self._user_row(conn, user_id))

    def save_avatar(self, user_id: int, data: bytes) -> Dict[str, Any]:
        self.ensure_initialized()
        if len(data) > MAX_AVATAR_BYTES:
            raise AccountError("Profile photo must be 2 MB or smaller.", 413)
        detected = detect_image_type(data)
        if detected is None:
            raise AccountError("Profile photo must be a PNG, JPEG, or WebP image.", 400)
        filename = f"u{user_id}_{secrets.token_hex(12)}{detected[0]}"
        target = self.uploads_dir / "avatars" / filename
        with self._connect() as conn:
            old = self._user_row(conn, user_id)["avatar_file"]
            target.write_bytes(data)
            conn.execute("UPDATE users SET avatar_file = ?, updated_at = ? WHERE id = ?",
                         (filename, int(time.time()), user_id))
            result = self._serialize_user(conn, self._user_row(conn, user_id))
        if old and old != filename:
            (self.uploads_dir / "avatars" / old).unlink(missing_ok=True)
        return result

    def resolve_upload_path(self, kind: str, filename: str) -> Optional[Tuple[Path, str]]:
        if kind not in ("avatars", "tickets"):
            return None
        if not re.fullmatch(r"[A-Za-z0-9_-]{8,80}\.(png|jpg|webp)", filename):
            return None
        root = (self.uploads_dir / kind).resolve()
        path = (root / filename).resolve()
        if path.parent != root or not path.is_file():
            return None
        ctype = {".png": "image/png", ".jpg": "image/jpeg", ".webp": "image/webp"}[path.suffix.lower()]
        return path, ctype

    def ticket_attachment_owner(self, filename: str) -> Optional[int]:
        """The user id of the ticket a screenshot belongs to."""
        self.ensure_initialized()
        with self._connect() as conn:
            row = conn.execute(
                "SELECT t.user_id FROM ticket_attachments a JOIN support_tickets t ON t.id = a.ticket_id "
                "WHERE a.filename = ?", (filename,),
            ).fetchone()
            return int(row["user_id"]) if row is not None else None

    # ------------------------------------------------------------ characters

    def link_character(self, user_id: int, canonical_name: str, pass_fp: str) -> Dict[str, Any]:
        """Attach a character whose password was just proved (moving it from
        any other account that had it)."""
        self.ensure_initialized()
        now = int(time.time())
        with self._connect() as conn:
            self._user_row(conn, user_id)
            existing = conn.execute(
                "SELECT id FROM linked_characters WHERE char_name = ? COLLATE NOCASE",
                (canonical_name,),
            ).fetchone()
            if existing is not None:
                conn.execute(
                    "UPDATE linked_characters SET user_id = ?, char_name = ?, pass_fp = ?, verified_at = ? WHERE id = ?",
                    (user_id, canonical_name, pass_fp, now, existing["id"]),
                )
            else:
                conn.execute(
                    "INSERT INTO linked_characters (user_id, char_name, pass_fp, verified_at) VALUES (?, ?, ?, ?)",
                    (user_id, canonical_name, pass_fp, now),
                )
            conn.execute(
                "UPDATE users SET default_character = '' WHERE id != ? AND default_character = ? COLLATE NOCASE",
                (user_id, canonical_name),
            )
            conn.execute(
                "UPDATE users SET default_character = ? WHERE id = ? AND default_character = ''",
                (canonical_name, user_id),
            )
            return self._serialize_user(conn, self._user_row(conn, user_id))

    def verify_user_password(self, user_id: int, password: str) -> bool:
        """Fresh re-authentication check against the account's website password."""
        self.ensure_initialized()
        with self._connect() as conn:
            row = conn.execute(
                "SELECT password_hash, is_blocked FROM users WHERE id = ?",
                (user_id,),
            ).fetchone()
            if row is None or row["is_blocked"]:
                return False
            return verify_password(password, row["password_hash"])

    def update_character_fingerprint(self, user_id: int, char_name: str, pass_fp: str) -> Optional[Dict[str, Any]]:
        """Update the stored password fingerprint for this account's link only.

        Returns the serialized user, or None if the character is no longer
        linked to this account (e.g. unlinked concurrently).
        """
        self.ensure_initialized()
        now = int(time.time())
        with self._connect() as conn:
            cur = conn.execute(
                "UPDATE linked_characters SET pass_fp = ?, verified_at = ? "
                "WHERE user_id = ? AND char_name = ? COLLATE NOCASE",
                (pass_fp, now, user_id, char_name),
            )
            if cur.rowcount == 0:
                return None
            return self._serialize_user(conn, self._user_row(conn, user_id))

    def count_recent_character_creations(self, user_id: int, window_seconds: int = 86400) -> int:
        """Count successful website character creations by this account within window_seconds."""
        self.ensure_initialized()
        cutoff = int(time.time()) - window_seconds
        with self._connect() as conn:
            row = conn.execute(
                "SELECT COUNT(*) AS n FROM character_creations "
                "WHERE user_id = ? AND created_at > ?",
                (user_id, cutoff),
            ).fetchone()
            return int(row["n"]) if row is not None else 0

    def record_character_creation(self, user_id: int, char_name: str) -> None:
        """Persist one successful website character creation for daily cap enforcement."""
        self.ensure_initialized()
        now = int(time.time())
        with self._connect() as conn:
            conn.execute(
                "INSERT INTO character_creations (user_id, char_name, created_at) VALUES (?, ?, ?)",
                (user_id, char_name, now),
            )

    def get_serialized_user(self, user_id: int) -> Optional[Dict[str, Any]]:
        self.ensure_initialized()
        with self._connect() as conn:
            try:
                row = self._user_row(conn, user_id)
            except AccountError:
                return None
            return self._serialize_user(conn, row)

    def unlink_character(self, user_id: int, char_name: str) -> Dict[str, Any]:
        self.ensure_initialized()
        with self._connect() as conn:
            cur = conn.execute(
                "DELETE FROM linked_characters WHERE user_id = ? AND char_name = ? COLLATE NOCASE",
                (user_id, char_name),
            )
            if cur.rowcount == 0:
                raise AccountError("Character is not linked to your account.", 404)
            conn.execute(
                "UPDATE users SET default_character = '' WHERE id = ? AND default_character = ? COLLATE NOCASE",
                (user_id, char_name),
            )
            return self._serialize_user(conn, self._user_row(conn, user_id))

    def owned_character(self, user_id: int, char_name: str) -> Optional[Dict[str, Any]]:
        """{"name", "stale", "level"} for a character linked to user_id, else None."""
        self.ensure_initialized()
        with self._connect() as conn:
            row = conn.execute(
                "SELECT char_name, pass_fp FROM linked_characters WHERE user_id = ? AND char_name = ? COLLATE NOCASE",
                (user_id, char_name),
            ).fetchone()
        if row is None:
            return None
        stale, level, _rank = self._character_state(row["char_name"], row["pass_fp"])
        return {"name": row["char_name"], "stale": stale, "level": level}

    def record_character_launch(self, user_id: int, char_name: str) -> None:
        self.ensure_initialized()
        with self._connect() as conn:
            conn.execute(
                "UPDATE linked_characters SET last_launched_at = ? WHERE user_id = ? AND char_name = ? COLLATE NOCASE",
                (int(time.time()), user_id, char_name),
            )

    # ----------------------------------------------------------- admin users

    def list_users(self, query: str = "") -> List[Dict[str, Any]]:
        self.ensure_initialized()
        q = query.strip().lower()
        with self._connect() as conn:
            rows = conn.execute("SELECT * FROM users ORDER BY is_admin DESC, created_at DESC").fetchall()
            out = [self._serialize_user(conn, r) for r in rows]
        if q:
            out = [u for u in out if q in u["username"].lower() or q in u["email"].lower()
                   or any(q in c["name"].lower() for c in u["characters"])]
        return out

    def admin_update_user(self, user_id: int, *, is_admin: Optional[bool] = None,
                          is_blocked: Optional[bool] = None, email_verified: Optional[bool] = None,
                          acting_user_id: Optional[int] = None) -> Dict[str, Any]:
        """Block or confirm an account. Staff rank is not set here: it
        follows the account's linked characters. Blocking signs it out."""
        self.ensure_initialized()
        if is_admin is not None:
            raise AccountError(
                "Website staff follows the characters an account links; there is no admin flag to set.", 400)
        if acting_user_id is not None and acting_user_id == user_id and is_blocked:
            raise AccountError("You cannot block your own account.", 400)
        with self._connect() as conn:
            self._user_row(conn, user_id)
            updates: List[str] = []
            params: List[Any] = []
            for column, value in (("is_blocked", is_blocked), ("email_verified", email_verified)):
                if value is not None:
                    updates.append(f"{column} = ?")
                    params.append(int(bool(value)))
            if updates:
                updates.append("updated_at = ?")
                params.extend([int(time.time()), user_id])
                conn.execute(f"UPDATE users SET {', '.join(updates)} WHERE id = ?", params)
            if is_blocked:
                conn.execute("DELETE FROM sessions WHERE user_id = ?", (user_id,))
            return self._serialize_user(conn, self._user_row(conn, user_id))

    def backup_to(self, target: Path) -> None:
        """A consistent copy of the database (SQLite's online backup)."""
        self.ensure_initialized()
        target.parent.mkdir(parents=True, exist_ok=True)
        with self._connect() as src, sqlite3.connect(str(target)) as dst:
            src.backup(dst)
        os.chmod(target, 0o600)


SCHEMA_SQL = """
CREATE TABLE IF NOT EXISTS users (
    id                INTEGER PRIMARY KEY AUTOINCREMENT,
    username          TEXT NOT NULL UNIQUE COLLATE NOCASE,
    email             TEXT NOT NULL UNIQUE COLLATE NOCASE,
    password_hash     TEXT NOT NULL,
    email_verified    INTEGER NOT NULL DEFAULT 0,
    is_admin          INTEGER NOT NULL DEFAULT 0,
    is_blocked        INTEGER NOT NULL DEFAULT 0,
    bio               TEXT NOT NULL DEFAULT '',
    theme             TEXT NOT NULL DEFAULT 'dark',
    avatar_file       TEXT,
    default_character TEXT NOT NULL DEFAULT '',
    notify_board      INTEGER NOT NULL DEFAULT 1,
    notify_tickets    INTEGER NOT NULL DEFAULT 1,
    created_at        INTEGER NOT NULL,
    updated_at        INTEGER NOT NULL,
    last_login_at     INTEGER
);

CREATE TABLE IF NOT EXISTS sessions (
    token_hash  TEXT PRIMARY KEY,
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    created_at  INTEGER NOT NULL,
    expires_at  INTEGER NOT NULL,
    ip          TEXT NOT NULL DEFAULT '',
    user_agent  TEXT NOT NULL DEFAULT ''
);
CREATE INDEX IF NOT EXISTS idx_sessions_user ON sessions(user_id);

CREATE TABLE IF NOT EXISTS email_tokens (
    token_hash  TEXT PRIMARY KEY,
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    purpose     TEXT NOT NULL,
    created_at  INTEGER NOT NULL,
    expires_at  INTEGER NOT NULL,
    used_at     INTEGER
);
CREATE INDEX IF NOT EXISTS idx_email_tokens_user ON email_tokens(user_id);

CREATE TABLE IF NOT EXISTS linked_characters (
    id               INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id          INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    char_name        TEXT NOT NULL UNIQUE COLLATE NOCASE,
    pass_fp          TEXT NOT NULL DEFAULT '',
    verified_at      INTEGER NOT NULL,
    last_launched_at INTEGER
);
CREATE INDEX IF NOT EXISTS idx_linked_chars_user ON linked_characters(user_id);

CREATE TABLE IF NOT EXISTS board_posts (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id    INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    flair      TEXT NOT NULL DEFAULT 'LFG',
    title      TEXT NOT NULL,
    body       TEXT NOT NULL,
    char_badge TEXT NOT NULL DEFAULT '',
    pinned     INTEGER NOT NULL DEFAULT 0,
    locked     INTEGER NOT NULL DEFAULT 0,
    deleted    INTEGER NOT NULL DEFAULT 0,
    created_at INTEGER NOT NULL,
    updated_at INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS board_comments (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    post_id    INTEGER NOT NULL REFERENCES board_posts(id) ON DELETE CASCADE,
    parent_id  INTEGER REFERENCES board_comments(id) ON DELETE CASCADE,
    user_id    INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    char_badge TEXT NOT NULL DEFAULT '',
    body       TEXT NOT NULL,
    deleted    INTEGER NOT NULL DEFAULT 0,
    created_at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_board_comments_post ON board_comments(post_id);

CREATE TABLE IF NOT EXISTS board_votes (
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    target_type TEXT NOT NULL,
    target_id   INTEGER NOT NULL,
    value       INTEGER NOT NULL,
    PRIMARY KEY (user_id, target_type, target_id)
);

CREATE TABLE IF NOT EXISTS support_tickets (
    id           INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id      INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    category     TEXT NOT NULL,
    char_context TEXT NOT NULL DEFAULT '',
    title        TEXT NOT NULL,
    body         TEXT NOT NULL,
    status       TEXT NOT NULL DEFAULT 'Open',
    staff_reply  TEXT NOT NULL DEFAULT '',
    replied_by   TEXT NOT NULL DEFAULT '',
    created_at   INTEGER NOT NULL,
    updated_at   INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS ticket_attachments (
    id           INTEGER PRIMARY KEY AUTOINCREMENT,
    ticket_id    INTEGER NOT NULL REFERENCES support_tickets(id) ON DELETE CASCADE,
    filename     TEXT NOT NULL,
    content_type TEXT NOT NULL,
    size_bytes   INTEGER NOT NULL,
    created_at   INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_ticket_attachments_ticket ON ticket_attachments(ticket_id);

CREATE TABLE IF NOT EXISTS character_creations (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id    INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    char_name  TEXT NOT NULL,
    created_at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_char_creations_user_time ON character_creations(user_id, created_at);
"""
