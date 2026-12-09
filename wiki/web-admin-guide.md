# Times of Chaos Web Admin Guide

The web admin is a private operations console for the Times of Chaos server.
It combines runtime status, parsed world inspection, area validation, protected
player lookup, gear analysis, a browser game connection, live logs, backups,
and queue-based administrative actions.

The interface is self-contained. CSS and JavaScript are served from
`webadmin/static/`; a running dashboard does not download fonts, frameworks,
icons, images, or terminal code from third-party CDNs.

The play-first browser client is available at `/client` and includes a compact
authenticated administration panel. See the [Game Client Guide](game-client-guide.md).

## Open The Dashboard

The automated installers start the dashboard with Docker and bind it to the
local machine by default:

```text
http://127.0.0.1:9001
```

The live server, on Oracle Cloud (see
[disaster-recovery.md](disaster-recovery.md)), serves it at:

```text
https://timesofchaos.com/
```

The first-party client is the same service at `/client`. Caddy answers on 80
and 443 there (80 only redirects to HTTPS, so the admin token never crosses
plain HTTP) and hands every request, WebSockets included, to the dashboard
on the host's `127.0.0.1:9001`. Behind it the dashboard runs in proxy mode
(`WEB_ADMIN_PROXY_HEADERS=1`): it takes each visitor's address and scheme
from Caddy's `X-Forwarded-For`/`X-Forwarded-Proto`, believed only from
`WEB_ADMIN_FORWARDED_ALLOW_IPS` (127.0.0.1), and the loopback auto-unlock is
always refused. See [hosting-guide.md](hosting-guide.md) "Behind A Reverse
Proxy".

Start a native development instance from the repository root with:

```bash
python -m webadmin.server \
  --host 127.0.0.1 \
  --port 9001 \
  --mud-host 127.0.0.1 \
  --mud-port 9000 \
  --queue area/webadmin.queue \
  --log-file log/toc.log \
  --event-log-file log/webadmin-events.tsv \
  --area-path area \
  --backup-path backups \
  --player-path player
```

The legacy `python scripts/web_server.py` command is a compatibility launcher
for the same canonical server. It no longer starts a separate prototype.

## Authenticate

World data, status, maps, gear results, creation tables, and the browser game
bridge are readable without signing in. Protected staff views and actions use
two paths:

1. **Website account linked to a level 60+ immortal (browser sessions).**
   The dashboard no longer has an admin token box (since Dec 6, 2026). Sign in
   with a website account whose email is confirmed and that holds a current
   (non-stale) link to a level 60+ character. Your staff rank follows that
   character's game trust (`get_trust`: 60–70 immortal, 71 trusted above
   implementors, 72 creator) for the whole sign-in, and `STAFF_PERMISSIONS` in
   `webadmin/server.py` gates each page and action to the matching `src/interp.c`
   command level (e.g., dashboard/commands/WIZINFO/events/moderation at 60,
   logins at 63, announce at 64, players and backups at 69, raw server logs,
   host status, shutdown and website accounts at 72). Mutating requests from
   a website session must be same-origin. See
   [Website Accounts](website-accounts.md) for the full design.
2. **`WEB_ADMIN_TOKEN` (scripts and local loopback).**
   Scripts and automation can still send `X-Admin-Token: <WEB_ADMIN_TOKEN>`
   (acting at creator rank, with commands logged as `WebAdmin`). A generated
   loopback-only local install automatically exchanges the token for an
   HttpOnly browser session unless `WEB_ADMIN_LOCAL_UNLOCK=0` is set. On the
   live host, `WEB_ADMIN_LOCAL_UNLOCK=0` is intentional and `/etc/toc/web.env`
   holds the token (mode 0600; read only with `sudo`, never print anywhere
   shared).

An unset server-side token disables token-based routes with HTTP `503`. An
incorrect token returns HTTP `403`. Treat the token as an immortal credential:
keep port `9001` bound to `127.0.0.1` behind TLS and never publish it directly
to the internet.

## Interface Sections

### Overview

Overview shows parsed area, room, mobile, and object totals; dashboard and game
reachability; the configured game endpoint; authentication state; and the
current area-health severity totals. When authenticated, **Operations health**
also summarizes pending queue actions, the newest backup, the newest player
save, and the most recent log or structured server activity.

The dashboard status is always online when `/api/health` answers. Game status
is a short TCP reachability check against `MUD_HOST:MUD_PORT`; it does not prove
that login, area loading, or gameplay is healthy. For that, the public
`/api/ready` answers 200 only while the game's loop answers an MSSP query, and
on the live host `/api/ops-summary` serves `toc-ops-summary`'s verdict on the
backups and self-healing. Both answer HEAD as well as GET, which uptime
monitors such as UptimeRobot send.

### World Database

World Database searches mobiles, objects, and rooms. Results are requested in
pages of 25, 50, or 100 records, so large worlds do not create thousands of
browser rows at once.

Select a row to inspect decoded flags, values, affects, descriptions, spawn
rooms, carried objects, exits, and related records. Data comes from the Python
area parser's current snapshot, not directly from live C structures.

### Areas And Health

**Health issues** shows the complete area-health report with severity and text
filters. Findings are paginated in the browser.

**Area catalog** searches area names, builders, filenames, and vnum ranges.
Select **Map** to open the computed room graph. Scroll over the map to zoom,
drag empty map space to pan, and select a room to open its detail record.

The map is a graph layout derived from exits. It preserves adjacency but may
move colliding rooms away from their exact compass grid position. Up/down and
disconnected components are also placed in available two-dimensional space.

### Players

Players reads extensionless, alphabetic save filenames from `PLAYER_PATH`.
Names are resolved case-insensitively while preserving their real filename
casing. Symlinks and invalid filenames are ignored.

The player search needs the admin token, and it covers dormant characters
too: those the game has moved to `player/archive/` at boot because they
have not been saved in two years (`PLAYER_ARCHIVE_DAYS`, 730). They appear
in the list beside everyone else, and opening one shows the status
"Archived (not seen in two years; logging in brings them back)". Nothing is
moved by viewing it. If a live save and an archived file share a name, the
search lists the name once and the profile is read from the live save.

The profile includes resources, class, guild, race, remorts, currency,
attributes, armor, active affects, learned skills, description, and equipped
objects. Password hashes and carried inventory are not returned.

### Gear Finder

Gear Finder ranks parsed objects for a selected class, race, and level. It
uses class-specific stat weights, object affects, race restrictions, wear
locations, and average weapon damage. Expand **Score details** to see the
calculation used for an item.

It lists what a player can get: gear a mobile carries, wears or sells, gear in
a chest that can be opened, and gear the game makes at a death, which no area
file shows -- a Hyrule guardian's drop table, Ganon's relics, a cleared
room's boomerang, a holiday boss's drops (only during its holiday) and the
black market's rarities. For those the source line gives who drops it, where,
the chance a kill and what the way there needs, and the API entry carries the
same as `drop_sources` (`webadmin/gear_drops.py`).

The result is an analysis aid, not an exact combat simulator. It does not model
every proc, spell interaction, resistance matchup, temporary affect, dual-wield
rule, or player preference.

### Game Console

Game Console opens a WebSocket bridge to the configured game endpoint. It uses
a command field with history instead of loading a third-party terminal library.
The console renders standard and bright ANSI colors, backgrounds, and text
attributes. Telnet negotiation and unsupported cursor controls are hidden.
Decoding persists across network messages, including split color sequences and
password prompts that switch the command field to masked input when requested
by the MUD. Output is inserted as text, never as server-supplied HTML. Reconnect
resets the decoder; Clear only removes visible scrollback. Enable color in the
game itself if the character is configured for plain-text output.

The bridge is not token-protected because it behaves like another route to the
public game port. Network controls around the dashboard still apply.

### Live Logs

Live Logs requires admin authentication. **Connect** opens `/ws/logs` and sends
the token in the first WebSocket message, keeping credentials out of URLs and
proxy access logs. **Read latest** uses `GET /api/logs` for a bounded snapshot
of 1 to 5,000 lines.

The stream follows appends and detects truncation or rotation. The browser caps
retained terminal text so a long-running tab does not grow without bound.

The embedded `/client` administration panel also opens `/ws/events`, a
dedicated Server Info and WizInfo stream. It loads a bounded snapshot first,
then follows new game events and can filter the view by channel. These records
come directly from the game process rather than relying on terminal-log text.

### Host Status

Host Status is an authenticated, read-only host view enabled with
`WEB_ADMIN_HOST_STATUS=1`. The live host enables it (`deploy/toc-restore`
writes it to `/etc/toc/web.env`); other installs leave it off by default. It
reports uptime, CPU load, memory, the actual root filesystem's use, board
temperature when available, the deployed and checked out revisions, and
tracked-change count.

While this view is open in a visible, authenticated browser tab, its resource
monitor samples CPU utilization, physical memory and swap use, and aggregate
non-loopback network throughput every five seconds. The browser retains at most
60 samples, giving a rolling view of about five minutes; samples are not written
to disk. Uptime, load, root-disk use, and board temperature update with the same
lightweight poll. Polling stops when the view is left, the session is locked, or
the tab is hidden.

Fixed allowlists expose only the ToC systemd units and timers named in
`TOC_HOST_SERVICE_UNITS`, `TOC_HOST_TIMER_UNITS` and `TOC_HOST_JOURNAL_UNITS`
(by default the `toc-*` units in `deploy/windows-vm/`: the game, dashboard,
state sync and its check, game recovery, auto-deployer, and the TLS cert sync
and health check). Recent boot ranges make clean
shutdowns and unexpected reboot windows visible. The journal pane is bounded,
filterable in the browser by the sources it holds, and limited to those
operational units and `systemd-shutdown` records.

This view is not SSH and cannot run a command, select an arbitrary unit, browse
the filesystem, or read a caller-supplied path. It does not return environment
files, tokens, SSH material, player files, or general root logs. On systemd
hosts, the dashboard service needs read-only journal membership
(`SupplementaryGroups=systemd-journal`); without it the journal panes say the
history is unavailable.

### Player Portal, Logins, And Dungeons

- **Player portal** (public browse + signed-in player features): website
  accounts, character linking, Armory sheets, password-free Play (`WEBLOGIN`),
  the **Create Character wizard** (`/#create`), **Prompt Builder** (`/#prompt`),
  **Reset Game Password**, Community Board, and Help & Bugs tickets. All
  character mutations go through the live game via `area/webadmin.queue`
  (`web_create`, `web_options`, `web_prompt`, `web_password`). See
  [Website Accounts](website-accounts.md).
- **Logins** (staff rank 63+): pairs start/end rows from `log/logins.tsv` into
  sessions. Superseded open rows for the same character close as `reconnected`
  or `no logout`, and any excess open rows beyond the game's live MSSP
  `CON_PLAYING` count close as `no logout`, preventing stale `"still connected"`
  rows after MOTD drops or crashes.
- **Dungeons**: shows active dungeon runs, completion records, and live tuning.

### Operations

Operations contains protected administrative controls:

| Control | Result |
|---|---|
| Create backup | Queues `backup`; the game creates and prunes archives |
| Refresh dashboard data | Reparses area files and swaps in a validated snapshot |
| Shut down game | Queues `shutdown`; requires typing `SHUTDOWN` |
| WizInfo broadcast | Queues a staff message with a minimum level |
| Immortal command | Runs one command through the game's WebAdmin actor |

**Refresh dashboard data does not reload the running game world.** It updates
only the dashboard parser after rejecting snapshots with critical area-health
issues. Reboot or use the appropriate in-game workflow for live world changes.

The live host ships `main` through `toc-auto-deploy` once CI passes and no
mortal is playing, or `toc-deploy` by hand; see
[disaster-recovery.md](disaster-recovery.md).

On the live host, Operations also has a **Server maintenance** panel
(2026-11-22): six fixed actions -- run the state sync, repair it (reclone),
check for a deploy now, deploy `main` now (type `DEPLOY`), restart the
website, and a read-only health report -- with each result listed below. The
dashboard itself runs nothing: it writes one request file
(`GET`/`POST /api/host/actions`, behind the token), and the root helper
`toc-host-action` runs only the action it names. Where the helper is not
installed the panel says "Not installed". See
[disaster-recovery.md](disaster-recovery.md), "From the website, without SSH".

Immortal commands have maximum trust and can alter live state. Queue payloads
reject newlines, control characters, and the `|` protocol delimiter, but the
meaning of an accepted command remains as powerful as entering it in game.

The **Operational status** panel reports live game reachability, pending queue
line count, backup age, player-save count, and the most recently modified
player files. Player names link directly to their protected dashboard profile.
Queue contents are deliberately never returned to the browser. A queued count
is a moment-in-time observation, not proof that an action completed; confirm
important operations through the resulting game state and logs.

**Server Info and WizInfo** reads the game's structured event file, supports
channel and text filters, and shows the newest 100 matching events from a
bounded 300-event snapshot. This keeps routine lycanthropy or backup messages
searchable without allowing a noisy channel to make the page unmanageable.

**Recent backups** initially shows ten rows. **Show all** expands the bounded
list of up to 100 archives, while the status summary reports the complete
archive count and age of the newest file.

## HTTP And WebSocket Authentication

Protected HTTP requests send:

```text
X-Admin-Token: <WEB_ADMIN_TOKEN>
```

Validate a token without performing an operation:

```bash
curl -H "X-Admin-Token: $WEB_ADMIN_TOKEN" \
  http://127.0.0.1:9001/api/auth/check
```

Read the protected operations snapshot without exposing queue command text:

```text
GET /api/admin/status
```

Its response contains runtime reachability, queue count and file metadata,
backup count/latest metadata, player-save count/recent names and timestamps,
and log/event file metadata. It does not contain player-file contents, tokens,
queued command payloads, or log messages.

When explicitly enabled, read the protected host snapshot:

```text
GET /api/host/status
GET /api/host/resources
```

Authentication is checked before feature availability: an unauthenticated
request receives `403`, and an authenticated request receives `503` when
`WEB_ADMIN_HOST_STATUS` is off. `/api/host/status` includes the fixed systemd,
Git, boot, and journal snapshot. `/api/host/resources` is the lightweight live
sample and reads only fixed `/proc`, thermal, and root-filesystem sources.
Neither route accepts a command, unit, path, or line-count parameter.

The protected WebSockets connect to `/ws/logs` or `/ws/events`, then send this
within five seconds:

```json
{"type":"auth","token":"<WEB_ADMIN_TOKEN>"}
```

Do not put the token in a WebSocket query parameter. The old
`?x_admin_token=` form is no longer accepted.

## Useful API Queries

Return only the area-health summary:

```text
GET /api/area_health?include_issues=false
```

Search and page mobiles or rooms:

```text
GET /api/mobs?q=ganon&limit=50&offset=0
GET /api/rooms?q=hyrule&limit=50&offset=0
```

Search and page objects:

```text
GET /api/objects?name=sword&min_level=20&max_level=40&limit=50&offset=0
```

List responses include `X-Total-Count`, the number of records matching the
query before `offset` and `limit` are applied.

The complete endpoint matrix is in the [Hosting Guide](hosting-guide.md).

## Troubleshooting

### Admin remains locked

Confirm the server process received `WEB_ADMIN_TOKEN`, recreate the container
after `.env` changes, and ensure the browser token matches exactly:

```bash
# From the checkout's root.
docker compose --project-directory . -f docker/compose.yml config
docker compose --project-directory . -f docker/compose.yml up -d --force-recreate
```

`GET /api/config` reports `admin_token_configured` but never returns the token.

On the live host, `WEB_ADMIN_LOCAL_UNLOCK=0`; seeing the token dialog is
expected. The saved browser token must match the value in `/etc/toc/web.env`.
The server technically accepts any nonempty value, including `x`; such a value
is a weak shared secret.

### Game shows offline

Check the dashboard's configured endpoint and the game process:

```bash
curl -fsS http://127.0.0.1:9001/api/health
# From the checkout's root.
docker compose --project-directory . -f docker/compose.yml ps
docker compose --project-directory . -f docker/compose.yml logs --tail 100 game
```

For a split deployment, pass the reachable game address with `--mud-host` and
`--mud-port` or set `MUD_HOST` and `MUD_PORT`.

### Player list is empty

Unlock admin access, verify `PLAYER_PATH`, and confirm the dashboard account
can read regular player files. Directories, dotted files, names containing
nonletters, and symlinks are intentionally hidden. Archived characters are read from
`PLAYER_PATH/archive`, so that folder must be readable too for them to
appear.

### Logs say file not found

Verify `LOG_FILE` points to the same log written by the game and that the
dashboard process can read it. In Docker the standard path is
`/app/log/toc.log`.

If the Server activity panel is empty after new activity occurs, verify
`EVENT_LOG_FILE` points to `log/webadmin-events.tsv` and that the game can write
that shared `log/` directory. Existing messages from before this feature was
started are not reconstructed.

### World changes do not appear

Use **Refresh dashboard data** after editing area files. If the refresh is
rejected, open **Areas and health** and resolve the critical findings. Changes
inside the running game still require its own reload or reboot procedure.

## Development Checks

Run the focused web-admin suite:

```bash
python -m unittest tests.test_webadmin_api -v
```

Run all repository validation before publishing:

```powershell
.\scripts\validate.ps1
```

The focused suite checks self-contained assets, API pagination, player privacy,
mixed-case save resolution, log authentication, bounded log tailing, protected
operations and host metadata, host opt-in/authentication, queue-payload privacy,
queue validation, and
last-known-good parser reload behavior.
