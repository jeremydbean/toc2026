"""The message board (posts, nested comments, votes) and support tickets
(with screenshots), in the accounts database (accounts.py)."""
from __future__ import annotations

import secrets
import time
from typing import Any, Dict, List, Optional, Tuple

try:
    from webadmin import accounts
except ImportError:  # pragma: no cover
    import accounts  # type: ignore

AccountError = accounts.AccountError
MAX_TICKET_ATTACHMENTS = 3
POST_COLUMNS = (
    "p.*, u.username AS author_username, u.avatar_file AS author_avatar, u.is_admin AS author_is_admin, "
    "COALESCE((SELECT SUM(v.value) FROM board_votes v WHERE v.target_type = 'post' AND v.target_id = p.id), 0) AS score"
)
TICKET_SELECT = ("SELECT t.*, u.username AS author_username, u.email AS author_email, "
                 "u.notify_tickets AS author_notify FROM support_tickets t JOIN users u ON u.id = t.user_id")


def _avatar(filename: Optional[str]) -> Optional[str]:
    return f"/api/uploads/avatars/{filename}" if filename else None


class PortalStore:
    def __init__(self, account_store: accounts.AccountStore) -> None:
        self._accounts = account_store

    def _conn(self):
        return self._accounts.connection()

    # ------------------------------------------------------------- board

    def _post_dict(self, r, my_vote: int = 0, comment_count: int = 0) -> Dict[str, Any]:
        return {
            "id": r["id"], "flair": r["flair"], "title": r["title"], "body": r["body"],
            "char_badge": r["char_badge"] or "", "author": r["author_username"],
            "author_is_admin": bool(r["author_is_admin"]), "author_avatar_url": _avatar(r["author_avatar"]),
            "score": int(r["score"]), "my_vote": my_vote, "comment_count": comment_count,
            "pinned": bool(r["pinned"]), "locked": bool(r["locked"]), "created_at": r["created_at"],
        }

    def list_posts(self, *, sort: str = "hot", flair: str = "all", query: str = "",
                   viewer_user_id: Optional[int] = None, limit: int = 50) -> List[Dict[str, Any]]:
        limit = max(1, min(limit, 100))
        where, params = ["p.deleted = 0"], []
        if flair and flair.lower() != "all":
            where.append("p.flair = ?")
            params.append(flair.strip())
        q = query.strip().lower()
        with self._conn() as conn:
            rows = conn.execute(
                f"SELECT {POST_COLUMNS}, COALESCE((SELECT COUNT(*) FROM board_comments c "
                f"WHERE c.post_id = p.id AND c.deleted = 0), 0) AS comment_count "
                f"FROM board_posts p JOIN users u ON u.id = p.user_id WHERE {' AND '.join(where)} "
                f"ORDER BY p.created_at DESC LIMIT 1000",
                params,
            ).fetchall()
            mine: Dict[int, int] = {}
            if viewer_user_id is not None and rows:
                marks = ",".join("?" for _ in rows)
                for vr in conn.execute(
                    f"SELECT target_id, value FROM board_votes WHERE user_id = ? AND target_type = 'post' "
                    f"AND target_id IN ({marks})", [viewer_user_id, *[r["id"] for r in rows]],
                ).fetchall():
                    mine[vr["target_id"]] = vr["value"]
        now = time.time()
        items = []
        for r in rows:
            if q and q not in r["title"].lower() and q not in r["body"].lower() \
                    and q not in r["author_username"].lower():
                continue
            post = self._post_dict(r, mine.get(r["id"], 0), int(r["comment_count"]))
            age_hours = max(1.0, (now - r["created_at"]) / 3600.0)
            post["_hot"] = (post["score"] + 1 + 0.5 * post["comment_count"]) / (age_hours ** 1.15)
            items.append(post)
        key = sort.lower().strip()
        if key == "new":
            items.sort(key=lambda p: (p["pinned"], p["created_at"]), reverse=True)
        elif key == "top":
            items.sort(key=lambda p: (p["pinned"], p["score"], p["created_at"]), reverse=True)
        else:
            items.sort(key=lambda p: (p["pinned"], p["_hot"], p["created_at"]), reverse=True)
        for it in items:
            it.pop("_hot", None)
        return items[:limit]

    def get_post(self, post_id: int, *, viewer_user_id: Optional[int] = None) -> Dict[str, Any]:
        with self._conn() as conn:
            row = conn.execute(
                f"SELECT {POST_COLUMNS} FROM board_posts p JOIN users u ON u.id = p.user_id "
                "WHERE p.id = ? AND p.deleted = 0", (post_id,),
            ).fetchone()
            if row is None:
                raise AccountError("Post not found.", 404)
            c_rows = conn.execute(
                "SELECT c.*, u.username AS author_username, u.avatar_file AS author_avatar, "
                "u.is_admin AS author_is_admin, COALESCE((SELECT SUM(v.value) FROM board_votes v "
                "WHERE v.target_type = 'comment' AND v.target_id = c.id), 0) AS score "
                "FROM board_comments c JOIN users u ON u.id = c.user_id "
                "WHERE c.post_id = ? AND c.deleted = 0 ORDER BY c.created_at ASC, c.id ASC", (post_id,),
            ).fetchall()
            post_vote, c_votes = 0, {}
            if viewer_user_id is not None:
                vr = conn.execute(
                    "SELECT value FROM board_votes WHERE user_id = ? AND target_type = 'post' AND target_id = ?",
                    (viewer_user_id, post_id),
                ).fetchone()
                post_vote = int(vr["value"]) if vr else 0
                if c_rows:
                    marks = ",".join("?" for _ in c_rows)
                    for v in conn.execute(
                        f"SELECT target_id, value FROM board_votes WHERE user_id = ? AND target_type = 'comment' "
                        f"AND target_id IN ({marks})", [viewer_user_id, *[c["id"] for c in c_rows]],
                    ).fetchall():
                        c_votes[v["target_id"]] = int(v["value"])
        nodes: Dict[int, Dict[str, Any]] = {}
        roots: List[Dict[str, Any]] = []
        for c in c_rows:
            nodes[c["id"]] = {
                "id": c["id"], "post_id": c["post_id"], "parent_id": c["parent_id"],
                "author": c["author_username"], "author_is_admin": bool(c["author_is_admin"]),
                "author_avatar_url": _avatar(c["author_avatar"]), "char_badge": c["char_badge"] or "",
                "body": c["body"], "score": int(c["score"]), "my_vote": c_votes.get(c["id"], 0),
                "created_at": c["created_at"], "replies": [],
            }
        for c in c_rows:
            parent = c["parent_id"]
            (nodes[parent]["replies"] if parent in nodes else roots).append(nodes[c["id"]])
        post = self._post_dict(row, post_vote, len(c_rows))
        post["comments"] = roots
        return post

    def _badge(self, conn, user_id: int, badge: str) -> str:
        """A character badge only for a character this account has linked."""
        name = badge.strip()
        if not name:
            return ""
        row = conn.execute(
            "SELECT char_name FROM linked_characters WHERE user_id = ? AND char_name = ? COLLATE NOCASE",
            (user_id, name),
        ).fetchone()
        return row["char_name"] if row else ""

    def create_post(self, user_id: int, *, flair: str, title: str, body: str, char_badge: str = "") -> Dict[str, Any]:
        if flair.strip() not in accounts.VALID_FLAIRS:
            raise AccountError("Flair must be LFG, Trade, Guides or News.", 400)
        title, body = title.strip(), body.strip()
        if not 3 <= len(title) <= 160:
            raise AccountError("Title must be 3 to 160 characters.", 400)
        if not 3 <= len(body) <= 10000:
            raise AccountError("Post must be 3 to 10,000 characters.", 400)
        now = int(time.time())
        with self._conn() as conn:
            if flair.strip() == "News" and not conn.execute(
                    "SELECT is_admin FROM users WHERE id = ?", (user_id,)).fetchone()["is_admin"]:
                raise AccountError("Only staff post News.", 403)
            cur = conn.execute(
                "INSERT INTO board_posts (user_id, flair, title, body, char_badge, created_at, updated_at) "
                "VALUES (?, ?, ?, ?, ?, ?, ?)",
                (user_id, flair.strip(), title, body, self._badge(conn, user_id, char_badge), now, now),
            )
            post_id = int(cur.lastrowid)
            conn.execute("INSERT INTO board_votes (user_id, target_type, target_id, value) VALUES (?, 'post', ?, 1)",
                         (user_id, post_id))
        return self.get_post(post_id, viewer_user_id=user_id)

    def create_comment(self, post_id: int, user_id: int, *, body: str, char_badge: str = "",
                       parent_id: Optional[int] = None) -> Dict[str, Any]:
        body = body.strip()
        if not 1 <= len(body) <= 4000:
            raise AccountError("Comment must be 1 to 4,000 characters.", 400)
        with self._conn() as conn:
            post = conn.execute("SELECT locked, deleted FROM board_posts WHERE id = ?", (post_id,)).fetchone()
            if post is None or post["deleted"]:
                raise AccountError("Post not found.", 404)
            if post["locked"]:
                raise AccountError("This thread is locked.", 403)
            if parent_id is not None and conn.execute(
                    "SELECT 1 FROM board_comments WHERE id = ? AND post_id = ? AND deleted = 0",
                    (parent_id, post_id)).fetchone() is None:
                raise AccountError("Parent comment not found.", 404)
            cur = conn.execute(
                "INSERT INTO board_comments (post_id, parent_id, user_id, char_badge, body, created_at) "
                "VALUES (?, ?, ?, ?, ?, ?)",
                (post_id, parent_id, user_id, self._badge(conn, user_id, char_badge), body, int(time.time())),
            )
            conn.execute("INSERT INTO board_votes (user_id, target_type, target_id, value) VALUES (?, 'comment', ?, 1)",
                         (user_id, int(cur.lastrowid)))
        return self.get_post(post_id, viewer_user_id=user_id)

    def vote(self, user_id: int, target_type: str, target_id: int, value: int) -> Dict[str, Any]:
        if target_type not in ("post", "comment"):
            raise AccountError("Invalid vote target.", 400)
        if value not in (-1, 0, 1):
            raise AccountError("Vote must be -1, 0 or 1.", 400)
        table = "board_posts" if target_type == "post" else "board_comments"
        with self._conn() as conn:
            if conn.execute(f"SELECT 1 FROM {table} WHERE id = ? AND deleted = 0", (target_id,)).fetchone() is None:
                raise AccountError(f"{target_type.title()} not found.", 404)
            if value == 0:
                conn.execute("DELETE FROM board_votes WHERE user_id = ? AND target_type = ? AND target_id = ?",
                             (user_id, target_type, target_id))
            else:
                conn.execute(
                    "INSERT INTO board_votes (user_id, target_type, target_id, value) VALUES (?, ?, ?, ?) "
                    "ON CONFLICT(user_id, target_type, target_id) DO UPDATE SET value = excluded.value",
                    (user_id, target_type, target_id, value),
                )
            score = conn.execute("SELECT COALESCE(SUM(value), 0) AS s FROM board_votes "
                                 "WHERE target_type = ? AND target_id = ?", (target_type, target_id)).fetchone()["s"]
        return {"target_type": target_type, "target_id": target_id, "score": int(score), "my_vote": value}

    def delete_post(self, post_id: int, acting_user_id: Optional[int], *, is_admin: bool = False) -> None:
        with self._conn() as conn:
            row = conn.execute("SELECT user_id, deleted FROM board_posts WHERE id = ?", (post_id,)).fetchone()
            if row is None or row["deleted"]:
                raise AccountError("Post not found.", 404)
            if not is_admin and row["user_id"] != acting_user_id:
                raise AccountError("You can only delete your own posts.", 403)
            conn.execute("UPDATE board_posts SET deleted = 1, updated_at = ? WHERE id = ?", (int(time.time()), post_id))

    def admin_update_post(self, post_id: int, *, pinned: Optional[bool] = None, locked: Optional[bool] = None,
                          deleted: Optional[bool] = None) -> Dict[str, Any]:
        updates, params = [], []
        for column, value in (("pinned", pinned), ("locked", locked), ("deleted", deleted)):
            if value is not None:
                updates.append(f"{column} = ?")
                params.append(int(bool(value)))
        with self._conn() as conn:
            if conn.execute("SELECT 1 FROM board_posts WHERE id = ?", (post_id,)).fetchone() is None:
                raise AccountError("Post not found.", 404)
            if updates:
                updates.append("updated_at = ?")
                params.extend([int(time.time()), post_id])
                conn.execute(f"UPDATE board_posts SET {', '.join(updates)} WHERE id = ?", params)
        if deleted:
            return {"id": post_id, "deleted": True}
        return self.get_post(post_id)

    # ------------------------------------------------------------ tickets

    def _ticket(self, conn, row) -> Dict[str, Any]:
        atts = [{"id": a["id"], "url": f"/api/uploads/tickets/{a['filename']}",
                 "content_type": a["content_type"], "size_bytes": a["size_bytes"]}
                for a in conn.execute("SELECT * FROM ticket_attachments WHERE ticket_id = ? ORDER BY id",
                                      (row["id"],)).fetchall()]
        return {
            "id": row["id"], "code": f"TK-{100 + row['id']}", "user_id": row["user_id"],
            "author": row["author_username"], "category": row["category"],
            "char_context": row["char_context"] or "", "title": row["title"], "body": row["body"],
            "status": row["status"], "staff_reply": row["staff_reply"] or "",
            "replied_by": row["replied_by"] or "", "attachments": atts,
            "created_at": row["created_at"], "updated_at": row["updated_at"],
        }

    def create_ticket(self, user_id: int, *, category: str, char_context: str, title: str, body: str) -> Dict[str, Any]:
        if category.strip() not in accounts.VALID_TICKET_CATEGORIES:
            raise AccountError("Invalid ticket category.", 400)
        title, body = title.strip(), body.strip()
        if not 3 <= len(title) <= 160:
            raise AccountError("Summary must be 3 to 160 characters.", 400)
        if not 5 <= len(body) <= 8000:
            raise AccountError("Details must be 5 to 8,000 characters.", 400)
        now = int(time.time())
        with self._conn() as conn:
            cur = conn.execute(
                "INSERT INTO support_tickets (user_id, category, char_context, title, body, created_at, updated_at) "
                "VALUES (?, ?, ?, ?, ?, ?, ?)",
                (user_id, category.strip(), char_context.strip()[:100], title, body, now, now),
            )
            return self._ticket(conn, conn.execute(TICKET_SELECT + " WHERE t.id = ?", (cur.lastrowid,)).fetchone())

    def add_ticket_attachment(self, ticket_id: int, user_id: int, data: bytes, *, is_admin: bool = False) -> Dict[str, Any]:
        if len(data) > accounts.MAX_ATTACHMENT_BYTES:
            raise AccountError("Screenshots must be 5 MB or smaller.", 413)
        detected = accounts.detect_image_type(data)
        if detected is None:
            raise AccountError("Screenshots must be PNG, JPEG or WebP images.", 400)
        ext, content_type = detected
        with self._conn() as conn:
            tk = conn.execute("SELECT user_id FROM support_tickets WHERE id = ?", (ticket_id,)).fetchone()
            if tk is None or (not is_admin and tk["user_id"] != user_id):
                raise AccountError("Ticket not found.", 404)
            count = conn.execute("SELECT COUNT(*) AS n FROM ticket_attachments WHERE ticket_id = ?",
                                 (ticket_id,)).fetchone()["n"]
            if count >= MAX_TICKET_ATTACHMENTS:
                raise AccountError(f"A ticket holds at most {MAX_TICKET_ATTACHMENTS} screenshots.", 400)
            filename = f"tk{ticket_id}_{secrets.token_hex(12)}{ext}"
            (self._accounts.uploads_dir / "tickets" / filename).write_bytes(data)
            conn.execute(
                "INSERT INTO ticket_attachments (ticket_id, filename, content_type, size_bytes, created_at) "
                "VALUES (?, ?, ?, ?, ?)", (ticket_id, filename, content_type, len(data), int(time.time())),
            )
            return self._ticket(conn, conn.execute(TICKET_SELECT + " WHERE t.id = ?", (ticket_id,)).fetchone())

    def list_user_tickets(self, user_id: int) -> List[Dict[str, Any]]:
        with self._conn() as conn:
            rows = conn.execute(TICKET_SELECT + " WHERE t.user_id = ? ORDER BY t.created_at DESC", (user_id,)).fetchall()
            return [self._ticket(conn, r) for r in rows]

    def list_all_tickets(self, status: str = "") -> List[Dict[str, Any]]:
        with self._conn() as conn:
            if status.strip():
                rows = conn.execute(TICKET_SELECT + " WHERE t.status = ? ORDER BY t.created_at DESC",
                                    (status.strip(),)).fetchall()
            else:
                rows = conn.execute(TICKET_SELECT + " ORDER BY CASE t.status WHEN 'Open' THEN 0 "
                                    "WHEN 'In Progress' THEN 1 ELSE 2 END, t.created_at DESC").fetchall()
            return [self._ticket(conn, r) for r in rows]

    def admin_update_ticket(self, ticket_id: int, *, status: Optional[str] = None,
                            staff_reply: Optional[str] = None, replied_by: str = "Staff"
                            ) -> Tuple[Dict[str, Any], Dict[str, Any]]:
        """Change status/reply; returns (ticket, who to tell)."""
        updates, params = [], []
        if status is not None:
            if status.strip() not in accounts.VALID_TICKET_STATUSES:
                raise AccountError("Status must be Open, In Progress or Resolved.", 400)
            updates.append("status = ?")
            params.append(status.strip())
        if staff_reply is not None:
            updates += ["staff_reply = ?", "replied_by = ?"]
            params += [staff_reply.strip()[:4000], replied_by.strip()[:40]]
        with self._conn() as conn:
            if conn.execute("SELECT 1 FROM support_tickets WHERE id = ?", (ticket_id,)).fetchone() is None:
                raise AccountError("Ticket not found.", 404)
            if updates:
                updates.append("updated_at = ?")
                params.extend([int(time.time()), ticket_id])
                conn.execute(f"UPDATE support_tickets SET {', '.join(updates)} WHERE id = ?", params)
            row = conn.execute(TICKET_SELECT + " WHERE t.id = ?", (ticket_id,)).fetchone()
            return self._ticket(conn, row), {"email": row["author_email"], "username": row["author_username"],
                                             "notify_tickets": bool(row["author_notify"])}
