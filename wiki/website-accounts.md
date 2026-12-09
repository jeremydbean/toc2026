# Website accounts and the player portal (Dec 6, 2026)

Players can make an account on the website, link their characters to it,
and from there open an Armory page per character, play a character from
the browser without typing its password, post on a community board, and
file Help & Bugs tickets with screenshots. Staff on the website is the
immortal an account links: no admin flag and no token box.

## Where things live

| Piece | File |
|---|---|
| Accounts, sessions, links, staff rank (SQLite) | `webadmin/accounts.py` |
| Sign-up / sign-in / profile / link / admin user routes | `webadmin/accounts_api.py` |
| Board and tickets (same database) | `webadmin/portal_store.py` |
| Armory, play tickets, board and ticket routes | `webadmin/portal_api.py` |
| Armory sheet builder | `webadmin/armory.py` |
| Character creation, options, prompt & game password routes | `webadmin/char_api.py` |
| Compiled creation tables & separate flavour | `webadmin/static/data/creation.json`, `creation_flavour.json` |
| Email (SMTP2GO, same settings as new-player notices) | `webadmin/mailer.py` |
| Checking and hashing in-game passwords in Python | `webadmin/mudpass.py` |
| Front end | `webadmin/static/portal.js`, `wizard.js`, `prompt-builder.js`, `app.js`, `client.js` |
| Password-free login & web character actions in the game | `src/comm.c`, `src/web_char.c` |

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
* **Website staff follows the linked character** (Dec 6, 2026). An
  account's staff rank is the highest game rank among its current links,
  worked out the way the game does (`get_trust`): the creator 72, an
  immortal (level 60+) its trust capped at 71, else its level; 0 for
  mortals. It counts for the whole sign-in while the email is confirmed and
  the account is not blocked (the earlier 12-hour lapse was removed on Dec 7,
  2026). There is no flag to tick
  (the old `is_admin` PATCH answers 400); the `is_admin` column is only a
  cached copy for board badges and News. The Users list shows each
  account's rank. Mutating staff calls from a website session must be
  same-origin.
* **What each rank opens** is `STAFF_PERMISSIONS` in `webadmin/server.py`,
  held to the levels of the matching game commands in `src/interp.c` by
  `tests/test_web_staff_ranks.py`: dashboard, commands, WIZINFO, events
  and moderation at 60; announce 64 (like ANNOUNCE); logins 63 (LASTLOG);
  player files and backups 69 (PSTAT, BACKUP); the raw server log, the
  host page, shutdown and website accounts at 72 (LOG, SHUTDOWN). The page
  hides what your rank cannot use (`VIEW_PERMISSION` and `data-perm` in
  `app.js` / `index.html`); the API refuses it regardless, saying which
  rank it needs. Events and WIZINFO are shown up to your rank, and you can
  send WIZINFO only up to it.
* **Commands from the website** run as your linked immortal, at its rank:
  `/api/command` queues `command_as|<id>|<account>/<character>|<rank>|<cmd>`
  and the game runs it through `interpret()` as a stand-in at that rank
  (`comm.c`, `run_web_command`), so it can do what you could in game and no
  more. What it printed goes to `area/webcmd/<id>.txt` (not `log/`, which
  is published) and `GET /api/command/<id>` gives it, once, to whoever sent
  it. SWITCH, SNOOP, RETURN, QUIT, DELETE, PASSWORD and REMORT are refused
  from the website. `tests/test_web_command_live.py` covers it.
* **The shared `WEB_ADMIN_TOKEN`** still works for scripts (header
  `X-Admin-Token`, creator rank, commands as `WebAdmin`), and the loopback
  unlock still works for local development, but the dashboard has no token
  box any more.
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

## Character creation, prompt builder & game password reset

All character mutations go through the live game via narrow `area/webadmin.queue`
actions (`<action>|<id>|<hex key=value payload>`) with JSON replies in
`area/webcmd/<id>.txt`; the website never writes player save files directly and
never puts a plaintext game password on disk.

* **Create Character wizard (`/#create`, `POST /api/create`).** Driven by
  `merc --dump-creation-data` -> `webadmin/static/data/creation.json` (plus
  separate hand-written flavour in `creation_flavour.json`) and live skill help
  via `/api/help/{topic}`. `GET /api/create/data` is public so visitors can
  browse races, classes, skills, and options before registering; creating a
  character requires a confirmed email address and counts successful creates
  against a SQLite-backed daily per-account limit (`TOC_WEB_CREATE_DAILY_LIMIT`,
  default 3). Passwords are hashed with SHA-512 crypt before queueing. The game
  runs the exact same name, ban, refusal, level-1 setup, and first-login
  welcome (`WebWelcome`) code as telnet creation; on success, the new character
  is linked to the account automatically.
* **Game options (`POST /api/account/characters/{name}/options`, `web_options`).**
  Chosen in the wizard (defaulting to the game's defaults) and optionally
  updatable on verified linked characters.
* **Prompt builder (`/#prompt`, `POST /api/account/characters/prompt`, `web_prompt`).**
  Uses the compiled `prompt_codes` and `col_table` entries from `creation.json`
  with presets, colour pickers, 160-character limit, and dark/light previews.
  Applies to one, several, or all current (non-stale) linked characters, both
  online and offline.
* **Reset game password (`POST /api/account/characters/{name}/password`, `web_password`).**
  Available on verified linked characters (stale links must be relinked first).
  Requires re-entering the website account password and that the character be
  offline in game. Hashes the new password with SHA-512 crypt before queueing,
  rewrites the save file's `Pass` line atomically via temp file + rename,
  updates the link fingerprint for that account only, and emails a confirmation
  notice to the account holder.

## Tests

`tests/test_web_accounts.py`, `tests/test_web_portal.py` (bridge against
a stand-in game), `tests/test_weblogin_live.py` (the real game),
`tests/test_creation_data.py`, `tests/test_web_char_api.py`,
`tests/test_web_char_live.py`, and `tests/test_webadmin_ui_review.py`.
