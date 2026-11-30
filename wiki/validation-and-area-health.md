# Validation and Area Health

This guide explains the ToC validation stack: what to run locally, what CI runs, what the area-health severities mean, and where to start when something fails.

## Quick Start

From PowerShell on Windows:

```powershell
.\scripts\validate.ps1
```

From Linux, macOS, or WSL:

```bash
bash scripts/validate.sh
```

Run the optional live-start smoke test when a change touches startup, the game loop, sockets, backups, or area loading:

```powershell
.\scripts\validate.ps1 -RunSmoke
```

```bash
RUN_SMOKE=1 bash scripts/validate.sh
```

## Prerequisites

Windows validation uses both Windows Python and WSL:

- WSL distro with `gcc`, `make`, and `libcrypt` development support
- Python 3.9+ in the Windows checkout
- Python dependencies installed from both requirement files

```powershell
.\.venv\Scripts\python.exe -m pip install -r webadmin\requirements.txt -r scripts\requirements.txt
```

Linux, macOS, WSL, and CI use the Bash runner:

```bash
python3 -m pip install -r webadmin/requirements.txt -r scripts/requirements.txt
```

## Full Validation Scripts

### `scripts/validate.ps1`

Use this from PowerShell at the repository root. It:

- maps the Windows checkout path to `/mnt/<drive>/...`
- runs C build steps in WSL
- runs Python checks and unit tests from the Windows checkout
- accepts `-Distro <name>` when your WSL distro is not named `Ubuntu`
- accepts `-RunSmoke` and `-SmokePort <port>` for a short live server smoke test

Example:

```powershell
.\scripts\validate.ps1 -Distro Ubuntu -RunSmoke -SmokePort 9999
```

### `scripts/validate.sh`

Use this from Linux, macOS, WSL, containers, and CI. It takes one argument --
`quick` (the checks that need no compiler; CI's `quick` job), `build` (the
strict build and the checks that need its binary; CI's `build` job) or `all`
(both, then every test module; the default) -- and accepts:

- `PYTHON=/path/to/python` to choose a Python interpreter
- `TOC_STRICT_CONVERSION=1` to make the strict warnings errors, as CI does
- `RUN_SMOKE=1` to run the live startup smoke test
- `SMOKE_PORT=9999` to choose the smoke-test port

Example:

```bash
PYTHON=python3 RUN_SMOKE=1 SMOKE_PORT=9999 bash scripts/validate.sh
```

## What The Suite Runs

| Step | Command or behavior | Purpose |
|------|---------------------|---------|
| Strict C build | `make clean && make WARNFLAGS=...` | One clean C17 build under the project strict-warning set (`validate.ps1` still builds twice, default then strict) |
| Area validation mode | `cd area && ../merc --check-area` | Boots the world database and exits without listening on a port |
| Recovery and iterator | `tests/test_game_recovery.sh`, `tests/test_list_iterator.c` under ASan/UBSan | The recovery script's failure paths and the list iterator's deferred free |
| Optional smoke | `timeout 25s ../merc <port>` | Confirms the server can start and remain alive briefly |
| Python syntax | `python -m py_compile ...` | Catches import and syntax errors in admin/helper scripts |
| Generated assets | `scripts/build_mudlet_package.py --check`, `scripts/build_seasonal_areas.py --check` | The Mudlet package and starter map, and the holiday area copies, match their sources |
| Legacy area checks | `scripts/check_parser.py`, `scripts/check_exits.py`, `scripts/check_resets.py`, `scripts/check_shops.py` | Validates basic parser counts and cross-reference integrity |
| Area-health lint | `scripts/area_lint.py --fail-on critical` | Catches structural area issues with severity tiers |
| Unit tests | `scripts/test-parallel.sh` (`all` only) | Every test module, across every core |
| Whitespace check | `git diff --check` (not `log/` or player state) | Catches trailing whitespace and patch formatting problems |

## Focused Commands

Load all area files without opening a socket:

```bash
cd area
../merc --check-area
```

Run only area-health lint:

```bash
python scripts/area_lint.py --fail-on critical --limit 20
```

Emit full JSON for tooling:

```bash
python scripts/area_lint.py --json > area-health.json
```

Audit the help against the game -- every command and learnable skill has a
page its user can read, no keyword is shared by accident, the class level
tables match `src/const.c`, and KEYWORDS is current:

```bash
python3 tools/help_audit.py                   # exit 1 on any finding
python3 tools/help_audit.py --write-levels    # regenerate the level tables
python3 tools/help_audit.py --write-keywords  # regenerate HELP KEYWORDS
```

It reads the help through `webadmin/help_index.py`, the same reader the
website and the Oracle use, which follows `area.lst` (then
`built/built.lst`) order and `do_help`'s exact-then-prefix lookup.
Intended exceptions live in `data/help_coverage.json`, each with a reason;
a shared keyword is either an alias or a staff/public split, and a split's
staff page must come first in the load order or staff never see it.
`tests/test_help_audit.py` runs it, and `tests/test_help_live.py` checks
the game's own HELP picks the same pages.

Fail on warnings too when doing cleanup work:

```bash
python scripts/area_lint.py --fail-on warning --limit 100
```

## Area-Health Severity Model

The linter is intentionally tiered. The repository should stay at zero critical issues. Warnings and info findings are still valuable, but many reflect legacy world-design patterns and can be cleaned up gradually.

Connectivity follows valid exits across area-file boundaries, teleport-room destinations, reset portal objects, movement manipulation objects (`climb`, `crawl`, and `jump`), and active `spec_pet_shop_owner` links to the shop's `vnum + 1` storage room. Rooms whose isolated group is entirely marked jail, private, solitary, implementor-only, or gods-only are reported as informational restricted rooms. Other code-driven transfers and unmarked staging rooms remain warnings because the area data does not prove how players reach them.

The parser accepts the same room-bitvector forms as the C loader, including letters (`DM`), decimal masks (`524`), and additive pipe syntax (`8|4096`). This matters for both connectivity and restriction classification.

Files in `area.lst` that contain only `#HELPS` or `#SOCIALS` are loader data files, not empty world areas, and are excluded from empty-area findings.

### Critical

Critical issues should block build, deploy, or merge decisions.

| Code | Meaning |
|------|---------|
| `missing-area-file` | A `.are` file is listed in `area/area.lst` but does not exist |
| `area-parse-error` | The Python area parser failed while reading an area file |
| `duplicate-vnum` | A mob, object, or room vnum is defined more than once |
| `exit-target-missing` | A room exit points to a positive room vnum that is not loaded |

### Warning

Warnings usually indicate bad data or design drift. They should be reviewed before large content releases.

| Code | Meaning |
|------|---------|
| `unparsed-area` | A listed file did not produce an area record |
| `area-has-no-content` | A file with an `#AREA` header has no parsed mobs, objects, or rooms |
| `disconnected-area-rooms` | An area spans more than one disconnected travel group after known exits, teleports, portals, and travel objects are included |
| `exit-target-invalid` | A room exit uses zero or another unsupported non-positive destination |
| `mob-level-outlier` | A mob level is outside the expected 0 to 100 range |
| `object-level-outlier` | A takeable object's level is outside the expected `-1` to 100 range; `-1` derives level from its carrier |

### Info

Info findings are cleanup candidates and are not deployment blockers by default.

| Code | Meaning |
|------|---------|
| `area-has-no-rooms` | An `#AREA` file intentionally contains mobs or objects but no rooms |
| `exit-placeholder` | A descriptive, non-traversable exit deliberately uses destination `-1` |
| `restricted-isolated-rooms` | A disconnected group is entirely protected by jail/private/solitary/staff-only room flags and is intentionally kept visible for review without warning severity |
| `one-way-exit` | A room exits to another room without a direct reverse exit |
| `mob-has-no-spawn` | A mob exists in area data but has no reset spawn room |
| `object-has-no-source` | An object has no room or spawned-mobile source, including through its full container-reset chain |
| `static-object-level-outlier` | A non-takeable scenery object has an unusual but gameplay-irrelevant level |

## Current Disconnected-Room Review

The baseline, recounted on 2026-11-30, is 102 listed area entries, 2,509 mobiles, 3,767 objects, and 7,766 rooms, with 0 critical, 12 warning, and 1,697 informational findings. Most of the informational growth since the first Hyrule pass is source-less objects the generated Hyrule guardians drop at kill time rather than through area resets (see the baseline notes in `AGENTS.md` for the exact arithmetic). The topology review earlier reduced the warning-level baseline from 21 areas to 11 without hiding unexplained rooms; the current 12 is that plus one later disconnected group. Operational pet storage, hardcoded/private rooms, jails, staff quest staging, and solitary rooms are now inferred or reported at info severity. The broken `#65` self-loop was repaired between `connect.are` and Hell room `#13418`, and Marilyn now uses the pet-shop special required by Solace's bird factory.

The Python tools report 102 entries from `area.lst`, while the native validator reports 95 indexed areas. This is expected: seven list entries (`commands`, `routelist`, `skills`, `spells`, `masters`, `toc`, `social`) are help/social data files with no `#AREA` record. The 95 includes the `custom.are` builder workshop; the C loader creates a separate online-building area only when `area.lst` does not list that file.

The remaining warnings have distinct causes and should not be bulk-suppressed:

| Area | Isolated room(s) | Evidence and next decision |
|------|------------------|----------------------------|
| `chess.are` | `24373-24375` | The Joker's Teacup is a closed three-room loop. An older unlisted `c.are` has a teacup object, but the active area has no object, reset, portal, or code path into the loop. Restore the encounter deliberately or remove the stale rooms. |
| `connect.are` | `67`, `68` | Comments identify Consortium-to-Underdark and Istari-to-High-Tower links. `consortium.are` and `istari.are` are not loaded by `area.lst`, so these are currently orphaned connector halves. |
| `grove.are` | `8999` | The room describes a fatal fall but has no entry, exit, deathtrap flag, teleport metadata, reset, or code reference. Decide whether it is a real death destination or dead content. |
| `kerofk.are` | `8774` | The description explicitly calls this an accidental history room. It is unmarked, so random teleport can expose it; mark it restricted if it is builder-only, or document it as an intentional teleport Easter egg. |
| `mid_ruin.are` | `5721-5723`, `5738`, `5700`, `5708`, `5732` | This mixes a rubble-sealed but populated guild wing, a mobile work room, a collapsed-stair trap, and an obsolete pet-store room. Each needs a separate keep/restore/remove decision. |
| `newthalo.are` | `9631`, `9778` | Room `9631` contains a mercenary, but `9630` is not a pet shop and has no pet-shop owner special. Room `9778` describes freefall death but has neither an entry nor a deathtrap flag. |
| `ofcol.are` | `5577` | Ravan's personal hideout contains a pet and explicitly has no exits, but lacks a private or staff-only flag. |
| `prison.are` | `20189` | Flar's personal warehouse has five object resets and no exits or access restriction. |
| `sewer.are` | `7130`, `7301` | Room `7130` describes north/drain travel but defines no exits. Room `7301` is an unfinished Realm of Silence entrance whose two descriptive exits both target `-1`. |
| `underdrk.are` | `25187` | This is an unmarked staging room for two tooth objects and their hidden-mob resets; no runtime code moves those objects elsewhere. |
| `valhalla.are` | `9996-9997`, `9998` | The wedding chapel/garden and Azlyn's room are event or personal spaces with no world entry and no private/staff-only flag. |

Re-run `python scripts/area_lint.py --fail-on warning --limit 100` after each world-design decision. A warning should disappear because a real route or explicit restriction was added, not because its vnum was placed on a silent allowlist.

## Web Admin Integration

The same area-health engine powers:

- the dashboard's Area Health tab
- `GET /api/area_health`
- `scripts/area_lint.py`
- unit tests in `tests/test_area_health.py`

Useful related endpoints:

| Endpoint | Authentication | Purpose |
|----------|----------------|---------|
| `GET /api/area_health` | No | Area-health summary and issues |
| `POST /api/reload` | Yes | Reparse dashboard area data |
| `GET /api/host/status` | Yes | Read opt-in, fixed-scope host and ToC service telemetry |
| `GET /api/host/resources` | Yes | Read an opt-in lightweight live host resource sample |
| `GET /api/backups` | Yes | List recent `*.tar.gz` backup archives |
| `GET /api/logs` | Yes | Tail the configured log file |
| `WebSocket /ws/logs` | Yes | Stream live logs after a JSON auth message |

Operational endpoints are disabled with HTTP 503 until `WEB_ADMIN_TOKEN` is configured. Once enabled, send it as:

```text
X-Admin-Token: your-token
```

The dashboard does not deploy; the live Oracle host is deployed by
`toc-deploy` and `toc-auto-deploy` (see
[disaster-recovery.md](disaster-recovery.md)).

## Backups And Diagnostics

The maintained deployment has three backup layers:

- Scheduled/admin archives: `backup` and web-admin backup actions create `backups/*.tar.gz` archives from `player/`. Each job first expires archives past the newest six that are older than 30 days (and the oldest past those six over a 4 GB budget), and starts none without room for it.
- Per-player snapshots: successful saves write snapshots under `player/versions/<Name>/`, at most one ordinary copy a minute (`PLAYER_SNAPSHOT_MIN_INTERVAL`), plus milestones (death, remort, restores and the rest). `snapshot_prune()` keeps every ordinary copy for a day, the newest of each hour for a week and of each day for a year, and a milestone for 90 days and the newest `PLAYER_MILESTONE_MAX` of its kind for ever. `prestore` bypasses throttling for its pre-change safety snapshot and atomically replaces the live file.
- Off-host state: `deploy/windows-vm/toc-state-sync`, started by
  `toc-state-sync.path` within seconds of a save and by its timer every
  minute, commits `player/`, `gods/`, `heroes/`, `corpse/`, the logs and the
  area runtime files to the public repository in plaintext, never
  force-pushed, then pushes the same commit to a private mirror. There is no
  encrypted copy (`AGENTS.md`, "Backups Say How They Went"). Check its
  receipts in `/var/lib/toc-state-sync/` and rehearse a restore
  (`wiki/player-backups.md`).

The `diagnostics` immortal command shows:

- boot time
- loaded area, room, mob index, and object index counts
- active descriptor count
- character and object list sizes
- active mob count
- next pfile and daily backup times

Use it after deploys, reloads, and backup-related changes.

## CI

`.github/workflows/validate.yml` runs on pushes to `main`, on pull
requests, every night, and by hand (Actions -> Validate -> Run workflow).
A `plan` job decides what a change needs (`scripts/ci/classify.py`):
documentation runs the cheap checks and any test that holds a document to
the code; the browser client, the dashboard and test modules run their own
tests; anything touching C, the world, the test harness, CI or deploy
policy runs everything -- the cheap `quick` checks, both builds, up to
fourteen duration-balanced test shards, the serial job and five sanitizer
shards. It
compares the change with the last commit on `main` whose `deploy-gate`
passed, so a documentation commit on top of failing code still runs that
code's full suite. The nightly run and a manual "full" run always run
everything.

`deploy-gate` is the verdict, and the one job the live host's auto
deployer reads: the plan must be the one this commit deserves, every job
it needed must have succeeded, and every module it selected must have run
once and passed. A full run takes about ten minutes; a documentation
commit about one. AGENTS.md ("Validation") has the details.

Keep CI green by running the relevant modules locally before pushing
(`scripts/test-parallel.sh <module>`), and `bash scripts/validate.sh quick`
for the cheap checks.

## Troubleshooting

### `merc --check-area` fails

Check the final loader output first. This usually means a C loader-level issue: malformed area syntax, missing sections, duplicate runtime assumptions, or code that crashes during `boot_db()`.

### `area_lint.py` reports critical issues

Fix critical issues before treating warnings or info findings. Start with parse errors and duplicate vnums because they can hide later findings.

### PowerShell validation cannot find WSL

Check your distro name:

```powershell
wsl -l -v
```

Then pass it explicitly:

```powershell
.\scripts\validate.ps1 -Distro YourDistroName
```

### Python API tests skip or fail

Install both requirement files into the Python environment you are using:

```bash
python -m pip install -r webadmin/requirements.txt -r scripts/requirements.txt
```

### Backup browser is empty

The web admin lists `*.tar.gz` files under `BACKUP_PATH`, defaulting to `backups`. Trigger a backup from the dashboard or in game with `backup now`, then refresh the Admin panel.

### Logs endpoint returns 403

`WEB_ADMIN_TOKEN` is set. Include `X-Admin-Token` for HTTP log, backup, player,
and operational routes. For `/ws/logs`, send
`{"type":"auth","token":"your-token"}` as the first WebSocket message; do not
place the token in the URL.

## Related Documentation

- [Developer Guide](developer-guide.md)
- [Area Building Guide](area-building-guide.md)
- [Web Admin Guide](web-admin-guide.md)
- [Hosting Guide](hosting-guide.md)
- [Operator Guide](operator-guide.md)
