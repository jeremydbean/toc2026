"""Emails to players: confirm an account, reset a password, ticket replies.

Sent through the same SMTP server and encrypted credential the new-player
notices already use (webadmin/newplayer_notify.py; toc-web.service has
ImportCredential=toc-smtp-password). TOC_SMTP_* overrides TOC_NOTIFY_SMTP_*:

  TOC_SMTP_HOST / TOC_NOTIFY_SMTP_HOST
  TOC_SMTP_PORT / TOC_NOTIFY_SMTP_PORT          (587 starttls, 465 ssl)
  TOC_SMTP_SECURITY / TOC_NOTIFY_SMTP_SECURITY  (starttls, ssl, none)
  TOC_SMTP_USER / TOC_NOTIFY_SMTP_USER
  TOC_SMTP_PASSWORD / TOC_NOTIFY_SMTP_PASSWORD  (or the credential)
  TOC_SMTP_FROM / TOC_NOTIFY_EMAIL_FROM
  TOC_PUBLIC_URL                                (default https://timesofchaos.com)

Unlike the notices, these need no TOC_NOTIFY_EMAIL_TO: they go to the player.
"""
from __future__ import annotations

import html as _html
import os
import smtplib
import ssl
from email.message import EmailMessage
from typing import Callable, Optional

try:
    from webadmin import newplayer_notify
except ImportError:  # pragma: no cover - run from inside webadmin/
    import newplayer_notify  # type: ignore

TIMEOUT = 20
DEFAULT_PUBLIC_URL = "https://timesofchaos.com"

# Tests install a sender here: callable(to, subject, text, html).
_CUSTOM_SENDER: Optional[Callable[[str, str, str, Optional[str]], None]] = None


def set_mail_sender(sender: Optional[Callable[[str, str, str, Optional[str]], None]]) -> None:
    global _CUSTOM_SENDER
    _CUSTOM_SENDER = sender


def _env_pair(primary: str, fallback: str, default: str = "") -> str:
    for name in (primary, fallback):
        value = (os.environ.get(name) or "").strip()
        if value:
            return value
    return default


def smtp_config() -> Optional[dict]:
    host = _env_pair("TOC_SMTP_HOST", "TOC_NOTIFY_SMTP_HOST")
    if not host:
        return None
    security = _env_pair("TOC_SMTP_SECURITY", "TOC_NOTIFY_SMTP_SECURITY", "starttls").lower()
    default_port = "465" if security == "ssl" else "587"
    try:
        port = int(_env_pair("TOC_SMTP_PORT", "TOC_NOTIFY_SMTP_PORT", default_port))
    except ValueError:
        port = int(default_port)
    user = _env_pair("TOC_SMTP_USER", "TOC_NOTIFY_SMTP_USER")
    password = os.environ.get("TOC_SMTP_PASSWORD", "") or newplayer_notify._smtp_password()
    sender = _env_pair("TOC_SMTP_FROM", "TOC_NOTIFY_EMAIL_FROM", user)
    if not sender:
        return None
    return {"host": host, "port": port, "security": security, "user": user,
            "password": password, "from": sender}


def smtp_configured() -> bool:
    return _CUSTOM_SENDER is not None or smtp_config() is not None


def public_base_url() -> str:
    """Links in emails always point at the configured site, never at the
    Host header of whoever asked (a forged Host would put an attacker's
    address in front of a reset token)."""
    configured = (os.environ.get("TOC_PUBLIC_URL") or "").strip().rstrip("/")
    return configured or DEFAULT_PUBLIC_URL


def _header(value: str) -> str:
    return value.replace("\r", " ").replace("\n", " ").strip()


def send_mail(to_email: str, subject: str, text_body: str, html_body: Optional[str] = None) -> bool:
    """True once handed to the mail server; False when mail is not set up."""
    to = _header(to_email)
    subject = _header(subject)
    if not to:
        raise ValueError("Recipient email is required")
    if _CUSTOM_SENDER is not None:
        _CUSTOM_SENDER(to, subject, text_body, html_body)
        return True
    cfg = smtp_config()
    if cfg is None:
        return False
    msg = EmailMessage()
    msg["Subject"] = subject
    msg["From"] = _header(cfg["from"])
    msg["To"] = to
    msg.set_content(text_body)
    if html_body:
        msg.add_alternative(html_body, subtype="html")
    context = ssl.create_default_context()
    if cfg["security"] == "ssl":
        server = smtplib.SMTP_SSL(cfg["host"], cfg["port"], timeout=TIMEOUT, context=context)
    else:
        server = smtplib.SMTP(cfg["host"], cfg["port"], timeout=TIMEOUT)
    try:
        if cfg["security"] == "starttls":
            server.starttls(context=context)
        if cfg["user"]:
            server.login(cfg["user"], cfg["password"])
        server.send_message(msg)
    finally:
        try:
            server.quit()
        except Exception:
            pass
    return True


def _html_page(title: str, intro: str, label: str, url: str, footer: str) -> str:
    t = _html.escape(title)
    i = _html.escape(intro).replace("\n", "<br>")
    lab = _html.escape(label)
    u = _html.escape(url, quote=True)
    f = _html.escape(footer)
    return (
        '<!doctype html><html><body style="margin:0;padding:24px;background:#060606;'
        'color:#ddd8d2;font-family:Menlo,Consolas,monospace;font-size:14px;line-height:1.6;">'
        '<div style="max-width:540px;margin:0 auto;border:1px dashed #5b241b;background:#0c0c0d;padding:24px;">'
        '<div style="color:#8f8984;font-size:11px;letter-spacing:0.25em;text-transform:uppercase;">'
        '// TIMES OF CHAOS</div>'
        f'<h2 style="margin:8px 0 14px;color:#ffffff;font-size:18px;text-transform:uppercase;">&gt; {t}</h2>'
        f'<p style="margin:0 0 18px;color:#e9e4de;">{i}</p>'
        f'<p style="margin:0 0 18px;"><a href="{u}" style="display:inline-block;padding:10px 18px;'
        'background:#e8452c;color:#ffffff;text-decoration:none;font-weight:bold;'
        f'text-transform:uppercase;letter-spacing:0.08em;">{lab}</a></p>'
        f'<p style="margin:0 0 12px;color:#8f8984;font-size:12px;word-break:break-all;">Or copy this link:<br>{u}</p>'
        f'<div style="border-top:1px dashed #2d2523;padding-top:12px;color:#6f6a65;font-size:12px;">{f}</div>'
        '</div></body></html>'
    )


def send_verification_email(to_email: str, username: str, verify_url: str) -> bool:
    text = (
        f"Welcome to Times of Chaos, {username}.\n\n"
        "Confirm your email address with the link below (it works for 24 hours):\n"
        f"  {verify_url}\n\n"
        "If you did not make this account, ignore this email.\n"
    )
    page = _html_page(f"Confirm your account, {username}",
                      "Click below to confirm your email address. The link works for 24 hours.",
                      "Confirm account", verify_url,
                      "If you did not make a Times of Chaos account, ignore this email.")
    return send_mail(to_email, "Times of Chaos - confirm your account", text, page)


def send_password_reset_email(to_email: str, username: str, reset_url: str, *, by_admin: bool = False) -> bool:
    intro = (f"An administrator started a password reset for your Times of Chaos account ({username})."
             if by_admin else
             f"Someone asked to reset the password of your Times of Chaos account ({username}).")
    text = (
        f"{intro}\n\n"
        "Use this link once to choose a new password (it works for 30 minutes):\n"
        f"  {reset_url}\n\n"
        "After a reset, type each linked character's in-game password once more before\n"
        "playing it from the website.\n\n"
        "If you did not ask for this, ignore this email: your password is unchanged.\n"
    )
    page = _html_page("Reset your password", f"{intro}\n\nThe link works once, for 30 minutes.",
                      "Reset password", reset_url,
                      "If you did not ask for a reset, ignore this email.")
    return send_mail(to_email, "Times of Chaos - reset your password", text, page)


def send_ticket_update_email(to_email: str, username: str, ticket_code: str, title: str,
                             status: str, staff_reply: str) -> bool:
    text = (
        f"Hi {username},\n\n"
        f"Your ticket {ticket_code} ({title}) is now: {status}\n\n"
        + (f"Staff reply:\n{staff_reply}\n\n" if staff_reply else "")
        + f"See your tickets at {public_base_url()}/#help\n"
    )
    return send_mail(to_email, f"Times of Chaos - ticket {ticket_code} {status.lower()}", text, None)


def send_character_password_changed_email(to_email: str, username: str, char_name: str) -> bool:
    url = f"{public_base_url()}/#characters"
    text = (
        f"Hi {username},\n\n"
        f"The in-game password for your linked character {char_name} was changed from the Times of Chaos website.\n\n"
        f"Your website link for {char_name} remains active. Review your characters at:\n"
        f"  {url}\n\n"
        "If you did not make this change, reset your website account password immediately and contact staff.\n"
    )
    page = _html_page(
        f"Game password changed for {char_name}",
        f"The in-game password for your linked character {char_name} was changed from your website account ({username}).",
        "View My Characters",
        url,
        "If you did not make this change, reset your website password immediately and contact staff.",
    )
    return send_mail(to_email, f"Times of Chaos - password changed for {char_name}", text, page)
