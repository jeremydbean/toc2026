"""Routes for website accounts: sign-up, sign-in, email confirmation,
password reset, profile, profile photo, character links, and the admin's
account list."""
from __future__ import annotations

import asyncio
import base64
import json
import urllib.parse
from pathlib import Path
from typing import Any, Awaitable, Callable, Dict, Optional

from fastapi import APIRouter, Depends, Header, HTTPException, Query, Request, Response
from fastapi.responses import FileResponse
from pydantic import BaseModel

try:
    from webadmin import accounts, mailer, mudpass
except ImportError:  # pragma: no cover
    import accounts  # type: ignore
    import mailer  # type: ignore
    import mudpass  # type: ignore


class RegisterRequest(BaseModel):
    username: str
    email: str
    password: str


class LoginRequest(BaseModel):
    identifier: str
    password: str


class VerifyEmailRequest(BaseModel):
    token: str


class ForgotPasswordRequest(BaseModel):
    identifier: str


class ResetPasswordRequest(BaseModel):
    token: str
    new_password: str


class ProfileUpdateRequest(BaseModel):
    bio: Optional[str] = None
    theme: Optional[str] = None
    default_character: Optional[str] = None
    notify_board: Optional[bool] = None
    notify_tickets: Optional[bool] = None


class LinkCharacterRequest(BaseModel):
    character_name: str
    password: str


class AdminUserPatchRequest(BaseModel):
    is_admin: Optional[bool] = None
    is_blocked: Optional[bool] = None
    email_verified: Optional[bool] = None


def client_key(request: Request) -> str:
    """The player's address: request.client is the real one in proxy mode
    (server.ForwardedPeerMiddleware rewrites it from X-Forwarded-For)."""
    return (request.client.host if request.client else "") or "unknown"


async def read_image_body(request: Request, limit: int) -> bytes:
    """The uploaded picture, as raw bytes or {"data_base64": ...} JSON, read
    no further than limit (Caddy caps the request too, but the dashboard
    also runs without it)."""
    declared = request.headers.get("content-length", "")
    allowance = limit * 4 // 3 + 1024  # base64 grows the JSON form by a third
    if declared.isdigit() and int(declared) > allowance:
        raise HTTPException(status_code=413, detail="That picture is too large.")
    chunks = []
    size = 0
    async for chunk in request.stream():
        size += len(chunk)
        if size > allowance:
            raise HTTPException(status_code=413, detail="That picture is too large.")
        chunks.append(chunk)
    raw = b"".join(chunks)
    if "application/json" in (request.headers.get("content-type") or "").lower():
        try:
            payload = json.loads(raw.decode("utf-8"))
            b64 = str(payload.get("data_base64") or "")
            if "," in b64:
                b64 = b64.split(",", 1)[1]
            raw = base64.b64decode(b64, validate=True)
        except Exception:
            raise HTTPException(status_code=400, detail="Invalid base64 image payload.") from None
    if not raw:
        raise HTTPException(status_code=400, detail="No image data uploaded.")
    if len(raw) > limit:
        raise HTTPException(status_code=413, detail="That picture is too large.")
    return raw


def _set_user_cookie(request: Request, response: Response, raw_session: str) -> None:
    response.set_cookie(
        key=accounts.USER_SESSION_COOKIE, value=raw_session, httponly=True,
        secure=request.url.scheme == "https", samesite="lax",
        max_age=accounts.SESSION_TTL_SECONDS, path="/",
    )


def _listed_name(path: Path) -> str:
    """The save file's name as the folder lists it: on a case-insensitive
    disk the path found may carry the visitor's own spelling."""
    folded = path.name.casefold()
    try:
        for entry in path.parent.iterdir():
            if entry.name.casefold() == folded:
                return entry.name
    except OSError:
        pass
    return path.name


def build_accounts_router(
    *,
    get_store: Callable[[], accounts.AccountStore],
    get_rate_limiter: Callable[[], accounts.RateLimiter],
    same_origin_check: Callable[[Request], bool],
    verify_admin: Callable[..., Any],
    get_session_user: Callable[[Request], Optional[Dict[str, Any]]],
    resolve_player_path: Callable[[str], Optional[Path]],
    request_is_staff: Callable[[Request, str], Awaitable[bool]],
    is_token_or_local_admin: Callable[[Request, str], bool],
    get_staff_rank: Optional[Callable[[Request, str], Awaitable[int]]] = None,
    permissions_for: Optional[Callable[[int], Dict[str, bool]]] = None,
) -> APIRouter:
    router = APIRouter()

    def session_user(request: Request) -> Optional[Dict[str, Any]]:
        return get_session_user(request)

    async def require_user(request: Request) -> Dict[str, Any]:
        user = await asyncio.to_thread(session_user, request)
        if user is None:
            raise HTTPException(status_code=401, detail="Sign in required")
        if request.method.upper() not in ("GET", "HEAD", "OPTIONS") and not same_origin_check(request):
            raise HTTPException(status_code=403, detail="Cross-site request refused")
        return user

    def store_call(fn, *args, **kwargs):
        async def run():
            try:
                return await asyncio.to_thread(fn, *args, **kwargs)
            except accounts.AccountError as exc:
                raise HTTPException(status_code=exc.status, detail=exc.message) from None
        return run()

    async def new_session(request: Request, response: Response, user: Dict[str, Any]) -> None:
        raw = await asyncio.to_thread(get_store().create_session, user["id"], ip=client_key(request),
                                      user_agent=request.headers.get("user-agent", ""))
        _set_user_cookie(request, response, raw)

    # ------------------------------------------------------------ sign-in

    @router.post("/api/auth/register")
    async def auth_register(body: RegisterRequest, request: Request, response: Response) -> Dict[str, Any]:
        if not get_rate_limiter().allow("register", client_key(request), limit=8, window_seconds=900):
            raise HTTPException(status_code=429, detail="Too many new accounts from here. Try again later.")
        user, raw_verify = await store_call(get_store().register_user, body.username, body.email, body.password)
        verify_url = f"{mailer.public_base_url()}/?verify_email={urllib.parse.quote(raw_verify)}"
        try:
            sent = await asyncio.to_thread(mailer.send_verification_email, user["email"], user["username"], verify_url)
        except Exception:
            sent = False
        await new_session(request, response, user)
        return {"authenticated": True, "user": user, "verification_email_sent": sent}

    @router.post("/api/auth/login")
    async def auth_login(body: LoginRequest, request: Request, response: Response) -> Dict[str, Any]:
        limiter = get_rate_limiter()
        ident = body.identifier.strip().lower()[:64]
        if not (limiter.allow("login", f"{client_key(request)}:{ident}", limit=12, window_seconds=300)
                and limiter.allow("login-name", ident, limit=40, window_seconds=3600)):
            raise HTTPException(status_code=429, detail="Too many sign-in attempts. Wait a few minutes.")
        user = await store_call(get_store().authenticate_user, body.identifier, body.password)
        await new_session(request, response, user)
        return {"authenticated": True, "user": user}

    @router.post("/api/auth/verify-email")
    async def auth_verify_email(body: VerifyEmailRequest) -> Dict[str, Any]:
        user = await store_call(get_store().consume_verification_token, body.token.strip())
        return {"verified": True, "user": user}

    @router.post("/api/auth/resend-verification")
    async def auth_resend_verification(user: Dict[str, Any] = Depends(require_user)) -> Dict[str, Any]:
        if user["email_verified"]:
            return {"sent": False, "already_verified": True}
        if not get_rate_limiter().allow("resend_verify", str(user["id"]), limit=3, window_seconds=900):
            raise HTTPException(status_code=429, detail="Wait a little before asking for another email.")
        fresh, raw = await store_call(get_store().create_verification_token, user["id"])
        url = f"{mailer.public_base_url()}/?verify_email={urllib.parse.quote(raw)}"
        try:
            sent = await asyncio.to_thread(mailer.send_verification_email, fresh["email"], fresh["username"], url)
        except Exception as exc:
            raise HTTPException(status_code=502, detail=f"Email delivery failed: {exc.__class__.__name__}") from None
        return {"sent": sent, "smtp_configured": mailer.smtp_configured()}

    @router.post("/api/auth/forgot-password")
    async def auth_forgot_password(body: ForgotPasswordRequest, request: Request) -> Dict[str, Any]:
        limiter = get_rate_limiter()
        ident = body.identifier.strip().lower()[:200]
        if not (limiter.allow("forgot", client_key(request), limit=6, window_seconds=900)
                and limiter.allow("forgot-name", ident, limit=3, window_seconds=3600)):
            raise HTTPException(status_code=429, detail="Too many reset requests. Try again later.")
        issued = await asyncio.to_thread(get_store().create_password_reset_token, body.identifier)
        if issued is not None:
            user, raw = issued
            url = f"{mailer.public_base_url()}/?reset_token={urllib.parse.quote(raw)}"
            try:
                await asyncio.to_thread(mailer.send_password_reset_email, user["email"], user["username"], url)
            except Exception:
                pass
        return {"ok": True,
                "message": "If an account matches, a reset link is on its way to its email address."}

    @router.post("/api/auth/reset-password")
    async def auth_reset_password(body: ResetPasswordRequest) -> Dict[str, Any]:
        user = await store_call(get_store().consume_password_reset, body.token.strip(), body.new_password)
        return {"ok": True, "username": user["username"]}

    @router.get("/api/auth/me")
    async def auth_me(request: Request, x_admin_token: str = Header(default="")) -> Dict[str, Any]:
        user = await asyncio.to_thread(session_user, request)
        staff = await request_is_staff(request, x_admin_token)
        admin_mode: Optional[str] = None
        if staff:
            if is_token_or_local_admin(request, x_admin_token):
                admin_mode = "token" if x_admin_token else "local"
            elif user and user.get("admin_active"):
                admin_mode = "user"
        rank = await get_staff_rank(request, x_admin_token) if get_staff_rank else 0
        return {"authenticated": user is not None, "user": user, "is_admin": staff,
                "admin_mode": admin_mode, "staff_rank": rank,
                "permissions": permissions_for(rank) if permissions_for else {},
                "smtp_configured": mailer.smtp_configured()}

    # ------------------------------------------------------------- profile

    @router.patch("/api/account/profile")
    async def account_update_profile(body: ProfileUpdateRequest,
                                     user: Dict[str, Any] = Depends(require_user)) -> Dict[str, Any]:
        updated = await store_call(get_store().update_profile, user["id"], bio=body.bio, theme=body.theme,
                                   default_character=body.default_character,
                                   notify_board=body.notify_board, notify_tickets=body.notify_tickets)
        return {"user": updated}

    @router.post("/api/account/avatar")
    async def account_upload_avatar(request: Request, user: Dict[str, Any] = Depends(require_user)) -> Dict[str, Any]:
        if not get_rate_limiter().allow("upload", str(user["id"]), limit=20, window_seconds=86400):
            raise HTTPException(status_code=429, detail="Too many uploads today.")
        raw = await read_image_body(request, accounts.MAX_AVATAR_BYTES)
        updated = await store_call(get_store().save_avatar, user["id"], raw)
        return {"user": updated, "avatar_url": updated["avatar_url"]}

    @router.get("/api/uploads/{kind}/{filename}")
    async def serve_upload(kind: str, filename: str, request: Request,
                           x_admin_token: str = Header(default="")) -> FileResponse:
        store = get_store()
        resolved = await asyncio.to_thread(store.resolve_upload_path, kind, filename)
        if resolved is None:
            raise HTTPException(status_code=404, detail="Upload not found")
        if kind == "tickets":
            # A bug screenshot is between the player and staff.
            owner = await asyncio.to_thread(store.ticket_attachment_owner, filename)
            user = await asyncio.to_thread(session_user, request)
            if not (await request_is_staff(request, x_admin_token)
                    or (user is not None and owner == user["id"])):
                raise HTTPException(status_code=404, detail="Upload not found")
        path, content_type = resolved
        cache = "public, max-age=86400" if kind == "avatars" else "private, no-store"
        return FileResponse(path, media_type=content_type,
                            headers={"Cache-Control": cache, "X-Content-Type-Options": "nosniff",
                                     "Content-Security-Policy": "default-src 'none'; sandbox"})

    # ---------------------------------------------------------- characters

    @router.get("/api/account/characters")
    async def account_list_characters(user: Dict[str, Any] = Depends(require_user)) -> Dict[str, Any]:
        return {"characters": user["characters"]}

    @router.post("/api/account/characters/link")
    async def account_link_character(body: LinkCharacterRequest, request: Request,
                                     user: Dict[str, Any] = Depends(require_user)) -> Dict[str, Any]:
        name = body.character_name.strip()
        if not name or not body.password:
            raise HTTPException(status_code=400, detail="Character name and in-game password are required.")
        limiter = get_rate_limiter()
        # Per account and address, and per character whoever asks, so many
        # throwaway accounts cannot share out guesses at one password.
        if not (limiter.allow("link_char", f"{user['id']}:{client_key(request)}", limit=10, window_seconds=300)
                and limiter.allow("link_char_name", name.casefold(), limit=10, window_seconds=3600)):
            raise HTTPException(status_code=429, detail="Too many tries. Wait a while and try again.")
        refused = HTTPException(status_code=401, detail="Wrong character name or in-game password.")
        path = await asyncio.to_thread(resolve_player_path, name)
        if path is None:
            raise refused
        stored = await asyncio.to_thread(mudpass.read_pass_hash, path)
        if not stored or not await asyncio.to_thread(mudpass.password_matches, body.password, stored):
            raise refused
        canonical = await asyncio.to_thread(_listed_name, path)
        updated = await store_call(get_store().link_character, user["id"], canonical,
                                   mudpass.pass_fingerprint(stored))
        return {"linked": canonical, "user": updated}

    @router.delete("/api/account/characters/{char_name}")
    async def account_unlink_character(char_name: str, user: Dict[str, Any] = Depends(require_user)) -> Dict[str, Any]:
        updated = await store_call(get_store().unlink_character, user["id"], char_name)
        return {"unlinked": char_name, "user": updated}

    # --------------------------------------------------------- admin users

    @router.get("/api/admin/users")
    async def admin_list_users(q: str = Query(default="", max_length=100),
                               _: None = Depends(verify_admin)) -> Dict[str, Any]:
        users = await asyncio.to_thread(get_store().list_users, q)
        return {"users": users, "total": len(users)}

    @router.patch("/api/admin/users/{user_id}")
    async def admin_patch_user(user_id: int, body: AdminUserPatchRequest, request: Request,
                               _: None = Depends(verify_admin)) -> Dict[str, Any]:
        acting = await asyncio.to_thread(session_user, request)
        updated = await store_call(get_store().admin_update_user, user_id, is_admin=body.is_admin,
                                   is_blocked=body.is_blocked, email_verified=body.email_verified,
                                   acting_user_id=acting["id"] if acting else None)
        return {"user": updated}

    @router.post("/api/admin/users/{user_id}/reset-password")
    async def admin_reset_user_password(user_id: int, _: None = Depends(verify_admin)) -> Dict[str, Any]:
        target, raw = await store_call(get_store().create_password_reset_for_user_id, user_id)
        url = f"{mailer.public_base_url()}/?reset_token={urllib.parse.quote(raw)}"
        try:
            sent = await asyncio.to_thread(mailer.send_password_reset_email, target["email"],
                                           target["username"], url, by_admin=True)
        except Exception as exc:
            raise HTTPException(status_code=502, detail=f"Email delivery failed: {exc.__class__.__name__}") from None
        return {"ok": True, "user_id": user_id, "email_sent": sent, "smtp_configured": mailer.smtp_configured()}

    return router
