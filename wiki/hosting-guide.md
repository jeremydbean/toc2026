# Times of Chaos Hosting Guide

> **The live server runs on Oracle Cloud.** For how the real
> `timesofchaos.com` host is deployed, backed up and recovered, see
> [disaster-recovery.md](disaster-recovery.md) -- that is the current,
> authoritative page. This guide is a general reference for installing
> and running your own copy (Docker or native).

This guide covers installation, configuration, service management,
persistence, backup, upgrades, monitoring, the web dashboard, and production
hardening. Docker Compose is the recommended deployment. Native Linux is useful
for development and controlled hosts; Windows should use Docker Desktop or WSL
2 rather than a direct Win32 build.

## Deployment Model

For Oracle's free Ampere instances, see [ARM compatibility and Oracle
hosting](oracle-arm-hosting.md). It records the emulated build/login checks,
their limits, and an initial configuration within the documented free tier.

ToC has two cooperating processes:

1. `merc`, the single C game server, listens on the MUD Telnet port (default
   `9000`) and reads world data relative to `area/`.
2. `webadmin.server`, an optional FastAPI process, listens on the dashboard port
   (default `9001`), parses area/player data, and writes administrative actions
   to `area/webadmin.queue` for the C server to consume.

The dashboard is not required to play. It should normally be private even when
the game port is public.

## Security Decisions Before Installation

Read [SECURITY.md](../.github/SECURITY.md) before opening firewall ports. At minimum:

- Use a unique, random `WEB_ADMIN_TOKEN`.
- Bind the dashboard to `127.0.0.1` or restrict port 9001 by firewall/VPN.
- Do not assume the admin token protects every dashboard route. World browsing
  and the browser game bridge remain public to clients that can reach the port.
- Remember that game login uses unencrypted Telnet. Passwords are hashed with
  SHA-512 crypt (`src/password.c`); old DES hashes remain in files not yet
  logged into and in git history (see [SECURITY.md](../.github/SECURITY.md)).
- Protect `player/`, `gods/`, `backups/`, and logs as sensitive data.
- Keep encrypted off-host backups and test restoration.

## Automated Installation

Installing is one command on Windows, macOS and Linux; the
**[Install Guide](install-guide.md)** has the commands, every option,
updating, backups and troubleshooting. In short, from a checkout:

```bash
./install.sh --public              # Docker (the default)
./install.sh --native --public     # compiled here, systemd services on Linux
```

```powershell
.\install.ps1 -Network Public -NoBrowser
```

The installer writes `.env` (settings and a random dashboard token) once and
never replaces a value in it, keeps everything the game writes in `state/`
(`TOC_STATE`), and waits for the game to answer before it returns. Docker
installs pull `ghcr.io/jeremydbean/toc2026` (amd64 and arm64, published after
CI passes on `main`) and build the checkout instead when no image can be
fetched or `TOC_BUILD=local` is set. Native installs build in the checkout,
load the world in a scratch copy, and run the game from `state/` exactly as
production runs from `/srv/toc/current`.

Prerequisites it installs:

- Windows: `winget`, Git, current WSL 2, and Docker Desktop
- macOS: Apple Command Line Tools, Homebrew, Git, and Docker Desktop (native:
  Homebrew's Python instead of Docker Desktop)
- Linux (apt, dnf, pacman, zypper): Git, OpenSSL, and Docker Engine with Compose
  v2 from the distribution or Docker's official install script (native: a C
  compiler, make, rsync, libxcrypt, zlib, and Python 3.10+)
- Approximately 2 GB free disk for images or build output, logs, and backups

After installation:

```text
Play in a browser: http://127.0.0.1:9001/client
MUD client:        localhost port 9000
Administration:    http://127.0.0.1:9001
Health:            http://127.0.0.1:9001/api/health
```

The generated `.env` is ignored by Git. On a shared host, restrict its
permissions and never paste its token into tickets or chat. Make your own
administrator with `./toc.sh promote <name>` once the character exists and
has quit.

## Network Binding

The checked-in Compose file is private by default:

```yaml
ports:
  - "${MUD_BIND:-127.0.0.1}:${MUD_PORT:-9000}:9000"
  - "${WEB_ADMIN_BIND:-127.0.0.1}:${WEB_ADMIN_PORT:-9001}:9001"
```

The installer writes host-facing values to `.env`. A typical public game uses:

```dotenv
MUD_BIND=0.0.0.0
MUD_PORT=9000
WEB_ADMIN_BIND=127.0.0.1
WEB_ADMIN_PORT=9001
WEB_ADMIN_ENABLED=1
```

Do not set `WEB_ADMIN_BIND=0.0.0.0` merely to make remote administration
convenient. Reach the loopback dashboard through an SSH tunnel, VPN, or an
authenticated HTTPS reverse proxy. Example SSH tunnel:

```bash
ssh -L 9001:127.0.0.1:9001 user@mud-host
```

Open `http://127.0.0.1:9001` locally while the tunnel is active.

Binding the dashboard to a LAN (`WEB_ADMIN_BIND=0.0.0.0`,
`WEB_ADMIN_LOCAL_UNLOCK=0`) is only for a private network where every device
is trusted: keep the admin token enabled and do not forward port 9001 from the
router. `:9001` cannot be omitted from such a URL, since the dashboard itself
does not listen on port 80; a public host puts an HTTPS proxy on 80 and 443 in
front of a loopback dashboard instead (see "Behind A Reverse Proxy").

To disable the dashboard process, set `WEB_ADMIN_ENABLED=0`. Remove or comment
its published port as defense in depth when maintaining a custom Compose file.

## Compose Lifecycle

The launchers are the normal interface because they start Docker when needed,
preserve configuration, fetch or build the image, and wait for health:

```bash
./toc.sh start
./toc.sh status
./toc.sh logs
./toc.sh restart
./toc.sh stop
./toc.sh update
./toc.sh backup
```

Windows uses the same command names through `.\toc.ps1`. Raw Compose remains
available for automation and troubleshooting. The Compose file is
`docker/compose.yml`, but its project is the checkout: run it from the
checkout's root with `--project-directory .`, which is where compose reads
`.env` and `./state` from and what it names the project after (the
checkout folder, as the launchers do). Without it compose would look for
both under `docker/` and start an empty world there.

```bash
# From the checkout's root.
compose() { docker compose --project-directory . -f docker/compose.yml "$@"; }

# Fetch the published image, or build this checkout under the same name.
compose pull game || compose build game

# Start/recreate as needed.
compose up -d

# Show container and port state.
compose ps

# Follow combined entrypoint, game, and dashboard output.
compose logs -f --tail 200 game

# Stop while preserving the container and bind-mounted data.
compose stop

# Start an existing stopped container.
compose start

# Recreate after configuration changes.
compose up -d --force-recreate

# Remove the container/network; host bind mounts remain.
compose down
```

The service uses `restart: unless-stopped`. Docker applies that policy even
when the entrypoint exits cleanly after an in-game `shutdown`. Use
`./toc.sh stop` (or `compose stop` / `compose down`, above) when the instance
must stay off.

The entrypoint itself runs `merc` in a loop. An in-game `reboot` or unexpected
game exit restarts `merc` after five seconds. An in-game `shutdown` writes
`area/shutdown.txt`, causing the entrypoint to exit cleanly. A `docker stop`
(and so `./toc.sh stop`) is passed to the game, which saves every player before
it exits; `stop_grace_period` gives it 60 seconds. Before 2026-10-21 the stop
reached only the entrypoint shell and Docker killed the game unsaved ten
seconds later.

On every start the entrypoint first brings the live world in `/app/area` (the
`state/area` mount) up to date from the image's copy in `/app/dist/area`
(`scripts/toc_sync_area.sh`, the same rules as `toc-deploy`): new and changed
area files arrive, files the code dropped go, and notes, reports, max-load
counts, bans, the PK board, `custom.are` and `area/built/` are kept. The
game's stdout and stderr go to `log/game.log`, which is what `docker logs`
shows; the game writes `log/toc.log` itself.

## Container Entrypoint Modes

With no arguments, the entrypoint starts the dashboard once and runs the
auto-restarting game loop. Build a standalone image first, then explicit
arguments use one-shot behavior:

```bash
docker build -f docker/Dockerfile -t toc2026 .

# Normal Compose/default mode.
docker compose --project-directory . -f docker/compose.yml up -d

# One-shot game server on the configured port.
docker run --rm toc2026 server

# One-shot game server on an explicit port.
docker run --rm toc2026 9500

# Start with new-character creation locked.
docker run --rm toc2026 newlock 9000

# Only bring /app/area up to date from the image, then exit.
docker run --rm -v "$PWD/state/area:/app/area" toc2026 sync

# Run another image command.
docker run --rm -it toc2026 bash
```

For routine operation, prefer Compose so persistence and ports remain
consistent.

## Configuration Reference

### Environment Variables

| Variable | Default | Used by | Meaning |
|---|---:|---|---|
| `TOC_MODE` | `docker` | Launchers | `docker` or `native` |
| `TOC_STATE` | `./state` | Launchers, Compose | Folder holding everything the game writes |
| `TOC_IMAGE` | `ghcr.io/jeremydbean/toc2026:latest` | Compose | Image to run; local builds are tagged with it |
| `TOC_BUILD` | unset | Launchers | `local` always builds instead of pulling |
| `TOC_BASE_IMAGE` | `ubuntu:24.04` | Compose build | Base image source, for a mirror |
| `TOC_BUILD_NETWORK` | `default` | Compose build | `host` where builds cannot resolve names |
| `TOC_BIND_ADDRESS` | unset | `merc` | Listen on this one IPv4 address only; native installs set it from `MUD_BIND` |
| `TOC_SERVICE` | unset | Native launcher | `systemd` when the installer created `timesofchaos-game`/`-web` |
| `MUD_BIND` | `127.0.0.1` | Compose host | Published game interface; `0.0.0.0` accepts remote players |
| `MUD_PORT` | `9000` | Compose host | Published host game port |
| `WEB_ADMIN_BIND` | `127.0.0.1` | Compose host | Published dashboard interface |
| `WEB_ADMIN_PORT` | `9001` | Compose host | Published host dashboard port |
| `PORT` | `9000` | Docker entrypoint | Internal game port for direct image use |
| `WEB_ADMIN_ENABLED` | `1` | Docker entrypoint | `0` prevents dashboard startup |
| `WEB_ADMIN_HOST` | `0.0.0.0` | Docker entrypoint | Dashboard bind address |
| `WEB_ADMIN_TOKEN` | unset | Dashboard | Shared secret; protected routes return 503 when unset |
| `WEB_ADMIN_LOCAL_UNLOCK` | `1` in generated `.env` | Dashboard | Issues a local browser session only when the configured bind and page host are loopback, never in proxy mode or to a request carrying a forwarding header |
| `WEB_ADMIN_LISTEN` | unset (`0.0.0.0`) | Dashboard | Default for `--host`; the live unit passes it, and `toc-web-proxy` sets `127.0.0.1` |
| `WEB_ADMIN_PROXY_HEADERS` | `0` | Dashboard | Default for `--proxy-headers`: believe `X-Forwarded-For`/`-Proto` from the addresses below |
| `WEB_ADMIN_FORWARDED_ALLOW_IPS` | `127.0.0.1` | Dashboard | Default for `--forwarded-allow-ips`: the proxies believed, addresses or CIDRs; never `*` |
| `WEB_ADMIN_HOST_STATUS` | `0` | Dashboard | Enables authenticated, read-only host resources, fixed-unit systemd status, boot history, repository metadata, and bounded operational journals |
| `TOC_REPOSITORY_ROOT` | repository root | Dashboard | Fixed checkout inspected by host status; not controllable through the API |
| `TOC_DEPLOYED_COMMIT_FILE` | `deployed-commit` beside `--log-file` | Dashboard | Fixed deployment marker read by host status (`toc-deploy` writes `log/deployed-commit`) |
| `TOC_HOST_SERVICE_UNITS`, `TOC_HOST_TIMER_UNITS`, `TOC_HOST_JOURNAL_UNITS` | the `toc-*` units in `deploy/windows-vm/` | Dashboard | Space- or comma-separated systemd units host status reports on |
| `WEB_ALLOWED_ORIGINS` | unset | Dashboard | Additional comma-separated origins allowed to open browser WebSockets |
| `TOC_UID` | host user/`1000` | Docker entrypoint | Runtime UID for writable bind mounts |
| `TOC_GID` | host group/`1000` | Docker entrypoint | Runtime GID for writable bind mounts |
| `QUEUE_PATH` | `area/webadmin.queue` | Dashboard | Queue used to communicate with `merc` |
| `LOG_FILE` | `log/toc.log` | Dashboard | Log file used by tail endpoints |
| `EVENT_LOG_FILE` | `log/webadmin-events.tsv` | Dashboard | Server Info and WizInfo activity file |
| `AREA_PATH` | `area` | Dashboard | Area data parsed for browsing and health |
| `BACKUP_PATH` | `backups` | Dashboard | Archive directory listed by the API |
| `PLAYER_PATH` | `player` | Dashboard | Player files parsed by player endpoints |

The Docker entrypoint supplies absolute queue and log paths on its command line.
Command-line arguments override the matching dashboard environment defaults.

With the checked-in Compose file, changing `MUD_PORT` or `WEB_ADMIN_PORT` in
`.env` changes only the host-facing port; internal ports remain 9000/9001 so the
dashboard bridge stays aligned. Hosts running the image directly without
Compose must keep internal `PORT` and `MUD_PORT` aligned.

### Dashboard Command-Line Arguments

```text
python -m webadmin.server [options]

--host <address>          default WEB_ADMIN_LISTEN, else 0.0.0.0
--port <number>           default 9001
--mud-host <address>      default MUD_HOST or 127.0.0.1
--mud-port <number>       default MUD_PORT or 9000
--queue <path>            default area/webadmin.queue
--log-file <path>         default log/toc.log
--area-path <path>        default area
--backup-path <path>      default backups
--player-path <path>      default player
--proxy-headers           default WEB_ADMIN_PROXY_HEADERS, else off
--forwarded-allow-ips <l> default WEB_ADMIN_FORWARDED_ALLOW_IPS, else 127.0.0.1
```

Run the module from the repository root when using relative defaults.

### Behind A Reverse Proxy

The live host serves the website through Caddy at `https://timesofchaos.com`
(`deploy/windows-vm/Caddyfile`), with the dashboard bound to `127.0.0.1:9001`
behind it. Any proxy on the same machine works the same way:

- Bind the dashboard to loopback (`--host 127.0.0.1`) so nothing reaches it
  but the proxy, and serve the proxy over HTTPS only: the admin token travels
  in `X-Admin-Token` and the first WebSocket message.
- Turn on `--proxy-headers` (`WEB_ADMIN_PROXY_HEADERS=1`). Every request then
  comes from the proxy's address, so without it the game bridge's PROXY line
  names `127.0.0.1` for every web player -- an address the game's connection
  guard and login lockouts exempt -- and same-origin checks see `http` where
  the browser used `https`. With it, `X-Forwarded-For` (read from the nearest
  hop back) and `X-Forwarded-Proto` are believed only from the
  `--forwarded-allow-ips` addresses (`127.0.0.1` by default; `*` is refused).
  The proxy must replace a client's own `X-Forwarded-For`, as Caddy does by
  default.
- The loopback auto-unlock is refused in proxy mode, and for any request that
  carries `X-Forwarded-For`, `X-Forwarded-Proto`, `X-Forwarded-Host`,
  `X-Real-IP` or `Forwarded` even when proxy mode is off, because through a
  local proxy every visitor would look local. It reads the TCP peer, never
  the forwarded address. Use the admin token.
- Pass the `Host` header through unchanged (Caddy's default): the dashboard
  compares it with the browser's `Origin`, and WebSockets must be upgraded
  through (`/ws`, `/ws/logs`, `/ws/events`).

Off by default, so a dashboard with no proxy in front believes no header.
uvicorn's own forwarded-header handling, on by default for loopback, is
turned off by the dashboard so the true peer is kept.

## Persistent Data And Permissions

The Docker build context excludes player, god, hero, corpse, log, backup, and
`.env` data, the `state/` folder, and the runtime files the game writes into
`area/` (reports, notes, bans, max-load counts). Runtime images therefore
contain code and an empty world's mount points rather than the host's private
files. Legacy hashes still exist in public Git history and must not be treated
as private credentials. Container-local changes disappear when a container is
replaced, so the checked-in Compose file persists every path the game writes,
all under one folder outside the checkout:

```text
./state/area     -> /app/area      the live world and its runtime files
./state/player   -> /app/player
./state/gods     -> /app/gods
./state/heroes   -> /app/heroes
./state/corpse   -> /app/corpse
./state/log      -> /app/log
./state/backups  -> /app/backups
```

Installs from before 2026-10-21 mounted `./player`, `./gods` and the rest
straight from the checkout -- which git tracks, so `update` refused after the
first save -- and kept `/app/area` inside the container, where each rebuild
lost it. The launchers move both into `state/` on the first start.

Do not mount the entire repository over `/app`; that can hide the built image
and create confusing version skew.

The entrypoint starts as root only long enough to align the image's `toc`
account with `TOC_UID`/`TOC_GID` and prepare bind mounts, then immediately
re-executes through `gosu` as that unprivileged account. The Unix installers
record `id -u` and `id -g`; Windows uses Docker Desktop-compatible `1000:1000`
defaults. If mounts remain unwritable, fix host ownership/ACLs instead of
running the game process as root. Inspect effective IDs with:

```bash
docker run --rm toc2026 id
docker compose --project-directory . -f docker/compose.yml exec game id
```

Never solve a permissions problem with world-writable player files.

## Backup Model

ToC has two local backup layers:

1. **Player snapshots:** each save copies the player file to
   `player/versions/<Name>/`, at most one a minute, and milestones are taken
   before every death, remort, deletion, staff change and restore. Ordinary
   copies are kept every one for a day, the newest of each hour for a week and
   the newest of each day for a year; milestones every one for 90 days and the
   newest 100 of each kind for ever. See [Player Backups](player-backups.md).
2. **Player archives:** the running game creates a timestamped `tar.gz` archive
   every four hours and a daily archive every 24 hours, each proven whole
   before it replaces anything. Past the newest six, archives older than 30
   days are pruned, then the oldest beyond a 4 GB budget
   (`TOC_BACKUP_KEEP`, `TOC_BACKUP_DAYS`, `TOC_BACKUP_BUDGET_MB`).

Immortal commands:

```text
backup                 show the next scheduled archive times
backup now             create the four-hour style archive immediately
backup daily           create the daily archive immediately
prestore <player>      list numbered player snapshots
prestore <player> <n>  restore a selected snapshot (n is a list number or a stamp)
prestore <player> <n> stash
                       put back only that snapshot's stash
```

`prestore` validates the selection, protects the current file with a safety
copy, and replaces through a temporary file. Follow its live output and ensure
the affected player is disconnected before restoration.

`prestore <player> <n> stash` restores the stash alone, added to what the
stash holds now, and leaves levels, gear and gold as they are; the player
may stay online. A snapshot listed as "before death" holds the stash at
the moment of death.

### Off-Host Backup

Local snapshots do not protect against host loss, ransomware, disk corruption,
or accidental deletion of the whole project. Back up at least:

```text
player/
gods/
heroes/
corpse/
backups/
area/ and data/ if the host has unpublished world changes
.env or a separately managed replacement secret
```

Encrypt the backup because player files contain password hashes, IP/history
fields, and gameplay data. Keep more than one retention tier and perform a test
restore on a non-production copy. (The live `timesofchaos.com` host is the
deliberate exception: by the owner's decision its state is pushed in plaintext
to the public repository and a private mirror within seconds of every save,
with no encrypted copy; see [disaster-recovery.md](disaster-recovery.md).)

### Archive Restore Procedure

For an installed copy, `./toc.sh backup` and `./toc.sh restore <archive>` do
all of this for `.env` and the whole `state/` folder. By hand:

1. Announce maintenance and stop the Compose service.
2. Copy the current `player/` directory to a separate safety location.
3. Extract the selected archive into a new staging directory, not directly over
   production.
4. Inspect the archive's paths and compare the staged player count and recent
   files with expectations.
5. Replace only the intended data, preserving ownership and permissions.
6. Start the server and verify logins, `diagnostics`, and recent character
   state before declaring the restore complete.

Archive layout is produced by running `tar` from `area/` against `../player`.
Always inspect with `tar tzf <archive>` before extracting because `tar`
normalizes parent-path components differently across implementations.

## Native Linux Deployment

`./install.sh --native` is the supported native installation: it installs the
packages, builds, loads the world in a scratch copy, creates a virtualenv for
the dashboard in `state/venv`, runs the game from `state/` (never the
checkout), and installs `timesofchaos-game.service` and
`timesofchaos-web.service` on a systemd host. `./toc.sh update` builds and
checks the new version while the old one runs and stops it only for the copy.
The manual steps below remain for development and hand-built hosts.

### Build

```bash
sudo apt update
sudo apt install build-essential libcrypt-dev zlib1g-dev python3 python3-venv
git clone https://github.com/jeremydbean/toc2026.git
cd toc2026
make clean
make
cd area
../merc --check-area
cd ..
```

Run once in the foreground:

```bash
cd area
../merc 9000
```

Run with the checked-in restart/log wrapper:

```bash
./startup.sh 9000
```

`area/startup.sh` delegates to the root `startup.sh`, for hosts that launched
from `area/`. Use `startup.sh` directly in new service definitions.

The retired root names `startup`, `install`, `cleanup` and `refresh` were
removed on 2026-11-12. Use `startup.sh`, `install.sh`, `make clean`, and
`bash scripts/validate.sh build` (a clean build plus native area validation)
in their place.

### systemd Example

Install the repository at `/opt/toc2026`, create an unprivileged `toc` account,
make the runtime directories writable by that account, and create
`/etc/systemd/system/toc2026.service`:

```ini
[Unit]
Description=Times of Chaos MUD
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=toc
Group=toc
WorkingDirectory=/opt/toc2026
ExecStart=/opt/toc2026/startup.sh 9000
Restart=on-failure
RestartSec=10
LimitNOFILE=4096

[Install]
WantedBy=multi-user.target
```

Then:

```bash
sudo systemctl daemon-reload
sudo systemctl enable --now toc2026
sudo systemctl status toc2026
sudo journalctl -u toc2026 -f
```

`startup.sh` already restarts `merc`; the systemd restart policy covers failure
of the wrapper itself. Run the dashboard as a separate restricted service, or
use Docker for the combined deployment.

## Native Dashboard Installation

From the repository root:

```bash
python3 -m venv .venv
. .venv/bin/activate
python -m pip install --upgrade pip
python -m pip install -r webadmin/requirements.txt

export WEB_ADMIN_TOKEN="$(openssl rand -hex 32)"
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

Use a process supervisor for production. Ensure the dashboard and game share
the same queue path and filesystem. The queue is local inter-process
communication, not a network message bus.

## Dashboard API Reference

### Authentication

Browser staff sessions authenticate by signing into a website account linked
to a level 60+ immortal (the dashboard no longer has a token box; see
[Website Accounts](website-accounts.md)). Scripts and automation continue to
authenticate against protected HTTP routes with:

```text
X-Admin-Token: <WEB_ADMIN_TOKEN>
```

If no token is configured, token-authenticated HTTP routes return `503`. A
wrong token returns `403`. The protected log and server-activity WebSockets
accept a connection and authenticate either via the signed-in staff session
cookie or this JSON message within five seconds:

```json
{"type":"auth","token":"<WEB_ADMIN_TOKEN>"}
```

The token is never placed in the WebSocket URL or reverse-proxy access log.

Example:

```bash
curl -H "X-Admin-Token: $WEB_ADMIN_TOKEN" \
  http://127.0.0.1:9001/api/backups
```

### Publicly Reachable Browsing Routes

These routes do not check the admin token:

| Method and path | Purpose |
|---|---|
| `GET /` | Dashboard application |
| `GET`/`HEAD /api/health` | Game/dashboard process and port health |
| `GET`/`HEAD /api/ready` | 200 only while the game's loop answers MSSP, 503 otherwise -- for an uptime monitor |
| `GET`/`HEAD /api/ops-summary` | The host's redacted backup and self-healing verdict (`toc-ops-summary`): 200 when `ok` and fresh, 503 otherwise; `?only=<checks>` judges just those |
| `GET /api/help`, `GET /api/help/{topic}` | Player help topics |
| `GET /api/changes` | The game's CHANGES list (staff entries only with a valid token) |
| `GET /api/directions` | Travel routes from the Oak Tree Square |
| `GET /api/leveling` | Leveling guide for a level |
| `GET /api/config` | Dashboard version and non-secret capability flags |
| `GET /api/stats` | Parsed world totals |
| `GET /api/area_health` | Area-health summary and findings |
| `GET /api/mobs` | Mobile list/search |
| `GET /api/mobs/{vnum}` | Mobile detail |
| `GET /api/rooms` | Room list/search |
| `GET /api/rooms/{vnum}` | Room detail |
| `GET /api/areas` | Area list |
| `GET /api/areas/{filename}/map` | Computed area map |
| `GET /api/objects` | Object list/search |
| `GET /api/objects/{vnum}` | Object detail |
| `GET /api/best_gear` | Class/race/level gear ranking |
| `WS /ws` | Browser-to-MUD bridge |

`GET /api/best_gear` requires `class_name`; optional query parameters are
`race_name` (default `human`), `level` (default `50`), and `limit` (default `5`,
maximum `50`). Example:

```text
/api/best_gear?class_name=warrior&race_name=dwarf&level=40&limit=10
```

The response has one key for each of the eighteen slots the game equips,
named and ordered as the equipment view shows them, and a slot nothing fits
is present with an empty list. The second of each pair (Right Finger, Neck
(2nd), Right Wrist) is ranked without the first one's top pick, so the best
two are different items. The page shows the top pick for every slot first,
then the ranked alternatives. Every item the class could wear at that level
is ranked **if a mob carries or wears it** (so the pick is actually
obtainable, not a unique or quest-only piece), including ones with no
bonuses:
an armour piece scores its own AC (multiplied the way `apply_ac()` does,
three times on the body and twice on the head, legs and about the body),
lights are listed under Light by item type, and a positive save counts
against an item, because a lower save is the better one.

List endpoints accept bounded pagination. `GET /api/mobs` and
`GET /api/rooms` accept `limit`, `offset`, and `q`; `GET /api/objects` accepts
`limit`, `offset`, and its existing filters, including `name`. The response
header `X-Total-Count` contains the full matching count.

The game bridge is public at the application layer, so restrict the entire
dashboard listener at the network/proxy layer unless browser game access is
intentionally available to players.

### Token-Protected Operational Routes

| Method and path | Purpose |
|---|---|
| `GET /api/auth/check` | Validate the supplied token |
| `GET /api/admin/status` | Read runtime, queue-count, backup, save, and activity-file metadata |
| `GET /api/host/status` | Read opt-in host resources, allowlisted systemd state, boot history, repository state, and bounded operational journals |
| `GET /api/host/resources` | Read the lightweight live CPU, memory, swap, network, disk, temperature, load, and uptime sample |
| `GET /api/logs?lines=200` | Tail 1-5,000 log lines |
| `WS /ws/logs` | Stream logs after first-message authentication |
| `GET /api/events?limit=200` | Return 1-1,000 Server Info and WizInfo events |
| `WS /ws/events` | Stream Server Info and WizInfo events after authentication |
| `GET /api/players` | List valid player save files |
| `GET /api/player/{name}` | Parse a player score, affects, skills, and equipment |
| `POST /api/wizinfo` | Queue an in-game staff broadcast |
| `POST /api/command` | Queue an immortal command |
| `POST /api/backup` | Queue a player archive backup |
| `GET /api/backups` | List up to 100 backup archives |
| `POST /api/shutdown` | Queue an intentional shutdown |
| `POST /api/reload` | Reparse dashboard area data after validation |
| `GET /api/host/actions`, `POST /api/host/actions` | List and request the live host's fixed maintenance actions (only where `toc-host-action` is installed; see [disaster-recovery.md](disaster-recovery.md)) |
| `GET /api/channels` | Public channel history from `log/channels.tsv` |
| `GET /api/logins` | Login journal |
| `GET /api/dungeons`, `GET /api/dungeons/report` | Dungeons (read-only): the switch, open runs by serial, recent runs from `log/dungeons.tsv`, tuning defaults beside live overrides; the report is `tools/dungeon_report.py`'s flags and drift |
| `POST /api/announce` | Queue an announcement to every player online |

`POST /api/reload` swaps the dashboard parser only after the new parse has no
critical area-health findings. It does **not** reload the live C server's world.
World changes require the appropriate game reboot/restart procedure.

`GET /api/host/status` and `GET /api/host/resources` are disabled with HTTP 503
unless `WEB_ADMIN_HOST_STATUS=1`. Neither accepts a browser-selected command,
unit, file, or journal scope. The resource endpoint avoids systemd, Git, and
journal subprocesses so the visible Host Status page can poll it every five
seconds; the browser holds only the latest 60 samples and writes no history to
disk. The full snapshot's journal panes need the web service to hold
read-only `systemd-journal` group membership; that does not grant sudo, root
file access, or arbitrary shell execution.

`POST /api/command` is equivalent to a high-impact administrative console.
Protect the token as an immortal credential and do not expose the route through
a public browser session without TLS.

## Monitoring And Health

### Container Checks

```bash
docker compose --project-directory . -f docker/compose.yml ps
docker compose --project-directory . -f docker/compose.yml logs --tail 200 game
docker stats toc2026_game
docker compose --project-directory . -f docker/compose.yml exec game ps -ef
```

### HTTP Health

```bash
curl -fsS http://127.0.0.1:9001/api/health
curl -fsS http://127.0.0.1:9001/api/stats
```

The health endpoint reports process/port observations. A successful HTTP
response does not prove players can authenticate or the entire world booted
without data errors; check `log/toc.log` and perform a real client smoke test.

### In-Game Diagnostics

Immortals can use:

```text
diagnostics
backup
memory
sockets
```

`diagnostics` reports boot time, world totals, descriptor counts, list health,
active mobiles, and backup schedule. The exact command set is trust-level
dependent; see [Operator Guide](operator-guide.md).

### New-Player Notices

When a new player finishes a sitting -- QUIT, a lost connection, or a
restart while they were on -- the game writes a summary to `area/notify/`
and the dashboard sends it by email or webhook, then removes the file.
"New" means no remorts, not staff, and under five hours played before the
sitting (`TOC_NEWPLAYER_HOURS` in the game's environment; `0` turns it off).
A lost link is told at once; the autoquit that follows is told only if they
came back and played on.

Each notice has the character's race, class and level change, session and
total time, experience, kills, deaths, quests, the areas they were in and for
how long, where they ended, commands typed and refused, the words the game did
not know, tutorial steps done, the Mud School diploma, achievement points and
coin by source.

`area/notify/` is never pushed by the state sync and the deploy leaves it be.
Until somewhere to send is configured the files wait (200 at most). Set it in
`/etc/toc/web.env` -- see `deploy/windows-vm/newplayer-notify.env.example` --
and restart `toc-web`. Oracle Cloud blocks outbound port 25, so email goes
over submission (587 with STARTTLS, or 465); a webhook (Discord, Slack, ntfy
or plain JSON) goes over HTTPS. To check without waiting for a player:

```bash
cd /srv/toc/current
sudo -u toc /srv/toc/venv/bin/python -m webadmin.newplayer_notify \
    --env-file /etc/toc/web.env --test
```

A send that fails is tried again, backing off to an hour; after twelve tries
the file moves to `area/notify/failed/`.

## Updating A Running Host

For an installed copy, `./toc.sh update` is the whole procedure: it refuses
a checkout with local code changes, fast-forwards it, then pulls the matching
image (Docker) or builds and loads the new world while the old game runs
(native), and restarts. `state/` is never touched. The manual procedure for
hand-managed hosts:

Use a maintenance window for code or area changes.

1. Review release notes and local changes with `git status`.
2. Run `backup now` and verify a new archive exists.
3. Copy mutable data off-host or take a host snapshot.
4. Stop the service.
5. Fetch/update code without overwriting local unpublished changes.
6. Run the full validation suite.
7. Rebuild the image or native binary.
8. Start in the foreground or inspect logs immediately.
9. Test a player login, world movement, save, dashboard health, and backup list.

Docker example for a clean tracking branch:

```bash
git fetch origin
git pull --ff-only
bash scripts/validate.sh
docker compose --project-directory . -f docker/compose.yml build --pull
docker compose --project-directory . -f docker/compose.yml up -d
docker compose --project-directory . -f docker/compose.yml logs -f --tail 200 game
```

Do not update a dirty production checkout blindly. Preserve local area work on
a branch or in a separate deployment artifact before changing revisions.

### Rollback

Keep the previous image tag or release directory until the new version has
passed login/save tests. Roll back code and world data together when their
formats changed. Restore player data only when the failed deployment actually
modified it; otherwise retain the newest valid character files.

## Firewall Baseline

Example with UFW when port 9000 should be public and dashboard access comes
through SSH/VPN:

```bash
sudo ufw default deny incoming
sudo ufw default allow outgoing
sudo ufw allow OpenSSH
sudo ufw allow 9000/tcp
sudo ufw enable
```

Do not add a public 9001 rule merely to expose administration. If you also run
the TLS player port (nginx stream -> loopback `TOC_TLS_BACKEND_PORT`, see
[SECURITY.md](../.github/SECURITY.md)), allow `9443/tcp` as well. If remote users
need the browser client, publish it through an HTTPS reverse proxy that forwards
WebSocket upgrades and applies suitable access controls (`sudo ufw allow 80/tcp`
and `443/tcp` for it; see "Behind A Reverse Proxy"). If a specific
administration network must reach it directly, scope the allow rule to that
source and still use TLS.

## ARM

The published image is built for amd64 and arm64, and a native install builds
on any 64-bit ARM Linux (`./install.sh --native` uses less memory than Docker
on a small board). On a memory-limited machine build with one compiler process
(`make -j1`) and install binary Python wheels
(`pip install --only-binary=:all: -r webadmin/requirements.txt`). The live
server itself is an Oracle Cloud ARM instance: see
[oracle-arm-hosting.md](oracle-arm-hosting.md) and
[disaster-recovery.md](disaster-recovery.md).

## Troubleshooting

### Port Already In Use

```bash
docker compose --project-directory . -f docker/compose.yml ps
sudo ss -ltnp | grep -E ':9000|:9001'
```

Stop the conflicting service or change both the host mapping and corresponding
environment value. Do not change only one side of a `host:container` mapping.

### Game Starts From The Wrong Directory

The C server expects `area/` as its working directory. Correct native forms:

```bash
cd area
../merc 9000
# or, for CMake:
../bin/rom 9000
```

Running `./merc` from inside `area/` is wrong for the current Make output.

### Areas Fail To Load

Run:

```bash
cd area
../merc --check-area
cd ..
python3 scripts/check_parser.py
python3 scripts/check_exits.py
python3 scripts/check_resets.py
python3 scripts/check_shops.py
python3 scripts/area_lint.py --fail-on critical --limit 100
```

Confirm the file is listed in `area/area.lst`, uses Latin-1-compatible content,
has valid sections, and does not collide with existing vnums.

### Dashboard Returns 503 On Admin Actions

`WEB_ADMIN_TOKEN` is unset in the dashboard process. Set it, recreate/restart
the service, and provide the same value through `X-Admin-Token`.

### Dashboard Returns 403

The provided token differs from the process environment. Check for trailing
whitespace, an old browser-stored token, a changed `.env`, or a container that
was not recreated after configuration changed.

### Dashboard Shows Stale World Data

Use the protected dashboard reload after validating files, or restart the
dashboard. Remember that this only refreshes dashboard parsing. Reboot `merc`
to load area changes into the game.

### Bind-Mount Permission Errors

Inspect `docker compose --project-directory . -f docker/compose.yml exec game
id` (from the checkout's root) and host ownership. On SELinux hosts, apply the
appropriate container volume label (`:Z` for a private bind mount) according to
local policy. Do not disable SELinux globally or make player files
world writable.

### Update Refuses: "this checkout has local code changes"

The launcher found edits to tracked code. Commit or stash them. Game data is
not counted: an installation from before the `state/` folder that still has
modified `player/` files in the checkout is moved and restored automatically.

### An Older Docker Install Lost Its Notes Or Max-Load Counts

Before 2026-10-21 the live world lived inside the container and each rebuild
replaced it. The current launchers copy it out of the old container into
`state/area` before replacing it; anything lost in earlier rebuilds is not
recoverable from the host.

### Container Reappears After Shutdown

`restart: unless-stopped` restarts a cleanly exited container. Use
`./toc.sh stop` (or, from the checkout's root,
`docker compose --project-directory . -f docker/compose.yml stop`) or change
the deployment's restart policy to match the desired in-game shutdown
semantics.

### Backups Are Empty Or Missing

Confirm `backups/` (`state/backups/` in an installed copy) is writable, `tar` and `find` exist in the runtime, the game
has reached its scheduled interval, and logs contain no `do_backup` errors.
Trigger `backup now`, then inspect both the in-game response/log and host
directory.

### Player Cannot Log In After Restore

Stop repeated attempts, preserve the current file, compare the restored player
name/capitalization and file permissions, and inspect the safety snapshot. Use
`prestore` for a single character when possible rather than extracting an
entire archive over a running server.

## Related Documentation

- [Operator Guide](operator-guide.md)
- [Developer Guide](developer-guide.md)
- [Validation And Area Health](validation-and-area-health.md)
- [Security](../.github/SECURITY.md)
- [README](../README.md)
