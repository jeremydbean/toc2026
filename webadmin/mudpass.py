"""Check a typed password against a character's saved `Pass` hash.

The same answer src/password.c's password_matches() gives, in pure Python,
so it works wherever the dashboard runs (macOS has no SHA-512 crypt(), and
Python 3.13 dropped the crypt module):

  * "$6$..."  SHA-512 crypt, written here exactly as password.c does it.
              A salt starting with PASSWORD_LEGACY_MARK (".8") is an old DES
              password the game moved over: it holds only the first eight
              characters, seven bits each, so the typed password is cut the
              same way first.
  * anything else is a DES crypt(); the system library reads it where it
    can (Linux), and it fails closed where it cannot.
"""
from __future__ import annotations

import ctypes
import ctypes.util
import hashlib
import hmac
import secrets
import threading
from pathlib import Path
from typing import Optional

PASSWORD_LEGACY_MARK = ".8"
SHA_ROUNDS_DEF = 5000
SHA_ROUNDS_MIN = 1000
SHA_ROUNDS_MAX = 999999999
SHA_SALT_MAX = 16
_ITOA64 = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
_PERM = (
    (0, 21, 42), (22, 43, 1), (44, 2, 23), (3, 24, 45), (25, 46, 4),
    (47, 5, 26), (6, 27, 48), (28, 49, 7), (50, 8, 29), (9, 30, 51),
    (31, 52, 10), (53, 11, 32), (12, 33, 54), (34, 55, 13), (56, 14, 35),
    (15, 36, 57), (37, 58, 16), (59, 17, 38), (18, 39, 60), (40, 61, 19),
    (62, 20, 41),
)


def _b64(b2: int, b1: int, b0: int, n: int) -> str:
    w = (b2 << 16) | (b1 << 8) | b0
    out = []
    for _ in range(n):
        out.append(_ITOA64[w & 0x3F])
        w >>= 6
    return "".join(out)


def sha512_crypt(key: bytes, setting: str) -> Optional[str]:
    """SHA-512 crypt of key under setting ("$6$[rounds=N$]salt[$...]")."""
    if not setting.startswith("$6$"):
        return None
    rest = setting[3:]
    rounds = SHA_ROUNDS_DEF
    custom = False
    if rest.startswith("rounds="):
        num, sep, rest = rest[7:].partition("$")
        if not sep or not num.isdigit():
            return None
        rounds = max(SHA_ROUNDS_MIN, min(SHA_ROUNDS_MAX, int(num)))
        custom = True
    salt = rest.split("$", 1)[0][:SHA_SALT_MAX].encode("latin-1", "replace")

    b = hashlib.sha512(key + salt + key).digest()
    a = hashlib.sha512(key + salt)
    n = len(key)
    while n > 64:
        a.update(b)
        n -= 64
    a.update(b[:n])
    n = len(key)
    while n:
        a.update(b if n & 1 else key)
        n >>= 1
    c = a.digest()

    dp = hashlib.sha512(key * len(key)).digest()
    p = (dp * (len(key) // 64 + 1))[:len(key)]
    ds = hashlib.sha512(salt * (16 + c[0])).digest()
    s = (ds * (len(salt) // 64 + 1))[:len(salt)]

    for i in range(rounds):
        h = hashlib.sha512()
        h.update(p if i & 1 else c)
        if i % 3:
            h.update(s)
        if i % 7:
            h.update(p)
        h.update(c if i & 1 else p)
        c = h.digest()

    encoded = "".join(_b64(c[x], c[y], c[z], 4) for x, y, z in _PERM)
    encoded += _b64(0, 0, c[63], 2)
    head = f"$6$rounds={rounds}$" if custom else "$6$"
    return f"{head}{salt.decode('latin-1')}${encoded}"


def _setting_is_legacy(stored: str) -> bool:
    salt = stored[3:]
    if salt.startswith("rounds="):
        idx = salt.find("$")
        if idx == -1:
            return False
        salt = salt[idx + 1:]
    return salt.startswith(PASSWORD_LEGACY_MARK)


def _des_key_form(typed: bytes) -> Optional[bytes]:
    out = bytearray()
    for byte in typed[:8]:
        masked = byte & 0x7F
        if masked == 0:
            return None
        out.append(masked)
    return bytes(out)


_CRYPT_LOCK = threading.Lock()
_LIBCRYPT = None


def _system_crypt(key: bytes, stored: str) -> Optional[str]:
    global _LIBCRYPT
    if _LIBCRYPT is None:
        name = ctypes.util.find_library("crypt")
        if not name:
            return None
        try:
            lib = ctypes.CDLL(name)
            lib.crypt.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
            lib.crypt.restype = ctypes.c_char_p
        except (OSError, AttributeError):
            return None
        _LIBCRYPT = lib
    with _CRYPT_LOCK:
        res = _LIBCRYPT.crypt(key, stored.encode("latin-1", "replace"))
    return res.decode("latin-1") if res else None


def password_matches(typed: str, stored: str) -> bool:
    if not typed or not stored or "\x00" in typed:
        return False
    key = typed.encode("latin-1", "replace")
    if stored.startswith("$6$"):
        if _setting_is_legacy(stored):
            cut = _des_key_form(key)
            if cut is None:
                return False
            key = cut
        computed = sha512_crypt(key, stored)
    else:
        computed = _system_crypt(key, stored)
    return bool(computed) and hmac.compare_digest(computed, stored)


def read_pass_hash(player_file: Path) -> Optional[str]:
    """The `Pass <hash>~` line of a save file's #PLAYER section."""
    try:
        text = player_file.read_text(encoding="latin-1")
    except OSError:
        return None
    in_player = False
    for raw in text.splitlines():
        line = raw.strip()
        if not in_player:
            in_player = line == "#PLAYER"
            continue
        if line == "End" or line.startswith("#"):
            break
        if line.startswith(("Pass ", "Pass\t")):
            value = line[4:].strip()
            if value.endswith("~"):
                value = value[:-1]
            return value or None
    return None


def make_sha512_hash(password: str) -> str:
    """Create a fresh SHA-512 crypt hash matching src/password.c's password_hash().

    Salt is 16 random itoa64 chars and never starts with '.' (which marks legacy
    moved DES hashes in src/password.c).
    """
    if not password or "\x00" in password or "~" in password:
        raise ValueError("Invalid password characters")
    first_pool = _ITOA64[2:]  # '0'..'z', never '.' or '/'
    salt = secrets.choice(first_pool) + "".join(
        secrets.choice(_ITOA64) for _ in range(SHA_SALT_MAX - 1)
    )
    hashed = sha512_crypt(password.encode("latin-1"), f"$6${salt}")
    if not hashed or "~" in hashed:
        raise RuntimeError("SHA-512 crypt hash generation failed")
    return hashed


def pass_fingerprint(stored_hash: Optional[str]) -> str:
    """What a link remembers of the password: changes when the password does.

    A digest of the saved hash, never the hash itself, so the accounts
    database holds nothing a password could be tested against.
    """
    if not stored_hash:
        return ""
    return hashlib.sha256(b"toc-link-v1\0" + stored_hash.encode("latin-1", "replace")).hexdigest()
