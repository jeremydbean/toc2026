"""Website character creation, options, prompt builder, and password reset routes.

Every state-changing operation queues a narrow, validated action to the live
game server (area/webadmin.queue) and waits for the game's JSON reply in
area/webcmd/<id>.txt. The website NEVER writes player files directly and NEVER
places a plaintext game password on disk.
"""
from __future__ import annotations

import asyncio
import json
import os
import re
import secrets
import time
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Tuple, Union

from fastapi import APIRouter, Depends, HTTPException, Request
from pydantic import BaseModel

try:
    from webadmin import accounts, mailer, mudpass
except ImportError:  # pragma: no cover
    import accounts  # type: ignore
    import mailer  # type: ignore
    import mudpass  # type: ignore


DATA_DIR = Path(__file__).resolve().parent / "static" / "data"
CREATION_DATA_PATH = DATA_DIR / "creation.json"
CREATION_FLAVOUR_PATH = DATA_DIR / "creation_flavour.json"

WEB_RESULT_DIR_NAME = "webcmd"
DEFAULT_POLL_TIMEOUT_SECONDS = 15.0
DEFAULT_CREATE_DAILY_LIMIT = 3
MAX_PROMPT_BATCH = 25

STALE_LINK = (
    "Your character's password changed, or your website password was reset. "
    "Link the character again with its in-game password."
)
UNCONFIRMED = "Confirm your email address first."

# Reserved names from check_parse_name() in src/comm.c
_RESERVED_NAMES = frozenset({
    "all", "auto", "immortal", "immortals", "self", "someone",
    "something", "the", "you", "loner", "none",
})


def encode_kv_hex(fields: Dict[str, str]) -> str:
    """Encode key=value pairs as lowercase ASCII hex for webadmin.queue.

    Hex never contains '|', newlines, control bytes, or non-ASCII bytes.
    """
    lines: List[str] = []
    for key, raw_val in fields.items():
        if not re.fullmatch(r"[a-z0-9_]+", key):
            raise ValueError(f"Invalid payload key: {key!r}")
        val = str(raw_val)
        if any(ch in val for ch in ("\n", "\r", "\x00")):
            raise ValueError(f"Unsupported newline or NUL in field {key}")
        try:
            val.encode("ascii")
        except UnicodeEncodeError as exc:
            raise ValueError(f"Field {key} must be plain ASCII") from exc
        lines.append(f"{key}={val}")
    raw = ("\n".join(lines) + "\n").encode("ascii")
    if len(raw) > 1900:
        raise ValueError("Queue payload is too large")
    return raw.hex()


def decode_kv_hex(hex_str: str) -> Dict[str, str]:
    """Decode a hex-encoded key=value payload back into a dict."""
    raw = bytes.fromhex(hex_str)
    if b"\x00" in raw:
        raise ValueError("Payload contains NUL byte")
    text = raw.decode("ascii")
    result: Dict[str, str] = {}
    for line in text.splitlines():
        if not line:
            continue
        key, sep, val = line.partition("=")
        if not sep:
            raise ValueError("Malformed key=value line")
        result[key] = val
    return result


def _derive_option_defaults(defaults: Dict[str, Any]) -> Dict[str, Any]:
    """Derive every option's default value from creation.json's compiled defaults."""
    act = set(defaults.get("act") or [])
    comm = set(defaults.get("comm") or [])
    lines = int(defaults.get("lines", 22))
    return {
        "autoassist": "autoassist" in act,
        "autoexit": "autoexit" in act,
        "autogold": "autogold" in act,
        "autoloot": "autoloot" in act,
        "autosac": "autosac" in act,
        "autosplit": "autosplit" in act,
        "nosummon": "nosummon" in act,
        "noloot": "canloot" not in act,
        "nofollow": "nofollow" in act,
        "damagenumbers": "damagenumbers" in act,
        "brief": "brief" in comm,
        "compact": "compact" in comm,
        "combine": "combine" in comm,
        "prompt_on": "prompt" in comm,
        "color": bool(defaults.get("color", True)),
        "screenreader": bool(defaults.get("screenreader", False)),
        "combat": str(defaults.get("combat_verbosity", "full")),
        "scroll": 0 if lines == 0 else lines + 2,
        "wimpy": int(defaults.get("wimpy", 0)),
        "tutorial": bool(defaults.get("tutorial", True)),
    }


def load_creation_bundle() -> Dict[str, Any]:
    """Combine generated creation.json (tables) with separate creation_flavour.json.

    Option defaults are derived from creation.json's compiled defaults rather
    than copied by hand in creation_flavour.json.
    """
    tables = json.loads(CREATION_DATA_PATH.read_text(encoding="utf-8"))
    flavour = json.loads(CREATION_FLAVOUR_PATH.read_text(encoding="utf-8"))
    derived = _derive_option_defaults(tables.get("defaults") or {})
    for group in flavour.get("options_groups") or []:
        for opt in group.get("options") or []:
            key = opt.get("key")
            if key in derived:
                opt["default"] = derived[key]
    return {
        **tables,
        "flavour": flavour,
    }


def check_name_format(raw_name: str) -> Tuple[bool, str, str]:
    """Check character name syntax mirroring src/comm.c's check_parse_name()."""
    name = (raw_name or "").strip()
    if len(name) < 2:
        return False, "", "Name must be at least 2 letters long."
    if len(name) > 12:
        return False, "", "Name cannot exceed 12 letters."
    if not name.isascii() or not name.isalpha():
        return False, "", "Name may only contain letters A-Z."

    checked = name[0].upper() + name[1:]
    canonical = name[0].upper() + name[1:].lower()
    lowered = name.lower()

    if lowered in _RESERVED_NAMES:
        return False, canonical, "That name is reserved by the game."
    if canonical != "Alander" and (lowered.startswith("aland") or lowered.endswith("alander")):
        return False, canonical, "That name is reserved."
    if all(ch in ("i", "l") for ch in lowered):
        return False, canonical, "Names made only of 'i' and 'l' are not allowed."

    adj = False
    for ch in checked:
        if ch.isupper():
            if adj:
                return False, canonical, "Adjacent capital letters are not allowed."
            adj = True
        else:
            adj = False

    return True, canonical, ""


def advisory_check_name(
    raw_name: str,
    *,
    resolve_player_path: Callable[[str], Optional[Path]],
    parser: Any,
) -> Tuple[bool, str, str]:
    """Mirror src/comm.c's check_parse_name() as a quick advisory check.

    Returns (available, canonical_name, reason). The game server's verdict on
    actual web_create is always authoritative.
    """
    ok, canonical, reason = check_name_format(raw_name)
    if not ok:
        return False, canonical, reason
    lowered = canonical.lower()

    if resolve_player_path(canonical) is not None:
        return False, canonical, "That name is already taken."

    # Advisory NPC name check against parsed world mobs
    mobs = getattr(parser, "mobs", None)
    if isinstance(mobs, dict):
        for mob in mobs.values():
            keywords = str(mob.get("name", "") if isinstance(mob, dict) else getattr(mob, "name", "")).lower().split()
            if lowered in keywords:
                return False, canonical, "That name belongs to an NPC in the world."

    return True, canonical, "Name looks available (the game confirms on creation)."


def _validate_game_password(password: str) -> None:
    if len(password) < 5:
        raise HTTPException(status_code=400, detail="In-game password must be at least 5 characters long.")
    if len(password) > 128:
        raise HTTPException(status_code=400, detail="In-game password cannot exceed 128 characters.")
    if "~" in password:
        raise HTTPException(status_code=400, detail="In-game password cannot contain '~'.")
    if not password.isascii() or any(ord(c) < 32 or ord(c) == 127 for c in password):
        raise HTTPException(status_code=400, detail="In-game password must use printable ASCII characters.")


def _serialize_options_fields(options: Optional[Dict[str, Any]]) -> Dict[str, str]:
    """Validate and serialize optional game-option fields for web_create / web_options."""
    if not options:
        return {}
    fields: Dict[str, str] = {}
    bool_keys = (
        "autoassist", "autoexit", "autogold", "autoloot", "autosac", "autosplit",
        "nosummon", "noloot", "nofollow", "brief", "compact", "combine",
        "prompt_on", "color", "screenreader", "damagenumbers", "tutorial",
    )
    for key in bool_keys:
        if key in options and options[key] is not None:
            if not isinstance(options[key], bool):
                raise HTTPException(status_code=400, detail=f"Option '{key}' must be a boolean.")
            fields[key] = "1" if options[key] else "0"

    if "combat" in options and options["combat"] is not None:
        val = str(options["combat"]).strip().lower()
        if val not in ("full", "brief", "quiet"):
            raise HTTPException(status_code=400, detail="Combat verbosity must be full, brief, or quiet.")
        fields["combat"] = val

    if "scroll" in options and options["scroll"] is not None:
        try:
            scroll = int(options["scroll"])
        except (TypeError, ValueError):
            raise HTTPException(status_code=400, detail="Scroll lines must be a number.") from None
        if scroll != 0 and not (10 <= scroll <= 100):
            raise HTTPException(status_code=400, detail="Scroll lines must be 0 (off) or between 10 and 100.")
        fields["scroll"] = str(scroll)

    if "wimpy" in options and options["wimpy"] is not None:
        try:
            wimpy = int(options["wimpy"])
        except (TypeError, ValueError):
            raise HTTPException(status_code=400, detail="Wimpy must be a number.") from None
        if wimpy < 0 or wimpy > 100000:
            raise HTTPException(status_code=400, detail="Wimpy must be non-negative.")
        fields["wimpy"] = str(wimpy)

    return fields


class CheckNameRequest(BaseModel):
    name: str


class CreateCharacterRequest(BaseModel):
    name: str
    password: str
    password_confirm: Optional[str] = None
    race: str
    sex: str
    class_name: str
    alignment: str
    options: Optional[Dict[str, Any]] = None
    prompt: Optional[str] = None


class UpdateOptionsRequest(BaseModel):
    options: Dict[str, Any]


class UpdatePromptRequest(BaseModel):
    prompt: str
    names: Union[str, List[str]] = "all"


class ResetCharacterPasswordRequest(BaseModel):
    website_password: str
    new_password: str
    new_password_confirm: Optional[str] = None


def build_char_router(
    *,
    get_store: Callable[[], accounts.AccountStore],
    get_rate_limiter: Callable[[], accounts.RateLimiter],
    same_origin_check: Callable[[Request], bool],
    get_session_user: Callable[[Request], Optional[Dict[str, Any]]],
    client_key: Callable[[Request], str],
    resolve_player_path: Callable[[str], Optional[Path]],
    get_parser: Callable[[], Any],
    get_area_path: Callable[[], Path],
    append_queue_action: Callable[[str], None],
    poll_timeout_seconds: Optional[Callable[[], float]] = None,
) -> APIRouter:
    router = APIRouter()

    async def require_user(request: Request) -> Dict[str, Any]:
        user = await asyncio.to_thread(get_session_user, request)
        if user is None:
            raise HTTPException(status_code=401, detail="Sign in required")
        if request.method.upper() not in ("GET", "HEAD", "OPTIONS") and not same_origin_check(request):
            raise HTTPException(status_code=403, detail="Cross-site request refused")
        return user

    def daily_create_limit() -> int:
        raw = os.environ.get("TOC_WEB_CREATE_DAILY_LIMIT", "").strip()
        if raw:
            try:
                return max(1, int(raw))
            except ValueError:
                pass
        return DEFAULT_CREATE_DAILY_LIMIT

    async def dispatch_web_action(action: str, fields: Dict[str, str]) -> Dict[str, Any]:
        result_id = secrets.token_hex(16)
        timeout = poll_timeout_seconds() if poll_timeout_seconds else DEFAULT_POLL_TIMEOUT_SECONDS
        expires_at = int(time.time() + max(timeout, 2.0))
        payload_fields = {**fields, "expires": str(expires_at)}
        try:
            hex_payload = encode_kv_hex(payload_fields)
        except ValueError as exc:
            raise HTTPException(status_code=400, detail=str(exc)) from None

        append_queue_action(f"{action}|{result_id}|{hex_payload}")

        result_path = get_area_path() / WEB_RESULT_DIR_NAME / f"{result_id}.txt"
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                text = await asyncio.to_thread(result_path.read_text, encoding="utf-8")
            except FileNotFoundError:
                await asyncio.sleep(0.1)
                continue
            try:
                await asyncio.to_thread(result_path.unlink)
            except OSError:
                pass
            try:
                data = json.loads(text)
            except json.JSONDecodeError:
                return {"ok": False, "error": "Unexpected response from the game server."}
            return data if isinstance(data, dict) else {"ok": False, "error": "Unexpected response from the game server."}

        raise HTTPException(
            status_code=504,
            detail="The game server did not answer in time; your request may still complete — check My Characters.",
        )

    @router.get("/api/create/data")
    async def get_create_data(request: Request) -> Dict[str, Any]:
        bundle = await asyncio.to_thread(load_creation_bundle)
        user = await asyncio.to_thread(get_session_user, request)
        if user is None:
            return bundle
        cap = daily_create_limit()
        created_today = await asyncio.to_thread(
            get_store().count_recent_character_creations, user["id"], 86400
        )
        return {
            **bundle,
            "email_verified": bool(user.get("email_verified")),
            "daily_limit": cap,
            "created_today": created_today,
            "remaining_today": max(0, cap - created_today),
        }

    @router.post("/api/create/check-name")
    async def check_create_name(
        body: CheckNameRequest,
        request: Request,
        user: Dict[str, Any] = Depends(require_user),
    ) -> Dict[str, Any]:
        limiter = get_rate_limiter()
        if not (
            limiter.allow("check_name", f"{user['id']}:{client_key(request)}", limit=60, window_seconds=300)
            and limiter.allow("check_name_addr", client_key(request), limit=120, window_seconds=300)
        ):
            raise HTTPException(status_code=429, detail="Too many name checks. Please slow down.")

        available, canonical, reason = await asyncio.to_thread(
            advisory_check_name,
            body.name,
            resolve_player_path=resolve_player_path,
            parser=get_parser(),
        )
        return {
            "available": available,
            "canonical": canonical,
            "reason": reason,
            "advisory": True,
        }

    @router.post("/api/create")
    async def create_character(
        body: CreateCharacterRequest,
        request: Request,
        user: Dict[str, Any] = Depends(require_user),
    ) -> Dict[str, Any]:
        if not user.get("email_verified"):
            raise HTTPException(status_code=403, detail=UNCONFIRMED)

        raw_name = (body.name or "").strip()
        if not raw_name:
            raise HTTPException(status_code=400, detail="Character name is required.")
        name_ok, _, name_reason = check_name_format(raw_name)
        if not name_ok:
            raise HTTPException(status_code=400, detail=name_reason)

        if body.password_confirm is not None and body.password != body.password_confirm:
            raise HTTPException(status_code=400, detail="Passwords do not match.")
        _validate_game_password(body.password)

        # Validate choices against compiled creation.json before queueing
        bundle = await asyncio.to_thread(load_creation_bundle)
        race = body.race.strip().lower()
        class_name = body.class_name.strip().lower()
        sex = body.sex.strip().lower()
        alignment = body.alignment.strip().lower()

        valid_races = {r["name"]: r for r in bundle["races"]}
        valid_classes = {c["name"]: c for c in bundle["classes"]}
        if race not in valid_races:
            raise HTTPException(status_code=400, detail="Invalid race.")
        if class_name not in valid_classes:
            raise HTTPException(status_code=400, detail="Invalid class.")
        if sex not in ("m", "f", "n", "male", "female", "neutral"):
            raise HTTPException(status_code=400, detail="Invalid sex.")
        if alignment not in ("g", "n", "e", "good", "neutral", "evil"):
            raise HTTPException(status_code=400, detail="Invalid alignment.")

        refusal = valid_races[race].get("refused_classes", {}).get(class_name)
        if refusal:
            raise HTTPException(status_code=400, detail=refusal)

        opt_fields = _serialize_options_fields(body.options)
        prompt_val: Optional[str] = None
        if body.prompt is not None:
            if len(body.prompt) > int(bundle["prompt"]["max_length"]):
                raise HTTPException(
                    status_code=400,
                    detail=f"Prompt cannot exceed {bundle['prompt']['max_length']} characters.",
                )
            if not body.prompt.isascii() or any(ord(c) < 32 or ord(c) == 127 for c in body.prompt):
                raise HTTPException(status_code=400, detail="Prompt must use printable ASCII characters.")
            prompt_val = body.prompt

        # Persisted daily cap (SQLite, only successful creates count) + hourly IP burst cap
        store = get_store()
        cap = daily_create_limit()
        created_today = await asyncio.to_thread(store.count_recent_character_creations, user["id"], 86400)
        if created_today >= cap:
            raise HTTPException(
                status_code=429,
                detail=f"Daily character creation limit reached ({cap} per day). Try again tomorrow.",
            )
        limiter = get_rate_limiter()
        if not limiter.allow("web_create_addr", client_key(request), limit=max(10, cap * 3), window_seconds=3600):
            raise HTTPException(
                status_code=429,
                detail="Too many character creation attempts from this address. Try again later.",
            )

        # Hash password with SHA-512 crypt BEFORE touching the queue: never write plaintext to disk.
        pwd_hash = await asyncio.to_thread(mudpass.make_sha512_hash, body.password)

        fields: Dict[str, str] = {
            "name": raw_name,
            "pwdhash": pwd_hash,
            "race": race,
            "sex": sex[0],
            "class": class_name,
            "align": alignment[0],
            "actor": re.sub(r"[^A-Za-z0-9_.-]", "", str(user.get("username", "")))[:48] or "website",
            "host": client_key(request),
            **opt_fields,
        }
        if prompt_val is not None:
            fields["prompt"] = prompt_val

        reply = await dispatch_web_action("web_create", fields)
        if not reply.get("ok"):
            raise HTTPException(status_code=400, detail=str(reply.get("error") or "Character creation failed."))

        canonical = raw_name[0].upper() + raw_name[1:].lower()
        # Preserve exact on-disk capitalization if visible immediately
        path = await asyncio.to_thread(resolve_player_path, canonical)
        if path is not None:
            canonical = path.name

        await asyncio.to_thread(store.record_character_creation, user["id"], canonical)
        try:
            updated_user = await asyncio.to_thread(
                store.link_character,
                user["id"],
                canonical,
                mudpass.pass_fingerprint(pwd_hash),
            )
        except accounts.AccountError as exc:
            raise HTTPException(status_code=exc.status, detail=exc.message) from None

        return {
            "ok": True,
            "character": canonical,
            "user": updated_user,
        }

    @router.post("/api/account/characters/{char_name}/options")
    async def update_character_options(
        char_name: str,
        body: UpdateOptionsRequest,
        request: Request,
        user: Dict[str, Any] = Depends(require_user),
    ) -> Dict[str, Any]:
        owned = await asyncio.to_thread(get_store().owned_character, user["id"], char_name)
        if owned is None:
            raise HTTPException(status_code=403, detail="That character is not linked to your account.")
        if owned["stale"]:
            raise HTTPException(status_code=409, detail=STALE_LINK)

        opt_fields = _serialize_options_fields(body.options)
        if not opt_fields:
            raise HTTPException(status_code=400, detail="Provide at least one option to update.")

        limiter = get_rate_limiter()
        if not (
            limiter.allow("web_options", f"{user['id']}:{client_key(request)}", limit=30, window_seconds=300)
            and limiter.allow("web_options_addr", client_key(request), limit=60, window_seconds=300)
        ):
            raise HTTPException(status_code=429, detail="Too many option updates. Wait a moment.")

        fields = {
            "name": owned["name"],
            "actor": re.sub(r"[^A-Za-z0-9_.-]", "", str(user.get("username", "")))[:48] or "website",
            **opt_fields,
        }
        reply = await dispatch_web_action("web_options", fields)
        if not reply.get("ok"):
            raise HTTPException(status_code=400, detail=str(reply.get("error") or "Could not update options."))
        return {"ok": True, "character": owned["name"]}

    @router.post("/api/account/characters/prompt")
    async def update_characters_prompt(
        body: UpdatePromptRequest,
        request: Request,
        user: Dict[str, Any] = Depends(require_user),
    ) -> Dict[str, Any]:
        bundle = await asyncio.to_thread(load_creation_bundle)
        max_len = int(bundle["prompt"]["max_length"])
        prompt_text = body.prompt
        if len(prompt_text) > max_len:
            raise HTTPException(status_code=400, detail=f"Prompt cannot exceed {max_len} characters.")
        if not prompt_text.isascii() or any(ord(c) < 32 or ord(c) == 127 for c in prompt_text):
            raise HTTPException(status_code=400, detail="Prompt must use printable ASCII characters.")

        store = get_store()
        results: List[Dict[str, Any]] = []
        targets: List[str] = []

        if isinstance(body.names, str):
            if body.names.strip().lower() != "all":
                raise HTTPException(status_code=400, detail="names must be 'all' or a list of character names.")
            linked = user.get("characters") or []
            if not linked:
                raise HTTPException(status_code=400, detail="You have no linked characters.")
            if len(linked) > MAX_PROMPT_BATCH:
                raise HTTPException(
                    status_code=400,
                    detail=f"You have more than {MAX_PROMPT_BATCH} linked characters; pick up to {MAX_PROMPT_BATCH} at a time.",
                )
            for entry in linked:
                if entry.get("stale"):
                    results.append({"name": entry["name"], "ok": False, "stale": True, "error": STALE_LINK})
                else:
                    targets.append(entry["name"])
            if not targets:
                raise HTTPException(status_code=409, detail=STALE_LINK)
        else:
            if not body.names:
                raise HTTPException(status_code=400, detail="Select at least one linked character.")
            if len(body.names) > MAX_PROMPT_BATCH:
                raise HTTPException(
                    status_code=400,
                    detail=f"Select at most {MAX_PROMPT_BATCH} characters at once.",
                )
            seen_names = set()
            for raw in body.names:
                clean = str(raw or "").strip()
                if not clean or clean.casefold() in seen_names:
                    continue
                seen_names.add(clean.casefold())
                owned = await asyncio.to_thread(store.owned_character, user["id"], clean)
                if owned is None:
                    raise HTTPException(status_code=403, detail=f"'{clean}' is not linked to your account.")
                if owned["stale"]:
                    results.append({"name": owned["name"], "ok": False, "stale": True, "error": STALE_LINK})
                else:
                    targets.append(owned["name"])
            if not targets and results:
                raise HTTPException(status_code=409, detail=STALE_LINK)
            if not targets:
                raise HTTPException(status_code=400, detail="Select at least one linked character.")

        limiter = get_rate_limiter()
        if not (
            limiter.allow("web_prompt", f"{user['id']}:{client_key(request)}", limit=30, window_seconds=300)
            and limiter.allow("web_prompt_addr", client_key(request), limit=60, window_seconds=300)
        ):
            raise HTTPException(status_code=429, detail="Too many prompt updates. Wait a moment.")

        actor = re.sub(r"[^A-Za-z0-9_.-]", "", str(user.get("username", "")))[:48] or "website"
        for char_name in targets:
            try:
                reply = await dispatch_web_action(
                    "web_prompt",
                    {"name": char_name, "prompt": prompt_text, "actor": actor},
                )
            except HTTPException as exc:
                results.append({
                    "name": char_name,
                    "ok": False,
                    "timeout": exc.status_code == 504,
                    "error": str(exc.detail),
                })
                continue
            if reply.get("ok"):
                results.append({"name": char_name, "ok": True})
            else:
                results.append({
                    "name": char_name,
                    "ok": False,
                    "error": str(reply.get("error") or "Could not update prompt."),
                })

        return {
            "ok": all(r["ok"] for r in results),
            "prompt": prompt_text,
            "results": results,
        }

    @router.post("/api/account/characters/{char_name}/password")
    async def reset_character_password(
        char_name: str,
        body: ResetCharacterPasswordRequest,
        request: Request,
        user: Dict[str, Any] = Depends(require_user),
    ) -> Dict[str, Any]:
        store = get_store()
        owned = await asyncio.to_thread(store.owned_character, user["id"], char_name)
        if owned is None:
            raise HTTPException(status_code=403, detail="That character is not linked to your account.")
        if owned["stale"]:
            raise HTTPException(status_code=409, detail=STALE_LINK)

        limiter = get_rate_limiter()
        if not (
            limiter.allow("char_pwd_acct", str(user["id"]), limit=6, window_seconds=900)
            and limiter.allow("char_pwd", f"{user['id']}:{client_key(request)}", limit=6, window_seconds=900)
            and limiter.allow("char_pwd_name", owned["name"].casefold(), limit=6, window_seconds=3600)
        ):
            raise HTTPException(status_code=429, detail="Too many password reset attempts. Wait a while.")

        # Fresh website password re-authentication
        if not body.website_password or not await asyncio.to_thread(
            store.verify_user_password, user["id"], body.website_password
        ):
            raise HTTPException(status_code=401, detail="Website account password is incorrect.")

        if body.new_password_confirm is not None and body.new_password != body.new_password_confirm:
            raise HTTPException(status_code=400, detail="New passwords do not match.")
        _validate_game_password(body.new_password)

        # Hash with SHA-512 crypt BEFORE touching the queue: never write plaintext to disk.
        new_hash = await asyncio.to_thread(mudpass.make_sha512_hash, body.new_password)
        actor = re.sub(r"[^A-Za-z0-9_.-]", "", str(user.get("username", "")))[:48] or "website"

        reply = await dispatch_web_action(
            "web_password",
            {"name": owned["name"], "pwdhash": new_hash, "actor": actor},
        )
        if not reply.get("ok"):
            raise HTTPException(
                status_code=400,
                detail=str(reply.get("error") or "Could not reset character password."),
            )

        # Store the new fingerprint for THIS account only so its link stays fresh.
        # If the character was unlinked concurrently, do not turn a succeeded reset into a 404.
        updated_user = await asyncio.to_thread(
            store.update_character_fingerprint,
            user["id"],
            owned["name"],
            mudpass.pass_fingerprint(new_hash),
        )
        link_updated = updated_user is not None
        if updated_user is None:
            updated_user = await asyncio.to_thread(store.get_serialized_user, user["id"]) or user

        email_sent = False
        if user.get("email_verified") and user.get("email"):
            try:
                email_sent = await asyncio.to_thread(
                    mailer.send_character_password_changed_email,
                    user["email"],
                    user["username"],
                    owned["name"],
                )
            except Exception:
                email_sent = False

        return {
            "ok": True,
            "character": owned["name"],
            "user": updated_user,
            "link_updated": link_updated,
            "email_sent": email_sent,
        }

    return router
