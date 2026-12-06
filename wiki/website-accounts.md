# Website accounts and the player portal (Dec 6, 2026)

Players can make an account on the website, link their characters to it,
and from there open an Armory page per character, play a character from
the browser without typing its password, post on a community board, and
file Help & Bugs tickets with screenshots. The owner can mark trusted
accounts as website admins.

## Where things live

| Piece | File |
|---|---|
| Accounts, sessions, links, admin flag (SQLite) | `webadmin/accounts.py` |
| Sign-up / sign-in / profile / link / admin user routes | `webadmin/accounts_api.py` |
| Board and tickets (same database) | `webadmin/portal_store.py` |
| Armory, play tickets, board and ticket routes | `webadmin/portal_api.py` |
| Armory sheet builder | `webadmin/armory.py` |
| Email (SMTP2GO, same settings as new-player notices) | `webadmin/mailer.py` |
| Checking an in-game password in Python | `webadmin/mudpass.py` |
| Front end | `webadmin/static/portal.js`, `app.js`, `client.js` |
| Password-free login in the game | `src/comm.c` (`weblogin_*`, `login_password_ok`) |

The database is `$STATE_DIRECTORY/accounts.db` -- `/var/lib/toc/accounts.db`
on the host (toc-web has `StateDirectory=toc`), `webadmin/.state/` when run
locally. Avatars and ticket screenshots sit beside it under `uploads/`.
It is never in a folder the state sync carries to GitHub. The dashboard
copies it to `/var/backups/toc/accounts-YYYYMMDD.db` (0600) every six
hours and keeps 14.

## Security design

* **Website passwords** are scrypt hashes. Unknown names cost the same time
  as known ones. Sign-in, sign-up, reset and resend are rate limited per
  address and per name. Rate limits key on `request.client.host`, which is
  the player's address only when `WEB_ADMIN_PROXY_HEADERS=1` (Caddy in
  front; set in `/etc/toc/web.env`).
* **Email links** (confirm, reset) are built from `TOC_PUBLIC_URL`
  (default `https://timesofchaos.com`), never from the request's Host
  header, so a forged Host cannot send a reset link to someone else's site.
  Tokens are stored hashed and are single use.
* **Linking a character** needs its in-game password, checked against the
  `Pass` line of the save file exactly as `src/password.c` does (SHA-512
  crypt, including moved DES passwords marked `.8`). Guesses are limited
  per account+address and per character name across all accounts.
* **Stale links.** A link stores a fingerprint of the saved hash. When the
  password changes in game, or the website password is reset by email, the
  link goes stale: no Armory, no Play, no admin until the player links it
  again with the current password. So taking over someone's email does not
  hand over their characters.
* **Website admin** (the checkbox in Users, owner-only) is effective only
  while the account holds a current link to a character of level 60+ and
  its sign-in is under 12 hours old. The flag cannot be set without such a
  link; admins cannot demote themselves; blocking signs an account out.
  Mutating admin calls from a website session must be same-origin.
* **Uploads**: PNG/JPEG/WebP checked by content, 2 MB avatars, 5 MB
  screenshots (Caddy's body limit is 6 MB), daily limits. Ticket
  screenshots are served only to their author and staff, `no-store`.
* **Board**: posting, commenting and voting need a confirmed email and are
  rate limited. Only staff post News. A character badge must be one of the
  poster's linked characters. Staff can pin, lock and delete.

## Password-free play (WEBLOGIN)

1. The page asks `POST /api/account/characters/<Name>/play-ticket`: a
   random ticket, good once, for 20 seconds, for that account only.
2. The browser opens `/ws?ticket=...`. The bridge consumes the ticket,
   checks the link is still current, and sends the game
   `PROXY ...` then `WEBLOGIN <secret> <Name>`.
3. The game writes a fresh 64-hex secret to `area/.weblogin.secret` (0600)
   at every boot. It accepts `WEBLOGIN` only as the first line after a
   PROXY header (which it accepts only over loopback) and only with that
   secret, then skips that character's password. A wrong secret closes the
   connection; an unknown name is not created; a website login that falls
   back to the name prompt is closed rather than letting it name another
   character. The log says "has connected from the website".

The secret file is in `.gitignore` and excluded from toc-deploy's
`rsync --delete`. Because the secret is made at boot, a deploy of the C
change needs a game restart before Play works.

## Tests

`tests/test_web_accounts.py`, `tests/test_web_portal.py` (bridge against
a stand-in game), `tests/test_weblogin_live.py` (the real game).
