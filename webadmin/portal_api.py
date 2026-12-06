"""Routes for the Armory, password-free play, the message board and
support tickets."""
from __future__ import annotations

import asyncio
import secrets
import threading
import time
from pathlib import Path
from typing import Any, Awaitable, Callable, Dict, Optional, Tuple

from fastapi import APIRouter, Depends, Header, HTTPException, Query, Request
from pydantic import BaseModel

try:
    from webadmin import accounts, accounts_api, armory, mailer, portal_store
except ImportError:  # pragma: no cover
    import accounts  # type: ignore
    import accounts_api  # type: ignore
    import armory  # type: ignore
    import mailer  # type: ignore
    import portal_store  # type: ignore

PLAY_TICKET_TTL_SECONDS = 20
STALE_LINK = ("Your character's password changed, or your website password was reset. "
              "Link the character again with its in-game password.")
UNCONFIRMED = "Confirm your email address first."


class PlayTicketRegistry:
    """Single-use tickets, good for 20 seconds, that let one signed-in
    account open /client as one of its characters without a password."""

    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._tickets: Dict[str, Tuple[int, str, float]] = {}

    def issue(self, user_id: int, name: str, ttl: int = PLAY_TICKET_TTL_SECONDS) -> str:
        token = secrets.token_urlsafe(24)
        now = time.monotonic()
        with self._lock:
            self._prune(now)
            self._tickets[token] = (user_id, name, now + ttl)
        return token

    def consume(self, token: str, user_id: int) -> Optional[str]:
        if not token:
            return None
        now = time.monotonic()
        with self._lock:
            self._prune(now)
            entry = self._tickets.pop(token, None)
        if entry is None or entry[0] != user_id or entry[2] <= now:
            return None
        return entry[1]

    def _prune(self, now: float) -> None:
        for k in [k for k, v in self._tickets.items() if v[2] <= now]:
            self._tickets.pop(k, None)

    def clear(self) -> None:
        with self._lock:
            self._tickets.clear()


class CreatePostRequest(BaseModel):
    flair: str = "LFG"
    title: str
    body: str
    char_badge: str = ""


class CreateCommentRequest(BaseModel):
    body: str
    parent_id: Optional[int] = None
    char_badge: str = ""


class VoteRequest(BaseModel):
    value: int


class AdminPostPatchRequest(BaseModel):
    pinned: Optional[bool] = None
    locked: Optional[bool] = None
    deleted: Optional[bool] = None


class CreateTicketRequest(BaseModel):
    category: str = "Bug Report"
    char_context: str = ""
    title: str
    body: str


class AdminTicketPatchRequest(BaseModel):
    status: Optional[str] = None
    staff_reply: Optional[str] = None


def build_portal_router(
    *,
    get_store: Callable[[], accounts.AccountStore],
    get_play_tickets: Callable[[], PlayTicketRegistry],
    get_rate_limiter: Callable[[], accounts.RateLimiter],
    same_origin_check: Callable[[Request], bool],
    verify_admin: Callable[..., Any],
    get_session_user: Callable[[Request], Optional[Dict[str, Any]]],
    request_is_staff: Callable[[Request, str], Awaitable[bool]],
    resolve_player_path: Callable[[str], Optional[Path]],
    parse_player_file: Callable[[str], Optional[Dict[str, Any]]],
    get_parser: Callable[[], Any],
    get_area_path: Callable[[], Path],
    best_gear: Callable[..., Awaitable[Any]],
    leveling: Callable[[int], Any],
) -> APIRouter:
    router = APIRouter()

    def pstore() -> portal_store.PortalStore:
        return portal_store.PortalStore(get_store())

    async def current_user(request: Request) -> Optional[Dict[str, Any]]:
        return await asyncio.to_thread(get_session_user, request)

    async def require_user(request: Request) -> Dict[str, Any]:
        user = await current_user(request)
        if user is None:
            raise HTTPException(status_code=401, detail="Sign in required")
        if request.method.upper() not in ("GET", "HEAD", "OPTIONS") and not same_origin_check(request):
            raise HTTPException(status_code=403, detail="Cross-site request refused")
        return user

    async def require_confirmed(user: Dict[str, Any] = Depends(require_user)) -> Dict[str, Any]:
        if not user["email_verified"]:
            raise HTTPException(status_code=403, detail=UNCONFIRMED)
        return user

    def call(fn, *args, **kwargs):
        async def run():
            try:
                return await asyncio.to_thread(fn, *args, **kwargs)
            except accounts.AccountError as exc:
                raise HTTPException(status_code=exc.status, detail=exc.message) from None
        return run()

    def posting_allowed(user: Dict[str, Any]) -> None:
        if not get_rate_limiter().allow("board", str(user["id"]), limit=30, window_seconds=3600):
            raise HTTPException(status_code=429, detail="You are posting too fast. Try again later.")

    # ------------------------------------------------- Armory and Play

    @router.get("/api/account/characters/{char_name}/armory")
    async def character_armory(char_name: str, request: Request,
                               x_admin_token: str = Header(default="")) -> Dict[str, Any]:
        user = await current_user(request)
        owned = await asyncio.to_thread(get_store().owned_character, user["id"], char_name) if user else None
        if owned is not None and owned["stale"]:
            raise HTTPException(status_code=409, detail=STALE_LINK)
        name = owned["name"] if owned else None
        if name is None:
            if not await request_is_staff(request, x_admin_token):
                if user is None:
                    raise HTTPException(status_code=401, detail="Sign in required")
                raise HTTPException(status_code=403, detail="That character is not linked to your account.")
            path = await asyncio.to_thread(resolve_player_path, char_name)
            if path is None:
                raise HTTPException(status_code=404, detail="Character not found")
            name = path.name
        path = await asyncio.to_thread(resolve_player_path, name)
        data = await asyncio.to_thread(parse_player_file, name)
        if path is None or data is None:
            raise HTTPException(status_code=404, detail="Character not found")
        level = max(1, min(70, int(data.get("level", 1) or 1)))
        try:
            gear = await best_gear(class_name=str(data.get("class_name", "warrior")),
                                   race_name=str(data.get("race", "human")), level=level, limit=3)
        except Exception:
            gear = None
        try:
            guide = await asyncio.to_thread(leveling, level)
        except Exception:
            guide = None
        return await asyncio.to_thread(armory.build_armory, char_data=data, player_file=path,
                                       parser=get_parser(), area_path=get_area_path(),
                                       best_gear=gear, leveling=guide)

    @router.post("/api/account/characters/{char_name}/play-ticket")
    async def issue_play_ticket(char_name: str, user: Dict[str, Any] = Depends(require_user)) -> Dict[str, Any]:
        owned = await asyncio.to_thread(get_store().owned_character, user["id"], char_name)
        if owned is None:
            raise HTTPException(status_code=403, detail="Link this character before playing it from here.")
        if owned["stale"]:
            raise HTTPException(status_code=409, detail=STALE_LINK)
        if not get_rate_limiter().allow("play_ticket", str(user["id"]), limit=30, window_seconds=600):
            raise HTTPException(status_code=429, detail="Too many launches. Wait a minute.")
        ticket = get_play_tickets().issue(user["id"], owned["name"])
        return {"ticket": ticket, "character": owned["name"], "expires_in": PLAY_TICKET_TTL_SECONDS,
                "client_url": f"/client?ticket={ticket}"}

    # ------------------------------------------------------------ board

    @router.get("/api/board/posts")
    async def board_list_posts(request: Request, sort: str = Query(default="hot", max_length=16),
                               flair: str = Query(default="all", max_length=24),
                               q: str = Query(default="", max_length=100),
                               limit: int = Query(default=50, ge=1, le=100)) -> Dict[str, Any]:
        viewer = await current_user(request)
        posts = await asyncio.to_thread(pstore().list_posts, sort=sort, flair=flair, query=q,
                                        viewer_user_id=viewer["id"] if viewer else None, limit=limit)
        return {"posts": posts, "total": len(posts)}

    @router.post("/api/board/posts")
    async def board_create_post(body: CreatePostRequest,
                                user: Dict[str, Any] = Depends(require_confirmed)) -> Dict[str, Any]:
        posting_allowed(user)
        post = await call(pstore().create_post, user["id"], flair=body.flair, title=body.title,
                          body=body.body, char_badge=body.char_badge)
        return {"post": post}

    @router.get("/api/board/posts/{post_id}")
    async def board_get_post(post_id: int, request: Request) -> Dict[str, Any]:
        viewer = await current_user(request)
        return {"post": await call(pstore().get_post, post_id, viewer_user_id=viewer["id"] if viewer else None)}

    @router.delete("/api/board/posts/{post_id}")
    async def board_delete_post(post_id: int, request: Request,
                                x_admin_token: str = Header(default="")) -> Dict[str, Any]:
        staff = await request_is_staff(request, x_admin_token)
        user = await current_user(request)
        if not staff:
            if user is None:
                raise HTTPException(status_code=401, detail="Sign in required")
            if not same_origin_check(request):
                raise HTTPException(status_code=403, detail="Cross-site request refused")
        await call(pstore().delete_post, post_id, user["id"] if user else None, is_admin=staff)
        return {"deleted": True, "id": post_id}

    @router.post("/api/board/posts/{post_id}/vote")
    async def board_vote_post(post_id: int, body: VoteRequest,
                              user: Dict[str, Any] = Depends(require_confirmed)) -> Dict[str, Any]:
        return await call(pstore().vote, user["id"], "post", post_id, body.value)

    @router.post("/api/board/posts/{post_id}/comments")
    async def board_create_comment(post_id: int, body: CreateCommentRequest,
                                   user: Dict[str, Any] = Depends(require_confirmed)) -> Dict[str, Any]:
        posting_allowed(user)
        post = await call(pstore().create_comment, post_id, user["id"], body=body.body,
                          char_badge=body.char_badge, parent_id=body.parent_id)
        return {"post": post}

    @router.post("/api/board/comments/{comment_id}/vote")
    async def board_vote_comment(comment_id: int, body: VoteRequest,
                                 user: Dict[str, Any] = Depends(require_confirmed)) -> Dict[str, Any]:
        return await call(pstore().vote, user["id"], "comment", comment_id, body.value)

    @router.patch("/api/admin/board/posts/{post_id}")
    async def admin_patch_post(post_id: int, body: AdminPostPatchRequest,
                               _: None = Depends(verify_admin)) -> Dict[str, Any]:
        return {"post": await call(pstore().admin_update_post, post_id, pinned=body.pinned,
                                   locked=body.locked, deleted=body.deleted)}

    # ---------------------------------------------------------- tickets

    @router.get("/api/tickets")
    async def list_my_tickets(user: Dict[str, Any] = Depends(require_user)) -> Dict[str, Any]:
        tickets = await asyncio.to_thread(pstore().list_user_tickets, user["id"])
        return {"tickets": tickets, "total": len(tickets)}

    @router.post("/api/tickets")
    async def create_ticket(body: CreateTicketRequest,
                            user: Dict[str, Any] = Depends(require_confirmed)) -> Dict[str, Any]:
        if not get_rate_limiter().allow("ticket", str(user["id"]), limit=10, window_seconds=86400):
            raise HTTPException(status_code=429, detail="Too many tickets today.")
        return {"ticket": await call(pstore().create_ticket, user["id"], category=body.category,
                                     char_context=body.char_context, title=body.title, body=body.body)}

    @router.post("/api/tickets/{ticket_id}/attachments")
    async def upload_ticket_attachment(ticket_id: int, request: Request,
                                       user: Dict[str, Any] = Depends(require_confirmed)) -> Dict[str, Any]:
        if not get_rate_limiter().allow("upload", str(user["id"]), limit=20, window_seconds=86400):
            raise HTTPException(status_code=429, detail="Too many uploads today.")
        raw = await accounts_api.read_image_body(request, accounts.MAX_ATTACHMENT_BYTES)
        return {"ticket": await call(pstore().add_ticket_attachment, ticket_id, user["id"], raw)}

    @router.get("/api/admin/tickets")
    async def admin_list_tickets(status: str = Query(default="", max_length=24),
                                 _: None = Depends(verify_admin)) -> Dict[str, Any]:
        tickets = await asyncio.to_thread(pstore().list_all_tickets, status)
        return {"tickets": tickets, "total": len(tickets)}

    @router.patch("/api/admin/tickets/{ticket_id}")
    async def admin_update_ticket(ticket_id: int, body: AdminTicketPatchRequest, request: Request,
                                  _: None = Depends(verify_admin)) -> Dict[str, Any]:
        acting = await current_user(request)
        ticket, notify = await call(pstore().admin_update_ticket, ticket_id, status=body.status,
                                    staff_reply=body.staff_reply,
                                    replied_by=acting["username"] if acting else "Staff")
        sent = False
        if notify["notify_tickets"] and notify["email"]:
            try:
                sent = await asyncio.to_thread(mailer.send_ticket_update_email, notify["email"], notify["username"],
                                               ticket["code"], ticket["title"], ticket["status"],
                                               ticket["staff_reply"])
            except Exception:
                sent = False
        return {"ticket": ticket, "email_sent": sent}

    return router
