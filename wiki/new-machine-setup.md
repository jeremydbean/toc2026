# New Machine Setup

How to go from nothing to full control of Times of Chaos from a machine that
is not the usual desktop -- a second PC, a laptop, a phone with a shell, or a
VPS. Written so that if the usual desktop is gone, this page plus your Oracle
account and GitHub login are enough to rebuild everything.

Nothing on this page is a secret. The private key and the admin token are
**not** here and never should be; this tells you where they live and how to
get them, not what they are.

---

## What "full control" needs

Two independent things:

1. **Ship code** -- edit, build, test, and get it live. Needs only a clone of
   the repo and a GitHub push login. **Works from any machine, including a
   cloud/sandboxed Claude session.**
2. **Reach the host directly** -- deploy instantly, read the live game, run
   staff commands on the box, rotate secrets. Needs the SSH **key** on the
   machine and a network that allows outbound port 22 (or 443). **Works from
   any real machine you set up.** A cloud or sandboxed session generally
   cannot: the ones this project has used had no `ssh`, no copy of the key
   and an HTTPS-only proxy that does not reach the host (see AGENTS.md,
   "Where This Actually Runs"). Check the session you have rather than
   assuming either way.

For day-to-day work on a friends game, (1) is enough: a push ships itself once
CI vouches for it and no player who is not staff is on (see below). (2) is for when you want
it at once or need to touch the host.

| Capability | Clone + GitHub | + key + port 22 | Typical cloud sandbox |
|---|---|---|---|
| edit / build / test / commit / push -> deploy | yes | yes | yes |
| instant SSH deploy, read live host, run restores, rotate token | no | yes | usually no |

---

## Ship code from anywhere (no host access needed)

A push to `main` **is** the deploy, but not at a fixed delay.
`toc-auto-deploy` looks every ten minutes. It ships the newest commit that
changed deployable code only when all of these hold:

- the `deploy-gate` job of a Validate run on a push to `main`, for that
  commit or one built on it, passed -- nothing else counts, and a
  cancelled, failed or missing run ships nothing;
- the game reports no mortal playing. It waits for mortals only: it reads
  MSSP's MORTALS count with `toc-game-probe --mortals` (2026-11-29), so
  staff online, however many and with no mortal on, do not hold it -- they
  get the deploy's warning and save like anyone. With mortals online the
  commit is held (`holding <sha> (...): N player(s) online; deploying when
  the game is empty`) and looked at again every ten minutes. A count the
  probe cannot read -- a probe that fails, or anything but a number -- holds it too
  (`the game did not say who is online`); only a game with nothing
  listening at all is deployed without a count;
- that commit has not already failed to deploy or been rolled back.

It then runs `toc-deploy` pinned to that commit, which rolls back if the game
does not come back healthy. Docs-, test-, and state-sync-only commits do not
trigger it.

```bash
git clone https://github.com/jeremydbean/toc2026
cd toc2026
# ...make a change...
git fetch && git rebase origin/main && git push origin HEAD:main
```

How long a full CI run takes varies (`tests/ci_durations.json` and the
run's step summaries say what it is now), and the empty-game hold can add
any amount. Two overrides exist, each read only from a line of its own in a
commit message; when you merely mention one, keep it inside a sentence or
in backticks as here. The marker `[deploy now]` on the commit that changes
the code skips the wait for CI for that commit (it does not cover code
pushed after it) -- `toc-deploy` still refuses anything that does not build
or whose world does not load. The marker `[deploy with players]`, on any
commit waiting to ship, lifts the empty-game hold and nothing else: CI must
still pass, and players are warned and saved before the restart. Use it
only when the owner has asked to ship with people on. Neither marker but
`[deploy now]` skips the wait for open dungeon runs: while one is going the
deploy waits (three hours at most; a day if the game's journal of runs
cannot be read) and no new run starts
([Disaster Recovery](disaster-recovery.md) has the details).

Check what is live without any host access:

```bash
git fetch
git show origin/main:log/deployed-commit      # the commit and when
git show origin/main:log/auto-deploy.status   # what the auto-deployer last did
```

The host also syncs `area/bugs.txt`, `typos.txt`, `ideas.txt`, `notes.txt`
and `log/toc.log` into the repo with every sync run -- one follows each
character save within seconds, and the timer runs one every minute -- so `git show origin/main:area/bugs.txt` reads the reports
without host access. Treat those synced copies as a backup, not the live
board: they are usually a minute or less behind, and further behind
whenever the sync is skipped or failing (a deploy or restore holding the
lock, a push outage). Those files carry player IP addresses -- filter them
out of anything you print or paste.

To read, investigate and answer reports, use `tools/reports.py` (`list`,
`show <id>`, `reply <id> "..."`, `--now` to send at once) rather than
reading the files by hand; it works from the same synced state after a
`git fetch`. The workflow is in the [Operator Guide](operator-guide.md)
("Players' reports, and answering them").

### Building on a new box

- **Linux / macOS / WSL:** build natively.

  ```bash
  make                                               # c17
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build   # strict c17
  cd area && ../merc --check-area && cd ..
  JOBS=1 scripts/test-parallel.sh <module>           # the one relevant test
  ```

- **Windows:** the C only builds under WSL. From PowerShell or Git Bash:

  ```bash
  MSYS_NO_PATHCONV=1 wsl bash -lc 'cd /mnt/c/Users/<you>/toc2026 && make && cmake --build build'
  ```

A change must build under **both** trees before you believe it works; see
AGENTS.md for why they disagree.

---

## Reach the host directly (SSH)

### What the host is

- Oracle Cloud, ARM (aarch64) Ubuntu 24.04, on Always Free resources in a Pay
  As You Go account (since 2026-11-29, when the free trial's end stopped the
  instance; see disaster-recovery.md)
- IP `129.159.105.156` (a reserved IP; `timesofchaos.com`, `www.timesofchaos.com`
  and the older `toc.jeremybean.com` resolve to it)
- SSH user `ubuntu`, port 22
- Exposed: game 9000, website 80/443 (Caddy; the dashboard is on 127.0.0.1:9001
  behind it once `toc-web-proxy` has run -- see disaster-recovery.md), SSH 22
- On the box: `/srv/toc/build` (the checkout `toc-deploy` builds), `/srv/toc/current`
  (the live tree), units `toc-game`, `toc-web`, `toc-state-sync`,
  `toc-auto-deploy`, `toc-daily-backup`.

### Put the key on the new machine

The private key lives on the usual desktop at
`C:\Users\JeremyBean\Downloads\oci_game_private_key` (and a copy at
`~/.ssh/toc-oracle`). Back it up into a password manager so a new machine is
a copy-paste away:

```powershell
Get-Content -Raw C:\Users\JeremyBean\Downloads\oci_game_private_key   # PowerShell
```
```bash
cat ~/.ssh/toc-oracle                                                 # Git Bash / Linux / macOS
```

On the new machine, write that blob (from `-----BEGIN OPENSSH PRIVATE KEY-----`
through `-----END OPENSSH PRIVATE KEY-----`) to a file and lock it down:

```bash
mkdir -p ~/.ssh
# paste the key into ~/.ssh/toc-oracle with an editor, then:
chmod 600 ~/.ssh/toc-oracle
```

Add a host alias to `~/.ssh/config`:

```
Host toc-oracle
    HostName 129.159.105.156
    User ubuntu
    IdentityFile ~/.ssh/toc-oracle
```

Deploy and health-check:

```bash
ssh toc-oracle 'sudo /usr/local/sbin/toc-deploy'
ssh toc-oracle 'systemctl is-active toc-game toc-web'
```

Notes:

- Windows PowerShell's OpenSSH refuses a key whose file permissions are too
  open. Use Git Bash, or make sure the key file is readable only by you.
- If outbound port 22 is blocked on the new machine's network, `nc -vz
  129.159.105.156 22` will hang or say no route. Then either deploy by push
  (above) or set up SSH over 443 from a machine that can already reach 22.

---

## If the key is lost entirely

You are not locked out. Oracle Cloud's web console has a **Cloud Shell** and a
**serial / console connection** that get you onto the instance with no SSH key
at all. From there, append a fresh public key to
`~ubuntu/.ssh/authorized_keys` and you have SSH again. So as long as you can
log into the Oracle account and GitHub, the game is fully recoverable:

- **Host gone, account still there:** restore the boot volume from its newest
  backup (weekly `toc-weekly` policy, or the manual full backup) and move the
  reserved IP to it; see [Disaster Recovery](disaster-recovery.md) "The machine
  is gone".
- **Host gone (reclaimed, deleted):** stand up any Debian-family box and run
  `deploy/toc-restore`, which rebuilds a working game -- code and live player
  state -- from this public repo alone. See [Disaster Recovery](disaster-recovery.md).
- **Key gone:** recover SSH via the Oracle console as above.
- **Desktop gone:** nothing here depended on it. Clone the repo, restore the
  key from your password manager (or the console), and you have everything.

---

## Related

- [Disaster Recovery](disaster-recovery.md) -- the live host, deploys, backups,
  and rebuilding on a fresh machine.
- `AGENTS.md` -- the full engineering playbook, including "Connecting and
  shipping from a new session".
