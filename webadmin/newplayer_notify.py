"""Tell the owner when a new player finishes playing, with what they did.

The owner, 2026-12-04: "i want to know when new players finish playing and
a summary of their play".

The game never touches the network. At the end of a new player's sitting
(quit, a lost link, or a shutdown) it writes one small file to area/notify/
(src/playlog.c, newplayer_notice): "key: value" lines under a
"TOC-NEWPLAYER 1" header. This module, polled by the dashboard
(server.py's lifespan), turns each file into a short message, sends it, and
removes the file once it has gone.

It is dormant until /etc/toc/web.env (the dashboard's EnvironmentFile) names
somewhere to send. Either or both:

  Email, over SMTP submission. Oracle Cloud blocks outbound port 25, so use
  587 (STARTTLS, the default) or 465 (TLS from the start):
    TOC_NOTIFY_SMTP_HOST=smtp.gmail.com
    TOC_NOTIFY_SMTP_PORT=587
    TOC_NOTIFY_SMTP_SECURITY=starttls        # or ssl, or none
    TOC_NOTIFY_SMTP_USER=you@example.com
    TOC_NOTIFY_SMTP_PASSWORD=app-password    # or the encrypted credential below
    TOC_NOTIFY_EMAIL_FROM=you@example.com    # default: the user
    TOC_NOTIFY_EMAIL_TO=you@example.com      # comma-separated for several

  The password is better kept out of web.env: stored encrypted with
  systemd-creds, systemd decrypts it for toc-web alone (ImportCredential= in
  deploy/windows-vm/toc-web.service), and it is read from there when
  TOC_NOTIFY_SMTP_PASSWORD is not set. Type it once, at a hidden prompt:
    sudo mkdir -p /etc/credstore.encrypted
    sudo systemd-ask-password -n "SMTP password:" | sudo systemd-creds encrypt \\
        --name=toc-smtp-password - /etc/credstore.encrypted/toc-smtp-password

  A webhook, over HTTPS:
    TOC_NOTIFY_WEBHOOK_URL=https://discord.com/api/webhooks/...
    TOC_NOTIFY_WEBHOOK_KIND=discord          # discord, slack, ntfy or json

Unconfigured, the files wait (the game keeps at most 200) and are sent once
something is set. A send that fails is tried again later, backing off to an
hour; after MAX_ATTEMPTS a file is moved to notify/failed/ and left.

Try it from the host without waiting for a player:

  sudo -u toc /srv/toc/venv/bin/python -m webadmin.newplayer_notify \\
      --env-file /etc/toc/web.env --test

With the password as an encrypted credential, run the test the way the
service runs, so systemd hands it the credential:

  sudo systemd-run --pipe --wait --quiet -p User=toc \\
      -p WorkingDirectory=/srv/toc/current -p EnvironmentFile=/etc/toc/web.env \\
      -p ImportCredential=toc-smtp-password \\
      /srv/toc/venv/bin/python -m webadmin.newplayer_notify --test

Nothing here raises into the dashboard: every failure is logged and kept.
"""
from __future__ import annotations

import argparse
import inspect
import json
import os
import smtplib
import ssl
import sys
import time
import urllib.request
from email.message import EmailMessage
from pathlib import Path
from typing import Dict, FrozenSet, Iterable, List, Optional, Tuple

HEADER = "TOC-NEWPLAYER 1"
POLL_SECONDS = 30
MAX_ATTEMPTS = 12
BACKOFF_MAX = 3600
TIMEOUT = 20

# The ways a notice goes out; a problem send() reports starts with one.
CHANNELS = ("email", "webhook")

# file name -> (attempts so far, earliest next try, channels it already
# went out on): a retry tries only the rest, so one way failing never
# sends the other twice (review, Dec 5, 2026).
_RETRY: Dict[str, Tuple[int, float, FrozenSet[str]]] = {}


# The systemd credential holding the SMTP password (see above).
PASSWORD_CREDENTIAL = "toc-smtp-password"


def _env(name: str, default: str = "") -> str:
    return (os.environ.get(name) or default).strip()


def configured() -> bool:
    return bool(_smtp_config() or _env("TOC_NOTIFY_WEBHOOK_URL"))


def _smtp_password() -> str:
    """TOC_NOTIFY_SMTP_PASSWORD if it is set; otherwise the encrypted
    credential systemd decrypted for this service ($CREDENTIALS_DIRECTORY,
    ImportCredential=toc-smtp-password), or nothing."""
    password = os.environ.get("TOC_NOTIFY_SMTP_PASSWORD", "")
    creds = os.environ.get("CREDENTIALS_DIRECTORY", "")
    if password or not creds:
        return password
    try:
        return (Path(creds) / PASSWORD_CREDENTIAL).read_text(encoding="utf-8").rstrip("\r\n")
    except OSError:
        return ""


def _smtp_config() -> Optional[dict]:
    host = _env("TOC_NOTIFY_SMTP_HOST")
    to = [a.strip() for a in _env("TOC_NOTIFY_EMAIL_TO").split(",") if a.strip()]
    if not host or not to:
        return None
    security = _env("TOC_NOTIFY_SMTP_SECURITY", "starttls").lower()
    default_port = "465" if security == "ssl" else "587"
    try:
        port = int(_env("TOC_NOTIFY_SMTP_PORT", default_port))
    except ValueError:
        port = int(default_port)
    user = _env("TOC_NOTIFY_SMTP_USER")
    return {
        "host": host, "port": port, "security": security, "user": user,
        "password": _smtp_password(),
        "from": _env("TOC_NOTIFY_EMAIL_FROM", user) or "toc@localhost",
        "to": to,
    }


# ----------------------------------------------------------------- reading

def parse(text: str) -> Optional[Dict[str, str]]:
    """A notice's fields, or None for a file that is not one."""
    lines = text.splitlines()
    if not lines or lines[0].strip() != HEADER:
        return None
    out: Dict[str, str] = {}
    for line in lines[1:]:
        key, sep, value = line.partition(":")
        if sep:
            out[key.strip()] = value.strip()
    return out if out.get("name") else None


def _int(fields: Dict[str, str], key: str) -> int:
    try:
        return int(fields.get(key, "0").lstrip("+"))
    except ValueError:
        return 0


def duration(secs: int) -> str:
    secs = max(0, secs)
    if secs < 60:
        return "%ds" % secs
    minutes = secs // 60
    if minutes < 60:
        return "%dm" % minutes
    return "%dh %02dm" % (minutes // 60, minutes % 60)


def _areas(raw: str) -> str:
    """'school 1500, midgaard 300' -> 'school 25m, midgaard 5m'."""
    if not raw or raw == "none":
        return "none"
    parts = []
    for item in raw.split(","):
        bits = item.strip().rsplit(" ", 1)
        if len(bits) == 2:
            try:
                parts.append("%s %s" % (bits[0], duration(int(bits[1].lstrip("+")))))
                continue
            except ValueError:
                pass
        parts.append(item.strip())
    return ", ".join(parts)


def _unknown(raw: str) -> str:
    """'lok +3, inv +1' -> 'lok x3, inv'."""
    if not raw or raw == "none":
        return "none"
    parts = []
    for item in raw.split(","):
        bits = item.strip().rsplit(" ", 1)
        if len(bits) == 2 and bits[1].lstrip("+").isdigit():
            n = int(bits[1].lstrip("+"))
            parts.append(bits[0] if n == 1 else "%s x%d" % (bits[0], n))
        else:
            parts.append(item.strip())
    return ", ".join(parts)


def how_left(fields: Dict[str, str]) -> str:
    how = fields.get("how", "?")
    if how == "linkdead":
        return "lost their connection"
    if how == "shutdown":
        return "was online when the game restarted"
    if fields.get("link") == "lost":
        return "timed out after losing their connection"
    return "quit"


def render(fields: Dict[str, str]) -> Tuple[str, str]:
    """(subject, body) for one notice."""
    name = fields.get("name", "?")
    session = _int(fields, "session_secs")
    lv_from, lv_to = _int(fields, "level_from"), _int(fields, "level_to")
    level = ("level %d" % lv_to) if lv_from == lv_to else ("level %d to %d" % (lv_from, lv_to))
    first = fields.get("created") == "yes"
    subject = "ToC: %s %s %s (%s, %s)" % (
        "new player" if first else "newer player", name,
        "finished their first session" if first else "finished playing",
        duration(session), level)

    when = _int(fields, "when")
    stamp = time.strftime("%a %b %d, %I:%M %p", time.localtime(when)) if when else "?"
    lines = [
        "%s %s %s." % (name, how_left(fields), stamp),
        "",
        "Character: %s %s, %s" % (fields.get("race", "?"), fields.get("class", "?"), level),
        "This session: %s%s" % (duration(session),
                                " (picked up again after a lost connection)"
                                if fields.get("continued") == "yes" else ""),
        "Total played: %s%s" % (duration(_int(fields, "played_secs")),
                                ", created this session" if first else ""),
        "Experience: %s" % fields.get("exp", "0"),
        "Kills: %d   Deaths: %d   Quests: %d" % (
            _int(fields, "kills"), _int(fields, "deaths"), _int(fields, "quests")),
        "Areas: %s" % _areas(fields.get("areas", "")),
        "Ended in: %s" % fields.get("ended_in", "-"),
        "Commands: %d typed, %d refused" % (_int(fields, "commands"), _int(fields, "refused")),
        "Words the game didn't know: %s" % _unknown(fields.get("unknown", "")),
        "Tutorial steps done: %s" % (fields.get("tutorial") or "0"),
        "Mud School diploma: %s" % fields.get("diploma", "none"),
        "Achievement points: %d" % _int(fields, "achievement_points"),
        "Coin: %s" % fields.get("coin", "none"),
    ]
    return subject, "\n".join(lines) + "\n"


# ----------------------------------------------------------------- sending

def send_email(subject: str, body: str, cfg: dict) -> None:
    msg = EmailMessage()
    msg["Subject"] = subject
    msg["From"] = cfg["from"]
    msg["To"] = ", ".join(cfg["to"])
    msg.set_content(body)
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


def webhook_request(subject: str, body: str, url: str, kind: str) -> urllib.request.Request:
    kind = (kind or "discord").lower()
    if kind == "ntfy":
        data = body.encode("utf-8")
        headers = {"Title": subject.encode("ascii", "replace").decode("ascii"),
                   "Content-Type": "text/plain; charset=utf-8"}
    else:
        text = "**%s**\n%s" % (subject, body) if kind == "discord" else "%s\n%s" % (subject, body)
        if kind == "discord":
            payload = {"content": text[:1990]}
        elif kind == "slack":
            payload = {"text": text}
        else:
            payload = {"subject": subject, "body": body}
        data = json.dumps(payload).encode("utf-8")
        headers = {"Content-Type": "application/json"}
    headers["User-Agent"] = "toc-newplayer-notify/1"
    return urllib.request.Request(url, data=data, headers=headers, method="POST")


def send_webhook(subject: str, body: str, url: str, kind: str) -> None:
    req = webhook_request(subject, body, url, kind)
    with urllib.request.urlopen(req, timeout=TIMEOUT) as resp:
        if resp.status >= 300:
            raise RuntimeError("webhook answered %d" % resp.status)


def send(subject: str, body: str, skip: Iterable[str] = ()) -> List[str]:
    """Send everywhere configured but the channels in skip; the problems,
    each "<channel>: <what>", or [] when all went."""
    skip = frozenset(skip)
    problems: List[str] = []
    cfg = _smtp_config() if "email" not in skip else None
    if cfg:
        try:
            send_email(subject, body, cfg)
        except Exception as exc:  # noqa: BLE001 - reported, never raised
            problems.append("email: %s" % exc.__class__.__name__)
    url = _env("TOC_NOTIFY_WEBHOOK_URL") if "webhook" not in skip else ""
    if url:
        try:
            send_webhook(subject, body, url, _env("TOC_NOTIFY_WEBHOOK_KIND", "discord"))
        except Exception as exc:  # noqa: BLE001
            problems.append("webhook: %s" % exc.__class__.__name__)
    return problems


# ----------------------------------------------------------------- polling

def _log(message: str) -> None:
    print("newplayer_notify: %s" % message, file=sys.stderr, flush=True)


def _takes_skip(sender) -> bool:
    if sender is send:
        return True
    try:
        params = inspect.signature(sender).parameters.values()
    except (TypeError, ValueError):
        return False
    return any(p.name == "skip" or p.kind is p.VAR_KEYWORD for p in params)


def poll_once(spool: Path, sender=send, now: Optional[float] = None) -> int:
    """Send what is waiting in spool/; return how many went."""
    if sender is send and not configured():
        return 0
    now = time.time() if now is None else now
    try:
        names = sorted(p.name for p in Path(spool).iterdir()
                       if p.is_file() and not p.name.startswith("."))
    except OSError:
        return 0
    # A sender of the old shape, (subject, body), is retried whole.
    per_channel = _takes_skip(sender)
    sent = 0
    for name in names:
        path = Path(spool) / name
        attempts, next_try, done = _RETRY.get(name, (0, 0.0, frozenset()))
        if now < next_try:
            continue
        try:
            fields = parse(path.read_text(encoding="latin-1"))
        except OSError:
            continue
        if fields is None:
            _set_aside(path, "not a notice")
            continue
        subject, body = render(fields)
        problems = sender(subject, body, skip=done) if per_channel else sender(subject, body)
        if not problems:
            try:
                path.unlink()
            except OSError:
                pass
            _RETRY.pop(name, None)
            sent += 1
            continue
        attempts += 1
        failed = {p.split(":", 1)[0].strip() for p in problems}
        if per_channel and failed <= set(CHANNELS):
            done = done | frozenset(c for c in CHANNELS if c not in failed)
        if attempts >= MAX_ATTEMPTS:
            _RETRY.pop(name, None)
            _set_aside(path, "; ".join(problems))
        else:
            _RETRY[name] = (attempts, now + min(BACKOFF_MAX, POLL_SECONDS * 2 ** attempts), done)
            _log("%s not sent (%s); trying again later" % (name, "; ".join(problems)))
    return sent


def _set_aside(path: Path, why: str) -> None:
    failed = path.parent / "failed"
    try:
        failed.mkdir(mode=0o700, exist_ok=True)
        path.rename(failed / path.name)
        _log("%s set aside in failed/ (%s)" % (path.name, why))
    except OSError:
        pass


# --------------------------------------------------------------------- cli

SAMPLE = """TOC-NEWPLAYER 1
name: Testplayer
when: %d
how: quit
link: connected
created: yes
continued: no
class: mage
race: elf
level_from: 1
level_to: 3
session_secs: 1940
played_secs: 1940
exp: +1450
kills: 14
deaths: 1
quests: 0
commands: 212
refused: 9
unknown: lok +3, inventroy +1
areas: school +1500, midgaard +440
ended_in: midgaard
tutorial: 6: look, move, score, equipment, kill, level
diploma: held
achievement_points: 25
coin: loot 2g 40s
"""


def load_env_file(path: str) -> None:
    for line in Path(path).read_text().splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        value = value.strip().strip('"').strip("'")
        os.environ.setdefault(key.strip(), value)


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--env-file", help="read TOC_NOTIFY_* from this file (e.g. /etc/toc/web.env)")
    ap.add_argument("--test", action="store_true", help="send a sample notice now")
    ap.add_argument("--spool", help="send what waits in this notify/ directory, once")
    args = ap.parse_args(argv)
    if args.env_file:
        load_env_file(args.env_file)
    if not configured():
        print("Nothing configured: set TOC_NOTIFY_SMTP_HOST and TOC_NOTIFY_EMAIL_TO, "
              "or TOC_NOTIFY_WEBHOOK_URL.", file=sys.stderr)
        return 2
    if args.test:
        subject, body = render(parse(SAMPLE % int(time.time())) or {})
        problems = send("[test] " + subject, body)
        if problems:
            print("Failed: " + "; ".join(problems), file=sys.stderr)
            return 1
        print("Sent: " + subject)
        return 0
    if args.spool:
        print("Sent %d." % poll_once(Path(args.spool)))
        return 0
    ap.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
