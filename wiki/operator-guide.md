# Times of Chaos Operator Guide

This guide is for trusted immortals and people responsible for a running ToC
instance. It focuses on safe operating procedures rather than gameplay. Exact
command availability depends on trust level; use `wizhelp` and
`help <command>` while logged in.

## Operating Principles

`set char <name> hp <value>`, `mana <value>` and `end <value>` accept up to
`POOL_MAX` (1,000,000,000; `hp` from -10, the others from 0). Pools are
`int`, no longer 16-bit, so the old 30,000 ceiling is gone. Each sets the
character's permanent base (`perm_hit`, `perm_mana`, `perm_move`) to the
value, and the bonuses standing at that moment -- gear, spells, TITANIC --
stay on top of it (`pool_set_base`), as a reload would rebuild them; when a
bonus later comes off, the maximum falls back to exactly the base you set.
None of them refills the current pool; use `restore <name>` when a refill
is intended. `set char <name> move <value>` sets the current
movement only, and `maxmove <value>` (1 to `POOL_MAX`) the maximum alone,
clamping the current pool to it.

`set skill <name>` supports group buckets as well as individual skills
(2026-12-08): `regular [0-100]` (mortal levels 1–50 class/guild/race/weapon
skills, excluding psionics, hero-only abilities, and remort capstones),
`class [0-100]` (adds the character's class hero-tier abilities),
`psionics` / `psi [0-100]` (all psionic powers), `all [0-100]` (every playable
skill across classes, excluding internal `-1` engine entries like `petrify`,
`socket`, and `set bonus` and dead `phase`), and `reset` (sets all learned
skills to 0). The percentage defaults to 100, and skills outside the chosen
bucket stay untouched.

1. Protect player continuity before convenience. Back up before upgrades,
   restores, mass edits, or experimental commands.
2. Prefer in-game and dashboard operations over direct file edits.
3. Never edit an online player's file. The next save can overwrite the edit or
   combine states unpredictably.
4. Treat player files, logs, backups, IP data, and password hashes as sensitive.
5. Validate area data before every game reboot that will load it.
6. Keep the web dashboard private. An admin token protects operational routes,
   not every read endpoint.
7. Record who changed what, when, why, and how it was verified.

## Trust And Command Discovery

Normal players advance through level 59 after remorts. Levels 60-70 are
immortal/staff levels (70 is implementor). Above them are trusts, not levels:
71, which only the creator can give with TRUST and which outranks every
implementor, and 72, the creator (a saved flag the founder grants with
CREATOR). A command's minimum trust is defined in `src/interp.c` (`CR` is the
creator alone); do not assume every immortal can perform every operation.

**Staff are immortals by level; trust only opens commands** (owner,
2026-11-12: "let trusted players act as mortals across the board",
"staff-only should ONLY apply to actual immortals level 60+"). TRUST on a
mortal lets them type the commands it reaches -- GOTO, STAT, LOAD and the
rest -- and counts in who may act on whom, and nothing else: they are hurt
(INVULN is refused), logged, quested, paid achievements, counted in private
rooms, kept out of staff rooms, deaf to IMMTALK, GODTALK and WIZINFO, shown
no staff-only CHANGES, REPORTS banner or mail to `immortal`, and blind to
wizinvis staff. To make somebody staff, make them an immortal by level.

**From level 66 (the level of SET) a character holds every skill and spell
at 100%** (owner, 2026-12-01), whatever the class, guild or race: set at
login and on ADVANCE, and every class, guild and level gate lets them
through. By level, not trust -- a lower character trusted to 70 gets
nothing. It is undone below 66: ADVANCE down puts each skill the kit raised
back to what it was (0 if they never had it), and a relog keeps that; a
promotion grants it again.

The same holds for possession: SWITCH is refused to anybody below immortal
level, trust or not (2026-11-14), and a switched immortal's QUIT returns them
to their body and SAVE saves their own character. Nobody else can command a
mobile an immortal is in -- CHARM PERSON and ORDER both refuse it -- and a
charmed player obeys ORDER only for what happens in the room (no aliases,
channels, tells, notes, settings, stash, spending or quitting).

```text
wizhelp
help <immortal-command>
diagnostics
```

**Luck is the creator's to command** (trust 72; 2026-11-17). FATE
<player> MISRECALL [room] / EMERGENCY / RUSH / MAP / DISASTER <kind> /
CLEAR fixes that player's next roll of that kind, spent where the roll is
made and never told to them, online or offline; FATE <player> LUCK <hours>
[points] (or LUCK OFF) gives or ends the timed `luck` affect; DISASTER <kind> AREA <area> starts a disaster in any
occupied area and DISASTER <kind> <player> lands one on them at once with
no saving throw (never lethal, never in a shelter); GRANTPSI is the
creator's too. HELP FATE, HELP DISASTER and HELP GRANTPSI have the
details; the log names who fated what (`Fate:`).

Command logging also varies. High-impact commands are generally logged, but
logs are not a substitute for change notes and host-level audit controls.

## Daily Check

Run or review:

```text
diagnostics
backup
who
sockets
```

Confirm:

- Boot time is expected and the game is not rebooting repeatedly.
- World counts are nonzero and consistent with the deployed revision.
- Descriptor and list diagnostics do not show corruption symptoms.
- The next four-hour and daily backups are scheduled.
- `log/toc.log` has no repeated crash, area-load, queue, or backup errors.
- Disk space can accommodate player versions, logs, image layers, and archives.
- Dashboard health agrees with a real MUD client connection.

Four read-only tools read the synced logs from git (run them from the
repository root after `git fetch`; they strip addresses, but they print
character names, so do not paste their output anywhere public):

```bash
python3 tools/log_report.py --since 2026-11-14     # players, refusals, BUG lines,
                                                   # sessions, encounters, crashes
python3 tools/balance_report.py                    # kill rates by area and band
python3 tools/consider_audit.py                    # CONSIDER against real fights
python3 tools/audit_players.py                     # player files against the tables
```

### Players' reports, and answering them

`tools/reports.py` reads BUG, TYPO and IDEA reports from the synced journal
and writes the replies:

```bash
python3 tools/reports.py list                 # unanswered, last 30 days (--all: every one)
python3 tools/reports.py show <id>            # who, where, last commands, the game's replies
python3 tools/reports.py reply <id> "short answer"         # ships with the next deploy
python3 tools/reports.py reply <id> "short answer" --now   # and sends it live now
```

A reply goes into `area/bug_replies.dat`. Commit it with the fix, and it is
posted to the player as a note from the Immortals when that deploy boots.
`--now` sends it to the live game at once as well (over `ssh toc-oracle`),
under the same id, so it is never posted twice. In game, staff can answer
with `REPORTS REPLY <player> <short answer>`: the player is told at once
if online, or at login. Keep replies to a few plain sentences: what was
wrong, what changed, what to do now.

Recounted on 2026-11-30, the checked-in parser inventory is 102 listed area
files, 7,766 rooms, 2,509 mobiles, and 3,767 objects (the native validator
said `areas=95 mobs=2509 objects=3767 rooms=7766`); recount with the tools
rather than trusting this line. Native and Python area totals differ because seven
listed help/social files have no `#AREA` record: the native validator reports
95 areas, including the `custom.are` builder workshop. Investigate unexpected deltas, not the known counting model.

### Live Host Quick Check

The live server is on Oracle Cloud; [disaster-recovery.md](disaster-recovery.md)
is the full runbook.

```bash
ssh toc-oracle 'systemctl is-active toc-game toc-web caddy nginx'
ssh toc-oracle 'systemctl list-timers toc-state-sync.timer toc-state-sync-check.timer toc-game-recovery.timer toc-auto-deploy.timer toc-tls-cert-sync.timer toc-tls-check.timer'
ssh toc-oracle 'curl -fsS http://127.0.0.1:9001/api/health'
```

The normal state is active game/web services and active timers. After
authenticating, the dashboard's **Host status** presents this service/timer
state plus root-disk use, boot/shutdown history, deployment state, and bounded
ToC journals without granting shell access.

## Start, Stop, And Reboot

### In-Game Commands

```text
reboot
shutdown
newlock
wizlock
```

- `reboot` exits the C server without the shutdown marker. `startup.sh` and the
  Docker entrypoint treat that as a restart request.
- `shutdown` writes `area/shutdown.txt`. The wrappers see it and exit cleanly.
  It does so wizinvis or not (until 2026-11-12 a wizinvis `shutdown` wrote no
  marker and was a restart); wizinvis only changes the line players see to
  "The game is shutting down." If the marker cannot be written the game stays
  up and says so, since it would only come back as after a `reboot`.
- Both are creator-only (trust 72).
- `newlock` controls new-character creation; creator-only.
- `wizlock` restricts login according to the command's live help; creator-only.

### The Automatic Seasonal Restart

Hallows End (Oct 18 - Nov 1) and Winter Veil (Dec 16 - Jan 6) load
decorated copies of `dresden`, `limbo` and `midennir`, and only at boot
(`src/season.c`). So the game restarts itself for them (owner,
2026-11-12): once a second it holds the season the areas were booted with
to the calendar's, and when they differ, it is 3:00 to 3:59 in New York
(computed from UTC by the US daylight-saving rule in
`src/holiday_rules.c`, never the host's TZ) and the game has been up an
hour, it announces "The world changes for Hallows End: a short restart in
5 minutes." (and "... is over and the world changes back" at the end),
again a minute ahead, saves every player, and restarts the way `reboot`
does: no `shutdown.txt`, so `toc-game.service` (`Restart=always`),
`startup.sh` and the container start it again, and the boot loads the
right areas. In practice that is 3am New York on Oct 18, Nov 2, Dec 16 and
Jan 7. Players online are restarted anyway (owner's choice; the hour is
chosen to be quiet), and the Hermie restart window may then open for them.
The hour of uptime is the guard against a loop: a boot that still
disagrees is not an hour old before the window closes. No other holiday
restarts anything -- the fair follows the calendar on the tick.

Staff `holidays` shows "seasonal areas loaded at boot: X; the calendar
wants Y; an automatic restart is due at 3am New York." and why it is
waiting, or how long is left. `holidays restart` shows the same;
`holidays restart cancel` (trust 70) calls it off -- players who were
warned are told -- and skips that night's window; `holidays restart now`
(trust 72, REBOOT's rank) starts the five-minute warning at once, at any
hour. Each step goes to `log/toc.log` (`Seasonal restart: ...`) and
WIZINFO. Tests only: `TOC_SEASON_REBOOT_ANYHOUR=1`,
`TOC_SEASON_REBOOT_WARN_SECS` and `TOC_SEASON_REBOOT_MIN_UPTIME`
(`tests/test_season_restart.py`); never set them on a host.

The Docker Compose service uses `restart: unless-stopped`, which can restart the
whole container even after a clean in-game shutdown. To keep it stopped, run:

```bash
./toc.sh stop        # or, from the checkout: docker compose --project-directory . -f docker/compose.yml stop
```

On the live host, use systemd instead:

```bash
sudo systemctl stop toc-game-recovery.timer toc-game toc-web
sudo systemctl start toc-game toc-web toc-game-recovery.timer
sudo systemctl restart toc-game toc-web
```

Stopping `toc-game` sends SIGTERM. The game saves connected players, closes
descriptors, and exits; systemd then starts it at boot or after a crash, and
the main-loop watchdog restarts a frozen process. `toc-game-recovery` is the
backstop for a game that crash-loops past systemd's start limit; stop its
timer first when an intentional outage must remain offline. See
[disaster-recovery.md](disaster-recovery.md).

### Planned Reboot Checklist

1. Announce the maintenance window and expected duration.
2. Ask players to `save`; allow active fights and transfers to finish.
3. Run `backup now` and verify the archive.
4. Enable the appropriate login/new-character lock if needed.
5. Validate the deployed code and area files at the host shell.
6. Use `reboot` for a wrapper-managed restart or stop/start the service for a
   full container/process refresh.
7. Watch the complete boot log.
8. Verify `diagnostics`, player login, movement, save, and dashboard health.
9. Remove locks and announce completion.

Never repeatedly reboot a crash loop without preserving the first useful logs.

## Diagnostics

`diagnostics` is the first in-game health command. It reports boot timing,
world totals, connected descriptors, global list counts, active mobile state,
and scheduled backups. Pair it with host information:

```bash
./toc.sh status    # or, from the checkout: docker compose --project-directory . -f docker/compose.yml ps
docker compose --project-directory . -f docker/compose.yml logs --tail 300 game
docker stats toc2026_game
curl -fsS http://127.0.0.1:9001/api/health
curl -fsS http://127.0.0.1:9001/api/stats
```

Additional trust-gated commands such as `memory`, `memcheck` (the stale-pointer
sweep's catches and the quarantine), `sockets`, `mwhere`, `owhere`,
`gwhere`, and `dump_exits` help inspect a suspected subsystem. Use their help
before running them against a busy production server.

## Backups

### Scheduled And Manual Archives

```text
backup
backup now
backup daily
```

- Four-hour archives use a timestamped filename.
- Daily archives use a date-oriented filename.
- Both archive `player/`. Before writing, the job expires archives past the
  newest six (`TOC_BACKUP_KEEP`) that are older than 30 days, then the oldest
  past those six while the archives hold more than `TOC_BACKUP_BUDGET_MB`
  (4096); without room for the new archive it starts none and tells staff on
  WIZINFO. A failed archive never replaces the last good one.
- Dashboard `POST /api/backup` queues the same backup operation.

Verify success in three places: the in-game/log completion message, a new
nonempty file in `backups/`, and an off-host copy when the operation protects a
major change.

The off-host copy is the public GitHub sync (`toc-state-sync`, within
seconds of every save through `toc-state-sync.path` and at least every minute
through its timer, plaintext, never force-pushed), followed by the same commit
to the private mirror. There is no encrypted off-host layer: the owner removed it on 2026-11-23 because it duplicated the sync
and cost a key that could be lost (`AGENTS.md`, "Backups Say How They
Went"). Check the sync with:

```bash
sudo cat /var/lib/toc-state-sync/last-attempt     # ok, nochange, skipped or failed, and why
sudo cat /var/lib/toc-state-sync/last-success     # when, and the commit GitHub holds
systemctl list-timers toc-state-sync.timer
systemctl is-active toc-state-sync.path
```

Only a restore proves a backup: run the drill in `wiki/player-backups.md`
now and then. The operations summary (`wiki/disaster-recovery.md`) judges
this and every other backup in one place.

### Player Version Restore

```text
prestore <player>
prestore <player> list
prestore <player> <number|stamp>
prestore <player> <number|stamp> stash
```

The list is newest first and includes the snapshot's level when readable,
and the stamp to type: the numbers move whenever a save adds a snapshot,
the stamp does not.
Before restoring:

1. Confirm identity and the exact loss window with the player.
2. Ensure the character is disconnected.
3. Run `prestore <player>` and record the current file and intended snapshot.
4. Select the smallest rollback that fixes the problem.
5. Complete the restore and preserve the automatically created safety copy.
6. Have the player log in, inspect inventory/equipment/level, and `save` only
   after confirming the restored state.

Do not extract a full server archive to recover one character unless the
version history is unavailable and a staged file-by-file restore is required.

### Restoring A Lost Stash

A snapshot marked `before death` is taken before the dead character is
extracted, so it holds the stash exactly as it stood when they died. When
a stash has been lost, put it back from that copy alone rather than the
whole file, which would roll back levels, gear and gold as well:

```text
prestore alaric
prestore alaric 20261010_162657 stash
```

Use the stamp when the player is online: their autosaves renumber the
list under you. The restore adds the snapshot's stash to whatever the
stash holds now and saves at once; the player keeps playing and is told,
or if offline finds it at their next login. The count it reports is of
top-level objects, as `stash` itself counts; anything inside a container
came back inside it. Each restore takes its own `before stashrestore`
copy, and nothing is removed, so a restore that turns out not to have
been needed leaves duplicates to take out rather than a loss. The
command's log line reaches `log/toc.log`, and the state sync carries it
to GitHub within a minute, so a session without host access can
confirm the result.

## Player Account Incidents

### Forgotten Or Compromised Password

Do not ask the player to send their old password. Verify ownership using the
host's established policy and private historical information that does not
expose another secret. Preserve the current player file and relevant audit log,
disconnect the character if compromise is active, then use an approved offline
recovery process.

Trusted staff can use the current recovery command only while the target is
offline:

```text
resetpwd <player> <newpassword>
```

The command refuses a target who is in the game or still at the login
prompts, and one rank protects (`rank_protects`: anyone who outranks you, or a
peer below implementor rank -- implementors may reset each other), validates
the new value, rewrites through a temporary player file, and announces the
reset without logging the password argument. Set a unique temporary value, deliver it
through an appropriately private channel, and ask the player to change it after
login. The command still crosses the operator's unencrypted Telnet connection.

Passwords are stored as SHA-512 crypt hashes (`src/password.c`; see
[SECURITY.md](../.github/SECURITY.md)). A password set by RESETPWD or PASSWORD counts
every byte. A character still on an old DES hash is moved to SHA-512 at their
next login but keeps DES's effective limit -- the first eight bytes -- until
they choose a new password, so ask a recovered player to change it. Telnet
sends login traffic unencrypted. Encourage a unique random replacement and
document the security limitation rather than promising modern protection.

### Corrupt Or Missing Player File

1. Stop automatic login/save activity for that character.
2. Preserve the file exactly as found.
3. Check `player/versions/<Name>/` and `backups/` (under `state/` in an
   installed copy) without modifying them.
4. Review logs around the last successful save and failure.
5. Use `prestore` if the live parser can safely list snapshots; otherwise stage
   an offline restore while the game is stopped.
6. Validate file ownership, capitalization, terminators, and required fields.
7. Test with the affected player and keep the safety copy.

Never use another character's file as a template without removing credentials,
identity, inventory, quest, and relationship state. Prefer a known valid
snapshot.

### Player Stuck Or Trapped

First determine whether the area intentionally blocks recall or requires a
puzzle/portal. Inspect room vnum, flags, exits, and area documentation. Use
trust-gated movement commands only after recording the original location and
checking carried followers, mounts, combat, and scripted state.

In Hyrule only the nine dungeons (rooms 30400-30645) are no-recall; the
overworld lets a player recall away. Inside a dungeon, PORTAL and ASTRAL WALK
still leave it; do not treat the dungeons' design as a generic recall bug.

### Maps And The Cartographer

The Mudlet map shows a player only what their character knows (`src/maps.c`,
HELP MAPS). Two level 65 commands, both logged:

```text
grantmap <player> <area|hyrule1..hyrule9|all>
grantmap <player> <area|hyrule1..hyrule9|all> revoke
grantmap list
cartographer [status|spawn|here|dismiss]
```

GRANTMAP gives the whole map of an area (by file name, as `camelot`, or the
start of its name), of one Hyrule dungeon, or of everything, to a player online
or saved. It saves their file, reports an unconfirmed save, refuses a player who
outranks you, and goes to WIZINFO at the pair's notice level. REVOKE at the
end takes a map back under the same rules: rooms the player has walked into
stay known, a Hyrule dungeon map found in play is kept, and no achievement is
taken away; an online player's Mudlet map hides the rooms at once.
CARTOGRAPHER shows where the wandering cartographer (mob
29942) is and when he leaves or next comes, or calls or dismisses him. His
arrival goes to the public log without a room and to WIZINFO with it.

## Herbs, Components And Quest Areas

Herbs and spell components are laid by the tick while anybody plays, up to 150
herbs and 100 components on the ground, and never rot. One the world laid that
nobody picks up within a day is moved to a room in another area (at most 20 a
round, never from under a player standing with it, never one a player
dropped); each round that moves any writes a `Forage:` line to `log/toc.log`
and WIZINFO with the counts, and tells players on INFO with no room or area.
`component` (level 69) lays a round now and runs the same move. A restart lays
the world afresh, so nothing moves until a day after it.

The questmaster never picks a target in Hyrule, the training yard, Azeroth,
Descent to Hell, the Keep of Mahn-Tor or the Voyage Across Sea. The last four
are `quest_unwanted_areas[]` in `src/quest.c`, taken out on 2026-11-15 and
2026-11-23 because players lost their quests there more than any other
area's; add an area there only on that kind of evidence (the
`quest-failed` outcome rows in `log/play.tsv` name the area), and say so in
HELP AQUEST.

## Moderation And Player Safety

Relevant command families include:

- Access: `allow`, `ban`, `deny`, `undeny`, `newlock`, `wizlock` -- all
  creator-only (trust 72), as are `log` and `snoop`.
- Session control: `sockets`, `dump`/disconnect handling, `freeze`, `jail`.
- Communication restrictions: `nochannels`, `noemote`, `nonote`, `noshout`,
  `notell`, `notitle`.
- Investigation: `finger`, `activity`, `where` variants, logs, and diagnostics.
- Correction: `restore`, `advance`, `transfer`, `goto`, `at`, `force`, and
  player-version restore, according to trust.
- `goto` also takes an area's name (GOTO HYRULE): the entrance WALKTO AREAS
  walks to, when no character, object or room has that name.
- `duel <p1> <p2>` (trust 66) forces a fight. It never touches PK: the two
  may fight each other whatever their PK and levels, and only each other --
  no third player may attack a duellist who was not PK already, and neither
  is made WANTED for it. One already PK stays PK, open to PK as ever. It
  ends when either dies, when they stop fighting each other (PEACE, FLEE,
  RECALL, leaving), or when either quits or loses link; nothing is saved.

### Jail sentences

```text
jail <player> status
jail <player> 30m | 2h | 7d | <days>     timed, at most 30 days
jail <player> indefinite                 until staff release them
jail <player> release                    (or: jail <player> 0)
```

- Works on players online, link-dead or offline (not on somebody still at
  the login prompts -- try again in a moment). Rank protects as for any
  staff command.
- A duration starts now and **replaces** any term being served; it never
  adds to it. A bare number is days, as it always was.
- The sentence is saved the moment it is given or lifted. If the save
  fails you are told and nothing changed; "written, not confirmed" means
  the change stands and the next save confirms it.
- A timed sentence ends by itself at its time: online with nothing typed,
  or at the next login if they are away. The release lands in the Temple.
  A release whose save fails leaves them jailed and is tried again ten
  seconds later (logged, and on WIZINFO).
- Nothing else ends it. Death (any kind, including SLAY and FARSLAY),
  recall, portals, travel spells, pocket rooms, PROJECT, PRAY, REMORT,
  DELETE, quitting, link loss and reboots leave the prisoner in room 3.
  TRANSFER, ITRANS and DRAG refuse a prisoner: release them first. FORCE
  makes them try, and the sentence refuses them like anyone else.
- Jailing turns on NOCHANNELS and NOTITLE only if they were off, and
  remembers which; release takes off only those. A nochannel or notitle
  you toggle during the sentence is yours, and release leaves it. Titles,
  WARNED and EXCON are never touched.
- STATUS shows the release time (UTC) and what is left, who set the term,
  since when, and what it imposed. A sentence from before 2026-11-12 shows
  as indefinite and "sentenced before sentences were recorded": nothing
  says which restrictions it added, so release leaves channels and title
  bans for you to lift by hand (an old " . (JAILED)" title is put back to
  the class title).

Use the least invasive action that stops harm. Preserve evidence before
changing state, avoid discussing private account details publicly, and make
time-bounded sanctions explicit in operator notes. `force` and arbitrary
dashboard commands are especially high impact because they can perform actions
as or around another character.

## Web Dashboard Operations

Protected dashboard routes require `X-Admin-Token`:

```text
GET  /api/logs
WS   /ws/logs (token in first JSON message)
GET  /api/events
WS   /ws/events (token in first JSON message)
GET  /api/logs/page
GET  /api/admin/status
GET  /api/host/status
GET  /api/host/resources
GET  /api/host/actions
POST /api/host/actions
GET  /api/players
GET  /api/player/{name}
GET  /api/logins
GET  /api/channels
GET  /api/oracle
GET  /api/dungeons
GET  /api/dungeons/report
POST /api/announce
POST /api/wizinfo
POST /api/command
POST /api/backup
GET  /api/backups
POST /api/shutdown
POST /api/reload
```

Important distinctions:

- `/api/command` writes a command to `area/webadmin.queue`; it is not a shell.
  The C server consumes and executes the queued immortal command.
- Queue acknowledgement means queued, not necessarily completed. Confirm the
  resulting game/log state. The Operations page and `/api/admin/status` expose
  a pending line count without exposing the privileged command text.
- The operational snapshot also reports game reachability, latest backup age,
  recent player-save timestamps, and log/event file activity. Use it to notice
  stale protection or a stuck queue, then verify with the underlying service.
- `/api/host/status` is an opt-in, read-only snapshot. It covers a fixed list
  of ToC services/timers (`TOC_HOST_SERVICE_UNITS` and friends), root
  filesystem capacity, memory/load/
  temperature, recent journal boots, deployed Git metadata, and bounded ToC
  operational journals. It accepts no arbitrary command, unit, or path and is
  not SSH. An authenticated request receives 503 when
  `WEB_ADMIN_HOST_STATUS` is disabled.
- `/api/host/resources` is the matching lightweight live sample for CPU,
  memory, swap, aggregate non-loopback network throughput, root disk, load,
  uptime, and temperature. Host Status polls it every five seconds only while
  that view is visible and keeps at most 60 samples in the browser.
- The main Operations page has a bounded, filterable Server Info/WizInfo event
  view. Routine activity is useful context but is not a durable audit log.
- `online.count` on `/api/admin/status` is the game's own tally of descriptors
  in `CON_PLAYING`, asked for over MSSP, and `online.source` reads `"game"`
  when that is where it came from. If the game cannot be reached the field
  reads `"journal"` and the number is only an upper bound: a session that ends
  without a recorded close leaves a stale `connect` in `log/logins.tsv`, so
  the journal over-reports and never under-reports. Check `source` before
  trusting the count to decide whether a restart is safe. The count includes
  staff; `toc-auto-deploy` asks the game for MSSP's `MORTALS` instead
  (`toc-game-probe --mortals`), so staff online never hold a deploy.
- `/api/host/actions` asks the host's root helper for one of a fixed list of
  maintenance actions (the Operations page's **Server maintenance** panel);
  [disaster-recovery.md](disaster-recovery.md) has the list.
- A WIZINFO line is also written to `log/webadmin-events.tsv`, which the state
  sync publishes. Lines saying where the black market dealer, the treasure
  goblin or a waiting turkey or dragon is right now go to staff online only
  (`wizinfo_unpublished`); `blackmarket` and `goblin` show where they are.
- `/api/reload` reparses area files for the dashboard and rejects a parser swap
  if critical area-health findings exist. It does not reload the live game.
- `/api/shutdown` queues an in-game shutdown request. Compose restart policy may
  still restart the container.
- The token is a shared secret without individual operator identity. Rotate it
  when staff access changes and keep separate host-level audit records.
- World browsing and the browser game bridge are not token-protected.
  Network-restrict the whole dashboard.

Never place the admin token in a screenshot, command history shared with
others, issue report, or URL. The log WebSocket sends it in the first JSON
message rather than the URL.

The live host's token in `/etc/toc/web.env` is persistent across deploys.
The dashboard there requires manual entry because `WEB_ADMIN_LOCAL_UNLOCK=0`;
**Remember on this browser** retains it only in that browser profile. Read it
on the host with `sudo` and never print it anywhere shared.

## Travel Directions

The dashboard's **Directions** view and the browser client's **Routes** panel
list every published route: those worked out of the world as it currently
stands, and those handed down by players. Both are public -- no admin token --
and both read the same `/api/directions`. Each card is tagged with which kind
it is and how well it holds up, and a drifted route that has a worked-out
replacement shows both.

The file is generated, not live. After any change to exits, portals or
`area.lst`, regenerate and commit it:

```bash
python3 tools/build_directions.py
```

Every area that holds rooms has a route but Dresden, which contains the square
the routes start from. The Quest Zone and Temple Despair, which nothing linked
to, were removed on 2026-11-11; `quest1.are` keeps only the objects the quest
master and the newbie kit hand out.

## Area And World Changes

The dashboard browser reads files independently of the C server. The safe
deployment sequence is:

```bash
cd /path/to/toc2026
bash scripts/validate.sh
```

Or, for focused area work:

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

Then:

1. Review all new critical, warning, and information findings.
2. Refresh the dashboard parser if staff need to inspect the files before the
   maintenance reboot.
3. Back up player state.
4. Reboot/restart `merc` to load the world.
5. Visit every changed entry, exit, reset, boss, shop, portal, trap, and reward
   with a test character of the intended level.

Area files are Latin-1. Do not convert them to UTF-8. `area/area.lst` determines
load order. Duplicate vnums and cross-area references can break areas other than
the file being edited.

Hyrule is generated from `data/hyrule_first_quest.json`. Edit the manifest and
generator, run `make hyrule-area`, and run Hyrule tests rather than changing the
generated `.are` file by hand.

## Incident Runbooks

### Repeated Crash Or Restart Loop

1. Preserve logs from before the first restart.
2. Stop the outer service to prevent log churn and repeated data writes.
3. Record the deployed commit/image, configuration, last player action, and
   latest area/data change.
4. Run native area validation and the full test suite on the same revision.
5. Reproduce on a copy with sanitizers or Valgrind if the failure is in C.
6. Roll back code/world together when a recent deployment is implicated.
7. Restore player data only if evidence shows it was corrupted.

### World Boots With Area Errors

Stop before allowing players in. Do not patch around a duplicate vnum or parse
failure on production. Correct the source branch, run validation, deploy a
reviewed build, and retain the failed log for diagnosis.

### Note Board Damaged

The board is `area/notes.txt`. A note whose closing `~` line was lost, a
text cut short, or a missing field does not stop the boot or swallow
the next note: the loader keeps every note it can read, and when it had
to mend anything it renames the file as it was to
`area/notes.txt.malformed-<epoch>` and writes a clean board in its place.
Which of these happened is one line in `log/toc.log` (also in git through
the state sync):

| After `Load_notes: notes.txt was malformed; read N note(s), ...` | Meaning |
| --- | --- |
| `kept the file as it was in notes.txt.malformed-<epoch> and wrote a clean board.` | Repaired. The clean board is live; the aside is the original, byte for byte. |
| `but the clean board could not be written, so the file is left as it was and the next boot mends it again.` | Not repaired: the original is back in place and no aside is kept. Usually the disk -- full, read-only, wrong ownership, or something in the way of `notes.txt.tmp`. Players still see the notes read at this boot. |
| `but could not set it aside (...), so it is left as it was.` | Not repaired; the rename failed for the reason given. |
| `but the clean board could not be written and the original could not be put back: it is in notes.txt.malformed-<epoch>.` | There is no `notes.txt` now. Copy the aside back to `notes.txt` before the next boot. |

Report replies posted at boot from `area/bug_replies.dat` say the same
thing their own way: `Bug replies: posted N replies; the board is saved.`,
or `Bug replies: the board could not be saved, so N replies were not
posted; the next boot tries again.` Nobody is told of a reply that was not
saved, and none is posted twice. In play a failed save is reported too:
NOTE SEND keeps the note as the player's draft, and REPORTS REPLY says
nothing was sent.

To recover:

1. Fix the cause first (`df -h`, the ownership and permissions of `area/`,
   anything left at `area/notes.txt.tmp`).
2. After a repair, read the board in game (`note list`) against the aside.
   Nothing deletes the aside; remove it once the board is known good.
3. After a failed rewrite, restart once the cause is fixed: the next boot
   mends the same file and logs the repaired line.
4. If a repaired board is wrong, stop the game, copy
   `notes.txt.malformed-<epoch>` back over `notes.txt`, fix the damaged
   note by hand (each text ends with a line holding only `~`), and start
   it. The git history of `area/notes.txt` is a second copy.

### Disk Nearly Full

Stop write amplification first. Inspect logs, Docker images, build trees, player
versions, and backup retention. Move verified backups off-host before deleting
local copies. Do not delete the current player directory, newest known-good
archive, or evidence from an active incident.

### Dashboard Token Exposure

1. Restrict dashboard network access immediately.
2. Generate a new random token and recreate/restart the dashboard process.
3. Invalidate browser-stored old values and update the authorized secret store.
4. Review web/proxy logs and `area/webadmin.queue` for unexpected operations.
5. Change affected staff/game credentials if the token appeared beside them.

### Suspected Player-File Theft

Treat it as credential exposure. Preserve access logs, remove public dashboard
access, notify affected users to use unique replacements, and remind them that
any DES hash still in a file, or in git history, is fast to test offline, and
that SHA-512 crypt is slower but not proof against a weak password. Do not
publish the files or hashes while investigating.

## Maintenance Record Template

```text
Date/time and timezone:
Operator:
Reason:
Revision/image before:
Revision/image after:
Backup verified:
Validation run and result:
Player impact:
Commands/actions performed:
Smoke tests:
Rollback point:
Follow-up:
```

## Related Documentation

- [Hosting Guide](hosting-guide.md)
- [Website Accounts](website-accounts.md)
- [Web Admin Guide](web-admin-guide.md)
- [Security](../.github/SECURITY.md)
- [Validation And Area Health](validation-and-area-health.md)
- [Developer Guide](developer-guide.md)
- [Area Building Guide](area-building-guide.md)
- [Hyrule: First Quest](hyrule-area.md)
