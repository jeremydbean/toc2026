# If Something Is Broken, Start Here

One page, in the order you will actually need it. Everything on it has
been run at least once rather than only written down.

The game runs on an Oracle Cloud instance (Always Free ARM on a Pay As You Go account since 2026-11-29, Ubuntu
24.04) reached at `129.159.105.156`, which `timesofchaos.com` (and
`www.timesofchaos.com`, and the older `toc.jeremybean.com`) points to.
It moved there on 2026-10-01. Two earlier hosts are gone and not coming
back: a Hyper-V VM on the owner's Windows desktop (powered off), and
before that a Raspberry Pi that died on 2026-09-29. Anything telling you
to `ssh toc@toc.local`, touch `/run/toc2026/update.request`, or start a
`TOC-Production` VM is describing a dead machine.

## Where everything is

| | |
| --- | --- |
| Host | Oracle Cloud instance, Ubuntu 24.04 ARM, region us-ashburn-1 |
| Public IP | `129.159.105.156` -- **reserved**, so it survives a stop/recreate |
| Reach it | `ssh toc-oracle` from PowerShell or Git Bash on the owner's desktop (alias in `~/.ssh/config`, key `~/.ssh/toc-oracle`). Fallback, Git Bash only: `ssh -i /c/Users/JeremyBean/Downloads/oci_game_private_key ubuntu@129.159.105.156` -- PowerShell refuses that copy of the key as unprotected |
| Game lives in | `/srv/toc/current` (state) and `/srv/toc/build` (git checkout) |
| Public | `timesofchaos.com:9000` game (plain Telnet); `timesofchaos.com:9443` game over TLS (Mudlet Secure, via nginx stream -> `127.0.0.1:9002`); `https://timesofchaos.com/` website -- player portal, dashboard, and browser client -- through Caddy on 80 and 443 |
| Dashboard | `toc-web` on `127.0.0.1:9001` behind Caddy, in proxy mode (see "The website" below); website accounts DB at `/var/lib/toc/accounts.db` (backed up every 6 h to `/var/backups/toc/accounts-YYYYMMDD.db`, never in `toc-state-sync`) |
| Firewall | OCI VCN security list **and** the instance's own iptables -- a port must be open in both (22, 80, 443, 9000, 9443) |
| Env files | `/etc/toc/web.env` (admin token, proxy mode, SMTP/URL) and `/etc/toc/game.env` (`TOC_TLS_BACKEND_PORT=9002`, `TOC_MSSP_TLS_PORT=9443`), both root 0600 |

## Is it up?

```bash
curl -s https://timesofchaos.com/api/health
```

`{"status":"ok","merc":true,"webadmin":true}` means the game process is
alive and the dashboard can see it. Anything else, work down this page --
and if only the website is down while the game answers on 9000, see "The
website" below (`systemctl status caddy toc-web`).

## The game is down

```bash
ssh toc-oracle
systemctl status toc-game toc-web
sudo journalctl -u toc-game -n 50
```

The game is set to restart itself: `Restart=always` after a crash, a
60-second watchdog for a hang, enabled units after a reboot, and
`toc-game-recovery` every couple of minutes as the backstop if it ever
crash-loops past systemd's start limit. Recovery also asks the running
game for its MSSP count (`toc-game-probe`) -- an open port is not enough --
and restarts a game that has not answered for two runs in a row
(2026-11-29). If it is still down, things that have actually caused it:

- **`custom.are: No such file or directory`** -- `area/custom.are` is
  tracked in git and listed in `area.lst`, and an install that treated
  it as a runtime file left it out. Copy it from
  `/srv/toc/build/area/custom.are`. (`toc-deploy` now keeps the live copy,
  which holds builders' RSAVEd rooms newer than git's, and copies git's
  only when the live tree has none.)
- **Unmet condition `ConditionPathExists=!/etc/toc/maintenance`** --
  a maintenance marker is in place. `sudo mv /etc/toc/maintenance
  /etc/toc/maintenance.off` and start the units.
- **A shutdown marker** at `/srv/toc/current/area/shutdown.txt`, left by
  an in-game `shutdown`. It is tracked in git, so a restore brings it
  back -- `toc-restore` removes it. Delete it, `systemctl reset-failed`,
  start.

## The instance itself is down

Soft-reboot or start it from the OCI console (Compute -> Instances ->
the instance -> Reboot / Start), or `sudo reboot` over SSH if you can
still reach it.

If it shows **Stopped** and nobody stopped it, look in Governance ->
Audit for an `InstanceAction` stop. One with every identity field empty
and a `SYSTEM-` grouping id was Oracle's doing. On 2026-11-29 that was
the free trial ending: a hard power-off at 09:11 UTC, with no shutdown,
and seven hours down. The account has been Pay As You Go since then, so
Oracle no longer stops it for a trial ending or for being idle. A
`monthly-1-dollar-cap` budget emails the owner if a month's spend reaches
$1. Despite its name it is an alert, not a limit: Oracle Budgets stop
nothing. While the
account was still free, every Start was refused with "Too many requests
for the tenant" (429). Audit entries from "database_preprod" are
Oracle's own service, not a user. The reserved IP (`toc-server-ip`)
stays attached across a stop, so DNS never needs changing. The enabled units bring the game, dashboard, sync and
recovery back on their own; a full reboot has been tested end to end. If
the instance will not start with "out of host capacity", that is the ARM
free-tier capacity limit -- retry later, or restore onto another shape
or another provider (see "The machine is gone").

## The website: Caddy on 80 and 443

The dashboard and browser client are served at `https://timesofchaos.com`
by Caddy (Ubuntu's `caddy` package), which gets and renews its Let's
Encrypt certificates itself and only redirects on port 80, so the admin
token never crosses plain HTTP. `www.timesofchaos.com` and
`toc.jeremybean.com` redirect to it. Caddy hands every request, WebSockets
included, to `toc-web` on `127.0.0.1:9001`, which is no longer reachable
from outside. Its configuration is `deploy/windows-vm/Caddyfile` in git,
installed as `/etc/caddy/Caddyfile`; the dashboard's side is four lines in
`/etc/toc/web.env` -- `WEB_ADMIN_LISTEN=127.0.0.1`,
`WEB_ADMIN_PROXY_HEADERS=1`, `WEB_ADMIN_FORWARDED_ALLOW_IPS=127.0.0.1`,
`WEB_ADMIN_LOCAL_UNLOCK=0` -- plus `MUD_PUBLIC_HOST=timesofchaos.com`.
`toc-web.service` reads them; a deploy never changes them.

**Setting it up (once, and again on a new box).** In this order:

1. **DNS** (Namecheap -> Domain List -> timesofchaos.com -> Advanced DNS):
   an `A` record for host `@` and one for `www`, both `129.159.105.156`.
   Remove Namecheap's parking `CNAME`/`URL Redirect` records for `@` and
   `www` if present. Publish no `AAAA` record: nothing here listens on
   IPv6. Keep `toc.jeremybean.com` pointing at the box -- old Mudlet
   profiles use it.
2. **OCI security list** (Networking -> Virtual Cloud Networks -> the VCN
   -> the subnet's security list -> Add Ingress Rules): source
   `0.0.0.0/0`, IP protocol TCP, destination port `80`; and the same for
   `443`. Stateful, no source port.
3. **The code**: the commit carrying `toc-web-proxy` must be live
   (`log/deployed-commit`); the script refuses until the live dashboard
   knows proxy mode.
4. **The script**, from the owner's desktop (PowerShell or Git Bash):

   ```bash
   ssh toc-oracle 'sudo sh /srv/toc/build/deploy/windows-vm/toc-web-proxy --dry-run'
   ssh toc-oracle 'sudo sh /srv/toc/build/deploy/windows-vm/toc-web-proxy'
   ```

   It installs Caddy and the Caddyfile (validated first), opens 80 and 443
   in iptables before the REJECT rule (saved with `netfilter-persistent`),
   starts Caddy and checks it answers, and only then moves the dashboard to
   loopback -- putting the unit and `web.env` back if the dashboard does not
   return. A failure before that last step leaves the website on public
   9001, untouched. It is safe to run again. It ends by fetching
   `https://timesofchaos.com/api/health` through Caddy; if DNS or the
   security list is not ready yet it only warns, and Caddy keeps trying for
   the certificate on its own (`journalctl -u caddy`).

Steps 1 and 2 can be done in either order and before step 4; the
certificate arrives within a minute of both being in place. DNS changes can
take a while to propagate: `dig +short timesofchaos.com` should answer
`129.159.105.156`.

**Rolling it back**:

```bash
ssh toc-oracle 'sudo sh /srv/toc/build/deploy/windows-vm/toc-web-proxy --rollback'
```

That takes the three proxy lines out of `web.env` (the token,
`MUD_PUBLIC_HOST` and `WEB_ADMIN_LOCAL_UNLOCK=0` stay), restarts the
dashboard on public `0.0.0.0:9001` -- reachable as long as 9001 is still
open in the security list and iptables, which setup leaves alone for this
reason -- and stops and disables Caddy. The Caddy package, its Caddyfile
and the 80/443 rules stay; nothing listens behind them.

**When it breaks**: `systemctl status caddy toc-web`, `journalctl -u caddy
-n 50`. `curl -s http://127.0.0.1:9001/api/health` on the host tells the
dashboard from the proxy. A certificate problem is almost always DNS or the
security list.

## TLS player port: nginx stream on 9443

`timesofchaos.com:9443` serves Telnet-over-TLS for Mudlet's **Secure** box
(live since 2026-12-07; full design in `.github/SECURITY.md`). Plain Telnet on
`9000` is unchanged.

- **Proxy path:** `nginx` with `libnginx-mod-stream` listens on `9443 ssl`
  (`/etc/nginx/toc-stream.d/toc-tls.conf`, installed from
  `deploy/windows-vm/toc-tls.conf`) and forwards PROXY protocol v1 from
  `127.0.0.2` to the game's loopback-only backend `127.0.0.1:9002`. Ubuntu's
  default nginx HTTP site is disabled so Caddy keeps ports `80` and `443`.
- **Game env:** `/etc/toc/game.env` (root 0600, loaded via `EnvironmentFile=-`
  in `toc-game.service`) sets `TOC_TLS_BACKEND_PORT=9002` and
  `TOC_MSSP_TLS_PORT=9443` (MSSP advertises `TLS 9443`).
- **Certificate sync & checks:** `toc-tls-cert-sync.timer` (daily) copies
  Caddy's Let's Encrypt cert/key into `/etc/nginx/toc-tls/` whenever the
  fingerprint changes, validates the pair and `nginx -t`, reloads nginx, and
  rolls back to `previous` on error. `toc-tls-check.timer` (daily) runs an
  end-to-end TLS + MSSP `PLAYERS` probe.
- **Setup / rollback on a fresh host:**
  `sudo sh /srv/toc/build/deploy/windows-vm/toc-tls-setup` (and `--rollback`
  to remove the nginx stream config). Note that installing `nginx` while Caddy
  holds port 80 requires a temporary `/usr/sbin/policy-rc.d` returning `101`
  during `apt-get install` so dpkg does not fail trying to bind port 80.
- **Checks:** `systemctl status nginx toc-tls-cert-sync.timer toc-tls-check.timer`,
  `sudo /usr/local/sbin/toc-tls-check`, and from outside:
  `openssl s_client -connect timesofchaos.com:9443 -servername timesofchaos.com -verify_hostname timesofchaos.com -verify_return_error`.

## Deploying a code change

```bash
sudo /usr/local/sbin/toc-deploy             # fetch, build, check, install, restart
sudo /usr/local/sbin/toc-deploy --dry-run   # build and validate only
sudo /usr/local/sbin/toc-deploy --rollback  # the code from the newest snapshot, back
```

Before it stops the game it copies the running code -- code only, with
the same exclusions the install uses -- to
`/srv/toc/rollback-code-<stamp>/` (the two before it are kept), and a
deploy that cannot make that copy stops with the game still running. A
world that fails `--check-area` stops it before anything is touched. A
step that fails after the game was stopped (an rsync out of disk), or a
game that does not come back healthy, puts that code back and restarts
the game -- automatically when the timer deployed it. **A rollback never
touches state**: players, corpses, notes, bans, max-load counts,
`custom.are` and `area/built/` stay as the game left them. Healthy means
the dashboard answers *and* the game itself answers MSSP with a player
count, which it only does once the world has loaded. A stop that fails
part way installs nothing and starts both services again on the code
they were running. Its exit status says how far it got -- 10 rolled back
and healthy, 11 rolled back but not healthy, 12 new code not healthy and
left alone (`--rollback` then), 13 nothing installed and the old code
healthy again, 14 nothing installed and not healthy, anything else
stopped before the game was touched -- and the auto-deployer's status
line says the same. It never takes player state from git.

**A rollback records the code it put back.** The install writes
`.code-revision` in the live tree (the commit and the sha256 of its
`merc`), each snapshot carries the same line as `.snapshot-revision`,
checked against the snapshot's binary, and a rollback writes that commit
to `log/deployed-commit` (third field `rollback <snapshot>`) and the
tree's `.code-revision`, each written aside and renamed into place. A
snapshot from before identities were kept, or a copy that did not
finish, is recorded as `unknown`: `toc-auto-deploy` then says "the live
code is unknown" and ships nothing, and `toc-game-recovery` builds
nothing -- run `toc-deploy` by hand. The commit rolled back from goes
into `/var/lib/toc-auto-deploy/rolled-back`, and the auto-deployer holds
it and anything older until newer code lands (remove the line to let it
ship again). Recovery also refuses to rebuild when the tree's
`.code-revision` and `log/deployed-commit` disagree -- the state an
unhealthy deploy left for a person (exit 12) is in -- since that would
put one commit's binary into another's tree.

`toc-game-recovery`, which restarts a game systemd has given up on (or one
still running that has missed two MSSP probes in a row), rebuilds only the
commit that is live when restarts do not work -- never the untested tip of
`main`.

`toc-deploy` writes its build and world-check output to a fresh `mktemp`
file each run and keeps it only when that step fails; the failure message
names it. (A fixed `/tmp/toc-deploy-*.log` left by a test run as another
user once blocked a root deploy, 2026-11-29.)

**Usually you do not need to run it.** `toc-auto-deploy.timer` checks
`main` every ten minutes (waiting up to `TOC_AUTO_DEPLOY_LOCK_WAIT`, default
30 s, if `toc-state-sync` holds `/run/toc-deploy.lock`) and deploys new code once CI's `deploy-gate`
job has passed for it on a push to `main` (CI takes about fifteen
minutes), pinned to that commit and rolling the code -- never player
state -- back if the game does not come back healthy; `[deploy now]` on a line of its own in the message of the commit
carrying the code skips the CI wait for that code (not for code pushed
after it). It never restarts the game while a player who is not staff is
on, or while the game cannot say who is: the status reads `holding <sha>
(...): N player(s) online` (or `the game did not say who is online`) and it looks
again every ten minutes until no player is on (owner, 2026-10-20). Staff
online do not hold it (2026-11-29: MSSP's MORTALS count, read with
`toc-game-probe --mortals`); they get the deploy's warning and save like
anyone. `[deploy with players]` on a line of its own, in any commit
waiting to ship, lifts the hold after a minute's warning. A game that is not
running at all is deployed.
It also waits for open dungeon runs (owner, 2026-12-02), `[deploy with
players]` or not: while `area/dungeon_runs.txt` has an `open` line (a staff
test run aside) the status reads `waiting: N dungeon run(s) in progress`,
and `area/deploy_pending.txt` stops new runs from starting or being joined
so the open ones end. After three hours from its first wait for a commit
(`TOC_DUNGEON_WAIT_MAX`, seconds) it deploys anyway and says so; `[deploy
now]` does not wait. The marker is removed after the deploy and whenever
nothing is pending; the game ignores one older than an hour. If the runs
cannot be counted while the game runs -- the journal missing (the game
writes it at every boot), unreadable or not in the game's format, or the
marker not written -- the status reads `deferring <sha>: open dungeon runs
cannot be ruled out -- <why>`, staff get one WIZINFO a reason, and the
three-hour cap does not apply; after a day of it without a break
(`TOC_DUNGEON_UNKNOWN_MAX`, seconds) it deploys with a `WARNING` in the
status, the log and WIZINFO. A deploy by
hand does not wait, but prints the open runs it will close as crashes. A deploy by hand is the other override; both
markers are explained once, in [New Machine Setup](new-machine-setup.md)
("Ship code from anywhere"). Docs, tests and state-sync commits never
trigger it. What it
decided last is in `/srv/toc/current/log/auto-deploy.status` (also in
git, via the state sync), the live commit in `log/deployed-commit`, and
its history in `journalctl -t toc-auto-deploy`. To stop it:
`sudo systemctl disable --now toc-auto-deploy.timer`. If a deploy failed,
`/var/lib/toc-auto-deploy/last.log` has the output; it will not retry
that commit, so push a fix or run `toc-deploy` by hand.

## Are we actually backed up right now?

Read the operations summary first. It judges every backup and self-healing
job from what the job recorded -- never from systemd's word that a unit
ran -- and it is in three places, so one of them answers even when another
is what broke:

```bash
cat /var/lib/toc/ops-summary.json            # on the host
curl -s https://timesofchaos.com/api/ops-summary   # anywhere: 200 only when "ok" and fresh
git show origin/main:log/ops-summary.json    # in git, via the state sync
```

`"overall": "ok"` and an empty `problems` list is what you want; each
problem is one line naming the job and why. A `generated_utc` older than a
quarter hour means `toc-heartbeat.timer` itself has stopped -- and in git,
that the sync has. The checks (`deploy/windows-vm/toc-ops-summary`, every
five minutes):

| check | healthy when |
| --- | --- |
| `game` | `toc-game-probe` gets a count (the loop runs) |
| `web` | the dashboard answers `/api/health` |
| `public_sync` | a verified sync under 20 minutes old, no refused drop, and the last success whole: one that pushed but left something behind (`partial=` in its receipt -- an hourly copy that failed, unpushed commits that could not be carried) is a problem |
| `mirror` | judged by what the host is configured to do (`MIRROR_REMOTE` in `toc-state-sync.service`, read through systemd) as well as by its receipt: not configured is `off`; configured and the sync never run is `pending`; configured, the sync run, and no receipt is a problem; otherwise the receipt under 20 minutes old, `ok`, and holding the very commit the public sync last verified on GitHub (three minutes' grace while it catches up, 2026-11-29) |
| `game_archives` | the game's own newest archive in `backups/` under 5 hours old **and whole**: read through member by member as a restore would, holding character files that open with `#PLAYER` (an empty `player/` is not a backup), the whole gzip stream checked as `gzip -t` would; the verdict is remembered by name, size, mtime and SHA-256 and read through again after six hours (`TOC_ARCHIVE_REVERIFY_MIN`). A damaged newest archive names how old the last whole one is |
| `disk` | 4 GB and 10% of inodes free |
| `recovery` | the last `toc-game-recovery` run (every two minutes) ended 0 with no failed restarts |
| `units` | every support unit loaded from the file the repository ships, its timer active, no daemon-reload outstanding, and no unit whose last run `failed` |

For the public sync alone:

```bash
cat /run/toc-state-sync.status
sudo cat /var/lib/toc-state-sync/last-attempt /var/lib/toc-state-sync/last-success
systemctl list-timers 'toc-state-sync*'
```

`ok ... last_attempt=ok ... unpushed=0` is what you want. `toc-state-sync`
commits characters, gods, heroes, the note board, the reports and the logs
to `main` within seconds of every save and at least every minute
(`toc-state-sync.path`, `toc-state-sync.timer`); `toc-state-sync-check` complains every
quarter hour if that stops, to the journal, to that marker file, and
into the game where staff will see it (WIZINFO).

**The private mirror follows the verified public commit** (review,
2026-11-29/30). After the public push is confirmed, the sync pushes to the
mirror exactly the commit GitHub was seen to hold -- the one `last-success`
records as `remote_commit`; if `main` moved on during the check, that is
the newer commit GitHub showed, once it is shown to contain this run's --
never forced, and nothing at all (`no commit verified on GitHub to
mirror`) when no commit was verified. The `mirror` check compares the
whole commit id in the mirror's receipt with the public receipt's. A
mirror receipt written before the latest public receipt, holding an
older commit, is `catching up` -- not a problem -- for three minutes after
the public receipt (`TOC_MIRROR_GRACE_SEC`, 180); after that, or if a
mirror run after the public receipt still holds another commit, it is
`behind` and reported. A run cut off between the public receipt and the
mirror push used to leave an older `ok` that still looked current.

**How the sync reports itself** (review, 2026-11-23). Its unit used to take
exit 1 for success and the check judged systemd's `Result`, so a sync
failing every run read healthy. Now every run writes `last-attempt`
(`ok`, `nochange`, `skipped` by a deploy, or `failed` and why), and
`last-success` is written only when GitHub shows the run's commit: a push
`git ls-remote` then sees, or a run with nothing to commit whose tree
GitHub already holds. The check judges those: no receipt, a receipt older
than 20 minutes, or an unpushed count it cannot read is a failure. The
timers run on the wall clock (`OnCalendar`), so a failed run is tried again
a minute later whatever systemd thinks of it.

**A drop it refuses.** A `player/`, `gods/` or `heroes/` that lost more than
a fifth of its files since the last sync (once it holds ten), or emptied, or
cannot be read all the way down -- a disk not mounted, a restore half done
-- is refused before anything is copied: nothing is mirrored with
`--delete` and nothing is pushed, so GitHub keeps the last good state.
Each part is judged on its own as well as the whole: characters by name
across `player/` and `player/archive/` (archiving moves one, so a move is
not a loss), every other subdirectory of `player/` alone, any part that
had files and now has none, and the `player/recovery/*.tsv` ledgers, which
may never get shorter. The check reports a refusal at once. If the drop is meant (old characters purged),
let it through once:

```bash
echo "purged the test characters, ticket 12" | sudo -u toc tee /var/lib/toc-state-sync/allow-drop
```

The reason, the counts and the run are in the commit message and the
journal; the file is set aside as `allow-drop.used-<epoch>` and ignored once
it is a day old.

If it is failing, the usual causes are the deploy key
(`/srv/toc/.ssh/id_ed25519_state_sync` and the repository's deploy key
list must agree), a full disk, or a corrupt clone at
`/srv/toc/state-repo` (symptom: `object file ... is empty` -- move the
clone aside and let the sync re-clone).

### From the website, without SSH

The admin website's **Operations** page has a **Server maintenance**
panel (2026-11-22) that runs a fixed list of actions on the host, behind
the admin token:

| Button | What it does |
| --- | --- |
| Run the state sync now | starts `toc-state-sync` and shows its last journal lines -- the reason it fails |
| Repair the state sync | moves `/srv/toc/state-repo` aside to `state-repo.broken-<stamp>` (kept, never deleted) and runs the sync, which clones afresh |
| Check for a deploy now | starts `toc-auto-deploy` at once; it still ships only code CI passed and still holds for players |
| Deploy main now | runs `toc-deploy` (warns and saves players, rolls back by itself if unhealthy); asks you to type DEPLOY |
| Restart the website | restarts `toc-web` |
| Show the host's health | changes nothing: services and timers, the sync's last result, disk, memory, recent journals |

Each result -- state, exit status and output -- is listed under the
buttons. Nothing typed on the page is run: the dashboard (sandboxed, user
`toc`) writes `/var/lib/toc/host-actions/request`, and
`toc-host-action.path` starts the root helper `/usr/local/sbin/toc-host-action`,
which runs only the actions it names and writes results to
`/var/lib/toc-host-actions/` (also in the journal: `journalctl -t
toc-host-action`). `toc-deploy` installs the helper, its units and that
directory after a healthy deploy; until then the panel says "Not installed".

**From a session that can only push.** Commit a line to
`ops/host-requests.txt` -- `<32 hex id> <action> <unix time>`, the file's
header says how -- and push to main. The auto-deployer hands it to the
same helper within ten minutes (state-sync, state-sync-reclone,
restart-web and status only; never deploy, which a push already is), and
the state sync brings the result back as `log/host-actions/<id>` within
about a minute more. It starts no CI run and no deploy.

### What fixes itself

- The state sync clears a lock or rebase a killed run left, and a clone
  git calls broken is moved to `state-repo.broken-auto-<stamp>` and
  cloned afresh -- at most once an hour; broken again sooner, it waits
  for **Repair the state sync**. A network or GitHub failure is only
  reported. Since 2026-11-29 its git flushes every write to disk
  (`core.fsync`), so a power cut should leave the last whole commit rather
  than a broken clone; that day's cut needed the reclone.
- The journal is written to disk every ten seconds
  (`/etc/systemd/journald.conf.d/toc.conf`, from
  `deploy/windows-vm/journald-toc.conf`), so the run-up to a power cut is
  kept.
- After a boot, UptimeRobot's backup and mirror monitors (they read
  `/api/ops-summary?only=...`) stay red for one heartbeat, about five
  minutes, while the game starts. They turn green on their own.
- Every two minutes `toc-game-recovery` starts any enabled toc timer (and
  the helper's path unit, and caddy) found stopped, starts `toc-web` if it
  is down, and restarts it after two missed health checks in a row. A
  maintenance window (`/etc/toc/maintenance`) or a deploy leaves all of it
  alone, and a unit disabled on purpose stays off.
- The disk. The sync's git clone is shallow and packed as it grows, the
  build tree is packed by the auto-deployer, and when the disk falls below
  6 GB free the recovery timer clears what can be made again (the journal,
  apt's cache, the git copies, old rollback archives and set-aside clones,
  old saved binaries) and tells staff on WIZINFO. Staff are also told every
  fifteen minutes while less than 4 GB is free. On 2026-11-22 the disk had
  filled with 43 GB of loose git objects and the sync failed for a day.

## The machine is gone

**First choice, if the account still exists:** restore the boot volume
from a backup. Its `toc-weekly` policy keeps an incremental backup each
Sunday at 10:00 UTC for 20 days, alongside the manual full backup
`toc-boot-2026-11-29`: at most 4, all within the free 5. In the OCI
console, go to Storage -> Boot volume backups -> the newest -> Create
boot volume, then create an instance from that volume (A1.Flex, 4 OCPU /
24 GB), and move the reserved IP `toc-server-ip` to it. Everything on
the machine comes back as it was at the backup, setup included. Then
bring player state up to the minute from GitHub, as below. A backup is
up to a week old, while the state sync is at most a minute behind.

This is the one that matters, and it is rehearsed rather than
theoretical. On any fresh Debian-family box:

```bash
sudo apt install -y build-essential cmake zlib1g-dev libcrypt-dev git python3-venv
git clone https://github.com/jeremydbean/toc2026.git /tmp/toc
sudo sh /tmp/toc/deploy/toc-restore
```

`toc-restore` clones, confirms the characters really came with the
clone, builds, validates the world, installs to `/srv/toc/current`, and
now also installs every systemd unit, builds the dashboard venv, writes
a fresh admin token and starts the game -- so it comes up running and
self-restarting. It stops rather than proceeding if the repository has
no characters in it.

Rehearse it any time without touching anything live:

```bash
TOC_PREFIX=/tmp/drill sh deploy/toc-restore
```

Last rehearsed 2026-10-01 on the Oracle host: 968 characters, 212
heroes, world validated, about two minutes.

Three things are not in the repository, and none blocks a restore
because each can be made again:

- the admin token -- `openssl rand -hex 32` into `/etc/toc/web.env`
  (toc-restore writes one if none exists)
- the state-sync deploy key -- `ssh-keygen -t ed25519`, then add the
  public half to the repository with **write** access, so backups resume
- the private mirror's deploy key (`/srv/toc/.ssh/id_ed25519_github_mirror`,
  toc's, 0600) -- made the same way and added, with write access, to
  `toc2026-player-backups`; until then the `mirror` check reports it and the
  public sync goes on regardless

One host-specific step is not automated, because it is per-provider:
**open the game port in the firewall.** On the Oracle box that is an
iptables ACCEPT before the REJECT rule, saved with
`netfilter-persistent` -- the OCI security list alone is not enough.
Most other providers (Linode and the like) need nothing here.

The restore brings the website up on public 9001 over plain HTTP. Put it
back behind Caddy with `toc-web-proxy` (see "The website" above): it opens
80 and 443 in iptables itself, but the provider's own firewall (the OCI
security list) is still yours to open.

### Restoring over an install that is still there

`toc-restore` builds the whole new tree beside the live one and swaps it
in; nothing live is touched until the new tree is whole (reviews,
2026-11-23 and 2026-11-24):

- **Everything that can refuse refuses first.** A `current/` that already
  holds state is refused, before the clone, unless `TOC_RESTORE_REPLACE=1`
  is set. Then the maintenance lock (below) is taken, and the clone, the
  build and the world check run, all outside `current/`.
- **Staged.** The code and the state (`deploy/toc-restore-state`) are laid
  into `/srv/toc/.restore-stage-<UTC stamp>/` and the state compared with
  the checkout file for file. A failure here deletes the stage and leaves
  the game running, untouched.
- **Under the maintenance lock** (`/run/toc-deploy.lock`), which every
  other writer defers to: `toc-state-sync`, from its timer or its path
  unit, skips; `toc-auto-deploy` waits; `toc-game-recovery` neither
  restarts the game nor turns a stopped timer back on. Under it the
  restore stops `toc-game` and `toc-web` itself -- you do not stop
  anything first -- carries the old tree's runtime files (`area/*.txt`
  and the like) into the stage, and swaps: the old `current/` is
  **renamed** to `/srv/toc/pre-restore-<UTC stamp>/`, whole, never
  deleted, and the stage renamed into its place. The game's own archives
  (`backups/`) are moved across into the new tree.
- **A step that fails before the swap is finished puts the old tree back**
  and starts again what it stopped (exit 1); a failure before anything was
  stopped just deletes the stage. Each stage's failure is tested
  (`tests/test_player_backups.py`, `RestoreSwapTests` and
  `RestoreStateTests`), as is a sync started in the middle of a restore
  (`test_a_sync_mid_restore_never_pushes_a_half_laid_tree`, which pushed
  11 characters of 12 before the lock).
- **After the swap nothing rolls back.** Once the restored tree is renamed
  into place, a required unit that does not come up (exit 4) or a backup
  verdict that fails (exit 6) leaves the restored tree in place -- for
  exit 6, running -- and the old tree whole in `pre-restore-<stamp>/`.
  Putting the old tree back then is your decision, not the script's.

```bash
cp /srv/toc/build/deploy/toc-restore /srv/toc/build/deploy/toc-restore-state /tmp/
sudo TOC_RESTORE_REPLACE=1 sh /tmp/toc-restore
```

(Run from a copy: the restore fetches into `/srv/toc/build`, and a script
`sh` is still reading must not change under it. It takes the lock before
it touches that checkout, which a deploy also uses.)

On a host whose units are already installed, `TOC_RESTORE_SKIP_SERVICES=1`
restores the tree, starts again what it stopped and leaves the units
alone. Each restore leaves a `pre-restore-<stamp>/` -- a whole tree --
for you to delete once the restored game is known good.

Second review, 2026-11-24 -- what else a restore now refuses or proves:

- **Never into a name that is taken.** A `pre-restore-<stamp>/` already
  there (two restores in one second) used to take the live tree *inside*
  it, and a rollback then put back the wrong tree. The old tree now goes to
  the first free `pre-restore-<stamp>`, `-2`, `-3`, ...; the earlier one is
  never touched, and a failed swap puts back the right tree.
- **Room first.** The stage is a second copy of the tree on the disk the
  game saves to. Before the clone, and again before staging, the restore
  checks `df` for what it is about to write plus `TOC_RESTORE_RESERVE_MB`
  (512) kept free for the game's own saves, and exits 5 -- nothing
  stopped, nothing written -- when there is not. `TOC_RESTORE_SPACE_CHECK=0`
  skips it, at your own risk.
- **Running, not just started.** A bare-host restore used to enable every
  unit with `|| true` and say "game is up" regardless. Now
  `deploy/toc-restore-verify` must find `toc-game`, `toc-state-sync.timer`,
  `toc-state-sync.path`, `toc-state-sync-check.timer` and
  `toc-game-recovery.timer` active and enabled (waiting up to 30 seconds for
  the game to boot), or the restore says **RESTORE NOT COMPLETE**, names
  each unit, and exits 4. `toc-web`, auto-deploy, the heartbeat and the
  host-action path are named as warnings. With
  `TOC_RESTORE_SKIP_SERVICES=1`, what it stopped must be active again.
- **`toc-restore-state` on its own is live.** It used to default to
  `TOC_RESTORE_LIVE=0`, so run by hand into `/srv/toc/current` it swapped
  state under a running game and sync with no lock. Every run now takes the
  maintenance lock and refuses while `toc-game` runs, unless
  `TOC_RESTORE_LIVE=0` is given -- which only `toc-restore`'s own staging
  call does, and which is refused for the live tree itself
  (`TOC_LIVE_TREE`, `/srv/toc/current`, symlinks resolved).

- **A game systemd did not start is seen too** (third review, 2026-11-24).
  Both scripts read `/proc` for a process named `merc` -- or `rom`, the
  CMake build's `bin/rom` (fourth review) -- working in the tree: `toc-restore-state` refuses (exit 2), `toc-restore` puts the old
  tree back and starts again what it stopped. A host with no `/proc` is not
  checked this way -- stop any hand-started game yourself.
- **The game running and backups reaching GitHub are two verdicts.** A
  fresh host has no state-sync deploy key, so its sync timer runs and every
  sync fails. The bare-host restore now ends with `GAME:` and
  `REMOTE BACKUPS:` lines: the second is *verified* only when the key at
  `/srv/toc/.ssh/id_ed25519_state_sync` is readable and a dry-run push with
  it is accepted (GitHub refuses a read-only key there, so this proves
  write access without writing) -- both as `toc`, with `HOME=/srv/toc`
  and the sync's own ssh options, as `toc-state-sync.service` runs (fourth
  review: as root, a key or `known_hosts` only root had passed) -- **and**
  a sync has carried the *restored* state to GitHub after the swap.
- **How the restore proves that** (review, 2026-11-27). Once the tree is
  swapped in, the restore lets go of its own hold on the maintenance lock
  and says so, because the sync skips while the lock is held: before this
  review it started the sync under its own lock, so the sync never ran and
  the verdict could never be met. If it was started by a caller that still
  holds the lock (`TOC_DEPLOY_LOCKED` set), it cannot let go and warns
  `the caller holds the maintenance lock, so the sync skips until it is
  let go`. It then runs one sync and hands `deploy/toc-restore-verify` the
  moment of the swap (`--since <epoch>`), the sync's clone (`--state-repo
  /srv/toc/state-repo`) and the restored tree (`--tree /srv/toc/current`).
  Full verification needs all four of:
  1. a `last-success` receipt in `/var/lib/toc-state-sync` written at or
     after the swap -- a receipt from after the restore began but before
     the swap no longer counts;
  2. that receipt's `remote_commit` equal to the clone's `HEAD`;
  3. the remote branch (`git ls-remote origin`) standing at that same
     commit;
  4. the clone's `player/`, `gods/`, `heroes/` and `corpse/live/` the same
     as the restored tree's, file for file (`versions/` aside; a directory
     missing on one side counts as empty).

  Push access without that is reported as push access, not as a backup.
  Anything short of it is **GAME RUNNING, BACKUPS NOT VERIFIED** and exit 6
  -- on a bare host and on an existing host restored with
  `TOC_RESTORE_SKIP_SERVICES=1` alike. Exit 6 does not roll back (above).
  After putting the key in place (or letting go of the lock), check again.
  The bare-host message prints this command with the swap's epoch filled
  in; use it. On an existing host, or if it has scrolled away, any epoch
  after the swap is valid -- the one taken just before the sync you run
  now is simplest:

  ```bash
  since=$(date +%s)                          # or the epoch the restore printed
  sudo systemctl start toc-state-sync.service    # oneshot: returns when the run ends
  sudo sh /srv/toc/build/deploy/toc-restore-verify \
      --backup-key /srv/toc/.ssh/id_ed25519_state_sync \
      --backup-remote git@github.com:jeremydbean/toc2026.git \
      --as toc --home /srv/toc --sync-receipts /var/lib/toc-state-sync \
      --since "$since" \
      --state-repo /srv/toc/state-repo --tree /srv/toc/current \
      toc-game.service
  ```

  `REMOTE BACKUPS: verified -- ... holding the restored state` is the
  answer you want; exit 0 from the verifier, 3 when backups are still not
  verified.

Exit codes: 0 done -- restored, running and backups verified; 1 failed
before the swap was finished, with the old tree back (or nothing touched);
2 the lock is held or a game is running (or the live tree was asked for as
a stage); 3 the target holds state and `TOC_RESTORE_REPLACE=1` was not
given; 4 restored but a required unit is not running (no rollback); 5 not
enough free space; 6 restored and the game running, but remote backups not
verified (no rollback; bare or existing host).

### When GitHub is unavailable

Both GitHub copies -- the public repository and the private mirror -- live
in one GitHub account. Losing the account, or GitHub being down when the
host is also lost, leaves only a copy held elsewhere. Keep one:

```bash
git clone --mirror https://github.com/jeremydbean/toc2026.git /Volumes/Drive/toc-mirror.git   # once
git --git-dir=/Volumes/Drive/toc-mirror.git remote update                                   # regularly
git --git-dir=/Volumes/Drive/toc-mirror.git log -1 --format=%cI main -- player              # verify: recent?
```

The last line is the check that it is current: the date of the newest
commit touching `player/`. Older than the interval `remote update` runs
at means it has stopped. Restoring from it needs no network at all --
`toc-restore` takes any git source as `REPO`:

```bash
git clone /Volumes/Drive/toc-mirror.git /tmp/toc        # the scripts, from the drive
sudo REPO=/Volumes/Drive/toc-mirror.git sh /tmp/toc/deploy/toc-restore
```

(Copy the mirror onto the new box first if the drive cannot be attached
to it.) Rehearsed end to end with synthetic data, GitHub deleted, by
`tests/test_player_backups.py`
`test_a_mirror_on_a_drive_restores_with_github_gone`.

**Deferred (owner, 2026-11-23) until an always-on machine is added:** run
the `remote update` and the date check on it hourly, and alert when the
date is more than a day old. A copy that is not updated and checked is a
copy of some past day.

## Moving to a different machine on purpose

Same as "The machine is gone", plus:

1. Reserve the new box's public IP with the provider so it cannot change
   under you (on OCI, convert the ephemeral IP to a reserved one).
2. Point `timesofchaos.com`, `www.timesofchaos.com` and
   `toc.jeremybean.com` at the new address. DNS is maintained by hand
   (Namecheap for timesofchaos.com) -- nothing on the host updates it.
3. Copy the secrets (the token and the two deploy keys) across, or make new ones, and open the firewall
   (9000, 80 and 443). Run `toc-web-proxy` once DNS points at the new box.
4. Bring the game up, then enable `toc-state-sync` on the new host --
   and make sure the old host is no longer syncing, or the two will
   fight over the branch.

## What survives what

| | Where | How often | Survives a dead disk | Verified by |
| --- | --- | --- | --- | --- |
| Characters, gods, heroes, notes, reports, logs | `main` on GitHub, plaintext | within seconds of a save; every minute | yes | `last-success` (GitHub shows the commit) |
| The same, a second copy | private `toc2026-player-backups`, `main` | right after each push | yes | the `mirror` receipt; the `mirror` check |
| The same, held off GitHub | a `git clone --mirror` on a drive the owner holds | as often as `remote update` runs | yes, and survives losing the GitHub account | the newest player commit's date (below) |
| The game's own archives of `player/` | `/srv/toc/current/backups/` | 4 h and daily | no | gzip and a full listing before the rename; then `toc-ops-summary` (`game_archives`): the gzip stream to its end, every member read through, the verdict cached under a SHA-256 key and the archive read through again every six hours |
| Snapshots of each character | `player/versions/` | every save, milestones | no (the sync carries the tagged ones) | `#END` and a checksum |

The GitHub sync -- within seconds of every save -- is the live backup and it is running. It is
the whole off-host copy, by decision (owner, 2026-11-23): enough to
rebuild from (that is what "The machine is gone" does) but plaintext and
public. The encrypted six-hourly backup that used to sit beside it was
removed -- it archived nothing the sync did not already carry, added no
secrecy over data that is already public, and cost an age key that could
be lost. A private plaintext mirror now follows each push; a copy held
off GitHub, on a drive, is the one that survives losing the account
("When GitHub is unavailable" below).

## Recovery matrix

What each failure costs, worked out from the code (2026-11-23) and timed
on the host (2026-11-24). The times are what those trials and a day of the
live journal showed, not promises: a slow GitHub, a deploy or an outage
stretches them. "A character's save" is every tick online
(`AUTOSAVE_CYCLE_TICKS` 1; a tick is 40 to 80 seconds, at random), and at
every level, quest, death, restore, stash change and quit; a save counts
only once the file, its rename and the directory are flushed to the disk.
A save reaches GitHub, and then the private mirror, in seconds
(`toc-state-sync.path`; "The recovery point, measured" below).

| Failure | What it is restored from | Data that can be lost |
| --- | --- | --- |
| **Game process crash** | each character's last save on the host; `toc-game-recovery` restarts the game within two minutes | that character's play since its last save: at most one tick, 80 seconds |
| **Power loss / kernel crash** | the same saves: flushed before they count, so the previous file stands, never a torn one | the same as a crash: at most one tick (80 seconds) of a character's play |
| **Full disk** | the last good save of each character: a save is written aside and renamed only when whole, so a failed one leaves the old file; the game's archive is skipped and staff told on WIZINFO; `disk` alarms below 4 GB | play after the disk filled, if the game stops before space is freed; nothing already saved |
| **A corrupt or wrong player file** | `player/versions/` (a snapshot at every save, at most one a minute; milestones before every death, remort, deletion, staff change and restore), git history within seconds of each save, the game's archives | the minute between the last good snapshot and the damage; `PRESTORE <player> <stamp>` |
| **A failed push** (network, GitHub, the key) | everything is still on the host; each run's commit is kept and carried into the next push (`refs/toc/unpushed/*` and `unpushed-*.bundle`), never reset away | nothing while the host survives; the off-host copy lags by the outage, and `public_sync` goes red after 20 minutes |
| **The host lost** | the public repository (and the private mirror): the last push, seconds behind the last save | the unsaved play since a character's last save -- at most one tick, 80 seconds -- plus the time a save takes to reach GitHub: about 7 seconds, at worst about 40 (a minute more if a push races another pusher, or for as long as a deploy holds the lock); the whole of a push outage, if one was running when the host went |
| **GitHub access lost** (the account, or an outage) | the host, untouched; the drive mirror if it is kept | nothing while the host lives. Host and GitHub both lost: back to the drive mirror's last `remote update` -- everything, without one |
| **A restore onto a host that still has state** | the backup, staged beside the live tree and swapped in under the maintenance lock | nothing: the restore refuses before writing unless asked to replace, stops the game itself, moves the old tree aside whole (`pre-restore-<stamp>/`), and puts it back if a step before the swap fails; after the swap a failed unit or backup verdict leaves the restored tree in place and the old one aside for you |

Two windows remain: the play since a character's last save (at most one
tick, 80 seconds) and the time a save takes to reach GitHub -- seconds,
longer during a deploy or a push outage, which the game plays through.

### The recovery point, measured (2026-11-24)

Timed on the host with systemd 255, real units and synthetic data (a
local remote, a push slowed by 4 s to match GitHub), and from a day of the
live sync's journal:

| From a save to the off-host copy | Time |
| --- | --- |
| a save with no sync running: the 3 s debounce, the copy, the push | 7.3 s (live runs: median 7.1 s, 95th percentile 11.9 s, longest 17.7 s) |
| a save just after a running sync's copy | 11.4 s, at worst two runs (about 40 s); **before this review** it waited for the next minute's tick -- 26.8 s in the trial, up to about 80 s, and a minute more if that tick met the deploy lock (two in half an hour on the live host) |
| a sync meeting `toc-game-recovery` (0.6 s every 2 min) or auto-deploy's check (2-3 s every 10 min) on the lock | waits up to 15 s; it used to skip to the next tick |
| a push that races another pusher | up to five tries, 30 s of waits between |
| a deploy or a restore holding the lock | skipped until it ends (a deploy: up to 77 s seen), then the next tick |
| a network outage | the whole outage; each try now gives up in 15 s (it hung 133 s per git command without `ConnectTimeout`) |

Saves that go on through three rounds of one run are left to the timer,
which now fires on the minute (`AccuracySec=1s`). So in those trials,
losing the whole host with the network up and no deploy running would
have cost a character at most one tick of play (80 s) plus about 40 s --
about two minutes at the worst seen, about 40 s typically. These are
observations from one day and one test rig, not a guarantee.

## How near zero loss this gets

Built on 2026-11-23 (owner: as near zero loss as can be had; the private
GitHub mirror as the store; play never held up by an outage):

- **Every save reaches GitHub within seconds.** `toc-state-sync.path`
  starts the sync when a save is renamed into `player/`, `gods/`, `heroes/`
  or `corpse/live/`; the run pushes the public repository, verifies it, and
  pushes the same commit to the private mirror. A save made while a run is
  going starts none -- systemd drops it -- so the run goes round again when
  anything changed after its copy. The timer, every minute, catches the
  rest.
- **Every playing character is saved every tick** -- 40 to 80 seconds
  (`AUTOSAVE_CYCLE_TICKS` 1) -- besides every level, quest, death,
  restore, stash change and quit.
- **Availability first through an outage.** When the network or GitHub is
  down the sync's commits are kept and carried forward, never reset away,
  and the first run that can push sends them all. The game never waits.
  A save is lost only if the host itself dies during the outage.

What this does not give, and cannot on its own: **zero data loss.** A
sync that pushes after the save is a copy taken *after* the fact, so the
recovery point is never zero:

- play since a character's last save (at most one tick, about 80 seconds)
  is only in the game's memory;
- a save made while the host is cut off from GitHub is on the host's disk
  alone until the first push that succeeds -- lose the disk then and it is
  gone, however long the outage ran;
- a save in the seconds before a host dies may not have been pushed yet
  (a run takes seconds; three rounds at most, then the minute timer);
- what the sync never carries -- `backups/`, the game's own archives, and
  anything outside `player/ gods/ heroes/ log/ corpse/` -- is not
  recovered from GitHub at all.

Zero loss would need the game to wait for a remote acknowledgement before
it calls a change made, which this design chose against (availability
first). What is not built, and would close the last window -- the play since a
character's last save -- is described below. The design choices it
would need are recorded so the next step starts from them.

### The last step: a per-change journal

The one window left is the play since a character's last save -- at most
one tick, 80 seconds. Closing it means saving each change that matters as it happens,
not on a cycle: a write-ahead journal of character changes, appended and
flushed locally at every change, replayed over the last save at boot, and
pushed with the saves (the sync already carries everything under
`player/` within seconds). It was not built on 2026-11-23 because it means
hooking every place a character's state changes in a twenty-year-old C
codebase -- hundreds of call sites -- with a replay that must reproduce
them exactly (commands cannot simply be re-run: combat and loot are
random). A cheaper half-step, if ever wanted: save a character within a
few seconds of any command they issue, instead of on the minute -- care
needed, because a command can extract the character it ran for.

The choices it would inherit are already made: the store is GitHub (the
public repository and the private mirror, in that order); an outage is
availability first -- play goes on, the journal and the commits queue, and
the first push that succeeds sends them; nothing waits for an
acknowledgement, so a save is lost only if the host dies during an outage.
A stricter policy -- refusing logins once a bounded backlog of unconfirmed
changes is reached -- would need the game to read the sync's receipts,
which it does not.

## Rolling out the 2026-11-23 hardening

A push to main deploys the code but not all of it at once: the
`toc-deploy` that ships `toc-install-units` is the copy already on the
host, so the support units go in on the auto-deployer's next run after
it, from the build tree at the live commit (or on the next deploy). On
the host, after the deploy:

```bash
sudo journalctl -t toc-auto-deploy -n 20 --no-pager  # "installed and verified the support units"
sudo sh /srv/toc/build/deploy/windows-vm/toc-install-units /srv/toc/build/deploy/windows-vm
systemctl list-timers 'toc-*'                        # OnCalendar times, all active
systemctl show toc-state-sync.service -p SuccessExitStatus -p FragmentPath  # no "1"
sudo /usr/local/sbin/toc-ops-summary; cat /var/lib/toc/ops-summary.json
curl -s -o /dev/null -w '%{http_code}\n' https://timesofchaos.com/api/ready   # 200
```

Then, by hand, the two things that are accounts:

1. **Watching it from outside.** The free way (owner, 2026-11-23:
   UptimeRobot, no second service): HTTP monitors that read the verdict --
   `https://timesofchaos.com/api/ops-summary?only=public_sync,game_archives,disk,recovery,units`
   for the sync, the archives, the disk and self-healing, and
   `...?only=mirror` for the private mirror. `only` judges just the checks
   named (any of `game`, `web`, `public_sync`, `mirror`, `game_archives`,
   `disk`, `recovery`, `units`; another name is a 400),
   and a summary older than a quarter hour is a 503 whatever it says, so a
   stopped checker alarms too. These routes answer **HEAD** as well as
   GET: UptimeRobot sends HEAD, and until 2026-11-23 they returned 405 to
   it, so both monitors showed a two-hour outage while the game was up.
   When a monitor and `curl` disagree, the web log names the method. Or
   **the heartbeat**: a check at a
   dead-man's-switch service (healthchecks.io's free tier has twenty; a
   10-minute period), its URL in `/etc/toc/heartbeat.env`
   (`deploy/heartbeat.env.example`, root, 0600). The next summary says
   `sent ok`.
2. **An outside check of the game**: an uptime monitor (or OCI Health
   Checks, an HTTP monitor on `https://timesofchaos.com/api/ready` --
   free within the Always Free allowance, which needs an IAM policy for
   the health-checks service and an alarm topic) that alarms on anything
   but 200.

Then prove it, once: a restore drill from the public repository into a
scratch directory (`wiki/player-backups.md`, "Proving a restore works"),
never over the live tree; and `toc-ops-summary` reading `"overall": "ok"`.
Until all of that is seen, the hardening is source code and installed
units, not a verified backup.

## What a review reads first

A session that cannot reach the host reads, in this order:

1. `git show origin/main:log/ops-summary.json` -- the verdict. Its
   `generated_utc` is the newest moment anything on the host spoke; old,
   and the sync (or the host) is down.
2. `git log -1 --format=%cI origin/main -- player` -- when a save last
   reached GitHub.
3. `log/auto-deploy.status` and `log/deployed-commit` -- what is live.
4. A `status` host request (`ops/host-requests.txt`) when the summary is
   stale: its answer comes back through the sync as
   `log/host-actions/<id>`, so it cannot help while the sync is the thing
   that is broken. Then it is the owner's: the heartbeat monitor will have
   alarmed already.

Staff in the game hear of a failing sync, a low disk and a skipped game
backup on WIZINFO -- never ANNOUNCE.

Player state is committed in **plaintext** to a public repository. That
is deliberate: it is a test environment, the owner would rather lose the
secrecy than the characters, and anyone cloning the repo to run the game
themselves gets a populated world. See the note in `AGENTS.md` before
changing it.
