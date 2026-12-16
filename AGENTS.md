# Agent Instructions For Times of Chaos

These instructions apply to automated coding work in this repository. Use the
source code, tests, and maintained guides as authority. Historical notes and old
wiki format pages are context, not proof of current behavior.

## Project Identity

- Repository: `jeremydbean/toc2026`
- Runtime: legacy single-process C MUD based on Diku/Merc/ROM
- World data: Latin-1 `.are` files loaded from `area/area.lst`
- Dashboard: FastAPI/Uvicorn in `webadmin/`
- Primary Make output: repository-root `merc`
- CMake output: repository-root `bin/rom`
- Game working directory: `area/`
- Default game/dashboard ports: `9000` and `9001`

Maintained documentation:

- `README.md`: project front door and quick starts
- `wiki/player-guide.md`: player progression and systems
- `wiki/player-command-reference.md`: player command map
- `wiki/achievements.md`: achievement catalog, command views, persistence, and hooks
- `wiki/player-backups.md`: snapshots, corpses, PRESTORE, and restores through git
- `wiki/game-client-guide.md`: browser terminal, ANSI, paging, and client controls
- `wiki/install-guide.md`: one-command installs (Docker or native), updates,
  backups, promote, uninstall -- for anyone running their own copy
- `wiki/hosting-guide.md`: deployment/configuration/persistence
- `wiki/disaster-recovery.md`: current Oracle Cloud hosting, deploy and recovery
- `mudlet/listing-submission.md`: Mudlet listing readiness and review handoff
- `wiki/operator-guide.md`: immortal and incident procedures
- `wiki/developer-guide.md`: architecture and development workflow
- `wiki/area-building-guide.md`: authoritative area format reference
- `wiki/validation-and-area-health.md`: validators and issue codes
- `wiki/hyrule-area.md`: generated Hyrule design and workflow
- `.github/SECURITY.md`: actual security boundaries and hardening
- `.github/CONTRIBUTING.md`: review checklist

## Non-Negotiable Data Safety

- Do not modify anything under `player/` or `gods/` without explicit user
  permission for the exact files and purpose.
- Treat `heroes/`, `backups/`, `.env`, logs, and player snapshots as sensitive.
- Never use a real character file as a test fixture.
- Do not expose or commit password hashes, admin tokens, private logs, IP data,
  or other player information.
- Do not modify archived `area/korzath2old.are` or
  `area/savedTrinidad.are` as active world content.
- Do not silently convert `.are` files to UTF-8. They are Latin-1 and contain
  `~`-terminated strings.
- Do not hand-edit generated Hyrule output for a lasting change. Update
  `data/hyrule_first_quest.json`, `data/hyrule_room_prose.json` (room names
  and descriptions), `data/hyrule_mob_prose.json` (enemy and boss text)
  and/or the generator, regenerate, and test.
- Work with existing uncommitted user changes. Never discard, reset, or rewrite
  unrelated work.

## Start Every Task With Context

1. Read `git status --short --branch`.
2. Inspect relevant code, declarations, tests, help, and documentation before
   deciding on an implementation.
3. Use `rg`/`rg --files` for search.
4. Trace cross-module contracts: command table, declarations, persistence,
   help, area data, parser, API, and tests.
5. Prefer established repository patterns over a new abstraction.
6. Keep scope narrow and preserve unusual behavior unless the task explicitly
   changes it.

Do not stop at a proposed fix when the user asked for implementation. Carry the
change through verification and a clear result.

## Build And Run

Primary Linux/macOS build:

```bash
make clean
make
cd area
../merc --check-area
../merc 9000
```

The Make build is `-std=c17` (it was `-std=gnu89` until 2026-11-11), with
ROM definitions and `libcrypt`/`libm` where applicable.

**Build both trees before believing a change works.** They disagree on more
than warnings:

- Both are strict C17 now (owner, 2026-11-11: the Makefile was
  `-std=gnu89`, and POSIX functions visible under one were hidden under the
  other). A file needing POSIX -- `getaddrinfo`, `fileno`, `ftruncate`,
  `fsync` -- must define `_DEFAULT_SOURCE` and `_POSIX_C_SOURCE` **before
  any header**, as `src/comm.c` and `src/act_wiz.c` do; `inet_aton` and
  `gethostbyname` fail both builds. They still differ in warning flags and
  in how `unix` is defined, so build both.
- `merc.h` defines `unix` as a fallback from its own include point, so a
  `#if defined(unix)` above that `#include` behaves differently in each
  build.

**If Make and CMake disagree on runtime behaviour, suspect the build before
the code.** Until 2026-09-18 the Makefile had no header dependency tracking:
its pattern rules depended only on the `.c` file, so editing a header
recompiled nothing. That is not a slow build, it is a silently corrupt one
-- `MAX_INPUT_LENGTH` sizes three arrays inside `DESCRIPTOR_DATA`, so
changing it rebuilt only the touched translation units with the new struct
layout while the rest kept the old, which links cleanly and then reads and
writes past the fields it thinks it is addressing. It is fixed with
`-MMD -MP` and `-include`, but `make clean` is still the safe answer to
anything inexplicable.

CMake:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cd area
../bin/rom --check-area
```

Sanitizers:

```bash
cmake -S . -B build-sanitize \
  -DCMAKE_BUILD_TYPE=Debug \
  -DENABLE_SANITIZERS=ON \
  -DTOC_BIN_DIR="$PWD/build-sanitize/bin"
cmake --build build-sanitize
```

Every CMake tree writes `bin/rom` unless `TOC_BIN_DIR` says otherwise
(2026-11-12), so a Release rebuild used to overwrite the sanitizer binary
a test was about to run; give a second tree its own `TOC_BIN_DIR`. The
default stays `bin/` for the docs, the area scripts and CI.

**Build cost, measured 2026-11-12** (4 cores, gcc 13, no ccache): a clean
Make build is 6.8 s at -j4 (24.3 s at -j1), CMake 8.0 s; touching
`merc.h` rebuilds 62 of 75 objects in 6.1 s; touching one `.c` file, 1.0
s. Parsing `merc.h` alone is 24 ms a file (about 1.5 s of CPU across a
build); the time is the large files (`act_wiz.c` 1.8 s). Splitting
`merc.h`, or a precompiled header, would save at most those seconds, and
only for edits to a part few files use, so neither was done.

Supported long-running native wrapper:

```bash
./startup.sh 9000
```

`area/startup.sh` delegates to the root `startup.sh`, for hosts that launched
from `area/`. The other retired root names (`startup`, `install`, `cleanup`,
`refresh`) were removed on 2026-11-12; use `startup.sh`, `install.sh`,
`make clean`, and `bash scripts/validate.sh build`.

Installed copies (Docker by default, `--native` without it):

```bash
./install.sh --skip-prerequisites      # or --native
./toc.sh status
./toc.sh logs
./toc.sh stop
```

Windows uses `install.ps1` and `toc.ps1`. Docker Compose binds both ports to
loopback by default; `--public`/`-Network Public` exposes only the game port.
Compose uses `restart: unless-stopped`, so use the launcher `stop` command when
the container must remain off. See "The Installers" below for what they
depend on.

## Validation

Full Linux/macOS/CI suite:

```bash
bash scripts/validate.sh
```

Full Windows PowerShell suite (requires WSL):

```powershell
.\scripts\validate.ps1
.\scripts\validate.ps1 -RunSmoke
```

Focused checks:

```bash
make
cd area && ../merc --check-area && cd ..
python3 scripts/check_parser.py
python3 scripts/check_exits.py
python3 scripts/check_resets.py
python3 scripts/check_shops.py
python3 scripts/area_lint.py --fail-on critical --limit 100
python3 -m unittest discover -s tests
python3 -m unittest tests.test_money_safety tests.test_bank_interest tests.test_pkill_persistence tests.test_achievements
git diff --check
```

Current October 2026 Python baseline:

```text
102 listed area entries
2,508 mobiles
3,762 objects
7,766 rooms
0 critical, 12 warning, 1,691 information findings
```

The Signet of Killuminati (object 25043 in `mountain.are`, 2026-11-15:
the quest tokens carry immortals' crests, and the owner asked for his)
added one object and one `object-has-no-source` finding, as the other five
tokens have: only a recover quest makes one. The quest token range is
25038-25043, and `tests/test_aquest_system.py` holds the picker to it.
The count read 3,761 and 1,690 before it.

The exploration maps (2026-11-12) added one mobile and one object and
exactly two information findings: the wandering cartographer (29942 in
`seasonal.are`, `mob-has-no-spawn`: `maps.c` places him) and the area map
(96 in `limbo.are`, `object-has-no-source`: `map_item_create` makes every
one). The count read 2,507, 3,760 and 1,688 before them.

The cleanup of 2026-11-11 took the Quest Zone's 13 rooms and its one
mobile, Temple Despair (the list entry and its 7 rooms) and 18 information
findings with them; the count read 1,707 before it.

The shared area reader (2026-11-11) took one information finding off: room
17024's `one-way-exit` was false, because the dashboard parser had missed
17022's `D3 too dark to tell` back to it. Recounted then: 102 areas, 2,507
mobiles, 3,760 objects, 7,766 rooms, 0 critical, 12 warning, 1,688 info.

The guardians' keys (2026-11-10) added exactly nine information findings:
each is `object-has-no-source` now, made by `hyrule_guardian_slain` at the
guardian's death for every player it credits, not by a reset. The count
read 1,698 before them.

The holiday fairs (`area/holidays.are`, 2026-11-02) added the entry, ten
mobiles (the vendors), thirty-nine objects and exactly fifty information
findings: every one of them is made by `holiday.c` -- a vendor when its
holiday starts, its wares, the decoration, the treats on corpses and the
eggs -- and nothing places them with a reset. The count read 102, 2,498,
3,721 and 1,648 before them.

The October 2026 fidelity audit's enemy corrections added generated
Hyrule enemies for kinds new to their band (darknuts in Levels 5 and 8, zols
in Level 4); the mobile count was 2,496 before them and the Hyrule maze copy
30756 went with the maze fix. Hyrule's cleared-room rewards (2026-10-26) added eight
`object-has-no-source` findings: both boomerangs, two maps and four
compasses are made by `hyrule_room_cleared` when a room's enemies die, not
by a reset (`CLEAR_REWARDS`). Small keys are laid out in other rooms too,
so they stay sourced. The count read 1,640 before them.

The achievement trophy REDEEM hands out (object 95 in `limbo.are`,
2026-10-25) added one object and one `object-has-no-source` finding: only
REDEEM makes it. The mobile count and two information findings had moved
before that without this baseline following; recount, do not copy.

Objects and information findings both rose by exactly 53 on 2026-10-04,
when every Hyrule guardian gained a drop for each armour slot its first five
left open (`BOSS_EXTRA_DROPS`, vnums 30700 on): like the first five, they
are made by `make_corpse`, so each counts as `object-has-no-source`.

Removing the catalog's unplaced plain red ring (`30261`) and Ganon's copy
of the Blue Ring of Hyrule (`30578`, the shop's ring now carries the name)
took two objects and two `object-has-no-source` findings off in October
2026.

Hyrule's NES pass (October 2026) moved all three. Mobiles rose by 68: the
78 people of Hyrule became a record each, replacing nine shared ones, and
Level 6's band lost its only gel, whose room was really an old man's.
Objects rose by 47 and information findings by exactly 45: the guardians'
drop tables are five pieces each, made by `make_corpse` like the enemy
drop potions, so they count as `object-has-no-source`; the rest are the
Magical Sword, bombs, the bigger bomb bag and a gravestone, less the
bottomless bomb satchel and the money caves' rupee piles. The four rooms
are the hint caves.

The mobile count rose by about ninety when Hyrule's enemies became one
generated record per kind per level band (see `wiki/hyrule-area.md`).
Objects rose by thirty-five, and information findings by twenty-seven, when
Hyrule's bosses gained Heart Containers and its enemies random drops: the
27 drop potions are made by `make_corpse`, not by a reset, so they count as
`object-has-no-source` exactly as Ganon's relics always have. Eighteen more
came with the dungeon chain -- eight guardian keys, nine chests and the
final Triforce piece -- and one more finding, The Triforce, which
COMBINE makes and nothing places.

The information count fell from 1,571 when 176 resets that had been
commented out as "(removed: room/obj does not exist)" went back in; every
vnum they named was present all along. See the changelog entry for the
parsing mistake behind the claim.

Seven list entries are help/social files without `#AREA` (`commands`,
`routelist`, `skills`, `spells`, `masters`, `toc`, `social`), so the native
validator reports 95 areas against the Python tools' 102 entries. Online
building saves into `custom.are` (`BUILDER_AREA_FILE`); because `area.lst`
lists it, boot creates no extra area. Do not force native and Python area
totals to match by removing valid files or hiding the builder area.

Run tests proportional to risk. Movement, combat, extraction, persistence,
world loading, command authorization, and queue changes need the full suite plus
manual gameplay checks.

**The full suite is about 250 module-minutes, and the maintainer does not
want it run routinely.** 216 modules, 1,553 tests (2026-10-25); around 110
modules boot a real server that parses every area file (the generated
Hyrule alone is 446 rooms and 1,519 resets), and `tests/live_mud.py`'s
`drain(n)` sleeps its whole window. No single module is the floor any
more: `test_hyrule_walkthrough` took ten minutes in fixed windows and
takes under four synced (2026-10-25); the slowest now run five to seven.
`tests/ci_durations.json` holds every module's measured time.

**CI runs what a change needs, and the policy is `scripts/ci/classify.py`**
(2026-10-25). The `plan` job sorts every changed path: state the game
writes (nothing to run), documentation (the cheap checks, plus any test
that holds a document to the code -- the achievements catalog, the install
guides; the five wiki pages the Oracle reads are dashboard content), the
browser client's static files (its browser and web tests), the dashboard's
Python (the modules that use it), test modules alone (those modules), and
everything else -- C, headers, area and generator data, scripts, the
harness (`tests/live_mud.py`, `tests/fixtures/`, `scripts/ci/`), CI and
deploy policy, dependencies, and any path the policy does not name -- the
full suite with the sanitizer and serial jobs. No base, an unreadable
diff, the nightly run and a manual run with "full" ticked are full.
`tests/test_ci_classify.py` plays the policy.

**The comparison is with the last commit CI vouched for, never the push's
parent.** `toc-auto-deploy` ships a code commit on a passing run of any
commit built on it, so a docs commit pushed on failing code must not pass
on a docs-sized check. The plan diffs from the newest commit on main, an
ancestor of this one, whose push run's `deploy-gate` passed -- which puts
the failing code in this run's diff, and its full suite in this run. That
is an induction: a commit passed either by running everything or by
changing nothing at run time since one that did. The plan also records a
fingerprint of the deployable tree (the paths `toc-auto-deploy` calls
code; the two exclude lists are held together by a test), and a class
that claims no runtime change while the fingerprint moved is promoted to
full. Pushes to branches no longer run at all: a branch is validated by
its pull request, main by its push.

**A full CI run (`.github/workflows/validate.yml`) takes about ten
minutes** from push to verdict: 9.7 minutes and 87 runner-minutes on the
first run of the planned pipeline (Validate run 40241317306, 2026-10-25),
its eight shards finishing within sixteen seconds of each other (476-492
s). The split pipeline before it took 11.4 to 14 minutes and 95 to 117
runner-minutes (runs 40210613754, 40229059412, 40231173630); the single
job before that, 67 minutes at the median, for 89 runner-minutes.
**By 2026-11-22 it had drifted to 29 minutes** (nightly run 45043970158):
394 modules against October's 216 -- about 550 module-minutes -- in eight
shards planned from a `tests/ci_durations.json` last refreshed on Nov 12,
which knew 218 of them, so the 176 newer ones were costed at the median
and `test_tutorial` (twelve minutes, twelve boots) ended a shard at 28
minutes while another finished at 13. The file was refreshed from that run
and the shards raised to 14 and the sanitizer's to 5 -- 20 jobs at once,
GitHub's limit for a free account -- planned at about ten minutes each,
`test_tutorial` the floor. Refresh the file whenever the module count has
grown by a few dozen, and split a module that passes ten minutes. The jobs, all on free `ubuntu-24.04` runners (pinned,
like production: `ubuntu-latest` moves to 26) and as parallel as GitHub
allows:

| job | what | time |
| --- | --- | --- |
| `plan` | `classify.py`: what this change needs, against the trusted base | 20 s |
| `quick` | `validate.sh quick`: py_compile, the Mudlet map and seasonal areas `--check`, the area validators, whitespace. Every test job waits for it: a failed preflight launches no matrix (a manual "diagnostic" run overrides that, and the gate still fails) | 12 s |
| `build` | `validate.sh build`: C17 Make with strict warnings, world load, recovery scenarios, list iterator, smoke; then strict C17 CMake and its world load. Hands `merc` on. | 1 min |
| `build-sanitize` | ASan/UBSan CMake build, world load and a 45 s idle under them. Hands `bin/rom` on. | 1.5 min |
| `tests` (x14 at most) | the planned modules but the serial ones, in duration-balanced shards (a partial plan uses as few as fit it), four at a time, against `build`'s binary | 10-12 min |
| `tests-serial` | `test_login_throttle`, alone, beside the shards | 1 min |
| `sanitize-tests` (x5) | `SANITIZE_MODULES` against the sanitizer binary, two at a time | 9 min |
| `deploy-gate` | the verdict (below) | 10 s |

A shard still going at fifteen minutes is late; at the job's own
`timeout-minutes` it is cancelled, which fails the gate. Read the job's
step summary before concluding anything: each shard and the gate publish
a table of modules, times, skips and failures.

**`deploy-gate` is the only thing that says a commit is good, and
`toc-auto-deploy` reads that job by name.** It runs whatever the jobs
before it did (`if: always()`) and passes only when the plan is the one
this commit deserves -- for this commit, standing on a trusted base, and
exactly what classifying again from that base gives (`verify_plan`) --
every job the plan needed succeeded (a job it did not need may be
skipped; GitHub calls a skipped job a success, so job results alone
prove nothing), every module the plan selected ran exactly once (in one
shard or the serial job -- a module lost or run twice is named) in
results that name this commit, each planned sanitizer module ran once,
every module passed, and no test skipped for a reason
`tests/ci_allowed_skips.json` does not explain. A skip in CI
usually means something CI was meant to provide is missing -- the binary,
Node, Lua, fastapi -- so a skip fails the gate unless a rule there names
the module, the test and the reason and says why. Its first run failed on
exactly two: a test that skipped itself when a guard died too soon (fixed
to fight the training dummy) and the disk-full test, which needs a
private tmpfs and now gets one through the runner's passwordless sudo.
Rename the job and the deployer stops deploying until both change.

**The runner is `scripts/ci/run_tests.py`; `scripts/test-parallel.sh` is
a wrapper for it.** Each module runs in its own process group under
`scripts/ci/run_module.py`, which writes a record of every test (outcome,
time, skip reason, full traceback, subtests by name); a module with no
tests is an error. A module past `--module-timeout` (20 minutes) is
killed with its whole group, servers included, and so is everything when
the runner gets SIGINT or SIGTERM (a cancelled job), which reports
`cancelled`, never a pass. Test servers also die with their test process
(`PR_SET_PDEATHSIG`). `--artifacts` keeps, for each failed module, its
log, the server's output, the clients' transcripts and the test world's
own `log/` -- synthetic fixtures only, never a real player file.

```bash
scripts/test-parallel.sh                      # everything, every core
scripts/test-parallel.sh test_stash           # just these
JOBS=4 scripts/test-parallel.sh               # gentler on the machine
python3 scripts/ci/run_tests.py --plan 8      # how CI would shard it
python3 scripts/ci/run_tests.py --shard 3/8 --serial-mode exclude --list-plan
```

The shards are planned longest first onto the least loaded, from
`tests/ci_durations.json`, deterministically, so each shard job computes
the same plan and none can drift from another. Refresh that file from the
`ci-durations-a<attempt>` artifact the gate uploads when the shards drift
apart (`gh run download RUN -p 'ci-durations*' -D DIR` then
`python3 scripts/ci/refresh_durations.py DIR`, which keeps the newest
attempt's); a module it does not know is costed at the median, and every
module at least two seconds.

**It runs from the repository root, and that is load bearing.** A third
of the modules reach for `src/`, `area/` or `import webadmin` relative to
the root; `python -m` puts the working directory on `sys.path` and
`discover -s tests` adds `tests/` so `import live_mud` still resolves.
Running from inside `tests/` -- which is the obvious way to write it --
fails eleven modules with import and file-not-found errors that look
like product bugs and are not.

**An open port is not a booted game.** `comm.c` listens (`init_socket`)
before `boot_db` and the boot-time work (`corpse_registry_boot` moving
`<id>.ending.corpse` into history, recovery, restores), so a connect
succeeds while boot is still running. `LiveMud._launch` therefore waits
for "ROM is ready to rock" after the port opens; a test that read a
corpse's history straight after `restart()` read it before boot and
failed on slower machines and CI (`test_recovery_failures`, 2026-12-01).

**`test_login_throttle` runs on its own.** Its tests measure against the
wall clock, so a dozen servers competing for the same cores make them miss
a window and time out waiting for "wrong password". They were part of
`test_live_gameplay`, which held the whole six-and-a-half-minute module to
a runner of its own for one minute of timing; the rest of it runs in the
shards now. `SERIAL_MODULES` in the workflow (`--serial` to the runner)
names the modules that get a machine to themselves -- in CI their own
job, beside the shards rather than after them; locally a tail after the
rest. Add to it only for a real timing dependency, not to quiet a flake
with a cause.

**`LiveMud.drain(seconds)` sleeps its whole window on purpose.** Making
it return early when the game goes quiet is the obvious speedup and it
was tried in 2026-09: `test_recall_point` then failed with an `affect`
reply that arrived as an empty string, because output comes in bursts
with gaps in them and a drain that stops at the first gap returns before
the reply. When a test needs to know a command has been answered, use
**`MudClient.sync(line)`**: it types a barrier (TIME), the line, and the
barrier again, and returns what came between the two answers. The game
answers a descriptor's commands in order, so everything the line
produced is in hand, however long its lag held it, and nothing sent
before it began is counted as its reply. TIME, not WORTH: any position
may type it (WORTH is refused to the mortally wounded) and a switched
immortal gets the same answer. The barrier is typed input, so it counts
down lag and is logged; never sync a command whose test proves something
happens with nothing typed after it -- WIMPY's flee after KILL is listened
for with `expect()`. `MudClient.must(line, *expected)` is sync that fails
unless the reply says what the command was for. Output that arrives
later on its own -- a tick, a wandering mobile, the result of lag
counting down -- is not covered; assert on what the command says.

**A test that cannot run here skips; a test that had bad luck must not.**
Five tests used to skip themselves when the world was unlucky (no quest
target, nothing fought back) or on a harness condition that never
happens; in CI each was a pass that tested nothing. Make the luck
deterministic (the training dummy cannot die; give a fixture
infravision rather than hope it is daytime) or assert. The gate fails
the skip either way.

**A sanitizer report fails the test whose server wrote it**, teardown
included: `LiveMud.__exit__` reads the server's output after stopping
it, and raises if an ASan/UBSan/LSan report is there (or prints it
beside a test that already failed). `LiveMud(expect_crash=True)` is for
the one test that crashes a server on purpose.

CI's other conveniences:

- **Superseded runs are cancelled** (`concurrency` with
  `cancel-in-progress`, per ref; the nightly and manual runs have a group
  of their own). A docs commit that cancels a code run in flight does not
  lose it: the docs commit's plan diffs from the last vouched-for commit,
  so it runs that code's full suite itself. Do not reach for `[skip ci]`
  to save a run -- the classifier is what makes a docs commit cheap; the
  state sync's `[skip ci]` is its own belt to `paths-ignore`.
- **A full regression runs every night** (`schedule`) and by hand
  (Actions -> Validate -> Run workflow, "full"); "diagnostic" runs the
  tests even when the cheap checks failed, and the gate still fails it.
- **Failures are announced as they happen**: the runner writes a GitHub
  annotation the moment a module fails -- the module, the first failing
  test and its message, and where its artifacts will be -- not only when
  the shard ends.
- **A job installs only what it is missing** (`scripts/ci/install_deps.sh`):
  a package the image carries costs nothing, a missing one is installed
  from the image's lists and only then are they refreshed, and the time
  goes to the step summary. `lua` is installed only on the shard that
  runs `test_mudlet_assets`. One shard once spent 292 s in `apt-get`.
- **ccache**, because `validate.sh` opens with `make clean` on
  purpose -- stale objects have bitten this codebase before -- and the
  cache is what stops that costing a full rebuild every time. The
  Makefile's `CC` is `?=` so the workflow can point it at ccache;
  making it `:=` again silently disables this.
- **Each binary is built once per run** and handed to the jobs that test
  it as an artifact, so every shard tests the same `merc`.

Default to: build both trees, run the one relevant test module, ship. Write
the regression test and let CI run everything. Reach for the full suite only
when a change is broad enough that collateral damage is a real risk, and say
why. Wrap any live probe in `timeout` -- never poll in a shell loop waiting
for a test to finish.

`tests/test_webadmin_api.py`, `tests/test_web_help_and_paging.py` and
`tests/test_players_online.py` need `fastapi` and `httpx`; without them they
skip, and until 2026-09-24 two of them skipped *silently*, taking the
admin-auth and host-header-spoofing tests with them. Install into a virtualenv
outside the repo (`.venv` is not in `.gitignore`); this machine uses
`C:\Users\JeremyBean\toc-venv`. A new test module that imports
`webadmin.server` must guard the import and skip with a reason, the way those
three do, or it errors instead of skipping wherever the dependency is absent.

**A failure count is not a problem count.** CI was red for four days
reporting "203 failures", which was five problems: one asserted inside a
`subTest` looping over all 443 Hyrule rooms, so a single wrong expectation
printed itself 197 times and buried the rest. Before believing a large
number, group the failures by test name. And prefer one set comparison to a
subTest per item when the collection is large -- the same assertion rewritten
that way now prints one readable line.

Four of those five guarded code that had been deliberately refactored into a
shared helper and went on asserting at the old address. When a
source-inspection test fails after a refactor, check whether the behaviour
moved before changing the test, and repoint the assertion at where it lives
now -- never weaken it so it passes.

`MudClient.expect` says which way it failed in the first line, because that
is all CI reprints: **"server hung up before"** means the connection closed
without the text arriving, **"timed out waiting for"** that the server was
slow. The first message is what found the login throttle tests' CI failure
(4caaafc): the server hung up at the password prompt. `do_quit`'s sweep for
duplicate logins closed every connection holding the quitter's name,
including one at the login prompts, so a quit still waiting out lag -- the
fixture's own `quit` -- killed the next login attempt silently. The sweep
now asks for `CON_PLAYING` (`tests/test_quit_isolation.py`).

Live-test gotchas that look like product bugs and are not:

- Character names must be **alphabetic only** and at most 12 characters.
  A digit makes creation fail and the save file never appears.
- **A name that is a mobile's keyword is refused too**, with the same
  symptom ("no saved player file"). New area content can break an old
  fixture this way: Hyrule's potion sellers took "seller" in October 2026
  and `test_shop_purse`'s "Seller" failed CI from then. Prefix fixture
  names with Z.
- `stat room` prints both `Number:` (the area-relative number) and
  `Vnum:`. Only `Vnum:` is what `goto` and `set room` want.
- `parse_login_journal()` returns **file order, oldest first**.
- **Lag counts down only while a command is waiting** (`comm.c`, the
  `ch->wait` check in the input loop) -- except in a fight, where
  `fight_lag_update` counts it every pulse -- so `drain()` after a
  lagging command outside a fight burns none of it: the next command sits out the whole lag
  before it runs, and its reply window has to hold both. A 3-second
  window after the recorder's whirlwind (`PULSE_VIOLENCE`, 3 s) failed
  `test_hyrule_walkthrough` in CI twice running on 2026-10-06 with an
  empty reply, and passed every time locally.
- Guildmaster mob vnums are not room vnums. `goto 4701` goes to a room;
  the Necro Guild Master lives in room 4721.
- **`Levl=70` in a fixture makes an immortal, and aggressives ignore
  immortals.** A test that patches a character to level 70 and drops
  them somewhere dangerous is quiet; the same fixture at a mortal level
  is in combat before the first command is typed, and the reply the
  test asserts on arrives buried in combat rounds. Put a mortal fixture
  somewhere safe -- the Temple is 4207 -- set up what you need, then
  `goto` the dangerous room. It is also the better test: whatever you
  are proving is then standing before the first blow instead of racing
  it. A live test that passes in ~57s and fails in ~30s is usually
  failing its first assertion, not behaving differently.
- **A client only reads its own socket while it drains.** In a two-client
  test the hero's death message is not in `hero.transcript` after
  `run(keeper, "slay zhoarder")`: nothing pumped the hero's socket. Drain
  the client whose output you assert on.
- **Test worlds have no random disasters** (`TOC_NO_DISASTERS`, set by
  `tests/live_mud.py` beside `TOC_NO_GOBLIN`; DISASTER still works). An
  earthquake stunned a level 20 fixture in the Temple mid-test in CI on
  2026-10-23 -- "You are too stunned to do that." -- which is what
  started the rework below. A low-level fixture at a few hit points with
  no fight is the sign. Nor random visits from Herbie the angel
  (`TOC_NO_HERBIE`, 2026-11-03), who heals the most hurt player in the
  world: a fixture set to one hit point was healed before its next
  command in CI. Staff HERBIE still sends him.
- **A mobile a test loads may walk away -- use the fixture world.** The
  Korzath security guard (29012) six tests fought is WIMPY and STAY_AREA,
  and on a busy runner it left the room between LOAD and the first KILL
  or CAST often enough to fail three modules in one afternoon
  (2026-10-25: "They aren't here"). `set mob 29012 act +sentinel` was the
  advice here, and it never worked: SET MOB refuses every prototype that
  came with the game, and the tests checked only that the reply lacked
  "Syntax". `LiveMud(fixtures=True)` loads `tests/fixtures/area/ztestfix.are`
  into the test world (rooms 32700-32708 joined to nothing -- the bout
  ring 32707 leads only into the lava pit 32708, whose VOLCANIC room
  affect kills whoever arrives -- a sentinel sparring guard, mob 32700)
  and `place_sparring_guard()` loads it and
  proves with STAT that it stands where it was put.
  `tests/test_fixture_hygiene.py` fails on the old habit.
- **Something dropped or killed on a street may be eaten.** A stray dog
  (`spec_fido`) devours an NPC corpse and a janitor picks up what lies
  about; `test_disasters` failed on "You do not see that here" when one
  wandered in between the dragon's death and LOOK IN CORPSE. Fight or drop
  where nothing walks in -- `transfer` both to a fixture room (the
  sparring floor, 32700, or 32703) -- rather than allowing for the luck.
- **Confirm a setup command by what it says, not by a missing error.**
  `MudClient.must(command, *expected)` syncs and fails unless the reply
  names one of `expected`; `room_of()` reads a character's room from
  STAT. `set char <x> hp N` sets the *maximum*: RESTORE brings them to it.
- **`sync` cannot follow a character who cannot type WORTH.** WORTH needs
  POS_SLEEPING; a character a trap leaves mortally wounded is answered
  "You are hurt far too bad for that." and the barrier never comes. Pass
  `barrier="time"` (TIME is POS_DEAD). And never sync after a command
  whose test proves something happens with nothing typed after it --
  WIMPY's flee after KILL is listened for with `expect()`.
- **A stinking cloud lasts one to three ticks** (`raf->timer = dice(1,3)`)
  and can blow away a moment after it is raised; a test proves it stood
  through a move by finding it still there afterwards (`stat room`), and
  counts only the gas inside the move's own burst of output, prompt to
  prompt, since the cloud also gasses its room every tick in the same
  words (`tests/test_trap_movement.py`).
- **The test servers append to tracked runtime logs.** A module run from
  the repository root leaves `log/webadmin-events.tsv` and `log/toc.log`
  modified, and `git rebase` then refuses with "unstaged changes". Check
  them out before rebasing; they are never part of a change.

## Source Ownership Map

- `src/comm.c`: sockets, descriptors, login, main loop, output, and paging
- `src/color.c`: canonical game-color parsing and terminal color conversion
- `src/telnet_proto.c`, `src/gmcp.c`: Telnet negotiation and Mudlet protocol data
- `src/achievements.c`: achievement catalog, progress, display, and persistence helpers
- `src/diary.c`: DIARY -- each mortal's daily summary, kept in `player/diary/<Name>`
- `src/recycle.c`, `src/memguard.c`: allocation, liveness tags, the
  quarantine, the stale-pointer sweep and MEMCHECK
- `src/db.c`: world boot and native area parser
- `src/interp.c`: command registration/order/trust/logging
- `src/act_move.c`: movement, exits, traps, recall, run/speedwalk
- `src/walkto.c`: WALKTO -- named destinations, pathfinding from the
  player's room, and the paced walk
- `src/jail.c`: JAIL, the sentence's hold at every placement
  (`jail_hold_room` from `char_to_room`), its expiry, and the refusals
- `src/build.c`: in-game building in words -- SET MOB/OBJ <vnum>, MSHOW, OSHOW, PLACE/RESETS/UNPLACE, BUILD,
  with the name tables for every mobile and object flag word; ANEW/ASAVE/MCREATE/
  OCREATE are in `act_wiz.c` and the area writer in `db.c`
- `src/act_info.c`: displays, leveling, remort
- `src/act_obj.c`: objects, equipment, shops, banks, item use
- `src/act_comm.c`: channels and communication
- `src/act_wiz.c`: immortal operations and player restore
- `src/fight.c`: combat, death, flee, ranged attacks
- `src/magic.c`, `src/magic2.c`: spell behavior
- `src/skills.c`: practices, groups, gain, teaching
- `src/gear_compare.c`: advanced equipment comparison
- `src/save.c`: pfile format and player snapshots
- `src/update.c`: ticks, advancement, scheduled archives
- `src/const.c`: class/race/skill/group/title tables
- `webadmin/server.py`: dashboard UI/API/queue/WebSockets
- `webadmin/static/client.*`, `command-sequence.js`: play-first browser
  terminal, client controls, and shared bounded command chaining
- `webadmin/area_reader.py`: the one Python reader of `.are` files, token
  for token as `src/db.c` reads them, with offsets; every tool goes through it
- `webadmin/area_parser.py`: the dashboard's dataclasses and flag tables,
  built from `area_reader`'s records
- `webadmin/static/console-output.js`: streaming ANSI/Telnet console decoder
- `webadmin/area_health.py`: shared lint engine
- `tools/build_directions.py`: builds `webadmin/directions.json`, the travel
  routes both the dashboard and the player client display
- `tools/costs_to_copper.py`: the one-pass area converter kept for reference
- `tools/reprice_by_level.py`: prices objects against what the character who
  can use them earns; re-runnable, and a fixed point on the committed files

Commands added or revived in September 2026, and where they live:

- `spellup` / `spellpurge` (`src/act_wiz.c`) place and clear Hermie, mob
  vnum 98 in `limbo.are`, who casts from a menu. There is no speech hook in
  this codebase -- spec_funs run on a pulse and never see player speech --
  so `do_say` in `src/act_comm.c` calls `spellup_listen()` directly.
- `dns` (`src/act_wiz.c`) toggles hostname resolution, lists connected
  descriptors, and resolves one address. It was a stub in `src/stubs.c`.
- `practicelist` (`src/act_info.c`) lists who can practise the skills you
  already know. `gainlist` (alias `abilities`, `src/abilities.c`) lists
  every skill and spell the character's class and guild can buy -- X
  missing, + learned -- grouped by what to GAIN, with the trainer and the
  WALKTO; `gainlist trainers` is the old per-trainer view
  (`gainlist_by_trainer` in `act_info.c`). The same list rides to the
  Oracle with every question (`abilities_oracle_summary`). It never
  announces itself at a level gain (owner).
- `changes` (`src/changes.c`) reads `area/changes.dat`: entries headed
  `@ <id> <yyyy-mm-dd>`, newest first. It shows the last two weeks'
  entries a character has been shown fewer than three times and counts
  each showing (`ChangesSeen`, case 'C'); `changes all` shows everything.
  Add an entry for every player-visible change, and never reuse or alter
  an id -- the counts are kept by id. A change only staff can use is
  headed `@ <id> <date> staff` and shown to staff alone, marked "(staff
  only)" (owner, 2026-10-23: immortal changes stay out of the players'
  list); never put the creator rank in either. **A blank line inside an
  entry is a paragraph break**, in game and on the website alike, and a
  `#` line is a comment anywhere (review, 2026-11-13: the game dropped an
  entry's later paragraphs, which `/api/changes` showed); the website's
  header is read as `sscanf` reads it -- any spacing, `staff` in any case
  (`webadmin/changes_index.py`, `tests/test_web_changes.py`).
- `alias` / `unalias` live in `src/act_comm.c`; expansion is in
  `src/interp.c` and must not leave a trailing space, or commands that read
  their whole argument (`goto`) fail on it. An alias may hold up to
  `ALIAS_MAX_COMMANDS` commands split on `;` (`\;` is literal): the first
  runs at once and `queue_alias_input()` in `src/comm.c` puts the rest at
  the front of `d->inbuf`, counted by `d->alias_queued`, so lag applies
  between them and each is logged by its own name. A line that came out of
  an alias is never alias-expanded again -- that is the recursion limit --
  and is exempt from the input-spam count and from `!`.
  A *typed* line with semicolons is split the same way by
  `split_typed_commands()` in `comm.c` (quotes and `\;` keep a
  semicolon), with the rest queued through `queue_alias_input()` -- so a
  chained command is not alias-expanded either. A line whose first word is
  ALIAS, UNALIAS or a password command is never split.
  **The browser consoles send a typed line whole and let the game split
  it** (audit, 2026-10-21). They used to split it themselves and send the
  pieces, and the game split each piece again: `say left\;quit` quit, an
  ALIAS body was cut at its first semicolon, and a BUILD answer or a
  password became two commands. `TocCommandSequence.encode` in
  `webadmin/static/command-sequence.js` returns the line to send; only
  the play client's own aliases make it rebuild one, escaping every
  literal semicolon. Generated routes still go a command a frame
  (`sendCommandSequence`): they hold none of those and can run past the
  game's 20 commands a line.

## C Change Rules

- Match the surrounding style; both builds compile as C17.
- Add new source files to `CMakeLists.txt`; Make globs `src/*.c`, CMake does not.
- Add declarations in the established header and avoid implicit declarations.
- Use `snprintf`, `toc_strlcpy`, and `toc_strlcat` with the true destination
  size. Do not add `sprintf`, `strcpy`, or unbounded `strcat`.
- Use `UNUSED_PARAM(x)` for intentionally unused parameters.
- Preserve game output line endings (`\n\r`).
- **Every string the game sends is ASCII.** Clients are told ISO-8859-1
  and the web client decodes Latin-1, so a UTF-8 em dash reached players
  as `â€"` (56 of them, found in the logs 2026-10-21). Write `--`.
  `tests/test_source_ascii.py` fails on any byte above 127 inside a string
  literal; comments may hold anything.
- Use `send_to_char()` for immediate player text and `page_to_char()` for
  scrollable output. Both paths convert canonical `{HH}` color tokens; do not
  send raw player-facing color markup through `write_to_buffer()`.
- **A listing that loops is built in a bounded `DString`, never a fixed
  array** (growable output buffers, 2026-11-12). `src/dstring.h`:
  `dstring_init_limit( &out, DSTRING_OUTPUT_MAX )` (256K), then
  `dstring_printf` / `dstring_append_cstr`, then `page_to_char(
  dstring_cstr( &out ), ch )` and `dstring_free( &out )` on every way out.
  It grows with `realloc`, not `alloc_mem`, so the 32,704-byte size class
  does not apply; `page_to_char` sends text past its 32,000-byte pager
  block unpaged and `write_to_buffer` sends a large text in pieces, so no
  sink has a ceiling it can reach. An append that would pass the limit
  appends nothing, returns false and sets `out.truncated` -- whole lines
  only -- and `dstring_fits( &out, n )` asks first, which is how a
  listing keeps room for its trailer and says "... the rest" only when it
  really was cut. STASH (a 500-slot stash listed about 185 in 4,096
  bytes, while STASH GET takes the numbers shown), HISTORY, NOTE
  LIST/UNREAD/SEARCH, WHO, REPORTS, GAINLIST and GAINLIST PREVIEW,
  CHANGES, DIARY LIST and the Hall of Heroes' plaque and tablet were
  converted; output is byte-identical whenever nothing was cut
  (`tests/test_long_listings.py`, `tests/test_dstring.py`, which also
  holds each to it). Commands that send line by line (INVENTORY,
  EQUIPMENT, a shop's LIST, AFFECTS, PRACTICE, SCORE, WHERE, COMPARE
  UPGRADES, MEMCHECK, DNS LIST) never had a ceiling and are left alone; a
  line of its own is still a fixed `buf` with `snprintf`.
- **Colour tokens are `{` and two hex digits, anywhere they appear.**
  Area names open with a level range in braces (`{30 50}`), so show one
  through `area_shown_name()` or the range is eaten. `act()` converts
  tokens in substituted text (`$t`, `$p`) as well as its format and
  capitalises past leading escapes; a slot set to plain emits a reset;
  cut player text with `color_truncate()` and close a coloured title with
  `color_close()`. A login never overrides a saved COLOR OFF.
  `tests/test_ansi_color.py`.
- **The COLOR palette is saved by index** (`Color <slot> <index>`), so
  `col_disp_table` in `color.c` only ever grows at the end: the 256-colour
  names (2026-10-23) follow `plain`. A new name needs its xterm value in
  the Mudlet package's `GAME_COLOUR` too (rebuild the package). A raw
  escape sent to a player asks `color_is_enabled()` first --
  `send_to_char` strips tokens, not escapes. The web consoles draw 0-15
  from their themes and 256-colour and true colour exactly
  (`ansi-fg-rgb` with an inline `--ansi-fg`); reverse video swaps the
  `--ansi-fg`/`--ansi-bg` properties every colour rule sets
  (`tests/test_ansi_web.js`).
- Both web terminals use `TocConsoleOutput` in `console-output.js`; keep the
  ANSI/Telnet state machine shared. `reset()` starts a new connection and exits
  password mode; `resetStyle()` clears display state without touching Telnet or
  password masking. The player client's Clear uses only `resetStyle()`. Control
  strings are never transcript text. Update all three Mudlet version strings
  and rebuild the package when its script changes, so existing clients upgrade.
- Test formatted output with color enabled and disabled, and with paging both
  enabled and disabled. Keep normal summary views within the default page size
  when practical.
- Validate player-controlled numbers before conversion, multiplication, loops,
  indexing, allocation, or narrowing.
- Revalidate pointers after calls that can kill, extract, move, or free a
  character/object.
- Restore temporary room pointers, global movement flags, and iterator state on
  every return path.
- Preserve command-table order semantics. Prefix matching can make an earlier
  entry win.
- A word that is **exactly** a social's name is that social, even when
  it is the start of a longer command: `interpret()` drops a prefix
  command match for an exact social. POKE was unusable for years as an
  abbreviation of POKER. `tests/test_social_lookup.py` lists every
  social a longer command would otherwise hide.
- **A skill typed by its whole name is that skill.** `full_command_names`
  in `interp.c` is matched, whole words in any case, before the prefix
  lookup: MIND LEECH ran MINDBLAST (which "mind" begins) and spent its
  mana, and FISTS OF FURY passed "of fury" as the target (review,
  2026-10-30). A new command for a skill with a multi-word name needs a
  row; `tests/test_command_name_tails.py` checks each row names a real
  skill and command, and plays the handler chosen and its cost.
- **An abbreviation leans to what the character can use** (owner,
  2026-10-30). A word of two letters or more that begins a skill command
  the character lacks (`command_usable`: the command's own name or whole
  name as a skill, never a spell -- HEAL is the healer's) goes to the next
  command it begins that they have (`cmd_tab_usable_lookup`, the same
  candidate list), never to one `command_lean_refused` names (QUIT,
  DELETE, REMORT, PASSWORD, SACRIFICE...). A single letter and a whole
  name typed are never moved, and staff are never leaned. A whole name
  may be abbreviated a word at a time (MI LE, CR DA BOB) when the
  character can use it. CAST resolves through `find_spell` (exact, then
  the caster's own by prefix, then by word, then `skill_lookup`), reads a
  slip in the rest of a name whose start is right, and suggests from
  `spell_suggest`; the Huh hint offers usable commands, whole names and
  known spells by `name_nearness`. `text_edit_distance` counts two
  swapped letters as one (HELP suggestions too).
  `tests/test_command_guessing.py`. **Neither reading of the rest takes a
  target** (review, 2026-10-30: CAST 'CHILL' TORCH ate Torch as a slip of
  "touch" and struck whoever the caster was fighting): a quoted name is
  exactly the spell's name, and a word that names something the spell
  can be cast at here (`cast_word_is_target`, by the spell's target
  type) is the target unless it is that word of the name whole
  (`tests/test_cast_targets.py`) -- asked of the spell already read,
  whether or not the longer name is the same spell: CAST CAUSE LI, with
  cause critical and cause light known, is the first at Lightfoot
  (review, 2026-11-02).
- Password-bearing commands must not be logged.
- **`fread_char` dispatches on the first letter of the key.** A new
  persisted field's `KEY(...)` has to sit in the `case` for that letter or
  it is never matched, and the loader then desyncs on the value: two keys
  added beside a related field in `case 'Q'` instead of `case 'R'` made
  every affected character hang the game at the login prompt. Use
  `fread_long` for a `long` field, not `fread_number`.
- Keep persisted enum/flag/slot/vnum values stable unless a migration is part of
  the task.
- Prices are counted in copper. `obj->cost` is copper and is `long`; shop
  and appraisal output goes through `format_price()`, which writes the
  non-zero denominations short (`5g 20s`, `1c`, or `free`). Do not print a
  bare number as a price.
- **A price is worth a number of kills, and the number is about forty.**
  `load_mobiles` rolls a mobile's coin from its level in six steps, and the
  steps are cliffs: a level 4 mobile carries one to eight copper, a level 5
  one about five silver, a level 10 one about five gold, a level 50 one
  about thirteen platinum. From level 10 up the world's prices sit against
  that correctly. Below it they did not -- a turkey burger in Mud School
  cost ten gold, sixty-six thousand level 1 kills -- and
  `tools/reprice_by_level.py` rescaled them. Price new low-level content
  in copper and silver, and run that tool: `tests/test_shop_prices.py`
  asserts it has nothing left to change. `add_money()` and `has_enough_gold()` still take
  **gold**, so a cost computed in gold -- REPAIR's, for one -- must be
  multiplied by `COPPER_PER_GOLD` before `format_price` sees it, and clamped
  first so the multiply cannot overflow a 32-bit `long`.
  **An area file's wealth figure is held to the level** (owner,
  2026-11-04): the figure splits into every denomination at once, so 400
  on a level 8 outlaw was two platinum, and `mob_index_set_wealth` now
  caps the coin at `MOB_WEALTH_CAP_ROLLS` (3) times the most the level
  roll gives (`mob_wealth_roll_max`), keeping the figure itself for the
  area writer (`tests/test_mob_wealth_cap.py`). Change the roll and the
  cap's mirror of it together.
- Carried denominations, bank copper, and lifetime casino totals are `long`.
  Route gameplay changes through `add_money()` (gold) or
  `spend_copper()`/`gain_copper()` (copper); preflight both source and
  destination before any transfer. **`adjust_coin_balance()` moves one
  pile, not the purse** -- it is right for picking up a specific coin and
  wrong for charging a price. Charging with it meant a character holding
  two and a half million platinum could not buy a twenty-two silver loaf,
  because the check read `ch->new_copper` alone. Use `has_enough_copper()`
  to ask, and `query_carry_copper()` rather than `query_carry_coins()` to
  weigh a payment, which otherwise weighs it as its own value in single
  coppers. Money objects hold an `int` pile size and larger corpse balances
  must be split into representable piles.

## Strict Warnings

Owner, 2026-11-12 ("do it all"). Silent narrowing -- an int stored into a
16-bit field -- is the class behind the WIMPY and pool bugs, so the whole
of `src/` is clean under **`-Wshadow -Wsign-compare -Wconversion
-Wsign-conversion`** (gcc 13 and clang 18, at -O0, at -O2 and under
ASan/UBSan), and both
builds carry them: the Makefile's default `WARNFLAGS` through
`CONVERSION_WARNINGS`, `scripts/validate.sh`'s strict set, and CMake's
`TOC_CONVERSION_WARNINGS` (CMake no longer passes `-Wno-sign-compare`).
CI makes them errors: `TOC_STRICT_CONVERSION=ON` on both CMake builds and
`TOC_STRICT_CONVERSION=1` for `validate.sh build`.
`tests/test_strict_warnings.py` compiles every `src/*.c` with them at -O0,
at -O2 and at -O0 with `-fsanitize=address,undefined`, and fails on any
warning, naming the file, line and flag. The three disagree: gcc folds
constants at -O2 it warns about at -O0 (a const size_t handed to
`alloc_mem`), and UBSan's instrumentation hides the ranges -Wconversion
reads (`LOWER`/`UPPER` into a char, clean until `-fsanitize=undefined`;
the shifted branch is cast to char now).

Keeping a file clean, without changing what the game does:

- **A sum of modifiers is an int.** `CHAR_DATA`'s `wait`, `carry_weight`,
  `carry_number`, `saving_throw`, `hitroll`, `damroll`, `armor[4]` and
  `mod_stat[]` were sh_int with int modifiers added into them; they are
  int now, as the pools and WIMPY are. Widening a field changes nothing a
  value in range does; its readers (`fread_number`, no `(sh_int)` cast)
  must not narrow it back. So are `pcdata->exp_bonus` (a sum of
  APPLY_EXP modifiers; `gain_exp` applies it in long long), the kill
  counts (`kill_table[].killed`, a prototype's `killed`), a prototype's
  `count` and `ch->timer`, which counts for ever for a link-dead immortal
  (2026-11-12). Values a builder writes (a prototype's dice, a room
  affect's numbers) and the capped ones (`queststreak`, practices,
  conditions) stay sh_int.
- **A value that must stay 16-bit goes through `sh_int_clamp(long long)`**
  (merc.h): unchanged when it fits, saturated at the ends otherwise --
  practices and trains at a level, the sex sums in `reset_char` and
  `affect_modify`, a mobile's computed armour and stats, a saved
  `PsiGrant`. Never a bare `(sh_int)` cast to quiet the warning: that
  keeps the wrap.
- **A cast is for a range you can see**: a constant (`(int) size` of a
  30000 buffer), a count already known non-negative (`(size_t) (count -
  at)` when `at < count`), a bit set read back as the bits it was written
  as. Say why in a short comment when it is not obvious.
- **Shadowing is fixed by renaming the inner one**, never by reusing the
  outer variable, which can change what a later line reads.
- **A signed/unsigned comparison is fixed at the type**, not by casting
  away a negative that can really happen.

**The second pass (2026-11-12) added four more to the line**:
`-Wcast-qual` (23 sites), `-Wmissing-prototypes` (12), `-Wunused-parameter`
(3) and gcc's `-Warith-conversion` (51: `sh_int += 1` and its kin -- the
`LOWER`/`UPPER` casts had already taken the rest). They ride in the
Makefile's `QUALITY_WARNINGS` (`-Wno-unused-parameter` is gone from the
default `WARNFLAGS`), in CMake's `TOC_CONVERSION_WARNINGS`/`_ERRORS`, and in
`validate.sh`'s strict set and its `TOC_STRICT_CONVERSION` errors, and
`tests/test_strict_warnings.py` compiles with all of them. **clang has no
`-Warith-conversion`**: the Makefile and `validate.sh` add it only when
`$(CC) -Werror -Warith-conversion` compiles, CMake only for
`C_COMPILER_ID` GNU, and the test only where its compiler takes it. How
each is kept clean:

- **A const string stays const.** `is_number`, `get_trust`, `get_eq_char`,
  `is_creator`, `is_creator_founder` and `is_killuminati` take const now;
  `one_argument_const( const char *, char * )` is the walk itself and
  `one_argument` hands the caller's own pointer back advanced (pointer
  arithmetic, no cast). A function that writes its argument
  (`get_char_world` and `get_obj_here`, through `number_argument`) is given
  a local copy, never `(char *)` a const string -- a string literal there
  would be written to.
- **A function is declared where its table is**: `do_` functions in
  `interp.h`, spell functions in `magic.h`, a spec function beside its
  module's other declarations in `merc.h` -- include the header in the file
  that defines it. A helper used by one file is `static`.
- **An unused parameter is `UNUSED_PARAM(x)`**, at the top of the body.
- **A 16-bit field's arithmetic is `x = sh_int_clamp( x + n )`**, never
  `x += (sh_int) n`. A field that is really a sum of modifiers is widened
  instead (`pcdata->exp_bonus`, the APPLY_EXP sum, is int: clamping it would
  make adding and taking off a modifier disagree).

`-Wstrict-prototypes`, `-Wold-style-definition` and gcc's
`-Wformat-overflow=2` joined the line on 2026-11-12 (Makefile
`QUALITY_WARNINGS`, CMake's lists, `validate.sh`, the test). Still outside
it: nothing. gcc's `-Wformat-truncation` (on by `-Wall`) is an error too
since 2026-11-12: it is reported only unoptimised (-O0, which the
sanitizer build is), so `tests/test_strict_warnings.py` compiles each file
to an object (`-c -o /dev/null`) rather than `-fsyntax-only`, which never
ran the pass that finds it. Eight `snprintf` sites had been cutting text
short silently; each was given room or a stated precision, and BUILD's
place answer is refused when PLACE could not take it whole.

**`-Wformat-truncation=2` joined the line the same day** (gcc only, like
`-Wformat-overflow=2`: Makefile `FORMAT_TRUNCATION_WARNING`, CMake's GNU
list, `validate.sh`'s gcc branch, the test). Level 1 reports only a likely
cut whose result is ignored; level 2 any cut the compiler cannot rule out,
checked or not. gcc 15 reported eight level-1 sites gcc 13 and 14 do not
(a directory entry's `d_name` is the trailing array of `struct dirent`, which
it does not bound) and eighteen at level 2. Clean under gcc 13 and 14 at
-O0, -O2 and the sanitizers; gcc 15 was not available to recheck. The
rules it leaves:

- **Text read back later is refused, never cut.** A path from a directory
  walk goes through `toc_path_join` (string_safe.c: true only when all of
  it fits, no snprintf of `d_name`); a ledger record that would lose its
  check and newline is refused (`recovery_record`); a telemetry row is
  refused whole (`telemetry_append`); test an snprintf's result with
  `snprintf_fits( n, size )` (merc.h).
- **A double is never `%.1f` into a short buffer**: that is up to 312
  bytes. `format_tenths( buf, size, value, limit )` writes one decimal
  place through integers, held to a stated limit (at most
  `FORMAT_TENTHS_MAX`); COMPARE's percentages and CONSIDER's progress row
  use it.
- **A pad is a precision on a run of spaces** (`"%.*s", pad, "      "`)
  bounded by the box, never `%*s` of an unbounded int.
- **A loop that appends lines uses a bounded DString** (ALIAS and RESETS
  were fixed buffers).

## Player-Facing Bug Review

For each changed command or gameplay path, check:

- missing, malformed, negative, zero, huge, and overflow input
- abbreviations and case handling
- unavailable skill/class/guild/race/level
- sleeping/resting/fighting/dead state
- NPC, charmed, switched, grouped, mounted, PK, and immortal variants
- closed/hidden/one-way/self-loop exits and all ten directions
- traps or scripts that kill/extract/move during a command
- target/item disappearance during combat or trigger callbacks
- duplicate/lost items, currency, experience, quest credit, or corpse ownership
- early returns that leave global state or room pointers changed
- save/reload behavior and old player files
- help text and actual behavior agreement
- color enabled/disabled, paging enabled/disabled, and narrow terminal layout

**A refusal is not a miss** (owner, 2026-10-13). When a skill cannot work
-- a pickproof lock, a steal from somebody five levels above you, a
backstab on a victim under a third of their health -- say why, before any
roll, in words a missed roll never uses. PICK answered a pickproof door
with the same "You failed." as a missed roll, with the roll made before
the door was even looked at, and a thief at 75% spent 150 attempts on
three such doors before filing a bug; 165 of the 229 doors a reset locks
are pickproof, so that was most of the skill. A missed roll is a fumble
now, told one of several ways (`pick_lock_roll_fails` in `act_move.c`,
STEAL's four in `act_obj.c`, RECALL's `recall_miss_message`), and the
refusals have their own lines. `tests/test_pick_lock.py` plays a
pickproof door, a fumble at 0% and a pick at 100%. The spells' and staff
commands' "You failed." are not this pattern and were left alone.

**A miss is not a lie, either** (2026-10-20). TRACK answered a missed
roll with a random direction in the same words as a found trail, and
HIDE said "You attempt to hide." whichever way the roll went; the logs
show players repeating both to find out. Say which it was.
`tests/test_player_frictions.py`.

**A player help topic is level 0.** A level from 1 to 59 on a help hides
it from every mortal below it, and a remort is level 3 again with all
its powers. Only a topic describing a command or channel the reader
cannot use below that level keeps a gate (`ALLOWED_GATES` in
`tests/test_help_keywords.py`). A group's own name is answered from
`group_table` when no topic matches (`help necro maladictions` lists the
members), so do not add a group's name as a keyword to a written topic.

Do not label deliberate random recall as a bug. It can choose any room that is
eligible and not protected.

Hyrule no longer blocks recall everywhere. It used to: every room carried
`ROOM_NO_RECALL` and nothing in the world exited into it, so it was a place
staff could visit and nobody could leave. Since the arcade cabinet was built,
only the dungeons keep the flag -- vnums 30400 to 30645, the contiguous run
named "Level N: ..." -- because walking out of Level 7 by saying a word is the
opposite of what a dungeon is for. The other 197 rooms let you recall away, and
`tests/test_hyrule_progression.py` asserts exactly that split. The overworld
carries `ROOM2_ALWAYS_LIT` (flags2 `B`, formerly `ROOM2_B_UNUSED`) because
field, forest, hills, mountain and desert are sectors `room_is_dark` blacks out
at sunset.

**A Hyrule room is dark only when it fits the room** (owner, 2026-11-10).
Every dungeon room and cave was generated ROOM_DARK -- Heartglow Hollow,
with two fires on its wall, among them. Darkness is now `"dark": true` on
the room's entry in `data/hyrule_room_prose.json` (`Prose.dark`,
`RoomSpec.dark`), set on three rooms: the Seeping Gallery ("the unlit
gloom"), the Lion's guardian's hall (its gate asks the Red Candle to light
it) and Ganon's Dark Chamber. Every other room in a sector that darkens at
night -- open ground and the dungeons' underground sector -- carries
`ROOM2_ALWAYS_LIT` (`room_flag_word`). Mark a room dark in the prose, never
in the area file; `tests/test_hyrule_progression.py` holds the list.

## Area Work

The authoritative reference is `wiki/area-building-guide.md`.

**An `.are` file is a token stream, not lines.** `fread_letter`,
`fread_number`, `fread_word` and `fread_string` all skip whitespace, including
newlines, so the game does not care where a builder broke a line. Anything
that reads area files with regexes has to be equally relaxed, and every one of
these shapes is real and load-bearing in the shipped world:

- `D0` and `D 0` both mean exit zero. 2,275 exits are written the spaced way.
- An exit's description may start on the same line as its number:
  `D3 too dark to tell`.
- A record header may carry trailing whitespace (`#114 `), or its name on the
  same line (`#24377 The White Queen's Chamber~`).
- `fread_flag` never handles a minus sign: given `-1` it returns 0 and ungets
  the `-` without consuming it, shifting everything after it.

Each of those silently dropped content from `tools/build_directions.py` at
some point, and the dropped content was then acted on: 176 resets across
`chess.are`, `korzath1.are` and `world.are` had been commented out as
"(removed: room/obj does not exist)" when every vnum they named was present
and every room reachable. If a validator says something is missing, confirm
against `../merc --check-area` and `scripts/check_exits.py` before deleting
anything.

Before restoring a reset that was commented out, read what it does. One of
those 176 was a button whose `value[4] == 3` kills everyone in the room except
whoever pushes it; arming that is a gameplay decision, not a repair.

**Every Python tool reads area files through `webadmin/area_reader.py`**
(modernization project 3, 2026-11-11). Its `TokenReader` is `fread_letter`,
`fread_number` (with `|`), `fread_long`, `fread_flag` (no sign),
`fread_string` and `fread_word`, and its loaders are `load_mobiles` through
`load_specials` in the same order, so every shape above reads as the game
reads it; every token keeps its offset, and files are read and written as
bytes, so an in-place writer changes one token and nothing else, CRLF
included. `AreaParser`, the area lint, the directions router, the Mudlet
map, the seasonal builder, both price tools and `scripts/check_*.py` all
use it; `listed_area_files(dir, built=False)` is the list for anything
committed. Do not write another reader -- add what a tool needs to this one.
Help keeps its own reader (`webadmin/help_index.py`), and the Hyrule
generator edits its own output as text. Moving the tools onto it fixed what
the old readers disagreed on (CHANGELOG, 2026-11-11): the dashboard parser
had lost 38 objects' affects and 130 extra descriptions in double-spaced
files, three mobiles' FLAGS2 words, room 17022's `D3 too dark to tell`
exit and two rooms with a name over two lines; the router read archived
and seasonal copies (`korzath2old.are`, `dresden_halloween.are`) for its
portals, and missed a portal written with a second flag word (9163) and a
teleport room (24254). One thing the game reads is likely a builder's
slip: wyvern.are's `R 0 1644 0 4` is read as "randomize no exits" -- R
takes two arguments -- so that maze room never scrambles.

- **A record ends where the game says it ends, not at the next `#`.** An
  object's affects, extra descriptions and actions follow its condition
  letter, and one of Hyrule's dungeon maps carries an ASCII floor plan in
  an extra description whose rows begin with a hash.
  `tools/costs_to_copper.py` scanned for the next `\n#`, landed inside that
  map and stopped -- leaving the last 85 objects in the world priced in
  gold after everything else had moved to copper, so a Magical Shield
  advertised at 130 rupees sold for one silver thirty. Read the trailing
  `A`/`E`/`T` records the way `load_objects` does.
- Parse sections structurally; do not use unbounded global text replacement.
- Keep vnums globally unique within each indexed type.
- Ensure positive exit targets exist.
- Validate reset context and references.
- Review one-way exits, disconnected groups, unspawned definitions, source-less
  objects, traps, teleports, portals, pet storage, and restricted rooms.
- Add active files to `area/area.lst` in the intended load order.
- Run native and Python validation after every area change.
- Explain intentional warning/info findings with evidence instead of adding a
  silent allowlist.

**A mobile's armour is read as its builder wrote it** (players' logs,
2026-11-21). Area files give armour in stock ROM units, which stock ROM
multiplied by ten; this loader never did, and caps a prototype at
`100 - 6 * level` (ten-times units) instead, so from about level 17 the
cap decides. Below it a positive figure read raw made a beast its builder
called poorly armoured -- Mud School's educated goblin, 8 meaning 80 --
hard to hit: a level 4 fighter missed seven blows in ten, every class
alike. `create_mobile` now gives a live mobile ten times a positive figure,
still under the cap; a negative figure, and Hyrule's generated ones, are as
they were, so no mobile is harder to hit than before. The prototype keeps
the file's figure for the area writer, MSHOW and SET MOB
(`tests/test_player_frictions_nov21.py`).

**Retiring an object players can hold needs a row in `retired_objects`**
(`src/save.c`): the retired vnum and what replaces it. Without one,
`fread_obj` drops the item at the holder's next login with a "bad vnum"
bug line -- which is how Alaric lost four satchels of bombs when the
Hyrule NES pass retired 30542. `tests/test_retired_objects.py` checks
every row points from a vnum that is gone to one that exists.

**What was inside a vanished container is kept, not lost.** The loader
frees its placeholder for a vnum it cannot find, but the `Nest` key had
already pointed `rgObjNest` at that placeholder, so the objects saved
inside were linked into freed memory -- lost at best, and in the test
world the login hung at the name prompt (2026-10-14). The incomplete
branch clears the slot now and a nested object whose parent slot is
NULL falls back to the character, or the stash when reading one, with a
"kept loose" log line. `tests/test_lost_containers.py` loads a gone
container holding a bag holding bombs, in both places.

**Check that the generator still reproduces the file before regenerating.**
It had drifted: 197 rooms in `area/hyrule.are` carried recall and always-lit
flags that had been applied to the generated output by hand, and
`scripts/build_hyrule_area.py` knew nothing about them, so the next
`make hyrule-area` would have put `ROOM_NO_RECALL` back on the whole area
and taken `tests/test_hyrule_progression.py` down with it. The rule now
lives in `room_flag_word()`. `area/hyrule.are` is also the one area file
committed with CRLF line endings; the generator writes LF, so a
regeneration rewrites every line of it.

Hyrule prices itself in ordinary gold and says so in the object
descriptions ("displayed for 130 gold"). Until 2026-10-03 it said rupees;
a rupee was always a gold coin underneath, so the owner had the word
dropped and no amount changed. The generator writes `cost *
COPPER_PER_GOLD`, and the coin piles are `ITEM_MONEY` with `value[1]` set
to `TYPE_GOLD`. The manifest's `"type": "rupee"` landmarks and the prose's
`rupee:B6` keys are data names and stay; nothing a player reads may say
rupee, which `tests/test_hyrule_progression.py` checks.
`tools/reprice_by_level.py` skips the file for both reasons: it is
generated, and its prices are already calibrated against its own drops.

Hyrule's dungeons climb from Level 1 (characters level 2-8) to Death
Mountain (53-59), and its enemies are generated once per kind per band, at
mobile vnum `31000 + code * 10 + (band - 1)` -- so a keese in Level 1 and
one in Level 9 are different mobiles. The like like, bubble and wallmaster
contact effects in `src/fight.c` find their kind through
`hyrule_enemy_kind()`, which decodes that vnum; `HYRULE_TIER_FIRST` and
`HYRULE_TIER_LAST` there must match `TIER_VNUM_FIRST`/`TIER_VNUM_LAST` in
the generator. The manifest's encounters are the NES cast; the generator
thins crowded rooms to at most three. Bosses keep their vnums (the
achievements name them); their stat lines are generated, and their room
lines and descriptions, like every enemy's, come from
`data/hyrule_mob_prose.json`. Every item a player can get sits at or below
the band it is found in -- the generator rewrites the retained catalog's
levels and stats from the bands. The Master Sword (level 58) lies in
Ganon's great chest,
and must stay the best weapon a mortal can get anywhere at 59 or below;
`tests/test_hyrule_progression.py` measures it against the whole world.
The old men, Zelda and the other non-combatants are refused by
`is_hyrule_bystander()` in `is_safe`, so their high levels cannot be
farmed.

**Nothing in Hyrule is aggressive** (owner, 2026-10-04): the generator's
`calm_mobiles()` strips `ACT_AGGRESSIVE` from every record, so do not read
that flag to tell a Hyrule enemy apart -- `hyrule_room_has_guardian()`, which
holds shutters shut, asks for a non-bystander Hyrule mobile instead. Enemy
stats follow the world's median hit points and damage a round at their
level (`HIT_POINT_CURVE`, `DAMAGE_CURVE`, the band calibrations), and the
overworld is graded along the routes to each dungeon; see
`wiki/hyrule-area.md`. `tests/test_hyrule_walkthrough.py` plays the whole
chain as a mortal -- run it after any change to the overworld, the gates
or the owl's directions.

**Worn powers are ROM `F` records.** `load_objects` reads
`F` / `A <location> <modifier> <bits>` and puts the bits on the prototype
affect; the Master Sword's haste and the Red Ring's sanctuary are the two
users. `equip_char`/`unequip_char` already apply and lift prototype
bitvectors and restore what spells or other gear still grant. Such a bit
is not an `AFFECT_DATA`, so AFFECTS and the `Char.Affects` feed list it
through `equipment_affects()` in `handler.c`, naming the item; a bit gear
can newly grant needs a row in its `gear_affect_names` table to show. A spell that
strips a bit by hand -- dispel magic on sanctuary, slow on haste -- must ask
`equipment_grants_affect()` first. The dashboard parser keeps them in
`Object.affect_bits`, apart from `affects`, which every caller reads as
stat applies, and `tools/costs_to_copper.py` and `tools/reprice_by_level.py`
step over it -- a reader that stops at an unknown trailer loses every
object after it, which `tests/test_shop_prices.py` catches. `fread_flag` reads no minus sign, so an infinite light is
written 999 (`create_object` makes it -1).

**The Triforce is holy sight, capped at 59.** `triforce_sight()` in
`handler.c` is asked wherever `PLR_HOLYLIGHT` grants sight, and
`sight_trust()` -- `staff_trust` (an immortal's trust, a mortal's level)
raised to `TRIFORCE_SIGHT_LEVEL` for the wearer -- is what sight compares
against a wizinvis or cloak level. Add a
new holylight check and it needs both; `tests/test_hyrule_progression.py`
fails on a `PLR_HOLYLIGHT` sight test that does not also ask the Triforce.

**A guardian is never driven from its chamber** (play journal,
2026-11-10: DESPAIR made Digdogger flee its den, past the gate that asks
for the recorder). `is_hyrule_guardian()` in `special.c` -- the
`spec_hyrule_guardian` or `spec_ganon` special -- is what do_flee asks
before despair answers a flee with the opponent's flight; a new way of
moving a mobile out of a fight asks it too (`tests/test_guardian_despair.py`).
**DESPAIR answers only a lone foe** (2026-11-21: Trentlin, at one hit
point among five killer clowns, fled into the despair of one and died to
another): with anyone else fighting the fleer, `do_flee` lets them flee
themselves.
Since the audit of 2026-11-10 the test is `hyrule_native()` in
`act_move.c` -- any of Hyrule's own mobiles, charmed or not -- and it is
asked by DESPAIR, FISTS OF FURY, STEAL and CHARM PERSON. Ask it, not
`hyrule_foe()`, which stops counting a charmed mobile. Instant death is
defied by the guardians of Levels 6 to 9 (`hyrule_defies_instant_death`;
owner: none on the last three dungeons), **and by anything nothing can harm
just now** (`hyrule_shrugs_off`: an unshrunk digdogger, a ringed patra, a
bubble or blade trap; review, 2026-11-13), which takes not even the hard
blow -- a backstab fatality or Farslay killed what the poison tick was
already refused.

**Hyrule's order holds however a character arrives** (audit,
2026-11-10). `hyrule_gate_check` asks for a dungeon's entry piece on any
arrival into its room range from outside it, and for the guardian's tool
on any arrival into the chamber but from its own treasure room;
`travel_spell_refuses` also refuses a Hyrule room whose every exit is a
closed secret exit (`hyrule_room_sealed`). A bound Hyrule object
(`hyrule_bound_object`) in a player's corpse is the owner's alone: GET
refuses anybody else, TELEKINESIS will not fetch the corpse for anybody
but its owner, and a corpse
that rots destroys it rather than spill it. PASS DOOR, ghost form and
DOOR BASH stop at a locked Hyrule door. Leaving a dungeon by PORTAL or
ASTRAL WALK is allowed (owner, 2026-11-10); lending a dungeon tool is not
-- see the keys, below.
`tests/test_hyrule_audit_nov10.py`. **TELEKINESIS fetches a player's corpse from anywhere** (owner,
2026-11-13): no room rule -- no-recall, safe, private, Hyrule -- stops it
but a jail (`ROOM_JAIL` or `ROOM_VNUM_JAIL`),
only who may loot it (`can_loot`), a corpse still settling, and the bound
rule above; everything else TK lifts keeps the room rules. **A gate counts the player's own
corpse** (bug report, 2026-11-12: a death in Level 5 left the pieces in a
corpse no entrance would let its owner reach): `hyrule_holds_for_gate` is
carried, or lying in their own `ITEM_CORPSE_PC` (owner by name) anywhere,
for the entry piece and the guardian's tool alike; nobody else's corpse
counts (`tests/test_hyrule_gate_own_corpse.py`).

**A mobile is never a corpse's owner, and nothing of Hyrule's is bottled**
(review, 2026-11-10). `get_obj`'s bound-item guard asks every actor but
staff, a mobile included: a charmed follower ORDERed to GET took a piece
from an offline player's corpse, and its own NPC corpse -- which the
guard does not look at -- then held it for anybody. A corpse rotting in
its owner's keeping is found through its containers
(`corpse_rots_with_owner` in `update.c`), so one in its owner's pack
keeps their bound things. TRAP THE SOUL refuses `hyrule_native` victims,
and CAST refuses it and CHARM PERSON on them before the mana and before
the provocation that follows any offensive cast (`do_cast`).
`tests/test_hyrule_review_nov10b.py`, `tests/test_corpse_bound_decay.py`.
A bottle filled with a Hyrule creature before that releases nothing when
opened (`hyrule_native_vnum`): it let a guardian loose anywhere, and after
the next reset there were two.

**No creature holds a bound object, and no NPC corpse gives one** (review
of c3923e53, P1: a bottled ordinary mobile, charmed, was ORDERed to GET
the shard from an opened chest with no key, killed, and its corpse carried
out through a portal). `get_obj` refuses any NPC a bound Hyrule object
anywhere, and anybody one in an NPC corpse; `make_corpse` destroys what a
mobile dies holding and logs it. The chest claim is the dungeon's own chest
(`OBJ_VNUM_HYRULE_CHEST_FIRST + level - 1`) only, so an owner's corpse in
Hyrule gives back their piece and Master Sword
(`tests/test_hyrule_guardian_keys.py`: `CreatureLaunderingTests`,
`CorpseRecoveryTests`). Tools stay untradeable: the owner's instruction
later the same day ("anything that's required for progression should be
unable to trade") supersedes the review's note that they may be lent.

**Random arrivals ask of the one moved** (review, 2026-11-10). TELEPORT's
candidate loop and `get_random_room` (recall misfires, FLING) ask
`travel_spell_refuses` of the character carried -- TELEPORT asked the
caster's sight and rules -- and `travel_spell_refuses` refuses a sealed
Hyrule room (`hyrule_room_sealed`) to a mobile too. The pools are
otherwise as they were: `get_random_room` still refuses safe rooms and
TELEPORT does not. `TOC_RANDOM_ROOM` (tests only) makes the first guess
of both that room (`random_room_candidate`); `tests/test_random_arrival.py`.
Both draw from the rooms there are, never a guessed vnum (see "Scattering
Things Into The World").

**The last two guardians are group fights, by balance, not by rule**
(owner, 2026-10-28: the ashen Gleeok needs two average high-level
players, Ganon three, and "one person CAN try" -- a party rule that
turned a soloist's blows aside was built and taken out the same day).
Since 2026-11-13 (owner) the sizes are for median players without
Hermie, measured live with `tools/hyrule_playtest/ganon_group.py` (any
guardian, any group size; the leader fights Ganon with the Silver Arrow
wielded, whose landed blows take a thirty-fifth of his health): a pair
just wins the ashen Gleeok. **Ganon is sized for three or four of the
best-geared mortals** (owner, 2026-11-18): copies of their own character
files -- gear, skills, stats, no staff trust or wizinvis -- buffed by
Hermie, in throwaway worlds; one thief alone used to win in half a minute.
See "The Best Mortals Against Ganon" in `wiki/hyrule-area.md`. (Before,
three median players won, with Hermie until 2026-11-13 and without her
after.) **CONFUSE is refused by every guardian** (`is_hyrule_guardian`,
before the mana): its stun left one throwing nothing for game hours. **A
guardian throws at whoever fights it, seen or not** (`ganon_may_target`:
only wizinvis staff above it are passed over): blindness, darkness or
invisibility silenced every volley (`tests/test_ganon_party_tuning.py`). His fireballs
are spell blows no parry stops, four every four seconds at random members
of the fight; add fireballs rather than enlarge them, since none may read
UNSPEAKABLE (over 250) through sanctuary -- and neither may his biggest
blow. **The guardians past Level 6 heal out of a fight** (owner,
2026-11-03): a tenth of their health a pulse -- Ganon in `spec_ganon`,
Levels 7 and 8 in `spec_hyrule_guardian` (`hyrule_guardians_that_heal`,
held to `BOSS_MOBS` by `tests/test_hyrule_guardian_heal.py`). Before it
the ashen Gleeok, a fight for two, fell to one player on 2026-11-02 who
fled twice, healed in town and came back to its open wounds. Levels 1-6
keep their wounds. Read a group playtest's transcripts, not only its verdict:
until 2026-10-28 the tool took a member's "is DEAD!!" for the
guardian's, so every lost group fight was scored a win, and a second
fight in one run is played in the relics the first one looted -- only a
run's first fight measures anything. DIVINE PROTECTION (one of Hermie's
buffs) spares each buffed player one death at three quarters of their
health; the tool counts those saves. An instant kill takes a tenth of
the other guardians' health (`HYRULE_INSTANT_KILL_DIVISOR`) and one Silver
Arrow blow's share of Ganon's (`hyrule_defies_instant_death`).

**The guardians are sized for players without Hermie** (owner,
2026-11-13: tuned for players without Hermie's buffs -- she appears only
after a restart that put players off). A median player at the top of the
band, unbuffed, wins about two fights in three against the first seven;
Level 8 is a fight for two such players and Ganon one for three. Until
then a median player lost alone and won two in three only after Hermie's
EMPOWER, TITANIC and the defence groups, and unbuffed died in seconds (a
level 40 to Digdogger in eight). "Median" is measured, not assumed: the
saved player files' hitroll, damroll and hit points by level, and a live
playtest of a warrior in average gear (the Gear Finder's median per slot,
or the Hyrule gear they would hold by then), autoattacking --
`tools/hyrule_playtest/playtest.py` (`PLAYTEST_TRIES`, `PLAYTEST_RATES`
for both sides' damage a second; `PLAYTEST_HERMIE=1` plays the old basis)
and `ganon_group.py`; see "Guardian Fights" in `wiki/hyrule-area.md`.
The old simulation scaled player damage by 2.5 to match the training
yard's best runs; do not reach for that scale again. Hit points still
climb guardian by guardian to Ganon's, and no guardian's blow may reach
his (`tests/test_hyrule_progression.py`). Gohma's and Aquamentus's catalog
sanctuary and Ganon's hide are stripped (`GUARDIAN_AFFECTS_REMOVED`):
hide wanted Hermie's detects to attack him at all. **CONSIDER learns each player's
skills and spells** (owner, 2026-11-14: "do anything you can do to improve
consider"; weapons predicted melee at 1.13x and the foe's blows at 1.01x,
but skills and spells added about half again): `consider_learn_fight` in
`act_info.c`, from `progress_slain`, feeds each kill alone (one player, no
pet, not instant, two rounds or more) into an average of the skill and
spell damage a round (`enc_by_skills / enc_rounds`) over about the last
`CONSIDER_LEARN_SPAN` (10) fights, saved as `SkillDamage <tenths> <fights>
<level>` under case 'S'; `consider_learned_skills` adds it to each player's
side in `gear_consider_fight` once `CONSIDER_LEARN_MIN` (3) fights are in,
while the level is within `CONSIDER_LEARN_LEVELS` (5) of where it was
learned, and CONSIDER says how much (`tests/test_consider_learning.py`).
The silent prediction in every engage row includes it. **And how each
player's melee lands** (2026-11-15: one monk's blows landed 1.3x the gear
model against easy foes, up to 3.8x against hard ones): the engage keeps
the model's unscaled melee a round on the mobile (`enc_pred_melee`,
tenths, from `gear_consider_take_melee`), and the same kill alone feeds
melee taken (the ledger less skills and pets, a round) over it into
`MeleeRatio <permille> <fights>` (case 'M', sharing `fight_skill_level`);
`consider_learned_melee` scales each player's melee by it, held to 0.5x-2x
(`CONSIDER_MELEE_LOW`/`HIGH`), once `CONSIDER_LEARN_MIN` fights are in.
**CONSIDER counts a
guardian's own attack** (`guardian_special_expected_per_round` in
`special.c`, from `gear_consider_fight`): the volley the fight would throw
now, three quarters of a pulse's a round, through `blow_landed_expected`,
shared by the members of the fight (`tests/test_consider_guardian.py`).
**A creature nothing can harm yet is no win** (review, 2026-11-13: an
unshrunk Digdogger was "You should win easily"): `consider_predict` asks
`hyrule_shrugs_off` first and answers `untouchable`, and CONSIDER says why
(too big, the ring of eyes, nothing harms it); `tools/consider_audit.py`
knows the verdict (`tests/test_hyrule_review_nov13.py`). "Play It Again"
(drain the lake) is the lake's puzzle only (`value[1]` names the room it
opens), never the den's.

**The dungeons are done in order, and the chain is data in three places
that must agree.** Each guardian drops its dungeon's key (Ganon's is the
Golden Key); the key opens the magical door behind it and the locked chest
there, which holds the dungeon's Triforce piece (Ganon's, the Master Sword
too: `CHEST_PRIZES`). The next dungeon's entrance asks for the piece and its
guardian's chamber for a tool found in an earlier dungeon, through
`hyrule_progress_gate` in `act_move.c`, asked per character by `move_char`
and `do_enter` -- never a door somebody else can hold open. The tools lie
where the NES keeps them (2026-10-25): the cellars under block stairs
(`MAJOR_ITEMS` in the manifest builder) and the goriyas' rooms for the
boomerangs (`DIRECT_DUNGEON_ITEMS`); `TOOL_SOURCES` in the generator names
each. The generator's `TOOL_SOURCES`, `ENTRY_NEEDS` and `GUARDIAN_NEEDS`,
that C table, and the plan table in `wiki/hyrule-area.md` must say the same
thing; `tests/test_hyrule_progression.py` checks them against each other and
the area file. Pieces are treasure, not keys,
because `save.c` drops keys at quit; they are NODROP so one character cannot
carry another through.

**Keys, prizes and tools are each player's own** (owner and review,
2026-11-10: a borrowed key took every piece past living guardians, a
bystander looted a chest another opened, a key kept over a reset opened
the refilled chest). A guardian carries no key (the generator writes no
`G` for it). Its death, in `raw_kill_internal` before the corpse, calls
`hyrule_guardian_slain`: every player the kill credits -- the killer, a
pet's or servant's master, the mortals of their group in the room (the
boss achievements' rule, `achievement_party_member`), and any mortal in
the room who struck it, grouped or not, however late they joined
(`hyrule_note_striker` from `damage()`: the latest `HYRULE_STRUCK_MAX`
fighters of its life, by character serial, never the file Id; owner, 2026-11-10: "joined late yes,
left room no"), never staff -- is handed a NODROP key of their own (`hyrule_guardian_key`: 30630-30637,
Ganon's Golden Key). A chest's prize -- the piece, and Ganon's Master
Sword -- is claimed by `hyrule_chest_claim` from `get_obj`: only with the
dungeon's key carried, as a copy, the chest keeping its own for the rest
of the party; the claim spends the key, Ganon's once both his prizes are
held, in either order or by GET ALL. Everything else the progression asks
for (`PROGRESSION_TOOLS` in the generator, `hyrule_progression_tools[]`
in hyrule.c: the boomerangs, raft, stepladder, bow, recorder, red candle,
Magical Key, Silver Arrow) is NODROP, and GET of one lying in Hyrule hands
each player a copy (`hyrule_tool_claim`), one each. Bombs, the shop's
candle and small keys stay tradeable: bought or spent, they carry nobody
past a gate. **The achievements follow the key** (review, 2026-11-13):
a guardian's boss row is unlocked for every mortal in the room it struck,
grouped or not, as well as the killer's group, and with no player credit
at all (its own poison tick) for its strikers
(`achievement_record_boss_strikers`); a claim from the chest
(`hyrule_chest_claim`) records the chest's row for its claimer, not only
OPEN of a closed chest -- a late striker went without both, and every
keyholder after the first opener without the chest's. A key goes at a quit like every key, and the guardian must be
beaten again. `tests/test_hyrule_guardian_keys.py`.

**A dungeon's own things crumble once it is left** (owner, 2026-11-12:
"i don't want a players inventory cluttered with items that are useless
after a dungeon run"). `crumble_kind` in `hyrule.c` names them: the
dungeon's map and compass (`value[4]`, crumbled unless the holder is in
that dungeon), the dungeons' own small keys (`HYRULE_SMALL_KEY`, 30227 --
every reset that lays one is inside a dungeon, so one carried across a
dungeon's edge either way opens nothing ahead), and a guardian's key once
`holds_chest_prize` (an unspent one is kept, so a hurt player may step out
to heal and come back for the chest). Never the shops' small keys (bought
for any dungeon), a tool, a piece, gear, bombs or coin; never the stash or
the floor; never an immortal by level. **It is checked once a pulse, never
in `char_to_room`** (`hyrule_crumble_update`, beside `fight_lag_update`):
each playing character's zone (hylog's numbering; the idle void and the
Oracle's sanctum count as the room the character was taken from,
`was_in_room` and `oracle_saved_room`) against `pcdata->hyrule_crumble_zone`
from the last check, memory only -- so SCAN and AT, which step out and back
within a pass, and those two trips crumble nothing; a new way of taking a
player somewhere and back counts in `crumble_zone` the same way. No
caller of `char_to_room` loses an object it holds, and a login starts
unknown, so quitting inside a dungeon keeps its things. Everything carried or worn at any depth is collected
first, then extracted, with `playlog_obj_gone_as("crumbled leaving Level
N")` naming the journal's item rows, a `crumbled` row in
`log/hyrule.tsv`, and a save. **What a map taught is never taken**:
`AchMaps` is untouched, so Map.Known still unfogs the dungeon, MAPS lists
it, and `hyrule_map_on_arrival` sends the plan from the prototype
(`dungeon_plan`) when no map is carried. The login fix
`20261112-hyrule-crumble` runs the same sweep for leftovers from before
(`hyrule_crumble_leftovers`: inside a dungeon its own things stay).
`tests/test_hyrule_crumble.py`.

**Characters are known by serial, never by the file Id** (review of
d19b0e92, 2026-11-12: two ungrouped characters sharing an Id, one fighting
Aquamentus and one idle in its room, and the idle one got the key). `Id`
is `number_range( 0, 65535 )` and was never unique; it stays in the file,
left alone. `pcdata->serial` (`Serial`, case 'S',
`PLAYER_SERIAL_FIRST` 65536 to `PLAYER_SERIAL_LAST` 2^30-1, so it is never
read for an Id) is unique against an index of every file in `player/` and
`player/archive/` built at boot (`player_serial_boot`) and every serial
given since; `player_identity_login` (the nanny, beside
`recovery_player_login`) gives one to anybody without their own -- none, or
one another file holds -- and saves, and gives a new character an Id no
file holds. `player_serial(ch)` is what anything asking "is this the same
character" compares: `hyrule_note_striker`/`hyrule_struck_by`, the hate
list, and column 2 of `log/progress.tsv`. It is saved, so a striker who
quits and comes back before the kill is still known; RENAME carries it
(`player_serial_rename`). `tests/test_guardian_serials.py`.
**A quest's token is its questor's by serial too** (review, 2026-11-12:
two characters sharing an Id could each pass the other's Id test). The
token's `value[4]` is `-player_serial` -- negative, so it is never read for
an old tag of Id + 1 -- and `quest_token_owned_by()` in `quest.c` is the one
test, asked by GET, TELEKINESIS and the quest's own find and clear-up. An
old tag still answers only its questor, by that Id and the name the token
carries; the name is never saved, so one read from a file (a corpse) names
nobody. The login fix `20261112-quest-serial` binds the old-tagged tokens a
character carries, wears or stashes, at any depth, to their serial when the
tag is their own Id and the token names them or nobody; one tagged for
another Id is left nobody's. A serial-bound token follows a RENAME
(`tests/test_quest_token_serial.py`).
**RENAME saves the new name before it removes the old file** (review,
2026-11-13): it unlinked the old file first and never checked the save, so
a failed save or a crash between them left no file at all. A save that
fails puts the name, the serial and the diary back and says so
(`tests/test_rename_durable.py`).
**An old name stays its character's** (review of 2b6b5826d, 2026-11-23:
notes are addressed by name, so a new character made under a renamed
player's old name read their private mail, IGNORE stopped filtering them,
and a queued report reply was skipped or misdelivered). `src/renames.c`
appends `<epoch>\t<Old>\t<New>` to `player/recovery/renames.tsv` and
flushes it after the new file is saved and before the old one is unlinked;
a record that does not land undoes the rename (the new file goes, the old
one was never touched; fault point `rename-record`). **`rename_record`
returns false only when the ledger holds no record** (review, 2026-11-23):
it used to fsync the line and then still fail -- the directory sync of a
new ledger, the table failing to grow -- and the caller deleted the new
file while the ledger kept `old -> new`, so after a restart the old name
led to a file that was gone and the character's own file answered to no
name. A failure after the flush now takes the line back off
(`rename_take_back`: truncate, fsync); if even that fails the rename is
kept, because the disk keeps it (fault points `rename-sync-dir`,
`rename-remember`). **`rename_load` is marked loaded only once it has read
the whole file** (or there is none): it set the flag before opening, so
one `EACCES`/`EIO`/`EMFILE` freed every retired name until a restart; now
an unreadable ledger is logged once and read again at the next use (fault
point `rename-load`; `tests/test_rename_identity.py`
`RenameDurabilityTests`, each restarting the game and logging in).
`rename_current_name` follows the record -- the latest line naming a name
decides, so a rename back gives the name back -- and the name prompt leads
an old name to the character it became, asking that character's password,
before the file is looked at (so a stale `<Old>.gz` is never loaded); a
new character and RENAME may not take a retired name
(`new_name_still_free`, `rename_retired`). Notes (To line and sender:
`notes_follow_renames` at the rename, at boot and at NOTE SEND), IGNORE
lists (`ignore_load` at every load, `ignore_follow_renames` for everyone in
memory at the rename) and bug replies (`bug_reply_entry`) follow it, so a
crash between the rename and those writes loses nothing
(`tests/test_rename_identity.py`). Not yet followed: other players'
STASH links (`stash_links`, by name) and a lying corpse's owner name
(`obj->owner`); a new thing keyed by a character's name follows the record
as these do.

**Ganon's finishing phase is his own marker** (review, 2026-11-10,
confirmed live). It was `AFF2_NO_RECOVER`, which NERVE DAMAGE and
NIGHTMARE also lay, so either put him at full health into the phase the
Silver Arrow finishes. `HYRULE_GANON_STUNNED` in his `hyrule_state` is
set by `reform_hyrule_ganon` alone and read by `is_stunned_hyrule_ganon`,
`spec_ganon`'s repair and regeneration, LOOK's red flash and `hit_gain`
(the tick no longer heals him out of it when an ordinary NO_RECOVER
affect wears off). `hyrule_state` is shared with Digdogger and Patra, so
every reading also asks that it is Ganon.

**The audits' lesser holes** (2026-11-10;
`tests/test_hyrule_followups_nov10.py`). A shutter into a guardian's
chamber asks the chamber's gate before it opens, and the gate says why
(it opened, then refused, and stood open behind the player). SHOOT
through a doorway refuses any `hyrule_native` target: Hyrule's creatures
are faced in their own rooms. Hit points that come off outside a blow --
a fire or frost shield's reflection, the poison and plague ticks -- ask
`hyrule_shrugs_off` (a bubble or blade trap, a ringed patra, an unshrunk
digdogger), or the shield and a poison tick finished Digdogger with no
Recorder. A reset never traps a Hyrule door at random: a trap took
PICKPROOF off a small-key door, and its teleport left a no-recall dungeon. `reset_area` refills and relocks Hyrule's chests
even with players about, since Hyrule is one area -- but never one a player
is standing at. `COMBINE TRIFORCE` is the only way to The Triforce.

**Keyed chests relock themselves on the tick, and only unattended ones.**
`obj_update` closes and locks every keyed container each tick, and now and
then traps one. Until 2026-10-05 it did that to every container in the
world, so a chest slammed shut between a player's OPEN and GET whenever a
tick fell there -- the "The chest is closed" that failed the walkthrough
and the dungeon chain test in CI for days, and never on demand. It now asks
for a container lying in a room no player is in
(`tests/test_container_relock.py`). A failure that only appears on a slow
runner and lines up with a tick or a reset is worth a seven-minute loop
before anything else.

**The NES machinery lives in `src/hyrule.c`** (October 2026; the plan is
"The NES Pass: Plan" in `wiki/hyrule-area.md`). Four rules to keep:

- **A Hyrule seal is not a door.** Bomb walls, bushes, Armos, blocks, the
  lake and the hungry Goriya are exits reset secret (`D` state 4) that only
  the NES's act with its tool opens. `hyrule_seal_refuses()` in
  `act_move.c` is asked by OPEN, PICK, DOORBASH and UNLOCK; a new way of
  opening an exit must ask it too. `reset_area` leaves an opened seal open
  while anyone is in Hyrule, because its puzzle object only comes back with
  an `O` reset, which waits for the area to empty -- resealing first would
  shut a way with nothing left to open it by.
- **What pays once pays each character once.** `pcdata->hyrule_secrets`
  is saved as `HyruleSecrets` under **case 'H'**, a bit per money cave,
  take-any cave, Heart Container and bomb bag; the bit layout is at the top
  of hyrule.c's secrets section and must not be renumbered.
- **Every person is a record of their own**, generated from the `npcs`
  table of `data/hyrule_mob_prose.json` into `HYRULE_NPC_FIRST`-`LAST`;
  `is_hyrule_bystander()` covers the range. Add a person there, not by
  reusing someone else's vnum.
- **A cleared room's item is given once per reset** (review, 2026-10-26).
  `raw_kill` reads `hyrule_foe(victim)` before extracting it and passes
  it to `hyrule_room_cleared`; nothing else dying clears a room, and
  `hyrule_reward_issued[]` holds each `hyrule_clear_rewards` row given
  until `reset_area` puts a foe back in its room
  (`hyrule_room_populated`, from the `M` reset). Before, any mobile's
  death in a cleared room laid the item again once it had been picked
  up (`tests/test_hyrule_clear_reward_once.py`).
- **Tables mirrored in C** -- the money caves' rooms and sums, the claims,
  the guardians for the drop tables, the potion shop rooms -- are held to
  the generator by `tests/test_hyrule_progression.py`,
  `tests/test_hyrule_nes.py` and `tests/test_hyrule_boss_drops.py`.

Hyrule workflow:

```bash
make hyrule-area
make test-hyrule
python3 scripts/check_exits.py
python3 scripts/check_resets.py
python3 scripts/area_lint.py --fail-on critical --limit 100
```

## Help

`tools/help_audit.py` holds the help to the game (help audit,
2026-10-27); `tests/test_help_audit.py` runs it and
`tests/test_help_live.py` checks the game's own HELP picks the same pages.

- **One reader.** `webadmin/help_index.py` reads help as `load_helps` and
  `do_help` do: `area.lst` then `built/built.lst` order, Latin-1,
  `fread_string` tokens, a quoted phrase one keyword, exact before prefix,
  nothing above the reader's trust. The website, the Oracle and the audit
  all use it; never parse help with a line regex again (the old loader
  globbed and sorted files, split quoted phrases and skipped wrapped
  headers, so HELP STONE SKIN worked in game and 404ed on the website).
- **One page per topic.** `commands.are` loads first, so an exact keyword
  there shadows any later page: a command page and a skill page for the
  same word means the second is never read (fifteen psionic and twenty
  skill pages had invented `commands.are` copies). A commands page that
  RULES, NEWS or STORY's `do_help(ch, "<name>")` lands on must be the
  content, not a description of the command.
- **A shared keyword is listed with a reason** in
  `data/help_coverage.json`: `alias`, or `staff-first` -- a staff page and
  a public page sharing a word, the staff page earlier in the load order
  so staff get it (GOBLIN, FARSLAY, INVIS, TELEPORT, EMPOWER, TITANIC).
- **Class level tables and KEYWORDS are generated**: `--write-levels`
  rewrites every `Mage:.. Cleric:..` minimum-level line on a spell or
  skill page from `skill_table`, `--write-keywords` the KEYWORDS topic.
  Never hand-edit either.
- **HELP GROUP <name>** answers a group from `group_table` before any page
  (`help_group_exact` in `act_info.c`), for a group a command shares a
  name with (WEATHER).
- `db.c`'s `help_fold_keyword` folds a header that wraps a line into one
  line; `help_keyword_exact` matches a quoted keyword whole.
- **Three passes, in order**: an exact keyword, then `is_name`'s prefix,
  then `help_phrase_prefix` -- two or more words asked, each the start of
  the matching word of one keyword phrase (HELP DIVINE INTER finds
  'DIVINE INTERVENTION'; owner, 2026-10-28). The last pass runs only when
  nothing else matched, so no page an older query found moves.
  `help_index.lookup` mirrors all three.
- **Then the group, then the first word.** After the three passes and the
  spell-group answer, two or more words fall back to the first word's
  page -- its exact keyword, or from three letters a keyword it begins --
  saying "No help on '<asked>'; here is <word>:" (play journal,
  2026-10-31: HELP GAINLIST TRAINERS found nothing). Only then the
  suggestions. `help_index.first_word_fallback` mirrors it for the
  website (`tests/test_help_exact_match.py`).
- **What gear gives** (owner, 2026-12-01: "helps for ... everything gear can
  have", and a focus per class): HELP GEAR lists every property with its
  page -- HITROLL, 'ARMOR CLASS', SAVES, 'HIT POINTS', 'WEAPON FLAGS',
  'ITEM AFFECTS', 'CARRY WEIGHT', RESISTANCES -- and 'GEAR FOCUS' says what
  each class wants. Their numbers are the code's (`one_hit`, `damage`,
  `blow_armor_floor`, `saves_spell`, `advance_level`, the `*_app` tables);
  `wiki/gear-guide.md` has the fuller figures and must move with them. No
  bare CARRY keyword: the Oracle names a topic whose keyword a question
  contains, and "carry" pushed STASH out of `test_oracle`.

## Achievements

`src/achievements.c`; the player guide is `wiki/achievements.md`, whose
catalog table `tests/test_achievement_expansion.py` holds to the source.
378 entries since the 2026-10-25 expansion (owner: about 175 new ones),
386 since the close calls and comedy rows (owner, 2026-11-01: fleeing on
one hit point, other close calls, funny things;
`tests/test_achievement_close_calls.py`). 412 rows (406 the catalog
test counts) since the maps' second round (owner, 2026-11-13): the
cartographer found per visit (`ACH_SET_CARTOGRAPHER_VISITS`, keyed by his
arrival time), a map found on a fallen foe (`value[2]` `MAP_FOUND_ON_FOE`),
a hidden Hindsight and the fifty-area tiers. 408 (414 rows) with Seeker
of Answers (a question put to the Oracle) and Schooled (the tutorial seen
through), 2026-11-13.
Rules the code depends on:

- **The table is append-only.** Earned achievements are saved by key
  (`Achv <key> <time>`) and indexed by position at runtime, so never move,
  rename or reuse a row; add at the end. `MAX_ACHIEVEMENTS` is 512 and
  `achievement_table_must_fit` fails the build past it.
- **A meta counts an explicit list** (`cohort_*` and `achievement_cohorts`).
  The five `_v1` lists are the original metas frozen as they stood on
  2026-10-24 -- Boss Hunter, Conqueror of Chaos, the relic metas, Artisan of
  Chaos, Death Becomes You, Hero of Hyrule -- and must never change, or
  adding a boss would quietly change what "every listed boss" asks. A new
  meta gets a new list; a visible meta never names a hidden member in its
  description (search would find it).
- **New state is saved by name**: `AchCount <name> <n>`, `AchSet <name> <id
  or a-b> ... ~`, `AchSpent <spent> 0`, all under case 'A' of `fread_char`.
  Add a counter to `achievement_counter` and its name to
  `achievement_counter_names` together; the same for sets. An unknown name
  is read and dropped. Sets are heap arrays freed by `achievement_free`
  from `free_char`. Counters start at zero: nothing is backfilled that the
  save cannot prove. **A set token is read strictly** (review,
  2026-10-26: `AchSet rooms 9223372036854775807` overflowed the range
  loop's increment under UBSan): `achievement_set_token` takes digits or
  digits-digits, no sign or trailing text, no `ERANGE`, nothing past the
  set's `achievement_set_max_id` (an int for vnums and area ids), and
  `achievement_set_insert` refuses the same. The range loop stops at its
  last value instead of stepping past it, one line tries at most twice
  the set's limit of ids, and every token is read to the `~` -- it used
  to stop at 20,000 and leave the rest for `fread_char` -- though only
  the first 20,000 are looked at. The writer asks for the next id only
  below `LONG_MAX`. `tests/test_achievement_set_load.py`, also in
  `SANITIZE_MODULES`.
- **Award at the success, never at the command**, and staff earn none of
  the new feats: `ACH_STAFF` is `is_staff(ch)` -- by level, so a mortal
  given trust earns them (owner, 2026-11-12) -- and
  `achievement_unlock` refuses an expansion row (from `goblin-kills-1`
  on) to staff, because the login catch-up and the state checks never
  asked (review, 2026-10-26; `tests/test_achievement_staff.py`). Rows
  before the expansion keep their old rule; nothing earned is removed. Party
  awards (`achievement_party_count`/`_event`) reach the credited player and
  their group in the room, mortals only.
- **A boss row with a negative auxiliary** matches a death anywhere in that
  room's area (Prince Starfire is WIMPY). **A Hyrule guardian's row** (its
  chamber's room) matches a death anywhere in that dungeon's room range
  (`hyrule_dungeon_gate`; players' logs, 2026-11-23: the ashen Gleeok,
  driven out by DESPAIR before 2026-11-10, died one room south and its
  killer had neither the boss row nor the chest's, which asks for it).
  The login fix `20261123-hyrule-piece-credit`
  (`achievement_hyrule_piece_credit`) gives the boss and chest rows for
  every Triforce piece a mortal holds, at any depth or stashed
  (`tests/test_hyrule_boss_credit.py`).
- **List views are cut into parts** of `ACHIEVEMENT_PART_BYTES` raw bytes so
  a part, colour converted, fits the pager's 32,000-byte block; a hidden
  achievement not yet earned matches no search.
- **Marks** are points less `achievement_marks_spent`; REDEEM sells only
  cosmetic and convenience perks (owner, 2026-10-25), and its spend rolls
  back with the earned set in a PRESTORE.

## Crafting

BREW, CONCOCT and SCRIBE share one table, `craft_recipes` in `magic2.c`,
matched by `craft_find` in any order. Every refusal (missing or wrong
ingredient, a combination that makes nothing, an herb with no brew) comes
before the roll and costs nothing; a real attempt pays the skill's beats
(12) first; the product is the crafter's level. A recipe's identity for
the recipe-book achievements is its method plus its `signature` spell,
which must be one of its spells and have a real `spell_fun`
(`tests/test_achievement_expansion.py`). `count_components` counts only
`ITEM_SPELL_COMPONENT`: objects 74 and 75 (the crafted tea and potion) sit
in the component vnum range, and counting them once stopped components
spawning anywhere.

**A craft is on the disk or undone** (review, 2026-10-27).
`craft_commit` takes the ingredients out and puts the product in, saves,
and reads the status: `DURABLE_FAILED` puts memory back to match the old
file (ingredients in the pack, no product, the player told);
`DURABLE_UNCERTAIN` keeps the new state, since the file may already be
it, and says the next save confirms it. Nothing is extracted before the
save answers. A CONCOCT failure commits its ingredients **before** the
blast, so a fatal one leaves them in no corpse, and an undone one does
not burn. Every attempt writes a `craft` row to `log/play.tsv`
(`craft_audit`: attempt id, method, signature, colour, input and output
vnums, spells, cast level, skill, chance, outcome, burn, saved,
unconfirmed or undone; a wizinvis crafter's attempt is not written). `PREVIEW` as
the first word asks the same matcher and makes nothing. A recipe names
spells by exact name (`craft_spell` has no prefix fallback), a quaffed
product carries no object or offensive spell, a scroll with an object
spell carries only those, and no recipe holds two spells that refuse
each other -- the ironbound scroll's stone skin and shield stopped its
own major globe (`tests/test_crafting_review.py`). RECITE refuses the
scroll as its own target and an object the reader does not carry before
the lag, and recasts each slot only at what is still there.

**TITANIC and EMPOWER are object-only spells** (owner, 2026-10-25). Their
skill rows sit at level 72 for every class -- `set skill all` and casting
both pass over them -- with real `spell_titanic`/`spell_empower` so a
crafted potion or scroll can carry them. The staff commands, Hermie and
the spells all go through `titanic_apply`/`empower_apply` in `act_wiz.c`;
change an effect there, once. A crafted one lasts half the maker's level,
never more than `SPELLUP_DURATION`, and refuses rather than toggles off.
**Hermie offers EMPOWER, never TITANIC** (owner, 2026-11-12), and EMPOWER
carries +50% experience (`APPLY_EXP`, read by `gain_exp` through
`pcdata->exp_bonus`). **TITANIC makes each pool `TITANIC_MULTIPLE` (5)
times what it was** -- a boost of four times; it added five on top, six in
all, before that day. The guardian calibration below was measured with
Hermie's TITANIC; it no longer applies as written.

## Resurrection

`src/resurrect.c` (owner, 2026-10-25). RESURRECTION is the cleric guild's,
for any class in it: it sits in the `cleric guild` group, so every member
holds it from the next login, and `spell_resurrection` refuses anyone not
in the guild (staff aside). It needs the dead player's consent: the cast
only stores an offer on them (`resurrect_by`, `resurrect_corpse`,
`resurrect_until`, memory only), and ACCEPT does the work. The corpse
pointer is looked for in the object list again before ACCEPT trusts it --
the corpse can rot, be purged or carried off in the two minutes -- and the
refusals (`resurrect_refusal`: a fight, jail, a no-recall room left, a
death trap, `travel_spell_refuses`, privacy) leave the offer standing. The
corpse is always used up, as RAISE DEAD's is, so it cannot call its owner
back twice; it ends in the corpse registry as "resurrected by <caster>".
ACCEPT sits after DEVOTE in the command table, so `ac` stays ACHIEVEMENTS
and `de` DEPART. Adding it took `MAX_SKILL` to 233: the table was full.

**ACCEPT is a transfer that is on the disk or not done** (review,
2026-10-26: it ended the corpse first and ignored the save). In order:
`corpse_registry_hold` writes the corpse's record and stops the registry
rewriting it; a pending `resurrect:<corpse id>` receipt; every object
(coin piles too) moves to the owner; the mark `restore:<op>` goes in the
file's `Fixes`; the save. `DURABLE_FAILED`: everything goes back into the
corpse in reverse, the mark is forgotten (`player_fix_forget`), the hold
lifted, the receipt abandoned and the offer still stands.
`DURABLE_UNCERTAIN` (review, 2026-10-27: it was undone like a failure,
though the file may already be the new one) leaves the transfer pending
(`corpse_registry_pending`): the next save of the owner that lands
settles it (`corpse_registry_owner_saved`, from `save_char_obj`), and so
does boot or the owner's next login, from the mark in the file. On the
disk: the held record goes into history as `resurrected` -- and if that
move fails the record stays whole and held, never a "gone" copy -- the
receipt commits, and only then does coin reach the purse and the
character the Temple. A crash between the save and the commit is settled
at boot: a pending receipt whose owner's file holds the mark
(`player_file_fix_has`) sends the record to history instead of laying
it; without the mark the corpse is laid whole and the receipt abandoned;
an unreadable file keeps the record and lays nothing.
`tests/test_resurrection_transfer.py`. **RAISE DEAD makes the same
transfer** (review, 2026-11-04: it moved the things, extracted the corpse
and ignored the save, so a failed save and a crash lost the kit it gave
back): both go through `corpse_give_to_owner` in `resurrect.c` --
`CORPSE_GIVE_REFUSED` before anything begins (an unsettled death, a held
corpse, a full Fixes list, a refused receipt), `DURABLE_FAILED` with
everything put back, `DURABLE_UNCERTAIN` left pending -- under the same
`resurrect:<id>` receipt, so boot and login settle either spell. RAISE
DEAD keeps its own rules: no consent, only what the owner can carry (the
rest falls to the floor once the transfer is on the disk; the held record,
whole, goes to history), and the owner is pulled to the caster only after.
It finds the owner by `resurrect_find_owner` (playing, never a copy loaded
from a file), refuses an owner hidden by WIZINVIS or protected by rank,
and asks `travel_spell_refuses` and `can_enter_private_room` of the
caster's room (`tests/test_raise_dead_transfer.py`).

**A death is the same kind of transfer** (review, 2026-10-27: the save
after a death was commented out, so a crash laid the corpse at boot and
logged the player in with the same things). `corpse_registry_died` opens
a `death:<corpse id>` receipt, writes the corpse's record, puts the mark
in the file and holds the track pending; `corpse_registry_death_settle`,
from `raw_kill_internal`, saves the player. A save that lands commits; a
save that does not leaves it pending -- nobody may take from the corpse
meanwhile (`corpse_registry_settling`, asked by GET: "still being laid
to rest"), and the owner's next save that lands settles it. Boot settles
a crash from the file: the mark there means the corpse is theirs and is
laid; no mark means the file still holds everything, so the record goes
to history as `undone` and nothing is laid; an unreadable file keeps the
record and lays nothing. **The mark must fit**: `player_fix_can_record`
is asked before anything moves, the list is read and built whole
(`read_whole_line`, no fixed buffer), spent `restore:` marks whose
receipt committed are dropped as it is rebuilt, and past
`PLAYER_FIXES_MAX` the operation is refused, never cut short
(`tests/test_death_transfer.py`).

**A death that cannot be recorded stays unsettled** (review, 2026-10-30:
a refused receipt or a full Fixes list left the corpse unpending, so
`corpse_registry_death_settle` saved nothing and a crash laid the corpse
beside a file holding the same things). The track is `PEND_UNRECORDED`
and its record says `State unrecorded`: nobody may take from the corpse,
and `corpse_registry_may_save` refuses every save of the owner, so their
file goes on holding everything -- that is what makes undoing the corpse
safe. `pend_retry` tries the receipt and mark again every ten seconds
while the owner is in the game, then saves them and the death settles as
any other. Before that: their leaving the game (the quit's save is
refused), a fresh login (`corpse_registry_login`, before anything at
login saves; a reconnect keeps the body that died) and a boot without a
committed receipt all undo the corpse to history as `undone`. Its cost is
that nothing the player does between the death and the recording is
saved. `death-recorded-crash` dies between recording and the save
(`tests/test_death_unrecorded.py`). **And nothing changes hands
meanwhile** (review, 2026-11-02: WITHDRAW one gold, GIVE it away, quit
and log in -- the taker kept it and the bank had it all back).
`corpse_registry_refuses_trade(ch, other)` -- true while
`corpse_registry_holds_still` (the owner's saves are refused) for either
party -- is asked first by GIVE (both ways), DROP, PUT into and GET from
anything not carried, DONATE, BUY, SELL, DEPOSIT, WITHDRAW, STASH,
SPLIT, STEAL and SACRIFICE, before anything moves. A new command that
moves coin or things between a character and anybody or anything else
asks it too. Saves stay refused: allowing them would defeat the
corpse's recovery (`tests/test_death_unrecorded_trade.py`). **Ask about
every party, not only the one typing** (review, 2026-11-03): STASH TAKE
asks about the owner it takes from (`corpse_registry_holds_still(owner)`,
an offline copy included) and SPLIT about every member it would pay --
the autosplit that picking up coin does goes through SPLIT -- and the
whole operation is refused. Looking moves nothing: STASH and STASH OF
stay open to a frozen character, and the actor's guard in `do_stash`
sits below them (`tests/test_stash_shared_transfer.py`,
`tests/test_split_frozen.py`).

## Who May Loot A Player's Corpse

`loot_refusal(ch, obj)` in `act_obj.c` is the one rule (owner, 2026-11-12:
a quit player's corpse was anybody's, and after a restart every corpse in
the world was, for the week a corpse lasts); `can_loot` is it as a bool.
The owner and staff (`is_staff`: an immortal by level, never a mortal's
trust and never a mobile's level)
always may; **no mobile ever may** -- a charmed follower ORDERed, a
janitor, a scavenger -- not even from a WANTED player's ownerless corpse;
while the owner is **in the game** (a playing descriptor whose `CH(d)` is
them -- not quit, not link-dead) their group may, and anybody when NOLOOT
gave leave (`PLR_CANLOOT`); while they are **not**, nobody else, whatever
NOLOOT said. **Killers are lootable, PKILL alone is not** (owner,
2026-11-12): a WANTED player's corpse has no owner (`make_corpse`, before
the death clears WANTED) and is anybody's -- a player's -- online or not;
a player who only had PKILL on and was attacked is protected like anyone
(`pk_state` is not leave). It returns why, for `act()`
with `$p` the corpse, and every way of taking from a corpse asks it of
the corpse at any depth (`loot_corpse_of`): GET of the corpse or out of
it, GET ALL, AUTOGOLD, SACRIFICE/JUNK of an empty one, TELEKINESIS, and
the mobiles' pick-ups (`spec_janitor`, the scavenger in `update.c`). A new
way of taking from or moving a player's corpse asks it too. **A death
still clears `PLR_CANLOOT`** (stock ROM, kept): leave is given per death
and the protection is what comes back, never what goes -- the review
that called this "death clears NOLOOT protection" had the flag backwards.
`tests/test_corpse_looting.py`.

## The Holiday Calendar

`src/holiday.c` (owner, 2026-11-02: World of Warcraft's schedule; minor
holidays simple -- clovers with a purpose, a Valentine's theme). One
table, `holidays[]`, holds every holiday: its key, name, dates, login and
TIME line, shopkeepers' word, treat and its chance, vendor and wares, and
decoration. Rules the code depends on:

- **One calendar.** `holiday_current()` decides what is on; season.c's
  `get_current_season()` asks `holiday_key()` and swaps areas for
  `halloween` and `xmas` only. A date is never compared anywhere else.
  The table is checked in order and the first match wins, so St.
  Patrick's Day (Mar 14-17) beats a Noblegarden that reaches back into
  it. Noblegarden is Easter week (`easter_date`, the Gregorian computus),
  Pilgrim's Bounty Thanksgiving week (`thanksgiving_day`, the fourth
  Thursday of November); the rest are fixed, Winter Veil across the new
  year. `HOLIDAYS <year>` prints any year's dates and `HOLIDAYS ON
  <yyyy-mm-dd>` any day's holiday from the same code. The calendar reads
  the host's local clock (`localtime`, the TZ the game runs under).
- **The arithmetic is `src/holiday_rules.c`** (review, 2026-11-02): day
  numbers, strict date parsing (`holiday_parse_date`: a real YYYY-MM-DD
  from 1900 to 9999, nothing else), Easter, Thanksgiving and the
  firework cooldown table. It includes no `merc.h`, so
  `tests/test_holiday_rules.c` checks every day from 1900 to 9999 and the
  cooldown at its boundaries; put new pure calendar rules there.
- **Test switches**: `TOC_SEASON` takes any holiday's key (`love`,
  `stpatrick`, `noblegarden`, ...) or `none`, which `tests/live_mud.py`
  sets by default; `TOC_DATE=YYYY-MM-DD` sets the date the calendar reads,
  and `TOC_DATE_FILE` names a file holding one, read at every look at the
  date, so a test walks one running world from holiday to holiday
  (`tests/test_holiday_lifecycle.py`). A test date that is not a real
  date is logged once and the clock used; staff HOLIDAYS says where the
  date came from. `TOC_HOLIDAY_DROPS=always` makes every NPC kill drop
  the treat. TIME's
  holiday line is the last line of `TIME_BARRIER_RE`, so a synced reply
  never carries it.
- **The fair is put up by the tick** (`holiday_tick`, from
  `tick_event_boss`): the decoration in the Oak Tree Square (2401) and
  the vendor for the whole holiday, both taken down when it ends, eggs
  too. Staff `HOLIDAYS REFRESH` runs it at once, and repeated refreshes
  never double it. **The vendor and the event boss are cleared at
  extraction** (`holiday_forget`, `event_boss_forget`, from
  `extract_char` beside `black_market_forget`), never found again by
  scanning the character list for their address: the allocator may hand
  a freed CHAR_DATA's address to the next mobile created, so PURGE ROSALIND then LOAD MOB
  made the loaded mobile "the vendor" (review, 2026-11-02). A boss slain
  is announced by `record_event_boss_defeat`; any other way out (PURGE,
  SUMMONEVENT, the timer) is logged "left the world without being slain"
  and announced as nothing. The boss is the actor of its own arrival and
  departure lines -- `act()` with no actor sends nothing. The two
  seasons' vendors (Hexley, Tinsel) are rows like the rest and no longer
  spawn at random. A decoration is found by vnum, never kept as a
  pointer.
- **Eggs**: the hunt keeps `EGG_CEILING` eggs lying in the square's own
  area (`eggs_lying(square->area)`; eggs dropped elsewhere do not starve
  it), and when Noblegarden ends `eggs_clear()` takes every egg lying on
  the ground anywhere, extracting as it walks the object list (tombstones
  make that safe); carried and contained eggs are their holders'.
- **Treats with a purpose**, each one hook: `holiday_corpse_drop`
  (make_corpse; red envelopes and eggs are filled as made, coin counted
  in kills at the carrier's level), `holiday_kill` (raw_kill, before the
  corpse: a clover's pot of gold goes into the victim's purse so the
  corpse lays it out), `holiday_eaten` (do_eat, after the object is gone:
  clover luck, candy heart, trick-or-treat), `holiday_given` (do_give: a
  rose to another player blesses both and is spent), `holiday_dropped`
  (single DROP: a firework; each area hears one at most every
  `FIREWORK_AREA_GAP` seconds, on its own clock in `firework_heard[]`,
  so rockets are no way to shout -- a single "last area" let A, B, A
  broadcast three times; review, 2026-11-02). **Luck is one timed
  affect, `luck`** (owner, 2026-11-20: "luck as a spell/flag that affects
  all things where luck is involved"): a skill-table row at level 72
  (`gsn_luck`, nobody learns or casts it) whose `modifier` is the points
  held, 1 to `LUCK_MAX` (3), with a spell's duration in ticks, saved as
  `AffD 'luck'`, listed by AFFECTS ("Spell: 'luck' -- N points ... for H
  more hours", at any level), worn off with "Your luck runs out." and
  lost at death like any spell. The four-leaf clover (29822, eaten; not
  Valhalla's lucky clovers 9943/9944, which are light-slot gear) adds a
  point and at least `CLOVER_LUCK_HOURS` (30) through `luck_grant(ch,
  points, hours, add)` -- adding never shortens a longer time (review,
  2026-11-20) -- while the creator's FATE <player> LUCK <hours> [points]
  sets both exactly, online or offline, and LUCK OFF is `luck_remove`. **While it lasts
  it bends the dice** (owner, 2026-11-17): `clover_luck(ch)` (the
  affect's points, a charmed pet's master's) is read by an extra map roll
  per point in a kill's corpse (`map_corpse_drop_lucky`), a pot of gold
  from any kill (`holiday_kill`, `LUCK_POT_STEP` 10% a point; a charmed
  pet's kill rolls its master's and credits them), the
  goblin's and dragon's rarity, the rush and emergency contracts, Herbie,
  a backstab's fatality and the Farslay rite (the victim's luck pushing
  back), the recall misfire (`recall_misfire_odds`), a disaster's blow
  (`disaster_saves`) and **a second chance at a loss**
  (`luck_second_chance`, `LUCK_RETRY_STEP` 10% a point): the losing play
  is played once more and wins or loses on its own -- AQUEST GAMBLE (a
  second 50/50 toss, `quest_gamble_toss`; the offer shows 57.5% at three
  points), the casino's slots, dice, roulette and poker, and Hyrule's coin
  game (owner, 2026-11-20: profit is fine for a rare effect). Nothing
  spends it. `TOC_LUCK_ROLLS=always` (tests only, `luck_roll`) makes every
  luck roll land while any is held, and `TOC_GAMBLE_TOSSES` (W/L in order)
  fixes the questmaster's coin (`tests/test_luck_review.py`). A new luck roll reads `clover_luck` (or
  `luck_roll`) and gets a step in merc.h (`tests/test_creator_luck.py`,
  `tests/test_holidays.py`).
  `holiday_snack` lets a clover, a candy heart and trick-or-treat candy
  past "too full" -- every new character starts full.
- **Holiday objects are unlevelled** (level 0), so
  `tools/reprice_by_level.py` leaves their prices alone and they price no
  shelf; nothing sold is free, since a shop sells at least for a copper.
- `tests/test_holidays.py` plays the calendar by date (Noblegarden in
  2027, Easter and Thanksgiving across two years), Love's rose, St.
  Patrick's clover and pot of gold, the Lunar envelope, Midsummer's
  firework, trick-or-treat candy and an empty square out of season;
  `tests/test_holiday_lifecycle.py` the review's findings (a recycled
  vendor or boss, removal against defeat, the boss's room lines, the egg
  budget and cleanup at 1, 96, 97 and 120, transitions in one process)
  and a HOLIDAYS ON matrix of every holiday's boundaries.
- **Staff HOLIDAYS** also says which seasonal areas boot loaded
  (`season_loaded_name()`; SUMMONEVENT STATUS too): they swap only at a
  reboot, so they can disagree with the holiday on the calendar -- until
  the automatic restart below.
- **The game restarts itself for Hallows End and Winter Veil** (owner,
  2026-11-12: "in the middle of the night the game will automatically
  reboot itself to the new holiday. maybe 3-4am EST"). `season_restart_update`
  (season.c, once a second from update_handler's memory pulse) holds
  `season_loaded` to `get_current_season()`; when they differ, it is 3:00
  to 3:59 in New York and the game has been up `SEASON_RESTART_MIN_UPTIME`
  (an hour), it announces (`announce_to_world`) five minutes and one
  minute ahead, saves every player and ends as REBOOT does --
  `game_reboot_unattended()` then `game_reboot_close()` in act_wiz.c,
  which `do_reboot` shares: no `shutdown.txt`, so `toc-game.service`
  (`Restart=always`), `startup.sh` and the container start it again. It
  is called off if the two agree again before it goes. **New York time is
  `holiday_new_york_time()` in holiday_rules.c**, from UTC by the US rule
  (second Sunday of March 07:00 UTC to first Sunday of November 06:00
  UTC), never `localtime`: the live host runs in UTC. The hour of uptime
  is the only loop guard: a boot that still disagrees is not an hour old
  before the window closes; nothing is written to disk. Staff HOLIDAYS
  RESTART [NOW|CANCEL]: CANCEL (trust `MAX_LEVEL`) skips that night's
  window, NOW (`LEVEL_CREATOR`, REBOOT's rank) starts the warning at any
  hour. Tests only: `TOC_SEASON_REBOOT_ANYHOUR`,
  `TOC_SEASON_REBOOT_WARN_SECS`, `TOC_SEASON_REBOOT_MIN_UPTIME`
  (`tests/test_season_restart.py`; the clock, every minute of 2007-2100
  and against zoneinfo, `tests/test_holiday_rules.c`/`.py`). Every other
  holiday follows the calendar on the tick and restarts nothing. A live
  test that walks the date with `TOC_SEASON` unset across Oct 18, Nov 2,
  Dec 16 or Jan 7 is safe: its world is never an hour old.

## The Seasonal Areas Are Generated

`src/season.c` swaps three areas for a holiday copy **at boot**: `dresden`,
`limbo` and `midennir` load as `<base>_halloween.are` from Oct 18 to Nov 1
(Hallows End) and as `<base>_xmas.are` from Dec 16 to Jan 6 (Winter Veil),
and restarts itself at 3am New York when the copies loaded disagree with
the calendar (The Holiday Calendar, above). The copies are built by `python3 scripts/build_seasonal_areas.py` (`make
seasonal-areas`) from the base file as it is now plus an overlay in
`data/seasonal/<base>_<tag>.json`: the `#AREA` line, the flavour text of
the rooms and mobiles a season decorates (name and description only), the
records that exist only in season (the Halloween vendor 2442 and treat
2403) and the resets that place them. Every object, exit, stat line,
price and ordinary reset comes from the base, so the in-season world can
no longer fall behind it. `scripts/validate.sh` runs `--check`, and
`tests/test_seasonal_areas.py` holds each copy to a superset of its base.

They were hand-kept snapshots of an older world until 2026-10-19, and
nobody noticed what they lacked because they only load in season: the
Halloween dresden had no room 4216, where every killed player is moved,
so a boot during Hallows End would have crashed the game on the first
death; limbo had no Oracle (97), no Hermie (98), no sanctum (8) and no
Rest Area (9); the Quest Master (7551) was gone from dresden and sat in
limbo instead, which is a fatal duplicate once dresden has him; and
every object still carried its pre-copper gold price. The live server
had booted on Oct 17, so it was running the base files through the
first days of the season, and the next deploy would have found all of
it. Rules this leaves:

- **Edit the base, not the copy, then rebuild.** A hand edit to a
  `_halloween` or `_xmas` file is overwritten by the next build. Flavour
  text goes in the overlay JSON; a seasonal record goes in its
  `records`, and may not use a vnum any base area has.
- **The in-season totals differ from the baseline.** Hallows End adds
  one mobile and one object (`mobs=2495 objects=3722`); Winter Veil adds
  none. `../merc --check-area` loads by today's date, so a count that
  moved on the 18th is the calendar, not a lost record. To validate the
  other season, copy `area/` somewhere and list the variant files in
  that copy's `area.lst` directly: `get_seasonal_area` only maps the
  base names.
- **`TOC_SEASON` overrides the calendar** (`get_current_season` in
  `season.c`): `none` boots the ordinary world, `halloween` or `xmas` a
  season out of its dates. `tests/live_mud.py` sets `none` by default,
  so a module run in late October or December is not asserting on
  decorated room names; `tests/test_seasonal_areas.py` passes a season
  through `extra_env` to boot each holiday world and check it whole --
  the square wears its pumpkins, Hermie, the Oracle and the Quest
  Master exist, and a slain mortal lands in the death room.
- **A room's LOOK details go in the overlay's `extras`.** `{"ROOMS":
  {"<vnum>": [{"keywords": ..., "lines": [...]}]}}`; the generator adds
  them as `E` records before the room's closing `S` (`with_extras`), and
  the seasonal test strips them with `without_extras` before holding the
  room's exits and flags to the base. Players look at what a description
  names (`look pump`, `look coffins` in the October 2026 logs), so a
  decorated room's nouns should each have one.
- **A seasonal copy is the area it stands in for** (review, 2026-11-13).
  The copy loads under its own file name, so anything that keeps an
  area's identity across boots asks `season_base_area()` (season.c):
  `achievement_area_id` (visits, maps learned, explored areas) and the
  map's always-known areas and GRANTMAP words. In season, Dresden and
  Limbo had stopped being always known on the map, and a map learned out
  of season was not honoured in it (`tests/test_maps_seasonal.py`).
  Visits, quest areas, maps and explored areas recorded during Hallows
  End 2026 under the copies' ids are moved to the base area by the login
  fix `20261114-season-area-ids` (`achievement_season_ids_migrate`).
- **The Python tools do not know the seasons.** `area_lint.py`,
  `scripts/check_exits.py` and the shop price test read `area.lst`, so they
  check the base files only; the generator is what keeps the copies
  honest.

## The Installers

`install.sh`/`install.ps1` and `toc.sh`/`toc.ps1` install and run a copy for
anyone (rebuilt 2026-10-21; the guide is `wiki/install-guide.md`). They are
not how the live host is deployed -- that is `toc-deploy` -- but they follow
its model, and the rules below are what keep an installed copy's characters
safe:

- **The game never writes into the checkout.** Everything it writes is in
  `state/` (`TOC_STATE`): `area`, `player`, `gods`, `heroes`, `corpse`,
  `log`, `backups`. Before this, Docker bind-mounted the checkout's
  `player/`, `gods/` and `heroes/`, which git tracks, so the first save made
  `toc.sh update` refuse for good; and it kept the live world inside the
  container, so every rebuild lost the notes, reports, max-load counts and
  bans. A new path the game writes must land under `state/`.
- **The live world is code plus state, synced like production.**
  `scripts/toc_sync_area.sh` brings `state/area` up to date from the code's
  `area/` with `toc-deploy`'s rules (runtime `.txt` files kept, `custom.are`
  and `built/` only filled in, a shutdown marker never carried over).
  `tests/test_install_layout.py` holds its exclude list and `runtime_txt`
  to `toc-deploy`'s: change one, change both. It compares checksums, because
  rsync's size-and-mtime check skipped a same-size edit made within the
  second.
- **The entrypoint (`scripts/docker-entrypoint.sh`) and the native runner
  (`scripts/toc_run_game.sh`) forward SIGTERM to merc** and wait for it, so
  a stop saves every player. The shell is PID 1 in the container and ignored
  the signal before; Docker then killed the game unsaved. `merc`'s output
  goes to `log/game.log`: it writes `log/toc.log` itself and copies each line
  to stderr, so redirecting it into `toc.log` doubled every line.
- **`TOC_BIND_ADDRESS`** (`init_socket` in `comm.c`) keeps the game on one
  IPv4 address; native installs set it from `MUD_BIND` so local-only means
  local-only without Docker. Unset, the game listens everywhere, as it
  always did -- production does not set it. A value that is not an address
  exits rather than widening.
- **The image is Ubuntu 24.04, like production**, loads the world at build
  time (`--check-area`), and ships no runtime state: `.dockerignore` excludes
  `state/` and the runtime files under `area/`.
  `.github/workflows/docker-image.yml` publishes amd64 and arm64 to
  `ghcr.io/jeremydbean/toc2026` only after Validate passes on `main`. The
  package starts private; the owner makes it public once. Launchers pull it
  and build locally when the pull fails or `TOC_BUILD=local`.
- **An installation from before `state/` is moved on its first start**
  (`toc_prepare_state`): an old container -- one whose `/app/area` is not a
  bind mount -- is stopped first so its players save, the checkout's data
  directories are copied, the container's world is copied out and the
  container removed. `update` then puts git's copies of the checkout's
  `player/`, `gods/`, `heroes/` and `log/` back so it can fast-forward, one
  tracked directory at a time. Nothing is deleted.
- **A restore stops the game and confirms it is gone before it moves
  anything, and keeps this installation's `.env`** (review, 2026-10-22).
  `stop_game` returns the stop's own status -- `set -e` does not reach
  inside a function called as a condition, so it returned its closing
  echo's 0 -- and `game_running` checks nothing is left (a partial stop);
  either aborts with the data and `.env` untouched and no game started.
  The data goes to this `.env`'s `TOC_STATE`; the archived `.env` named
  another machine's paths, so it is kept as `.env.from-backup` and never
  installed. A native restore rebuilds (`start_game 1`): the archive
  carries a `merc` built where the backup was taken.
  `tests/test_restore_backup.py` runs the real Bash function and the real
  `toc.ps1` against a stand-in `docker`.
- **A new world starts empty**; `--import-players` (`-ImportPlayers`) copies
  the repository's characters in. `toc.sh promote <name>` makes the owner's
  character the implementor from its file (logged out, a copy kept in
  `state/backups/`).
- **`update` finishes in the newly pulled launcher** (`exec toc.sh
  _finish-update`), so a fix to the launcher applies to the update that
  brings it. The bash and PowerShell launchers mirror each other; change
  both. `toc.ps1` writes player files in Latin-1 with LF, and PowerShell 5.1
  has no `[Text.Encoding]::Latin1` -- use `GetEncoding(28591)`.

## The Sanitizer Job Plays

The `sanitize` CI job used to boot the world and idle for 45 seconds, which
runs almost none of the game -- nobody connects. It now also plays a set of
live test modules against the ASan/UBSan binary (`TOC_SERVER_BINARY`,
honoured by `tests/live_mud.py`), two at a time because the sanitizer
build is slow enough that four at once miss the tests' reply windows. To
reproduce locally: build with `-DENABLE_SANITIZERS=ON`, copy `bin/rom`
somewhere, and run `TOC_SERVER_BINARY=<it> JOBS=2 scripts/test-parallel.sh
<modules>` with `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1`. Add a module
there when it exercises code nothing else in the list does.

## Fuzzing The Readers

Owner, 2026-11-12: every serious bug of late was in a file reader, so the
readers are fuzzed. `tests/fuzz/README.md` is the guide (the harness moved
from a root `fuzz/` into `tests/fuzz/` on 2026-11-12). Three libFuzzer
targets with ASan and UBSan, built by `tests/fuzz/build.sh` (clang and, on
Ubuntu, `libclang-rt-18-dev`) into the root's `build-fuzz/`, run by
`tests/fuzz/run.sh <target> <seconds>`. Nothing in it is a test module
(`discover` and the runner take `tests/test_*.py` only), and
`scripts/ci/classify.py` treats `tests/fuzz/**` as the harness: a change
anywhere in it runs the full suite:

- `fuzz_numparse` -- `numparse.c` against an independent 128-bit reference.
- `fuzz_player` -- a player file through `offline_player_load`, in a booted
  copy of the world: any `exit()` while reading is a crash (a player file
  refuses that character, never the game), no player may be left in the
  character list after `extract_char`, a file it accepts must survive the
  game's own save and load again, and LeakSanitizer checks (at the run's
  end at least: libFuzzer stops checking per input once global state grows).
- `fuzz_area` -- one extra area file at boot, every section loader plus
  `fix_exits`/`fix_reset_room_limits`, on an empty world: a malformed file
  must stop the boot through `exit()` (which the harness catches with
  `-Wl,--wrap=exit`), never crash, read out of bounds or hang.

The fuzz build compiles the game again with `-DTOC_FUZZ`, which adds only
`fuzz_world_mark`/`fuzz_world_rewind` to `db.c` (the Make and CMake
builds never define it). **A loader that writes a new global must have it
saved and put back there**, or the area target's inputs start meeting
each other's records. Seeds are synthetic only (`tests/fuzz/make_seeds.py` makes
the player ones in a throwaway world; never a real character's file);
`tests/fuzz/make_dict.py` takes the player dictionary from `save.c`'s keys.
Every input that ever found something is in `tests/fuzz/regressions/`, and
`tests/test_fuzz_smoke.py` builds the targets, replays them all and fuzzes
each target for a fixed count of inputs from a fixed seed (so CI cannot
fail on luck; the search proper is `run.sh`'s) -- CI installs clang on the
shard that runs it. A new finding's input goes in `tests/fuzz/regressions/`.
`tests/test_fuzz_findings.py` holds each finding to the real game.

What the first runs found (2026-11-12; about an hour of the player
target and 45 minutes of the area target, some 19 million inputs between
them, the last ten minutes of each clean; the README's table has them
all), each fixed:

- **An unknown key in a player file crashed the game** at that player's
  login: `bug()` formats an `int`, and `fread_char` passed the word's
  pointer cut to one, printed with `%s`. A rollback to an older build meets
  exactly that. Format a string into a buffer before `bug()`; never pass a
  pointer as its parameter -- and **`bug()` takes its text as a format**:
  a buffer holding anything a file or a player wrote has its `%`s taken
  out first, or a key `%n` writes through a null pointer (the second
  finding, once the first was fixed).
- **A refused player file with a pet and no `Room` crashed the game** in
  `free_char`'s `nuke_pets`: `stop_follower` asked `can_see` of a master
  with no room. Rooms are checked first now.
- **A player file whose `Act` carries bit A (`ACT_IS_NPC`) crashed the
  game at that login**: the player read as a mobile with no prototype.
  `fread_char` clears the bit and `fread_pet` sets it (a pet without it
  read as a player with no `pcdata`).
- **Quitting could duplicate a wielded weapon** (found as a crash freeing
  a refused, roomless copy): `extract_char` takes a player's things off
  one by one, and taking off a strength item let `affect_modify`'s
  low-strength check drop the wielded weapon into the room -- a copy the
  saved file still held, left on the floor whenever another object was
  carried between the two. `extract_obj_player` now holds that drop off
  (`unequip_leaving` in `handler.c`), and a roomless character never drops.
- **A player could lock themselves out with ALIAS** (the roundtrip
  oracle): `ALIAS "'ZQ" LOOK` saved `Alias 'zq look~`, which
  `fread_word` reads as an opening quote, so the rest of the file was
  read out of step and the next login refused the character. ALIAS
  refuses a name starting with a quote, the writer skips one (and an
  empty name), and the reader drops a nameless alias. Anything written
  as a bare word ahead of a string must be a word `fread_word` reads back.
- **A class, race or guild outside the tables** (`Cla 14`, a race no
  player may be, `Gui 9`) was read past the end of `class_table` and
  `pc_race_table` from the first stat asked for, and a `NumRemorts` of
  millions overflowed `reset_char`'s arithmetic, as an old file's gold
  `Cost` did multiplied into copper. `load_char_obj` refuses
  the character, file untouched, and gives the discarded copy values the
  tables hold so `free_char` can take off its worn things safely. A new
  field that indexes a table or scales arithmetic is checked there too.
  A second `#PLAYER` record is refused, as a second pet is.
- **An offline load of a file with no `Room`** left the copy in the
  character list (`extract_char` refuses a roomless character), and the
  player's next login "reconnected" into it. `offline_player_load` places
  it where a login would.
- **An area file cut off mid-string hung the boot** -- `bug()`'s line
  count read past EOF for ever -- a spell slot no spell has `abort()`ed
  it, a door reset in a negative room crashed it (`get_room_index`
  answers NULL for a negative vnum even at boot), a room affect type
  outside `room_aff_type[]` was read out of bounds, and a `#SOCIALS`
  section past `MAX_SOCIALS` wrote past the table. Each stops the boot
  cleanly now.
- **Leaks on every load**: the name `load_char_obj` starts with, the first
  of any repeated string key (`KEYS` in `save.c` frees what it replaces --
  use it for a new string key), the race name, a pet's or character's
  affect cut short by a malformed number (linked at once now, as an
  object's was), and every `capitalize()` -- a fresh `str_dup` nobody
  freed, at every save, file path and display. It returns one of a ring of
  sixteen static buffers now: use the result at once or copy it.

## The Mudlet Starter Map Is Generated

`mudlet/toc-world-map.xml` is built from the rooms by
`python3 scripts/build_mudlet_package.py`, and `scripts/validate.sh` runs it
with `--check` **before the test suite**. Any change to a room's name,
exits, sector or existence -- a new room in `limbo.are`, a typo fixed in a
room title, a Hyrule regeneration -- leaves the map stale, and CI then
stops at that check: from 2026-10-02 to 10-03 every push failed there and
no test ran in CI at all, because the Oracle's sanctum room had been added
without regenerating it. Rebuild it in the same commit as the room change,
and run `python3 scripts/build_mudlet_package.py --check` before pushing.

**The layout is drawn for Mudlet's mapper, and three things kept it from
reading** (owner, 2026-11-12, from a Mudlet 5.1.1 screenshot: "the way the
layers look on the map in mudlet is disorienting ... it's the map
everywhere. dresden is a mess"; Mudlet's source read for each):

- **Mudlet 5 draws the level above and below** the one shown, in the same
  area -- the level below as filled grey squares, the level above outlined
  (`TMapPainter.cpp`, `mudlet::mDrawUpperLowerLevels`, default on; 4.x has
  neither the drawing nor the key). It is a Mudlet-wide setting, not a
  profile's, so **the package never changes it silently** (owner,
  2026-11-12; package 1.5.15, `tocMudlet.applyLevels`): it hides the floors
  once per profile with `setConfig("showUpperLowerLevels", false)` and a line
  saying what it was (`getConfig`; when that cannot be read it says so and
  never guesses), what it is now and how to change it, keeping the old value
  as `levelsOriginal` in `toc-settings.lua`. After `tocgui levels
  on|off|toggle` (`levelsChoice`) it never touches the setting again, at start
  or anywhere; `original` and `status` exist too, and a 1.5.13/14
  `showLevels` toggle is carried over as the choice. Never reintroduce an
  apply-at-every-start. The strip over the mapper (`tocMudlet.showFloor`)
  names the map area and floor, and `tocgui mapcheck` (`tocMudlet.mapCheck`,
  bounded: 5,000 area rooms, 80 rooms within four steps, five examples a
  kind) reports the floors setting, the atlas layout against the profile's,
  rooms sharing a square in the area and bent or stretched exits near the
  player, by `exit_drawn_straight`'s rule.
- **`tocgui atlas` never replaces the map on one word** (owner, 2026-11-12):
  alone it explains what is lost; `backup` saves the map with `saveMap` as
  `toc-map-backup-<stamp>.dat` in the profile's folder; `confirm` backs up
  and loads only if the save landed; `force` loads without one. Keep the
  `ATLAS_LAYOUT` notice pointing at `tocgui atlas`.
- **`layout_area` opens the level instead of bending an exit.** A room
  whose square is taken used to go to the nearest free one, which bent every
  exit around it and packed Dresden into a block where neighbouring squares
  were not neighbouring rooms. Now every room on that level past the square
  moves one step on in the exit's direction (a half-plane moved alike can
  never stack two rooms), so exits keep their direction and are only
  stretched; `_settle` then moves or swaps single rooms while that
  straightens exits; each connected part is laid out alone and `_pack`s
  them in rows, the busiest level of each at z 0. Mudlet draws a planar exit
  as a line to wherever its room sits in the area, on any level, and up and
  down as a mark in the room: `exit_drawn_straight` is that rule, and
  `tests/test_mudlet_map_layout.py` holds the share of exits it passes (95%
  world-wide, 91% in Dresden on 2026-11-12; 89% and 73% before) and that no
  two rooms of an area share a square -- `build_map_bytes` also refuses to
  write one. A change to the layout changes every player's map only when
  they type `tocgui atlas`; bump `tocMudlet.ATLAS_LAYOUT` with a layout
  change so a profile on the old one is told once a session.
- **Each Hyrule dungeon is a map area of its own**, `Hyrule: Level N
  (<title>)` (`hyrule_map_area_name` in `src/hyrule.c`), on its floor plan:
  column x, row -y, z 0, cellars z -1 under the room they open from
  (`hyrule_map_place`, reading the plan from the dungeon map's prototype).
  `Hyrule.MapRoom`'s `area` is that name, and `Room.Info` for a dungeon room
  carries `"map": {"area", "x", "y", "z"}`; its own `area` stays the game's.
  They used to be the overworld's area: a plan ten levels down per dungeon,
  and a room walked into one step from the gate's, under the overworld. The
  dungeons stay off the atlas itself (owner, 2026-10-04).
- **The package keeps the atlas's area and square** for a room already on
  the map; only a room it creates takes `Room.Info`'s area (placed beside
  the room walked from), and a room `Room.Info` places with `map` goes
  exactly there every time. Moving every room into the area Room.Info named
  would undo any area split the atlas makes. The fog (`toc-fog.lua`) keeps
  each room's area by name, so dungeon areas survive a fog round trip.

## Directions And Reachability

`tools/build_directions.py` walks the world from the Oak Tree Square (room
2401) and writes `webadmin/directions.json`. Both the dashboard's Directions
view and the client's Routes panel read it through the public
`/api/directions`. Regenerate with `python3 tools/build_directions.py` after
any change to exits, portals or `area.lst`, and commit the JSON with the
change that caused it.

What counts as a way through, because it is more than exits:

- `ITEM_PORTAL` (30) objects, entered.
- `ITEM_MANIPULATION` (31) objects -- climbed, jumped, crawled, pushed,
  pulled, turned, burned, bombed, played to or fed. `value[0]` is the verb,
  `value[1]` the room, and `value[4] == 9` means it acts on the room it sits
  in and leads nowhere. 95 of them are in play and they are the only way into
  Dylan's front gate, the Lonely Mountain and the Mid-World treehouse.
- Rooms flagged `ROOM_TELEPORT` or `ROOM_RIVER`, which carry you on a timer.
  The three numbers after the sector are destination, speed and visibility.

It also writes **`area/routelist.are`**, the `HELP WALKTO` topic
documenting the command (below) and naming every area with a route and
how far out it is. That file is
generated: edit the generator, not the help, and `area.lst` must keep
listing it or the topic quietly disappears.
`tests/test_directions_router.py` asserts the generator reproduces it
byte for byte.

The JSON also carries a `links` array: every one of those ways through
as a `{from, command, to}` edge. That is what the Mudlet mapper needs --
it builds its graph from directional exits alone, so without them the
Hyrule rooms sit on the map with nothing joining them to the world and a
click answers "cannot find a path using known exits". Teleport rooms are
deliberately not in it: they carry you on a timer with no command to
send, so there is nothing a client could walk.

Three rules keep the output honest, all learned the hard way:

- **Price the edges.** Routing is Dijkstra, not breadth-first. A door, a
  portal or a rope costs one; a room that carries you costs eight, because
  you wait on its timer and cannot steer. Unweighted, the Newbie Train --
  eleven stops at five ticks each -- beat walking, and 29 routes told players
  to stand still instead of walk.
- **A room that teleports you to the recall point is an ejector, not a
  passage.** Six exist. The House of Pancakes (1607, in `wyvern.are`) says the
  ceiling crushed you, prints a fake `<1hp 0m 0mv>` prompt and drops you on
  the Temple altar; six decoy objects in the Oak Tree Square lead to it. It is
  a joke, and because it lives in `wyvern.are` the published route to Wyvern's
  Tower was once the single command `crawl hole`. Ejectors are excluded from
  routing, though `load_world()` still reports them, because the parity test
  against the dashboard parser depends on that staying faithful.
- **A door is as a reset leaves it.** `load_world()` reads the `D`
  resets and the exits' keys, and `door_lock()` says how a door is held:
  locked with a key that exists ("key"), or wizlocked or keyless
  ("barred", which only PASS DOOR gets past -- `move_char` lets it through
  any closed door). Either costs `LOCKED_COST`, so any way round wins;
  where none exists the route says `unlock <door>` before `open`, or no
  `open` at all for a barred one, and carries `needs` (`key 13006`,
  `pass door`), which the client's Routes panel shows. Four routes said
  "open door;e" at the Crystalmir farmhouse door (13039 east, reset
  locked) until 2026-10-21 and stopped at "It's locked".

90 of the 91 areas holding rooms have a route. Dresden has none because it
contains the start room. The Quest Zone's rooms and Temple Despair, which
nothing linked to, were removed on 2026-11-11 (owner: "remove any old unused
data"); `quest1.are` keeps only the objects the quest master and the newbie
kit hand out.

**Trainers and guild halls are in the JSON too**, as a `trainers` list
beside `routes` (and a short `places` list: the square, the Temple and its
altar). Each entry has `name`, `role` (`guild hall`, `guild clerk`,
`guildmaster`, `practice` or `train`), `class`, `guild`, `room`, `vnum`,
`commands`, `steps`, `rooms_away` and `members_only` -- the Mudlet package
reads exactly those keys -- plus `who`, `learners`, `teaches`, `gains`,
`trains`, `place`, `keywords` and `mob` for the Oracle and WALKTO. The
sources are the game's own tables, read from the C: `guildmaster_table`
in `src/const.c` (who teaches what, to whom) and `gg_table` in
`src/special.c` (which guard stands where). The six halls are named from
HELP GUILDS in `GUILD_HALLS`. The router does not model guards, so a route
into a hall is the members' route and `members_only` says whose; hall
rooms are walked the way `guild_closed_rooms()` walks them, except that
the hall's own door may carry you in (the monks' Palm of the Creator is a
teleport room). Castles -- Valhalla, Forsaken and the rest -- are set by
staff, not joined, and their halls are ordinary area routes.

**`area/walkto.dat` is generated from the same payload**, one
tab-separated line per destination (`kind vnum name place keywords who`),
LF line endings (`.gitattributes`), and `tests/test_walkto.py` asserts the
generator reproduces it byte for byte. It is code, not runtime state:
`toc-deploy`'s `area/*.txt` exclusion does not touch it and the test
copies `area/` wholesale. Regenerate after anything that moves a trainer,
a guard, a guild hall or an area entrance.

## In-Game Building

The player-facing reference is `wiki/building-guide.md`. It was built in
phases, all shipped by 2026-10-08: ANEW/ALIST/ASTAT; MCREATE/OCREATE and
ASAVE; SET MOB/OBJ <vnum> in words with MSHOW/OSHOW; PLACE/RESETS/UNPLACE;
built areas in git; and BUILD, the guided builder. BUILD takes every typed
line while it runs (`build_wizard_input`, called from comm.c **before**
`split_typed_commands`, since a description may hold a semicolon) and
builds only by calling the commands themselves, so it can never make what
they would refuse; `build_set_mob`/`build_set_obj` return whether the
change took so it can ask again. SET ROOM's flags, sector, desc and
detail are `build_set_room` too; its old flag letters still work, read
with `word_keep_case` because `one_argument` lowercases and the letters
are capitals -- and only capitals or digits count as letters, or a
mistyped name would set bits. WALKTO finds a built area by name at run
time (`walkto_built_area`): the generated, committed `walkto.dat`,
`directions.json` and HELP WALKTO must never read `area/built/`, or each
state sync would leave them stale and fail CI. Rules the code depends on:

- **An area made with ANEW owns its vnum range**, declared in an
  `#AREADATA` header (`load_areadata`). Mobiles and objects carry no area
  pointer, so the range is how `save_area_full` in `db.c` knows what to
  write, and why MCREATE/OCREATE refuse a vnum outside one. RSAVE on such
  an area saves it whole; a legacy `#AREA` area still saves rooms only.
- **Built areas live in `area/built/`**, listed in `area/built/built.lst`
  (`BUILT_AREA_DIR`/`BUILT_AREA_LIST`), which boot loads after `area.lst`
  and skips a missing file in rather than exiting. Building never edits
  `area.lst`, which is code. `toc-state-sync` commits the directory (no
  `--delete`, no `*.bak`/`*.tmp`), `toc-deploy` excludes it and only fills
  in missing files with `--ignore-existing`, and `.gitignore`,
  `validate.yml`'s `paths-ignore` and `toc-auto-deploy`'s excludes all
  name it -- `tests/test_building_areas.py` checks each. The Python tools
  read both lists through `listed_area_files()` in `area_parser.py`, and
  key a built area as `built/<name>.are`.
- **The writer is the loader's exact inverse**, and
  `tests/test_building_mobs_objs.py` holds it to that: save, reboot, save,
  byte for byte. Change a loader and change its writer in the same commit.
  Object trailers are prepended on load, so they are written last to
  first; spell values are written as slots; a reset the loader would exit
  on is left out and counted. One difference is the game's own: boot makes
  a room with no exits NO_MOB (`fix_exits`).
- **BUILD's slash escape re-finds its descriptor.** `/quit`, `/delete`
  and `/switch` inside the wizard free the character and its descriptor
  or move the descriptor to a mobile, and the next question was written
  into released memory. `build_wizard_input` looks its descriptor up in
  `descriptor_list` after `interpret` and asks only if it still holds
  `ch`. Any command run on behalf of a character must assume the
  character may be gone when it returns.
- **The index lookups refuse a negative vnum.** `is_number` accepts a
  leading minus and `vnum % MAX_KEY_HASH` is negative for a negative vnum,
  so `MSHOW -5` read before `mob_index_hash`. `get_mob_index`,
  `get_obj_index` and `get_room_index` return NULL below zero, which also
  covers stock MLOAD and anything else that forgot to check.
- **A prototype string made after boot goes through `str_perm`, never
  `str_dup`.** `create_object` and `create_mobile` give an instance its
  prototype's strings by pointer, and extracting the instance frees them
  unless they sit in `string_space`. A `str_dup`ed prototype name was freed
  by the first OSTAT and read back as garbage. Editing a prototype string
  replaces the pointer with a new `str_perm` and never frees the old one.

## Loading Somebody Who Is Not Playing

**Use `offline_player_load()`, never `load_char_obj` on a raw name.**
Every command that changes a character who is not in the game -- the
stash's LINK/OF/TAKE, GRANTPSI, UNDENY -- goes through it: it takes only
2-12 letters (a typed `../area/area.lst` reached a file path and was
saved over), refuses anyone `player_in_game()` finds, and frees what a
missing file leaves. **`player_in_game(name, &logging_in)`, not
`get_char_world`, decides whether somebody is online**: `get_char_world`
asks `can_see`, so an unseen partner looked offline and was loaded a
second time -- an item duplication. A character at the password prompt
counts as in the game.

A loaded character's pet has no room until login places it
(`CON_READ_MOTD` does, as it did before November 2025). `save_char_obj`
keeps an unplaced pet, `nuke_pets` gives one a room before extracting
it, and `free_char` clears the stash and an unplaced pet of a copy that
never entered -- a wrong password, a reconnect.

**A damaged corpse or snapshot is that file's problem, never the game's**
(review, 2026-11-12: a six-megabyte string in a corpse file ran off the
end of the string space and the boot died). `fread_string` and
`fread_string_eol` stop at the end of `string_space` as a malformed value
-- they used to check for room only once, before the string -- and
`read_objects_aside` (corpses, PRESTORE GEAR and STASH) reads under
`fread_aside_trap`, which only `fread_malformed` answers: the object part
read is released, the rest discarded, and the caller gets -1 ("a value in
its objects could not be read"), so a corpse at boot is renamed
`.unreadable` and the boot goes on. The player trap is set aside while it
reads, so a jump never lands in a loader further up the stack, and
`fread_obj_refuse` keeps its trapless handling there
(`tests/test_corpse_boot_damaged.py`).

**A player file with a malformed number refuses that character, never
the game** (roadmap, 2026-11-09). `fread_number`/`fread_long`/
`fread_string_eol` went to `exit(1)`, so one damaged file stopped the game
at that player's name prompt, and every reconnect again. While
`load_char_obj` reads a player file it arms `fread_player_trap` (a
`jmp_buf`); `fread_malformed` in `db.c` jumps back there, the copy gets
`pcdata->load_failed`, and the name prompt, `login_reload_character` and
`offline_player_load` refuse it (`player_file_unreadable`) -- never taking
it for a new name, which would save over the file. `save_char_obj`
refuses such a copy. Area files still fail fast at boot. A pet record is
the character's from `create_mobile` on, so a file abandoned mid-pet
leaves it to `free_char`; and a pet whose mobile and stand-in
(`MOB_VNUM_FIDO`) are both missing is left out instead of reaching
`create_mobile(NULL)`, which exited. `tests/test_player_file_refusal.py`
(also under the sanitizers). **One Nest a record, and nothing nested in
itself** (review, 2026-11-10): a second Nest pointed two slots at the
unfinished object, which became its own container, and the carry-weight
walk up its `in_obj` chain hung the game at that player's name. A
repeated Nest refuses the character before any slot moves, and
`fread_obj_nest_cycles` refuses a container chain that reaches the object
(readers with no trap keep the first Nest and the object loose).

**Only proven absence is a new character, and only a whole file is the
character** (review, 2026-11-09). A failed `fopen` was taken for "no such
player": a mode-000 file let the name be created again and the save
replaced a level 20 with a level 1. `player_file_presence()` in `save.c`
answers `PLAYER_FILE_ABSENT` only for `stat`'s ENOENT on the file and its
`.gz`; anything else is `PRESENT` or `UNKNOWN`, and the name prompt,
`new_name_still_free` and RENAME treat both as taken. A file that is
there and does not open, a section marker the loader does not know, a
line that is not a record, a file that ends before `#END`, a read error
(`ferror`) and a failed `fclose` all refuse the character exactly as a
malformed value does -- they used to load what came before and let the
next save write the shorter character over the file. A `.gz` copy is
decompressed only where no plain file exists. An object part way through
its record when reading stops is released (`fread_obj_unfinished`):
`create_object` had registered it, and every refused attempt left one
more object owned by nobody in the world. An object affect is linked as
soon as it is allocated. Fault points `player-open-<Name>` and
`player-read-<Name>` (`TOC_FAULT`) fail the open or the read.
**The release trusts nothing the record wrote** (review, 2026-11-09): the
prototype whose count `create_object` raised is kept apart
(`fread_obj_unfinished_index`), because a second `Vnum` key rewrote
`obj->pIndexData` -- to NULL, and the release took the game down, or to
another prototype, whose count it then lowered. A record with two Vnums
and a known object's record with no `Nest` refuse the character
(`fread_obj_refuse`, which jumps to the trap with 2 and a reason): the
dropped object let the next save write the character without it, and
went back to the pool still in the object list. A vanished prototype is
the old, kept case -- dropped, its contents loose. Readers with no trap
(a snapshot read aside, a corpse) keep their old behaviour, now through
the same release. OSHOW ends with how many of the prototype the world
holds, so a drifting count can be seen.

**`load_char_obj` fills a found character's gaps, never a new one's.**
`apply_class_and_guild_skills()` runs at the end of the loader so a
character short of something their class, guild or race owes them gets
it at login -- but the loader also builds the empty character a new name
starts from, whose class is still 0 (mage). Until 2026-10-21 every
character made since 2026-09-19 therefore held mage basics and mage
default beside their own class's groups; Trentlin, a warrior, asked in
say whether casting refresh was a bug. It now runs only when the file
was found, and creation applies the chosen class's groups at
`CON_GET_ALIGNMENT`. `tests/test_new_character_groups.py`.

**Those already made are corrected at login** (owner, 2026-10-21: remove
the mage spells from anyone who should not have them and refund the
practices). `rescind_stray_mage_groups()` in `skills.c`, the first login
fix (below), takes `mage basics` and `mage default`
from any mortal who is not a mage -- a remort wipes every group, so the
bug is the only way one got there -- zeroes their members, then gives
back through `apply_class_and_guild_skills` and the groups still held
everything owed another way, at the percentage it had (the dagger every
class wields, a spell in a group they bought). Each spell that does not
come back refunds the sessions its percentage above 1% would cost at
the character's intelligence now, which errs the player's way since some
came from use. Staff are left alone. It logs and WIZINFOs what it took,
and does nothing once the groups are gone.

## The Hall Of Heroes' Rolls

`src/heroes.c` (owner, 2026-11-11). `heroes/<Name>` keeps one record per
character who has reached hero level or been reborn: the old first line
(`Lev N Trust N  Name title`), then `Since` (first became a hero; 0 for
records from before), `Remorts`, `Reborn` (last remort), `Class`, `Race`.
`hero_record_write(ch, reborn)` writes it from `advance_level` the moment a
character reaches hero level, from `do_remort`, and at every save; staff
(`is_staff`: immortals by level, and the creator; owner, 2026-11-12) are
on neither roll, and a record reads as staff by `hero_rank_is_staff` --
level 60 or more, or the creator's trust of 72 -- so a mortal given trust
is on the rolls. `hero_records_backfill`
fills older records once at boot from the player files, active or archived.
In the Hall of Heroes (4649), LOOK PLAQUE shows the newest heroes and the
whole roll; LOOK TABLET (stone, reborn, remorts) the reborn, most lives
first. Records are never removed: the plaque keeps heroes whose characters
are gone (`tests/test_hero_rolls.py`). A record whose first line
names staff rank is on neither roll; a mortal later promoted has the rank
written into their record at their next save, or at boot from their file,
and keeps it (hidden) for a demotion. Its numbers are read with the checked
parsers: a malformed one is 0, never atoi's guess.

## The Player Archive

Owner, 2026-11-11: archive old players for backup, and bring one back by
itself when its player returns. At a serving boot (never `--check-area`)
`player_archive_dormant()` in `save.c` moves every character whose file was
last saved (`LogO`, or `LastOut` if newer) more than `PLAYER_ARCHIVE_DAYS`
(730) ago from `player/` to `player/archive/` (`TOC_ARCHIVE_DAYS` for
tests). Nothing is deleted, and the state sync carries both folders. Rules:

- **An archived name is taken**: `player_file_presence` looks in the archive.
- **Anything that loads or rewrites a character brings it back first**:
  `player_unarchive()`, from `load_char_obj` (login, `offline_player_load`),
  PRESTORE and RESETPWD. A new command that rewrites an offline file calls it.
- **Views that only read it read it where it lies**:
  `player_file_read_path()` (FINGER, MIRROR, ACTIVITY, the benchmark board,
  stash links, `player_file_fix_has`). Snapshots in `player/versions/` stay put.
- Python tools and the dashboard list `player/` only, so archived
  characters are not in their lists. `tests/test_player_archive.py`.

## No Pointer Outlives Its Target

Since the pools went (2026-11-11), a pointer to a character, object or
descriptor that survives into a later pass reads freed memory. An audit
found five and each is fixed and pinned (`tests/test_stale_pointers.py`):
`extract_char` stops every hunt or TRACK aimed at the one leaving and
clears any switched descriptor's `original` that names it; the idle purge
skips a body whose player is switched (`body_is_switched_from`);
`do_stop_hunting` clears a pointer the hunter list does not hold (a
player's TRACK); a bottled mobile and its bottle are unlinked both ways,
and a bottle leaving with nowhere to open takes its mobile with it
(`captive_dispose`); corpse tracks match by pointer alone; the relic globals
are cleared when their object goes. A new field or global that points at a
character or object is cleared in `extract_char`/`extract_obj` or a
`*_forget` hook, or looked up by id.

**A bottle destroyed is not a bottle opened** (review, 2026-11-12). An
object saved with `Trap <vnum>` makes its creature again whenever the file
is read, so letting it out when the object left memory -- the name
prompt's copy freed (a hang-up, a wrong password, the reload after a right
one), an offline load, a quit -- put one more in the world each time,
without the password. `extract_obj` and `extract_obj_player` call
`captive_dispose`, which unlinks the captive and extracts it, never
placing it in a room. Only an act of play opening the bottle calls
`char_from_obj`: OPEN, the genie's lever (manipulation case 2) and a
bottle that shatters with age (`obj_update`, before `obj_from_obj`; never
one in a stash, whose timers do not run -- `obj_held_nowhere`). It
lets the creature out where the bottle lies or its holder, at any depth of
containers, really stands (`captive_carrier_placed`: in the room's
people, not a file copy's `in_room`), and disposes of it anywhere else. A
new way of letting one out calls `char_from_obj` before destroying the
bottle (`tests/test_bottled_captives.py`). The genie lever (manipulation
`value[4]` 2) lets out the captive of the bottle it names
(`find_obj->trapped`); it read its own and let nothing out.

**One pet a file and one captive a bottle** (review, 2026-11-12). A
second `#PET` or a second `Trap` in one object made another mobile and
overwrote `ch->pet` or `obj->trapped`, leaving the first registered and
pointing at a character or bottle that was then freed -- a use after free
in the memory sweep. Both refuse the character through the loader's trap
(`fread_obj_refuse`; "has two pet records", "has an object record with two
traps") before anything is made, so the file stays as it is; a reader
with no trap makes nothing for the second. A record malformed after a pet
or captive was made is refused and frees it (`free_char`'s `nuke_pets`,
`fread_obj_release_unfinished`) (`tests/test_duplicate_ownership.py`).

## Pools Are Not 16-Bit

Owner, 2026-11-11. Hit points, mana and endurance -- the live pools, the
permanent ones (`pcdata->perm_hit/mana/move`) and every affect's
`modifier` -- are `int`, held to `POOL_MAX` (a billion, in `merc.h`) so a
pool plus its bonuses never overflows. SET HP/MANA/END/MOVE/MAXMOVE,
TITANIC's boost and the black dragon's size stop there, not at
the 30,000 the old 16-bit fields forced. Never cast a pool or a modifier
through `(sh_int)` or `clamp_sh_int` again (`tests/test_pool_cap.py`).
**Nor through `(int16_t)`** (2026-11-13: a step and a ridden step stored
`(int16_t)(move - cost)`, so 100,100 endurance read about -29,000 after one
move, and a summoned guardian's hit points wrapped the same way): the
test sweeps every pool, live and permanent, for either cast and walks a
step at 40,000 endurance.
Characters already wrapped kept a negative pool that the tick climbed
back from for days (the creator still read -24,249 of 100,000 on
2026-11-16); the login fix `20261116-wrapped-pools` puts back the value
plus 65,536 when the maximum allows, else 0 (`tests/test_wrapped_pools.py`).
A negative mana or endurance is an `ANOMALY:` (kind 7, `playlog_tick`): every
cost is checked before it is taken, and the plague tick floors at 0.
**So is WIMPY** (review, 2026-11-12: with 100,000 hit points WIMPY 40000
said 40000 and stored -25536, which never flees). `ch->wimpy` is an
`int`; WIMPY (a fifth of the maximum by default, at most half), SET CHAR
WIMPY (0 to `POOL_MAX`), the remort cut and `Wimp` in the file carry it
whole, and a wrapped negative an old file holds reads as 0
(`tests/test_wide_wimpy.py`).
**So is every sum on a maximum** (review, 2026-11-12). Every bonus to
`max_hit`/`max_mana`/`max_move` -- `affect_modify`, `reset_char`, the
load's unwear, a level, TRAIN -- goes through `pool_max_adjust()` in
`handler.c`: the stored maximum, what an earlier clamp carried and the
change are summed in long long, the maximum held to `[POOL_FLOOR,
POOL_MAX]` (minus a billion to a billion: not 1, because a maximum below
zero is the wreck `reset_char` rebuilds), and the rest kept in
`ch->pool_carry[]`, so taking a bonus off gives back exactly what was
there. The carry is saved as `PoolCarry <hit> <mana> <move>` under **case
'P'** only when not zero: `reset_char`'s full rebuild takes the bonuses
off the saved maximum, and without it took them off the clamped one. A
maximum set outright from its base clears it (`pool_carry_clear`). **SET
HP/MANA/END set the base** (`pool_set_base`): `perm_*` and the maximum
with every standing bonus -- worn gear as `reset_char` counts it, spells
-- on top, as a reload would make it; SET under a TITANIC used to leave
the boost to come off a value it never went on, and the maximum at
-799,999,900. A mobile has no base and gets the value. SET MAXMOVE and
ADVANCE's lowering still set the maximum exactly (`tests/test_pool_sums.py`;
the fixture ring of vigour, object 32713, is +1,000 hit points).
**Arithmetic on a pool is wide too** (review, 2026-11-11: 100 * hit
overflowed at 21 million, so LOOK called a character at 30 million of 30
million dying, and divine protection's max * 3 / 4 wrapped negative at a
billion). Multiply a pool only through `pool_percent`, `pool_scale` and
`pool_at_most` in `combat_rules.c`, which work in long long and bring the
answer back into range (`tests/test_pool_arithmetic.py`, also under UBSan).
SET CHAR refuses a numeric field whose value does not parse
(`mset_field_is_numeric`) before the snapshot; it used to read as -1.
Player files need nothing: `HMVP` and the affect lines were always plain
numbers.

## Vnums Are Not 16-Bit

Owner, 2026-11-11. A room's, mobile's and object's vnum, and everything
that carries one -- an exit's destination and key, a reset's arguments, a
shop's keeper, an area's declared range, a teleport room's destination,
the class table's guild rooms and first weapon, a guildmaster's vnum, a
quest's target -- is `int`, held to `MAX_VNUM` (1,000,000, in `merc.h`).
The ceiling bounds the tables indexed by vnum (WALKTO's search slots, the
black market's placed and key tables, the free-block finder's map), which
are touched only where vnums are in use, and stays far from `INT_MAX`.
`WORLD_SIZE` (30,000) is gone: ANEW, DIG and GOTO take `MAX_VNUM`, and
the room saver walks to `top_vnum_room` -- it stopped at 30,000 and left
every room above it out of RSAVE's file. `top_vnum_room`, `top_vnum_mob`
and `top_vnum_obj` (db.c, kept wherever a prototype enters a hash) are
how far a walk over vnums or a random guess (`random_room_candidate`,
TELEPORT, the old `number_range( 0, 65535 )`) goes; ALIST and the
free-block finder walk the hashes instead. The area loaders read a
record's vnum with `fread_record_vnum`, which stops the boot on one
outside 1..`MAX_VNUM` (it used to wrap: #40000 hashed to a negative
bucket and the boot crashed), and `load_areadata` refuses a built area's
`VNUMs` range that leaves 1..`MAX_VNUM`, since the range bounds every walk
over its prototypes and a short used to cap it. Vnums typed by staff are
parsed whole (`parse_int`), never cut at five digits -- MSHOW, OSHOW, SET MOB/OBJ,
MCREATE, OCREATE, RSHOW and BUILD all had `strlen( arg ) > 5`. Area files
and player files always wrote vnums as plain decimal numbers, so nothing
on disk changed and no migration exists. Never store a vnum in `sh_int`
again (`tests/test_wide_vnums.py`, which also boots an area numbered from
40,000 to 900,000 and plays it).

**A number past its type is malformed, never wrapped** (review of
d19b0e92, 2026-11-12). `fread_number`, `fread_long` and `fread_flag`'s
digits accumulated with no check, so `#4295367296` overflowed (undefined
behaviour) and wrapped to 400000 -- inside every range check after it --
and `--check-area` passed. Each digit now goes through `digit_append`
(`numparse.c`, before the arithmetic) and `|` sums through
`int_add_checked`; an overflow is `fread_malformed`: the boot stops with
the file and line, a player file refuses that character. Every digit is
still consumed. `fread_flag`'s letters read as they always did. A field
written as a `long` must be read with `fread_long`, or the first value
past `INT_MAX` now refuses the file instead of wrapping (a note's stamp
went to `fread_long` for that reason). **The stash/gear/corpse scan
(`scan_number_value` in `save.c`) refuses exactly what the readers
refuse**: `read_objects_aside` has no trap, and a number the scan passed
and `fread_number` refused exited the game from PRESTORE STASH. A new
reader without the trap needs a scan that agrees with it.
`webadmin/area_reader.py` refuses the same numbers.
`tests/test_number_overflow.py` (record, exit, key, reset, shop, special
and `#AREADATA` numbers, cost, flags, player `Room`/`RecallRoom`/object
`Vnum`, the PRESTORE STASH scan) and `tests/test_vnum_boundaries.py`
(32767, 32768, 65535, 65536 and 1,000,000 loaded, walked, reset, saved by
the writer and a player, and reloaded), both in `SANITIZE_MODULES`. The
shipped world and player files held no such value on 2026-11-12.

## Fixing Characters At Their Next Login

**A bug that left characters wrong is corrected by a login fix, never by
editing player files** (owner, 2026-10-21: a standard method). The files
live on the host and the state sync only copies host to git, so an edit
in the repository is overwritten within a minute and never read.
`src/fixes.c` holds `player_fixes[]`: an id that is never changed or
reused, a line for the log, and a function. `player_fixes_login()`,
called from the nanny once the character is in their room, runs each
fix the character has not had, records its id in `pcdata->fixes_done`
(`Fixes <id> <id>...~`, **case 'F'**), logs and WIZINFOs the ones that
changed something, and saves once. A character made after a fix exists
is born correct: a new character has every id marked and nothing run.
An old file with no `Fixes` line runs every fix once. A fix function
decides for itself who needs it (staff, class, level), says what it did
in plain words to the player, returns whether it changed anything, and
must be harmless on anyone. Its test plants the bug's leftovers in a
fixture's file -- **and deletes the fixture's `Fixes` line**, since a
fixture is a new character and would otherwise skip the fix -- logs in,
checks the correction, and checks a second login says nothing (see
`tests/test_new_character_groups.py`). Staff list them with `FIXES` and
see an online player's with `FIXES <player>`. A row says whether staff
get the fix; one that does not skips them **without marking**, so a
builder whose trust is later taken away still gets it. The second fix,
`20261021-mage-weapons`, undoes the same creation bug's other half --
the mage's weapon floors (dagger 80, whip 20) applied to every new
character -- for a weapon still at exactly the mage's value, which was
never trained since.

**A fix corrected after it shipped runs again under a new id.** A fix is
marked done once it runs, whatever it did, so changing its function
reaches nobody it already marked: `20261029-spare-shards` took back at
most 64 shards, and lifting the cap left those it had visited with the
rest. `20261030-spare-shards-again` runs the corrected sweep for
everyone. Write the function so a second run is harmless
(`tests/test_hyrule_spare_shards.py`).

## Player Backups And Restores

Owner, 2026-10-23: player data is the most important thing the game
keeps, and there must be basically no way a player and all their gear,
stash included, cannot be put back. `wiki/player-backups.md` is the
guide, with the loss windows and what is still only a proposal. The
rules the code depends on:

- **Snapshots are `player/versions/<Name>/<Name>.<stamp>[_NN][.<kind>]`**,
  taken at every save (at most one a minute) and as milestones: before
  death, remort, delete, ADVANCE, staff SET, GRANTPSI, COMBINE, CREATOR
  and every restore (`prestore`, `gitrestore`, `gearrestore`,
  `stashrestore`, `corpserestore`); before a mobile's kill takes its
  experience (`prepenalty`: the `death` copy already carries the
  penalty); after a level (`advance_level`'s wrapper) and a quest.
  `_NN` is a second copy of one kind in one second -- never skip one.
  `snapshot_name_parse()` is the one reader of the name; a new tool that
  lists snapshots goes through it. `snapshot_prune()` keeps every
  untagged copy for a day, the newest of each hour for a week and of each
  day for a year; a tagged one for 90 days and the newest
  `PLAYER_MILESTONE_MAX` of its kind for ever; the pinned one always.
  No list has a fixed cap (`snapshot_list_sorted` grows; PRESTORE pages).
- **A save or snapshot says whether it landed, and whether it is on the
  disk.** `save_char_obj` returns true only for a save fsynced and with
  its directory flushed; `save_char_obj_status()` tells `DURABLE_FAILED`
  (the old file stands) from `DURABLE_UNCERTAIN` (renamed into place, not
  confirmed -- the old file is gone, so it is not a failure to undo).
  `durable_commit` returns the same three. A snapshot is published only
  whole (it ends `#END`), read back against its checksum, and `ok` and
  `durable` are separate; a milestone goes in the ledger with its
  checksum. Record nothing, and report nothing done, on the strength of a
  save or snapshot that is not `DURABLE_OK` (independent review,
  2026-10-23: unconfirmed writes were reported as done). **A snapshot's
  directories are durable too** (review, 2026-11-04): `snapshot_ensure_dir`
  flushes a new directory's parent, and one found already there (EEXIST)
  is flushed once per process before it counts, since an earlier run may
  have made it without confirming it; a copy inside a directory not
  confirmed is published but not `durable`.
- **A choice that cannot be taken back waits for its milestone**
  (review, 2026-11-04: DELETE went on after its save failed, left a
  milestone of the older file and deleted the newer one).
  `player_milestone_required(asker, ch, tag)` is the current character
  saved, copied whole, on the disk and in the ledger, or a refusal that
  says so; DELETE, REMORT, COMBINE, ADVANCE and a staff SET ask it.
  DELETE then retires the uid (`recovery_player_retire` answers whether
  it was recorded) and removes the file, each checked and the uid put
  back if the file stays, and only then quits without saving
  (`quit_discards_file`) -- a save would write the file back. CREATOR and
  GRANTPSI take nothing away and only report a copy that did not land; a
  death cannot be refused and keeps its own handling
  (`tests/test_delete_milestone.py`).
- **The throttle and the prune read the directory as little as they
  can** (review, 2026-11-04). The newest copy of each player is kept in
  memory (`snap_newest`) from one scan and every publication, and read
  again only when the file it names is gone; the throttle still reads that
  file's own time. A milestone's prune reads and sorts the directory once
  for both its kind and the ordinary saves (`snapshot_prune_pass`), and
  `recovery_snapshot_uid` answers from an index built at boot from the
  ledger's whole records and kept up by each append (`snap_uid_note`). Test faults:
  `TOC_FAULT` (`fsync`, `dirsync`, and `autowrite`, which holds every
  save the tick makes on its own -- the autosave and bank interest's -- off for a test that must know which save wrote a file --
  matched by substring, so never a name holding `save`) and `TOC_FAULT_FILE` (one named point,
  `save 2` for the second save, `save-<Name> 2` for that character's
  second, which an autosave of somebody else cannot take -- though one
  of that character can, so ACCEPT's save has its own `accept-save`
  (CI, 2026-10-27), a death's `death-save-<Name>`, a craft's
  `craft-save`, GRANTPSI's `grantpsi-save` and a PRESTORE give's or retry's `prestore-save`; `dirsync-<Name>` makes that character's next save
  unconfirmed, `corpse-move` fails a corpse record's move into history;
  `ledger`, `crash-before-commit`, `death-recorded-crash`, RAISE DEAD's
`raise-save`, `snapshot-dir` (a versions directory's flush into its
parent); STASH TAKE's
  `stash-owner-save`, `stash-taker-save` and `stash-crash-between`, and
  `stash-owner-rewrite` -- the putting back, named without `save` so
  `TOC_FAULT` can hold it beside a `TOC_FAULT_FILE` point), read
  by `recovery_fault()` and set nowhere but `tests/`.
- **Nobody comes out of a file dead** (`revive_at_load`, end of
  `load_char_obj`): a `death` copy is written below zero hit points,
  position DEAD, in the room of the death, and a full PRESTORE to one
  logged Alaric in as a corpse no tick heals and QUIT refuses
  (2026-10-24). Read below STUNNED or at no hit points, a character
  stands at one hit point in the Temple. `tests/test_revive_at_load.py`.
- **Reading a snapshot never touches the game until all of it read.**
  `snapshot_read_gear`/`snapshot_read_stash`/`corpse_file_read` read aside
  through `read_objects_aside` and return the list or nothing.
- **Receipts live in the recovery ledger, never only in the player
  file** (handoff review, 2026-10-23: a git request's `restore:<id>` mark
  in the file was rolled back by a PRESTORE to its own undo copy, and the
  request ran again). `player/recovery/ledger.tsv` is append-only and
  fsynced: requests (pending, committed, rejected, retry), every PRESTORE
  with the copy that undoes it, milestones, corpses, and each player's
  uid (`recovery_uid`: made with the character, retired at deletion,
  never in the player file). An undo is a new event. Retry is for what
  may work later (a file not installed, a read or save that failed, a
  corpse still holding things); rejected for what never will. A record is
  whole only with its FNV check and its newline: a torn tail is copied to
  `ledger.torn.<epoch>` and cut off at boot, and a failed append is cut
  back at once (`ledger_append`), because a torn line once swallowed the
  next record and gave a player a second uid.
- **Every restore that gives objects goes through `prestore_give`**
  (GEAR, STASH, CORPSE): an undo copy that is `DURABLE_OK`, a pending
  receipt, the objects and the mark `restore:<op>` in the file, the save,
  the committed receipt -- in that order, each checked. A failed save
  gives an offline copy nothing (abandoned; the source is untouched) and
  leaves an online player's objects in memory, pending. Pending staff
  restores (ids with a colon: `gear:N`, `stash:N`, `corpse:<id>`,
  `full:N`) are settled at login by `recovery_reconcile_login` from the
  file's mark: committed, or abandoned and free to be done again. **A
  retry of a pending restore trusts the mark only from the disk**: an
  offline copy's mark was just read from the file, but an online
  player's is in memory, so the retry saves first -- giving nothing
  again -- and commits only on `DURABLE_OK` and a ledger write that
  landed (review, 2026-10-26: it committed unsaved, and a crash lost the
  restore and refused another). Git
  requests (no colon) are restores.c's. A full PRESTORE saves an online
  target, takes a `DURABLE_OK` undo copy, writes the new file aside and
  flushes it, writes pending -- and only then disconnects, renames and
  commits; any failure before the rename changes nothing. It keeps from
  the current file, never the snapshot, `Pass`, `Tru`, `Creator`,
  `Fixes` (with its own mark added), `HyruleSecrets` and `BlackMarket`,
  so a rollback restores play, never an old password, rank, a login
  fix to run twice or a one-time claim to pay twice. **And the jail
  sentence** (review, 2026-11-13: a snapshot from before it freed the
  prisoner with no JAIL RELEASE, one taken during a sentence since released
  jailed them again): `Jw_Timer` and `JailInfo` are kept from the current
  file, `PLR_JAILED` in `Act` is the current file's, and `Comm` loses what
  the snapshot's sentence imposed and gains what the current one did
  (`prestore_jail_scan`, `prestore_jail_line`;
  `tests/test_jail_review_nov13.py`). **A deleted
  character can be restored** (review, 2026-10-26): with no file there is
  no copy to undo with, so absence -- proved by `stat`'s ENOENT, never
  inferred from a failed open -- is recorded in the receipt as the undo
  state ("no file"). The snapshot must name the character, rank is
  checked from it (`prestore_snapshot_identity`, get_trust's rule), and
  the uid the ledger recorded with that snapshot (`recovery_snapshot_uid`)
  is put back after the commit (`recovery_reinstate_uid`). A name that
  another uid holds now is refused, as is one whose snapshot the ledger
  never recorded while somebody holds the name; a file that is there and
  cannot be copied is refused exactly as before
  (`tests/test_prestore_deleted.py`).
- **A player's corpse is written down as it is** (`src/corpses.c`):
  `corpse/live/<id>.corpse` with every object at any depth -- keys and
  blank maps too (`fwrite_obj_everything`) -- at the death and within a
  second of any change (`corpse_note_change` from `obj_from_obj` and
  `obj_to_obj`, `corpse_registry_moved` from `obj_to_room`), every ten
  minutes for its timer, and at shutdown (`corpse_registry_flush_all`).
  Boot makes each again exactly; one that cannot be read is renamed
  `.unreadable`, never deleted. When one ends (picked up, rotted, purged,
  restored) its last state goes to `corpse/history/<Owner>/` with why --
  and the live copy goes only once that is `DURABLE_OK`. If history
  cannot be written the end state waits in `live/` as
  `<id>.ending.corpse` (never laid in the world, listed and restorable,
  moved to history each minute and at boot once it can be); if nothing
  can be written the live copy is renamed `.stale.corpse`. A track never
  outlives its object. One put down again is kept again as a new record
  (a new id: lineage between the two is not recorded yet). CORPSE GEAR
  refuses a corpse whose recorded uid is not the name's uid now, unless
  FORCE. `make_corpse` wraps
  its `obj_to_room` in `corpse_registry_making` so a death is not taken
  for a corpse put down. PRESTORE GEAR and the git requests wait while
  the corpse holds things; any restore ends the owner's corpses and takes any
  still in the world out of it (`corpse_registry_forget_player`; a FORCE
  restore of a lying corpse left it there holding the same things, 2026-11-13).
- **A cloud session restores through `area/restores.dat`**
  (`src/restores.c`): `<id> <player> gear|stash|import <stamp> [<file>]`.
  `tools/player_history.py` finds a state in git and `export`s it.
- **Off the host**: the state sync carries `player/` (ledger included),
  every tagged copy but `level` and `quest`, the newest ordinary copy of
  each finished hour (mirrored to the host's keeping, so a pruned one
  leaves the tree but not git's history; owner, 2026-10-24), and
  `corpse/` (`live/`
  mirrored with `--delete`, so an ended corpse never comes back from git;
  `history/` never deleted); `toc-restore` lays all of it down.
  `tests/test_recovery_ledger.py`, `tests/test_corpse_keep.py`,
  `tests/test_player_backups.py`.
- **The game loop's pacing, its systemd watchdog ping and every measured
  duration use the monotonic clock** (`loop_clock`/`monotonic_ms` in
  `comm.c`; `playlog_now_ms` is it): a wall clock stepped back no longer
  sleeps the loop or starves `WatchdogSec`. `current_time` stays the wall
  clock for everything persisted and for the calendar. The ledger and
  lockout readers drain a line longer than their buffer instead of
  reading its tail as a record.
- **The in-game archives of `player/`** (`backups/<Mon.DD.YYYY-HH.MM.SS>.tar.gz`
  every four hours, `backups/<Mon.DD>.tar.gz` daily; `backup_launch` in
  `update.c`) are made by a detached shell, never on the game loop
  (2026-11-08), and **a failed one never costs the last good one**
  (review, 2026-11-09: tar wrote the day's name in place). Each job holds
  an `flock` on `backups/.backup.flock`, taken by the forked worker before
  the shell runs and kept by the shell and everything it starts, and waits
  its turn -- boot starts both. **Never a lock a job can judge stale**
  (review, 2026-11-09): the directory lock it replaced was reaped by two
  jobs that both saw one dead owner, the second deleting the lock the
  first had just taken, and both wrote. A job removes only temporaries
  whose writer's pid (in the name) is gone and an old directory lock whose
  owner is gone; it writes `.<name>.tar.gz.tmp.<pid>`, accepts it only on
  tar 0 or 1, non-empty, `gzip -t` and a full `tar t` listing, and renames
  it over the name; any failure or signal removes its own temporary and
  logs that the previous archive is kept. `tests/test_backup_detached.py`
  plays failure, interruption, a held lock, live and dead owners, overlap
  and replacement with a stand-in tar.

## Travel Spells Keep Room Rules

`travel_spell_refuses(ch, room)` in `act_move.c` is what earth travel,
gate, the portal spell, astral walk and ENTER ask before carrying a
character anywhere, and what `random_travel_room()` -- recall misfires,
tornadoes, teleport traps -- picks against: another class's guild
rooms, rooms `guild_closed_rooms()` says a guard would turn this
character from, Hyrule's order, and -- before the staff exemption -- a
jail sentence, which allows only the cell. Staff, newbie and private rooms are
`can_see_room` and the flags the spells already test. A new spell that
moves a character to another's room asks it too. Hyrule's check is
`hyrule_gate_check(ch, from, to, speak)`; WALKTO asks it silently through
`hyrule_gate_would_refuse` when choosing a route.

## WALKTO

`walkto <place>` (`src/walkto.c`) walks a player from wherever they are
to any destination in `area/walkto.dat`: the areas HELP WALKTO lists,
every guild hall, Melancholy the guild clerk, every guildmaster and
trainer, and the Temple. Staff may also give a room vnum. The pieces:

- **It finds the way again before every step**, with its own Dijkstra
  priced as the router prices it (a move or a portal one, a room that
  carries you eight), not `find_first_step` in `hunt.c` -- that walks
  six directions only, straight through death traps, locked doors and
  portals it cannot see. A door somebody shut, a room that filled up or a
  teleport that carried the walker are then just the next search, not a
  stale plan. Exits, free portals (`do_enter`), climb/crawl/jump objects
  (`do_manipulate`) and waits in teleport rooms are all ways through;
  portals that charge, levers and anything wanting a tool are not.
- **Every step is a real one**: `move_char`, `do_open`, `do_enter`,
  `do_manipulate`. Private rooms, guild guards (spec funs fire in
  `move_char`), boats, flying, movement points and Hyrule's gates all
  still apply, and a refusal ends the walk with the game's own reason.
  It opens doors that are shut but not locked, and named secret doors
  outside Hyrule, exactly as the published routes say to.
- **It never walks into a `ROOM_DT`**, not even as a destination:
  `walk_room_ok()` refuses one before asking anything else, and the step
  checks again. It also refuses ejectors, newbie rooms past level 10,
  other classes' class rooms, and every room `guild_closed_rooms()` says
  this character's guards would turn them from -- so a warrior asking for
  the Necro Guild Master is told only necromancers are let in, instead
  of being walked up to the guard.
- **Pacing is lag.** `walkto_update()` runs every pulse from
  `update_handler` and counts down the walker's own `ch->wait` (the input
  loop only does that when there is input), so a step costs
  `WALKTO_STEP_PULSES` (half a second) and any lag the walker carries.
- **It stops** on arrival, on any typed command other than WALKTO
  (`walkto_interrupt()` in the input loop, before `interpret`; a blank
  line does not count), on `walkto stop`, when a fight starts, when the
  walker is not standing, when moved by anything else (recall, summons,
  death, a leader) unless the room they left was one that carries you,
  on a refused step, on running out of moves, after
  `WALKTO_MAX_STEPS`, after two minutes waiting on a teleport, and on
  losing the link (`close_socket` clears it, so a reconnect does not
  resume). Nothing about a walk is saved.
- The whole route was not queued through `queue_alias_input()` because a
  queue cannot notice that a door is locked or a room is full until it
  has typed the next ten commands into it.

`walkto` alone fits one screen; `walkto trainers` and `walkto areas` page,
because they are lists asked for by name. `walk` and `wal` reach it; `wa`
is still WAKE.

## Dashboard Work

- The C server is authoritative. Dashboard parser reload is dashboard-only.
- Host status (`WEB_ADMIN_HOST_STATUS=1`, set by `toc-restore`) defaults to
  the `toc-*` units in `deploy/windows-vm/`; there is no `POST /api/update`
  or `TOC_UPDATE_REQUEST_PATH` any more (the Pi's updater, 2026-11-11).
- Protected routes use `WEB_ADMIN_TOKEN` in `X-Admin-Token`; an unset token
  disables them with 503.
- **Behind a reverse proxy every request comes from loopback** (2026-11-12,
  Caddy at timesofchaos.com). Proxy mode (`--proxy-headers`,
  `WEB_ADMIN_PROXY_HEADERS`, off by default) is `ForwardedPeerMiddleware`:
  it keeps the TCP peer in the scope (`PEER_SCOPE_KEY`) and, only for a
  peer in `--forwarded-allow-ips` (`127.0.0.1`; `*` refused), sets
  `client` from `X-Forwarded-For` (nearest untrusted hop back) and `scheme`
  from `X-Forwarded-Proto` -- so `request.client`, `websocket.client`, the
  bridge's PROXY line (the game's guard and lockouts) and the same-origin
  checks see the player. uvicorn's own copy is turned off
  (`proxy_headers=False`): it is on by default for loopback and would
  rewrite the client before the peer is kept. **A security decision reads
  `socket_peer()`, never `request.client`.** The local unlock
  (`local_admin_connection_allowed`, HTTP and WebSocket) is refused in
  proxy mode and for any request carrying a `FORWARDING_HEADERS` header,
  proxy mode or not: through a local proxy everybody looks local
  (`tests/test_web_proxy.py`).
- Protected WebSockets use an authenticated local cookie or a first JSON auth
  message. Never place the token in a WebSocket URL or query parameter.
- Player list/detail, logs, channel history (`/api/channels`), structured
  events, backups, and operational status are protected. World data, health, configuration flags, gear analysis, and
  the browser-to-game `/ws` bridge are public at the app layer. Do not claim
  the token protects the entire dashboard.
- `/api/admin/status` may expose queue depth and file metadata, but never queue
  payloads, player-file contents, tokens, or log messages.
- Treat queue writing as immortal command execution.
- Bound payloads and result limits; reject newlines/control data that can split
  queue records.
- Preserve the last known-good parser when reload validation fails.
- A typed line goes to the game whole from both consoles; the game splits
  it (see Commands above). Do not split it in the browser again. Store one
  history entry, and never touch password input.
- Add tests for no/wrong/correct token, malformed bodies, boundaries,
  filesystem races, and failed parser reload.
- Document authentication status for every new route.
- **A query filter that cannot be read is a 400 that says why**, checked
  once before the walk, never a bare `except: pass` that drops it:
  `/api/objects`' `stat_filter` is `_parse_stat_filter` (`<stat>><n>`,
  the stat part of an apply location; other operators refused)
  (`tests/test_object_stat_filter.py`).
- **The balance feed is parsed off the event loop**: a route reads it
  through `await balance.load_async(PROGRESS_LOG)` once, and hands that
  result on (see The Play Journal).
- **`/api/changes` is public** (2026-11-12): `webadmin/changes_index.py`
  reads `area/changes.dat` as `src/changes.c` does, and the Changes view
  shows it newest first. Entries headed `staff` come back only to a
  request `verify_token` accepts (`request_is_staff`, which never refuses);
  `tests/test_web_changes.py`.
- **Bump the `?v=` on any file you edit under `webadmin/static/`.** Both pages
  load their assets with a cache-busting query, and editing the file without
  changing the number ships nothing: the browser keeps what it has. This bit
  three separate times in one session -- a rewritten Routes panel nobody could
  see, a stylesheet fix that did not apply, and a script that still expected a
  filter element that had been removed. The last kind is worse than stale, it
  is broken.

## Server Maintenance From The Website

Owner, 2026-11-22: the state sync failed for a day and the only way to see
why or fix it was SSH from the desktop; "fixed actions", not a command box.
The Operations page's **Server maintenance** panel asks for one of six
actions -- `state-sync`, `state-sync-reclone`, `auto-deploy`, `deploy`,
`restart-web`, `status` (a read-only look: units, disk, memory, the
sync's, recovery's and auto-deployer's journals, never toc-game's or
toc-web's, which carry addresses) -- and lists the results
(`wiki/disaster-recovery.md`).

- **The dashboard never runs anything.** `webadmin/host_actions.py` (behind
  `verify_token`: `GET`/`POST /api/host/actions`) writes one file,
  `/var/lib/toc/host-actions/request` (`<32 hex id> <action>`, linked in
  whole with `os.link` so the helper never reads half a line and a second
  request never replaces the first); `toc-web` stays user `toc`,
  `NoNewPrivileges`, `ProtectSystem=strict`. One request at a time: 409
  while one waits or runs (a `running` result older than two hours no
  longer blocks).
- **The root helper names the actions.** `deploy/windows-vm/toc-host-action`,
  started by `toc-host-action.path` (`PathExists=` the request), reads the
  request only if it is a regular file, not a link, compares its first line
  with its own list, deletes it, and runs `run_action`'s case -- never
  anything from the file, which is never echoed either. Results go to
  `/var/lib/toc-host-actions/<id>` (root's, group `toc`, 0640, written aside
  and renamed; the newest 40 kept) and `logger -t toc-host-action`. The
  reclone moves the clone aside, never deletes it; the deploy runs
  `toc-deploy` with `TOC_DEPLOY_ROLLBACK=1`.
- **The two lists are one.** `ACTIONS` in host_actions.py and the helper's
  case list are held together by `tests/test_host_actions.py`, which runs the
  real helper against stand-in `systemctl`/`journalctl`/`toc-deploy`. Adding
  an action is adding it to both, with a test; never an action that takes an
  argument from the request.
- **Installed by `toc-deploy`** after a healthy deploy (the script, both
  units, `install -d -m 0750 -o root -g toc /var/lib/toc-host-actions`,
  `enable --now` the path unit only, since a website deploy runs inside the
  helper's service) and by `toc-restore`. The feature is on only where that
  results directory exists; elsewhere the panel says "Not installed". The
  first deploy to bring it runs the `toc-deploy` before it, which does not
  name it, so `toc-auto-deploy` (installed by that deploy, run as root every
  ten minutes) installs it once while the path unit is missing, from the
  build tree at the live commit -- the probe's fallback problem again.
- **A cloud session asks through git** (owner, 2026-11-22: "embed the
  ability for you to also run these commands as you need"). Commit a line
  `<32 hex id> <action> <unix time>` to `ops/host-requests.txt` and push
  to main; `toc-auto-deploy` reads origin/main's copy on its way out of
  every run (an EXIT trap, after it lets go of the deploy lock -- the sync
  the helper starts skips a run made under that lock) and hands the first
  new id to the helper through the same request file, one a run, never
  over a request the website made. Only `GIT_HOST_ACTIONS` (state-sync,
  state-sync-reclone, restart-web, status; `GIT_ACTIONS` in
  host_actions.py, held together by the test): never `deploy` -- a push
  is already one, through CI and the player hold -- nor `auto-deploy`,
  the reader itself. An id is handed over once
  (`/var/lib/toc-auto-deploy/host-requests-seen`); one asked more than six
  hours before it is read, or from the future, is refused with a result
  saying why, so old lines never run on a new host and may be cleared any
  time. `ops/**` is state to CI and the deployer (`STATE_GLOBS`,
  `DEPLOY_EXCLUDES`, `deployable()`, `paths-ignore`), so a request starts
  no CI run and no deploy. **The answer comes back with the state sync** as
  `log/host-actions/<id>` (IPv4 addresses masked), within about fifteen
  minutes of the push: read it from `origin/main` after a fetch. While the
  sync itself is broken no answer comes back -- ask for
  `state-sync-reclone`, then `status`.

## Self-Healing

Owner, 2026-11-22: "build self healing ability into these required tasks
and processes that restart them".

- **The state sync repairs itself** (`toc-state-sync`). Under its own
  lock nothing else runs git in its clone, so a lock file or a rebase it
  finds was left by a killed run and is removed (index, HEAD, the branch
  refs). A fetch or reset that fails on a clone git calls broken (no
  `HEAD`, a corruption message, or `git fsck --connectivity-only` failing)
  moves the clone to `state-repo.broken-auto-<stamp>` and clones afresh,
  writing `.git/toc-recloned`; a clone broken again within an hour
  (`TOC_STATE_RECLONE_GAP`) is left for a person, and only the newest two
  `broken-auto` copies are kept (one a person moved aside is never
  removed). Any other failure (network, GitHub, the key) is reported and
  not recloned.
- **The recovery timer keeps the services up** (`keep_services_up` in
  `toc-game-recovery`, every two minutes as root, before the game is
  judged, under the same deploy lock and maintenance marker): each of
  `KEEP_UNITS` (the sync, sync-check and auto-deploy timers, the
  helper's path unit, the backup timers, caddy) that is *enabled* but not
  active is started -- a unit disabled on purpose, or not installed, is
  left -- and `toc-web`, enabled, is started if it is down and restarted
  after two health checks in a row (`/api/health`) went unanswered
  (`web-health-failures` in `/var/lib/toc`). `tests/test_game_recovery.sh`
  scenarios 10-14, `tests/test_host_actions.py`'s `StateSyncHealingTests`.
- **The disk never fills again** (2026-11-22: it did. The sync's clone and
  the build tree held 24 GB and 19 GB of loose git objects -- every five
  minutes the sync commits the logs whole, and every fetch brings them
  back as loose objects -- against a repository of about 100 MB on
  GitHub; the sync failed a day and every save was at risk). Four layers:
  the sync clones `--depth 1` and packs its clone (`git gc`) once its
  loose objects pass 256 MB (`TOC_GIT_COMPACT_KB`), after the copy and
  outside the deploy lock; `toc-auto-deploy` packs the build tree past
  512 MB under the deploy lock; a reclone is refused below 2 GB free and a
  "No space left" error is never read as a broken clone; and
  `keep_disk_clear` in `toc-game-recovery`, below 6 GB or 10% of inodes
  free, at most once in 30 minutes, clears only what can be made again --
  the journal to 200 MB, apt's cache, both git copies packed (the sync's
  by its user, never while a sync runs), the old `rollback-code-*.tgz`,
  all but the newest set-aside clone, all but the newest five saved
  binaries -- never a player file, snapshot, corpse, `backups/` or log,
  and tells staff what it freed, or that the disk is still low and needs
  a person. `toc-state-sync-check` WIZINFOs below 4 GB free every fifteen
  minutes whatever else it finds (`tests/test_game_recovery.sh` 15-17,
  `DiskWarningTests`).

## Backups Say How They Went

Review, 2026-11-23: `toc-state-sync.service` took exit 1 for success
(`SuccessExitStatus=0 1`) and `toc-state-sync-check` judged systemd's
`Result` and the exit time, so a sync failing every run read healthy;
the game's archives expired only after a new one succeeded; most support
units were never installed by a deploy. Rules now:

- **A job's own receipt is the truth, never systemd's.** `toc-state-sync`
  writes `last-attempt` (`ok`, `nochange`, `skipped`, `failed` and why, from
  an EXIT trap, so a `set -e` death records its step) and `last-success`
  only when `git ls-remote` shows the run's commit -- a push, or a
  no-change run whose tree GitHub holds -- under `StateDirectory=`
  (`/var/lib/toc-state-sync`, `TOC_SYNC_STATE_DIR`), each written aside and
  renamed. A run that loses the lock to another records nothing; a deploy
  skip is `skipped` and never a success. `toc-state-sync-check` and
  `toc-ops-summary` read those: a missing or unreadable receipt, one past
  20 minutes, or an unpushed count `git rev-list` cannot give is a failure
  (`tests/test_state_sync_receipts.py`).
- **A tree that shrank past belief is refused before anything is copied**
  (the whole tree here; each part on its own too, two rules below)
  (`toc-state-sync`'s drop guard: `player/`, `gods/`, `heroes/` emptied,
  unreadable, or down more than `TOC_SYNC_MAX_DROP_PCT` (20) once at
  `TOC_SYNC_GUARD_MIN` (10) files; `corpse/live`, whose corpses rot, only
  past 90% of 50), so `--delete` never mirrors a half-mounted disk over
  GitHub's last good state. The override is a reason in
  `/var/lib/toc-state-sync/allow-drop`, under a day old, used once,
  recorded in the commit message and the journal. Never widen it to a
  flag that stays set.
- **There is no encrypted off-host backup, by decision** (owner,
  2026-11-23). `toc-state-sync` pushes `player/`, `gods/`, `heroes/` and
  `corpse/` to the public repository in plaintext within seconds of a save, never
  force-pushing, so that history is append-only and reaches back a year --
  a strict superset of what the old six-hourly `sync-player-backup.sh`
  archived. The encrypted copy added no secrecy (the same data is already
  public), shared one GitHub account with the primary, and cost an age key
  that could be lost; it was removed with its units, tests and the
  summary's `private_backup` check. Do not rebuild it without reading this
  paragraph: the gap worth closing is a copy **off GitHub**, not an
  encrypted one on it.
- **A private plaintext mirror follows the public push** (owner,
  2026-11-23). After a run's commit is verified on GitHub -- pushed, or a
  no-change run -- `toc-state-sync` pushes that same commit to
  `git@github.com:jeremydbean/toc2026-player-backups.git` `main`, with its
  own deploy key (`/srv/toc/.ssh/id_ed25519_github_mirror`, toc's, 0600;
  GitHub deploy key "toc-player-backup",
  `SHA256:SO0crPNGLGuPvKz3t7ymrUSQkXbdIXpgsoF/kAXetBc`). `MIRROR_REMOTE` is
  set in `toc-state-sync.service`; unset, the mirror is off. **Never
  forced**, so it can only be behind the public copy, never different; a
  mirror that moved is refused, not overwritten. **Best effort**: a mirror
  failure never fails the run -- the public push is the backup -- but it is
  written to `/var/lib/toc-state-sync/mirror`, logged, and reported by
  `toc-ops-summary`'s own `mirror` check (never `public_sync`, so a mirror
  problem never makes the public copy look broken). That check judges the
  host's **configuration** as well as the receipt (review, 2026-11-23: a
  missing receipt read "off" and healthy, so a lost state directory or a
  mirror that never ran looked like a mirror nobody wanted): `MIRROR_REMOTE`
  as systemd reports it for `toc-state-sync.service` -- unset is `off`; set
  and the sync never run is `pending`; set, the sync run, and no receipt is
  a problem. If systemd cannot be asked, the receipt alone decides. Both copies live in
  one GitHub account, so this covers the public repository being deleted
  or rewritten, not the account being lost. The mirror was seeded once with
  full history from the owner's Mac, because the host's clone may be
  shallow and a shallow clone cannot seed an empty remote -- and even then
  in steps of 1,500 first-parent commits, because GitHub dropped the single
  118 MB push ("unexpected disconnect while reading sideband packet").
  **GitHub Actions is disabled on the mirror** (Settings -> Actions ->
  "Disable actions"): it carries `.github/workflows/`, so with Actions on
  it ran Validate and the Docker build on private, metered minutes and
  emailed their failures. Leave it off. `main` is its default branch, so a
  plain `git clone` gets the state. Its only deploy key is
  "toc-player-backup"; the older "ToCPi" key (the owner's Windows machine,
  pushing age-encrypted archives to a `snapshots-vm` branch) and the
  `snapshots`/`snapshots-vm` branches were deleted on 2026-11-23 once the
  mirror was proven (`tests/test_state_sync_receipts.py`
  `test_the_private_mirror_gets_the_same_commit`,
  `test_a_mirror_that_moved_is_never_pushed_over`).
- **A commit a failed push left is never reset away** (review,
  2026-11-23). Each run began `git fetch && git reset --hard origin/main`,
  so the commit an earlier run made and could not push -- the only copy,
  off the live tree, of that moment -- was thrown away; a player file then
  damaged on the host could not be had back. Now `bring_up_to_date` keeps
  any commit ahead of GitHub as `refs/toc/unpushed/<UTC stamp>` in the
  clone and `unpushed-<stamp>.bundle` beside the receipts (newest
  `TOC_SYNC_PRESERVE_KEEP`, 20, of each), then rebases it onto GitHub's
  branch to go with this run's push -- even a run with nothing new pushes
  it. Only if it cannot be carried cleanly is the clone reset, with both
  copies kept and the run marked incomplete. A reclone still moves the
  broken clone aside rather than deleting it.
  (`tests/test_state_sync_receipts.py`
  `test_a_commit_a_failed_push_left_reaches_github_on_the_next_run`,
  `test_a_commit_that_cannot_be_carried_is_kept_not_reset_away`.)
- **The drop guard judges each part, not only the whole** (review,
  2026-11-23). `player/` held 977 files, 934 of them `archive/`: every
  active character, the recovery ledger and the diaries together were
  under the 20% line, so a missing or half-mounted subtree could leave
  GitHub's current tree -- the one `toc-restore` lays down. Now, beside the
  whole: characters are judged **by name** across `player/` and
  `player/archive/` (archiving moves one, `player_archive_dormant`, so a
  move is not a loss; a name in neither is gone), every other subdirectory
  of `player/` on its own, a part that had files and has none is a drop at
  any size, and `player/recovery/*.tsv` (the ledgers, append-only) may never
  get shorter. Counted with `comm` into a file, never `grep -f` (an empty
  pattern file -- everything gone -- gave no count) and never through a
  pipe (`fail` in a pipeline ends only a subshell). An unreadable subtree
  was already refused and still is. A legitimate mass deletion of active
  characters needs `allow-drop`. (`tests/test_state_sync_receipts.py`, "the
  drop guard, part by part".)
- **A success that left something behind says so.** The receipts carry
  `partial=`: an hourly-snapshot copy that failed, or was skipped because
  there is no `python3` (that used to be silent), or unpushed commits that
  could not be carried. The run still pushes -- a failed hourly copy must
  not cost the characters their backup -- but `toc-ops-summary` reports
  `public_sync: pushed, but incomplete (...)`. An unreadable
  `versions/<Name>` directory stops the milestone `rsync` and fails the
  whole run, loudly, as before.
- **A restore is staged, never merged** (`deploy/toc-restore-state`,
  review 2026-11-23). `toc-restore` copied state into an existing
  `current/` with `rsync -a` and no `--delete`, and never stopped the game:
  a restore over a live install kept a character deleted since and a corpse
  that had ended (remade at boot, gear and all), and the game saved over
  it. Now the code copy excludes the state directories; on the live tree
  the restore refuses while `toc-game`, `toc-state-sync.timer` or the sync
  runs; a tree holding state is refused unless `TOC_RESTORE_REPLACE=1`,
  which **moves** it to `pre-restore-<stamp>/` -- never deletes; the backup
  goes into empty directories and is compared with the checkout, file for
  file. `backups/` is never touched. (`tests/test_player_backups.py`
  `RestoreStateTests`.) *Superseded 2026-11-24:* the restore now stages the
  whole tree and swaps it in under the maintenance lock, stopping the game
  itself -- see "Restore, Rename And Sync Lag Review, 2026-11-24".
- **An archive counts when it is whole, not when it is new** (review,
  2026-11-23). `toc-ops-summary` judged the newest `backups/*.tar.gz` by
  its mtime alone, so one damaged after the game proved it -- or a
  well-formed archive of an empty `player/` -- read healthy. Now it reads
  the newest through, member by member, and opens each `player/<Name>`,
  which must begin `#PLAYER`: a restore drill on every new archive,
  remembered by name, size and mtime in `/var/lib/toc/archive-verified`.
  A damaged newest archive names how old the last whole one is.
- **Every save reaches GitHub within seconds, and play goes on through an
  outage** (owner, 2026-11-23: as near zero loss as can be had, the private
  mirror as the store, the game never held up). `toc-state-sync.path`
  watches `player/`, `gods/`, `heroes/` and `corpse/live/` with
  `PathChanged=`, which sees a save's rename into the directory (checked on
  the host, systemd 255: one save, one run; ten in half a second, one run; a
  write in a subdirectory, none). The service sleeps three seconds first so
  a tick's burst goes as one run; a save landing during a run starts none
  (measured), so the run goes round again itself when anything it watches
  changed after its copy (2026-11-24), and `toc-state-sync.timer`, every
  minute, catches the rest -- and
  `player/versions/`, the boards and the logs. When GitHub or the network
  is down the runs fail, their commits are kept and carried
  (`bring_up_to_date`), and the first run that can push sends them all;
  the game never waits. `TriggerLimitBurst=500`: a trigger limit that is
  hit stops the watch, and the path unit is in `toc-ops-summary`'s units.
  With `AUTOSAVE_CYCLE_TICKS` 1, the most a lost host costs is about a
  minute of a character's play; a per-change journal is what would close
  that (`wiki/disaster-recovery.md`, "How near zero loss this gets").
- **Timers are on the wall clock.** `Persistent=` applies only to
  `OnCalendar=`; on an `OnUnitActiveSec` timer it does nothing. The sync,
  its check and the heartbeat use `OnCalendar` with `Persistent=true`.
- **The game's archives make room first** (`backup_script` in
  `src/update.c`): expiry past the newest `TOC_BACKUP_KEEP` (6) and 30
  days, then the oldest past those six over `TOC_BACKUP_BUDGET_MB` (4096),
  runs before the archive and whatever it does; without twice the newest
  archive plus `TOC_BACKUP_RESERVE_MB` free (and the inodes) no archive is
  started, and staff hear it on WIZINFO. The recovery janitor applies the
  same rule under the same flock when the disk is low
  (`tests/test_backup_detached.py` `BackupStorageTests`, recovery
  scenario 18). The script string must stay under C's 4,095-character
  literal limit (`-Wpedantic` in CMake).
- **Every support unit goes through `toc-install-units`**, from
  `toc-deploy` after a healthy deploy, from `toc-restore`, and once from
  `toc-auto-deploy` while `toc-heartbeat.timer` is missing: changed units
  installed, one daemon-reload (also for one an earlier run could not
  make), a timer or path unit it has never introduced enabled and recorded
  in `/var/lib/toc/units-introduced` (the first run records what is
  already there, so a person's choice stands), an introduced one that is
  disabled left alone, no service ever restarted, and every unit proved
  loaded from the shipped file. A new unit file goes on its list, or `tests/test_ops_units.py`
  fails.
- **`toc-ops-summary`** (`toc-heartbeat.timer`, every five minutes)
  writes the redacted verdict to `/var/lib/toc/ops-summary.json` and
  `log/ops-summary.json` (so git has it), serves it at the public
  `/api/ops-summary` (503 unless `ok` and fresh), and fetches the
  heartbeat URL in `/etc/toc/heartbeat.env` only when every check is
  healthy (`/fail` otherwise). `/api/ready` is 503 unless the game's loop
  answers. A review reads `log/ops-summary.json` first
  (`wiki/disaster-recovery.md` "What a review reads first"). No name,
  message, secret or address ever goes in it.
- **A monitored route answers HEAD as well as GET** (2026-11-23).
  UptimeRobot, like most uptime services, sends HEAD, and FastAPI does not
  answer HEAD on an `@app.get` route: `/api/ready` and `/api/ops-summary`
  returned 405 to every check, so both monitors reported a two-hour outage
  while the game was up and `curl` (a GET) said 200. `/api/health`,
  `/api/ready` and `/api/ops-summary` use
  `@app.api_route(..., methods=["GET", "HEAD"])`
  (`tests/test_ops_units.py` `test_head_is_answered_for_the_monitored_routes`).
  When a monitor disagrees with `curl`, read the web log for the method
  before blaming the deploy.
- **A failed oneshot is a problem, and a root job names the clone it reads**
  (2026-11-23). `toc-state-sync-check.service` has no `User=` and runs as
  root against `/srv/toc/state-repo`, which `toc` owns; under systemd git
  gets no `HOME`, never reads root's `safe.directory`, and refuses "dubious
  ownership". The check sent that to `/dev/null`, failed every run with
  "cannot tell whether the clone holds unpushed commits" while the sync was
  healthy, and `toc-ops-summary` -- which only required *timers* to be
  active -- said `units: ok`. Now the check calls
  `git -c safe.directory="$STATE_REPO"` and keeps git's reason, and the
  summary names any unit whose last run `failed`. Any new root job that
  runs git on a `toc`-owned tree needs the same `-c safe.directory`; a
  manual `sudo` run will not show the bug, because it has `HOME=/root`.
  Reproduce with `sudo env -i git ...` or `sudo systemd-run --wait --pipe`.
- **A test skipped on macOS is not verified.** The receipt, backup and
  live-game tests need `flock`, `rsync` and the server binary, which a Mac
  lacks; they skip there and pass vacuously. Run them on the Linux host in
  a scratch copy (`tar` the `tests/` and `deploy/` files over, run as
  `ubuntu`, delete after) or let CI run them -- never report one as passing
  from a skip.

## Security Facts

- Game transport is plain Telnet.
- **Passwords are SHA-512 crypt** (`src/password.c`, 2026-11-07). Every
  password check is `password_matches(typed, stored)` and every new hash
  `password_hash(typed, name, out, size)` -- never `crypt()` directly
  (`tests/test_password.py` fails on one). A new password counts every
  byte. An old 13-character DES hash moves at the next login
  (`password_upgrade`, prepared at CON_GET_OLD_PASSWORD while the typed
  password is in hand, applied by `login_password_upgrade` from
  `login_note_success` only to a character still holding that DES hash; a
  fresh login is told and saved at CON_READ_MOTD, a reconnect at once) to
  `$6$.8<salt>$...`: SHA-512 of the first eight bytes, seven bits each, so
  exactly what DES accepted is accepted. Never move or rehash a password
  without the typed one, and never change what an existing hash accepts.
  The SHA-512 is our own, self-tested at boot ("Passwords: SHA-512 crypt
  self-test passed." in toc.log); on failure the game writes DES and moves
  nothing. A test fixture that plants a DES hash computes it through
  libcrypt by ctypes (Python 3.13 has no `crypt`), and must quit and wait
  for the close: a character left link-dead keeps its old password, and
  the next login is checked against that. The tests find crypt() per
  platform (`_libcrypt`, `crypt_link_flags`: libxcrypt and -lcrypt on
  Linux, libSystem on macOS) and compare with the system's SHA-512 only
  where it reads SHA-512 -- required on Linux, left out on macOS.
- **"Connect anyway?" is checked again at the yes** (review, 2026-11-09:
  the holder changed their password while the question waited, and the
  yes took the character). `d->auth_fp` is a fingerprint
  (`credential_fingerprint`, FNV-1a) of the stored hash the password was
  accepted against -- never the password; `connect_anyway_still_allowed`
  compares it with the hash of the character as the game holds it now
  (`connect_anyway_holder`: playing, link-dead, the body a switched
  immortal left, or a login at its MOTD) before any session is closed,
  and on a change asks for the password again and disturbs nobody; then
  deny, ban, wizlock and a lockout of the address, as a login would.
- **A password prompt takes its line whole** (`descriptor_reads_password`
  in `read_from_buffer`): '!' there is part of the password, not command
  history, and the line is never kept in `d->inlast` or counted as a
  repeat. PASSWORD accepted `!Znewpass1` and login then replaced it with
  the line before (review, 2026-11-09). Gameplay '!' is unchanged.
  `tests/test_review_nov09.py`.
- Player files and backups must be treated as exposed credentials if stolen.
- The dashboard should be loopback/private even with a token.
- Do not provide offensive password-cracking automation from repository data.
  Defensive verification must use explicit authorization and sanitized inputs.

See `.github/SECURITY.md` for mitigation and reporting procedures.

## Documentation Rules

- Keep `README.md` concise and route detail to focused guides.
- Update in-game help for player-visible syntax/behavior.
- Make commands runnable from the directory stated above them.
- Separate defaults, current measured baselines, and design guarantees.
- Recalculate world totals after `area.lst` or generated-world changes.
- Preserve historical format pages, but mark the modern area guide as
  authoritative.
- Correct stale instructions when source behavior changes.
- Distinguish source availability, verified deployment, submission, and listing
  acceptance. A GitHub commit alone does not establish any of the latter three.
- Never deploy a Git checkout over live player directories. Preserve runtime
  state, graceful saves (including link-dead players), and watchdog heartbeats.
- Use ASCII for new documentation unless an existing file requires otherwise.

## Git And Delivery

- Inspect status and diffs before editing and before final delivery.
- Never reset, discard, or overwrite unrelated user changes.
- Keep generated source/output changes together.
- Run `git diff --check`.
- Do not stage, commit, push, merge, or open a pull request unless the user has
  explicitly authorized that action for the current task.
- When publishing is authorized, use a focused branch/review flow and report the
  exact validation result.

## Live State Goes To GitHub

`deploy/windows-vm/toc-state-sync` runs **within seconds of every save,
and at least every minute** (2026-11-23: `toc-state-sync.path` starts it
when a save lands in `player/`, `gods/`, `heroes/` or `corpse/live/`;
`toc-state-sync.timer` every minute catches the rest) on
whichever host is running the game and commits `player/`, `gods/`,
`log/`, the `area/` runtime files and the areas built in game
(`area/built/`, see In-Game Building) to `main` **in plaintext**. It
commits nothing when nothing changed.

The interval was widened twice while chasing CI noise and put back
both times. Frequent syncing is what protects the characters; a
validate per sync is a separate problem with a separate fix, below.
Do not reach for the interval again.

**A sync must never start a CI run.** Every one used to, which is an
hour and a half of runner time to be told no code changed, three times
an hour. Two guards: `paths-ignore` in `.github/workflows/validate.yml`
for the paths the sync owns, and `[skip ci]` in the commit message.
Keep both -- a path added to the sync and forgotten in `paths-ignore`
is caught by the second.

This is the owner's decision, taken with the consequences understood:
the files carry DES password hashes and player addresses, the
repository is public, and the transport was never private. It is a test
environment and he would rather lose the secrecy than the characters --
the Pi died with no warning on 2026-09-29 and its saves survived only
because the card happened to be readable. Publishing them also means
somebody cloning the repo to run the game gets a populated world. Do
not re-encrypt this, move it to a private mirror, or narrow what it
covers. It is the backup: there is no encrypted off-host copy beside it
(see "Backups Say How They Went").

Everything it commits is in `.gitignore`, so every `git add` is `-f`.
That is deliberate, not a bug to tidy up.

**Its file list must name what the game actually writes.** Until
2026-10-01 seven entries lacked their `.txt` -- `area/pkilldata` for
`area/pkilldata.txt` -- and the copy loop skips a missing path without
a word, so PK standings, the wizlist, max-load state and the ban list
had reached no backup since the initial commit.
`tests/test_training_dummy.py` checks every entry against a file git
tracks or the source writes. `toc-deploy` installs this script, with
itself, `toc-state-sync-check` and `toc-game-recovery`, at the end of
every deploy that comes back healthy -- see below.

**If the sync starts failing with "object file ... is empty"**, its
clone is corrupt. It was, from 08:09 to 10:47 UTC on 2026-10-01, and no
player save reached GitHub in that time. Move the clone aside and let
the script re-clone: `mv /srv/toc/state-repo
/srv/toc/state-repo.corrupt-<date>`, then start `toc-state-sync.service`
and check the journal says `pushed`.

**Tracking `log/` gave the old Pi trap a new route.** Running
`--check-area` from the repository's own `area/` writes `log/toc.log`,
which is tracked, so a working tree goes dirty every time somebody
validates the world -- check `git status` before committing and
`git checkout -- log/toc.log` if it did. Worse, merc's banner ends in
a space, so an unfiltered `git diff --check` then fails on output the
validation itself caused; `scripts/validate.sh` excludes `log/` from
that check for exactly that reason, and the exclusion must stay. The same command run from
`build/area` makes merc write `build/log/toc.log`,
which is now a tracked file, so `git merge --ff-only` in the build tree
refuses and every later deploy fails. `toc-deploy` discards and
`reset --hard`s the build tree instead of merging, which is correct
there because it holds no local work. Anything else that keeps a second
checkout has to do the same.

It works in a clone of its own at `/srv/toc/state-repo`. The deployed
tree must not become a git repository -- installs rsync over it. Before
committing it does `fetch` then `reset --hard origin/main`, and on a
rejected push it rebases and retries, because a developer pushes to the
same branch.

**This changes the rule about committing files the game writes.** On
the Pi that was forbidden outright: its updater advanced the checkout
with `git merge --ff-only`, and a tracked file the game rewrites makes
that merge refuse, breaking every later deploy. The VM does not have
that problem -- its build tree at `/srv/toc/build` holds no live state,
and the state clone is not what gets deployed. Keep the two separate
and the trap stays shut.

**Two halves, and the second is the one people skip.**
`deploy/toc-restore` rebuilds a working game from the public repository
alone -- no archive to find, no key to have kept -- and takes
`TOC_PREFIX` so it can be rehearsed into a scratch directory without
touching anything live. Rehearse it when you change what the sync
covers; an untested restore is a hope.

`toc-state-sync-check` runs every fifteen minutes and makes a stalled
sync loud: journal at `daemon.err`, a marker at
`/run/toc-state-sync.status`, and a staff WIZINFO line, because the way
backups fail is quietly. **WIZINFO, never ANNOUNCE** (owner, 2026-10-04):
players can do nothing about a backup. It waits out a sync that is
running -- systemd zeroes the exit time while one is, which read as
"99999 minutes ago", and a deploy starts both timers in the same second
so they collide every fifteen minutes.

**`AUTOSAVE_CYCLE_TICKS` is the other half of the promise.** A sync
within seconds of a save is pointless if the game rarely saves -- stock ROM
wrote a character's file every thirty minutes. `char_update` saves each
playing character once per cycle. It was 5 (every five minutes, staggered
by descriptor); since 2026-11-23 it is **1**, every playing character every
minute, which puts every save in the same tick -- a handful of small
flushed files a minute at this game's size. Tests that crash seconds after
an event hold the tick's saves off with `TOC_FAULT=autowrite`.

## Where This Actually Runs

**The game runs on Oracle Cloud: an Always Free ARM (aarch64) Ubuntu
24.04 instance at `129.159.105.156`, which `timesofchaos.com` resolves
to** (and `www.timesofchaos.com` and the older `toc.jeremybean.com`). It
moved there on 2026-10-01. That address is a **reserved** IP, a
standalone resource that survives a stop or recreate of the instance --
so it outlives the box, and is deleted deliberately only when the whole
project is torn down. (The first few hours used an ephemeral
`129.213.53.66`, now released.) Both earlier hosts are gone --
before Oracle it ran on a Hyper-V VM on the owner's Windows desktop (now
powered off), and before that on a Raspberry Pi that died without
warning on 2026-09-29 -- and the characters were carried forward through
each move. Only Oracle is live: there is no VM to reach at `172.28.90.2`
and no Pi at `toc.local`.

**The website is Caddy on 80 and 443** (owner, 2026-11-12: "host the
admin panel on port 80 and the game on 9000 at timesofchaos.com").
`https://timesofchaos.com` is Caddy (`deploy/windows-vm/Caddyfile`,
installed as `/etc/caddy/Caddyfile`, Let's Encrypt on its own; 80 only
redirects), reverse-proxying everything, WebSockets included, to `toc-web`
on `127.0.0.1:9001`; `www.` and `toc.jeremybean.com` redirect to it. The
game stays plain Telnet on 9000. `deploy/windows-vm/toc-web-proxy` sets it
up once (`ssh toc-oracle 'sudo sh
/srv/toc/build/deploy/windows-vm/toc-web-proxy'`; `--dry-run`,
`--rollback`): Caddy installed and validated and answering first, then the
dashboard moved, with the unit and `web.env` put back if it does not
return. The move is four lines in `/etc/toc/web.env`
(`WEB_ADMIN_LISTEN=127.0.0.1`, `WEB_ADMIN_PROXY_HEADERS=1`,
`WEB_ADMIN_FORWARDED_ALLOW_IPS=127.0.0.1`, `WEB_ADMIN_LOCAL_UNLOCK=0`),
never in `toc-web.service`, whose own defaults are the old public bind:
`toc-deploy` and `toc-restore` install that one committed unit, so a deploy
never moves the dashboard by itself. The DNS records (Namecheap, `@` and
`www`) and the OCI security list's 80/443 ingress are the owner's; the
script opens iptables itself. `wiki/disaster-recovery.md` "The website".

### Connecting and shipping from a new session

On the owner's desktop, from **either shell** (PowerShell or Git Bash):

    ssh toc-oracle 'sudo /usr/local/sbin/toc-deploy'            # ship main
    ssh toc-oracle 'sudo /usr/local/sbin/toc-deploy --dry-run'  # build + validate only
    ssh toc-oracle 'systemctl is-active toc-game toc-web'       # is it up

`toc-oracle` is a host alias in `C:\Users\JeremyBean\.ssh\config`
(129.159.105.156, user **ubuntu**, key `~/.ssh/toc-oracle`). Wrap a
deploy in `timeout 1200` from Bash; it takes a few minutes. The whole
loop for any change is: edit, build both trees in WSL, run the relevant
test module, commit, `git fetch && git rebase origin/main && git push`,
then the deploy line above -- without asking (see the deploy rule below).

**Why the alias exists (2026-10-05).** The original key,
`C:\Users\JeremyBean\Downloads\oci_game_private_key`, is readable by the
`CodexSandboxUsers` group. Git Bash's ssh does not care, but Windows
OpenSSH -- what PowerShell runs -- refuses it ("UNPROTECTED PRIVATE KEY
FILE ... bad permissions") and then fails with `Permission denied
(publickey)`, which looks exactly like a server or key problem and is
neither. `~/.ssh/toc-oracle` is a copy readable by the owner's account
only; the Downloads original is left alone because Codex uses it. If the
alias is ever missing, `ssh -i /c/Users/JeremyBean/Downloads/oci_game_private_key
ubuntu@129.159.105.156` from **Git Bash** still works.

**From the owner's Mac (2026-11-23)** the same alias exists in
`~/.ssh/config`: `HostName timesofchaos.com`, user `ubuntu`, its own key
`~/.ssh/toc-oracle`, `IdentitiesOnly yes`. A Claude session on the Mac
reaches the host directly with `ssh toc-oracle`. The two `toc-oracle` keys
are **different keys with one name**: in `/home/ubuntu/.ssh/authorized_keys`
the Windows one is `oci-game-server` (`SHA256:yM8U/b0TLTYdTFCRmzIi0VLyDng6jBdF+2iX8s8IkrY`)
and the Mac one `toc-oracle access from mac`
(`SHA256:c1FXAdGqqIZ+MnmrdIwGIXzTzBEksopy3RgMLhTe8f0`). A third,
`jeremy-desktop` (`SHA256:rIEuBB+6/lRC7YNqQrMvWvyJP8K8qZxS0l6bykcG8k0`),
was not accounted for that day. Connecting by bare host name
(`ubuntu@timesofchaos.com`) bypasses the alias, offers the default key,
and is refused -- use the alias.

Three things a new session cannot get past, and should say so rather
than retry: a chat opened outside `C:\Users\JeremyBean\toc2026` loads
neither this file nor the project memory; a cloud or remote session has
no copy of the key at all; and the host's admin token never leaves
`/etc/toc/web.env` (read it there with `sudo`, never print it).

**A push to `main` is a deploy** (owner, 2026-10-05). `toc-auto-deploy`
runs on the host every ten minutes: when `main` carries code that is not
live and CI's `deploy-gate` job passed on a push to `main` for it (see
CI above; nothing else counts), it runs `toc-deploy` pinned
to that commit, with automatic rollback if the game does not come back
healthy. Docs, tests and state-sync commits never trigger it, and a
commit that failed to deploy is not retried until something newer lands.
So a session that can only push -- a cloud session -- still ships: push,
and the game updates up to ten minutes after CI goes green (CI takes
about fifteen minutes), once nobody is playing. Put `[deploy now]` on a line of its own in the message of the commit that
changes the code to skip the CI wait for an urgent fix -- it covers that
commit's code and state-only commits on top of it, never later code
(audit, 2026-10-21); `toc-deploy` still refuses anything that does not
build or whose world does not load. Every auto-deploy decision is about
the newest commit that changed deployable content: the failed-attempt
record, the override and the CI run -- the newest Validate run on a push
to `main` for that commit or a descendant, so a `[skip ci]` code commit
is never covered by an older green run, and a cancelled, failed or
missing run, or one with no passing `deploy-gate`, ships nothing. A desktop session may still run
`toc-deploy` by hand for an immediate deploy; the two share a lock.

**Nothing pasted into a cloud session's chat gets it onto the host**
(2026-10-11). Its sandbox has no `ssh` binary, its only outbound path is
an HTTPS proxy with a domain allowlist that does not include the game
host, a connection to port 22 is refused at the network layer, and the
harness refuses attempts to tunnel out or to add a git-carried command
runner as a containment escape. An SSH key, the dashboard token or
`chmod 600` on a key file changes none of that, so do not ask for them;
the owner pasted the key three times before this was written down. What
such a session can do is everything that lands by push, and it can
verify a staff action from the synced log. A staff command that has to
run on the host -- a PRESTORE, an ANNOUNCE -- is the desktop's job or
the owner's, in game.

**A cloud session has HTTPS only** -- no SSH, no key, no project memory;
this file is all it gets, and the sandbox's proxy will not let it reach
`timesofchaos.com` (or `toc.jeremybean.com`) either. It should edit, build both trees, run the
relevant test module, commit, and push straight to `main` after
`git fetch && git rebase origin/main` (no branch or pull request), then
check rather than assume:

- CI: `https://api.github.com/repos/jeremydbean/toc2026/actions/runs`
  (public, no auth).
- What is live: `log/deployed-commit` in git (the commit and when), and
  what the auto-deployer last decided and why: `log/auto-deploy.status`.
  The state sync carries both to GitHub within a minute, so
  `git fetch` and read `origin/main:log/auto-deploy.status`.
- Reports: the synced `area/bugs.txt`, `typos.txt`, `ideas.txt` and
  `log/toc.log` stand in for the host's, up to a minute stale. They
  carry player addresses, so filter IPs out of anything printed.

**Give the owner times in Atlanta local time** (America/New_York: EDT,
UTC-4, until the first Sunday of November, then EST, UTC-5) (owner,
2026-10-21). GitHub, the logs and `log/deployed-commit` are in UTC:
convert before reporting, and schedule check-ins with that in mind.

Recount world totals from the tools (`area_lint.py`, `merc --check-area`)
rather than copying a figure from a doc -- the baseline above was wrong
for a day because one was copied.

On the host: `/srv/toc/build` is the git checkout `toc-deploy` resets
and builds, `/srv/toc/current` the live tree it rsyncs into, units
`toc-game` and `toc-web`, plus `toc-state-sync`, `toc-state-sync-check`,
`toc-game-recovery`, `toc-auto-deploy`, `toc-game-probe` and
`toc-daily-backup`, all in `/usr/local/sbin`. `toc-deploy` installs the
newer copies of the first six, and the auto-deploy units, at the end of
every healthy deploy.
`toc-auto-deploy` keeps its state in `/var/lib/toc-auto-deploy`
(`attempted`, `last.log`); `journalctl -t toc-auto-deploy` has its
history.
The SSH user is **ubuntu** (the VM used `tocadmin`; that is history).

`wiki/disaster-recovery.md` is the one page to read when something is
broken: what is down, how to deploy, whether the backups are working,
and how to rebuild on a new machine.

**The automatic deploy waits for an empty game** (owner, 2026-10-20: do
not reboot while players are on). `toc-auto-deploy` asks the game for
its count of playing descriptors over MSSP (`toc-game-probe`, the same
question webadmin's `probe_game` asks) and holds a commit -- status
`holding <sha>: N player(s) online` -- until it reads zero, looking
again every ten minutes; it is not marked attempted, so the first empty
tick ships it. **A count nobody can read is not zero** (redesign,
2026-10-25): the probe answers a number, `down` (connection refused --
no game, so nobody in it, and the deploy goes ahead) or `unknown` (it
connected and got no count: a hung or half-started game, where players
may be stuck), and `unknown` holds the commit exactly like a count
above zero. It used to deploy on `unknown`. Recovering a sick game is
`toc-game-recovery`'s job, not a reason to push new code through it.
`tests/test_auto_deploy.py` plays the gate and runs the probe against a
live server and a silent listener. The host's copy of the script only updates at
the end of a healthy deploy, so the first deploy after this rule landed
had to be timed by hand against the synced login journal.
`toc-deploy` run by hand is the override, and it still warns and saves
everyone first. **A cloud session's override is `[deploy with players]`**
on a line of its own in any commit waiting to ship -- only when the owner asks to ship with
people on (owner, 2026-10-24: "ship now, just send the announcement
before reboot"). It lifts the hold and nothing else: CI still has to
pass (that is `[deploy now]`'s, for its own commit), players get a
minute's warning through the queue, then `toc-deploy`'s announce, save
and announce. A commit pushed only to carry the marker works. Like any
change to the script, it works from the deploy after the one that
installs it.

**A marker counts only on a line of its own** (`has_marker` in
`toc-auto-deploy`; blanks around it allowed). Anywhere in the message, a
sentence that merely named one was an order: on 2026-10-25 a commit body
saying "[deploy now] and [deploy with players] keep their meanings" was
read as both, and the game was restarted under a player it was holding
for. Never write either marker on a line of its own unless you mean it,
and when you only mean to name one in prose, keep it inside a sentence --
or in backticks, as here.

*Superseded for automatic deploys by the rule above; still how a deploy
by hand behaves.* **Deploy whenever the change is ready, connected
players or not.** The owner settled this on 2026-09-29: do not hold, do
not ask, and do not wait for an empty mud. By the time the stop is reached the update has
already been fetched, built and validated, and holding a validated
update until nobody is on is the worse failure -- the Pi's updater
waited up to fifteen minutes and then went ahead regardless, which is
the same answer taken slowly.

What is owed to whoever is connected is a **warning and a save**, in
that order, and `toc-deploy` does both before `systemctl stop`: an
announce, then `command|fsave` through the webadmin queue, which is
`do_forcesave` and writes every playing character, then a second
announce. The game saves on a clean shutdown as well; the explicit
save is the belt to that pair of braces, because a session's progress
is not something to lose to a restart nobody expected. The queue is
polled rather than read on write, so each step needs a moment before
the next one is worth sending.

**The host's copies of the deploy scripts are installed at the end of a
healthy deploy.** This used to say an install step ran before the
restart; there was none. A fix to `toc-deploy` or the state sync sat in
git while the VM ran the old copy, and on 2026-10-01 that old
`toc-deploy` -- which did not list `dpsboard.txt` as runtime state --
copied git's benchmark board over the live one on every deploy,
discarding the day's best runs. Now `toc-deploy` installs itself,
`toc-state-sync`, `toc-state-sync-check`, `toc-game-recovery`,
`toc-auto-deploy` and `toc-game-probe` from the build tree once the game
answers healthy, so a change to any of them takes effect on the deploy
that carries it, from the end of that run.

**The webadmin queue runs commands as a stand-in character with no
player data**, so anything that needs `pcdata` -- `dummy`, for one --
does nothing from it. Use it for `fsave`, `announce` and staff commands
that act on the world; do the rest in game.

`toc-deploy` exists because doing this by hand is how `area/custom.are`
went missing: it is tracked in git *and* listed in `area.lst`, so
treating it as a runtime file and excluding it left the game unable to
boot. **It is excluded now and seeded only when missing**, like
`area/built/` (audit, 2026-10-21): RSAVE writes builders' workshop rooms
there and the state sync carries it host to git, so git's copy is up to
a sync behind and copying it over the live one lost what was saved
since. A change to it is made in game. `tests/test_deploy_install.py`
runs the script's own rsync and seeding on synthetic trees.

**How `toc-deploy` fails** (`tests/test_deploy_failures.py`, stubbed): a
world that fails `--check-area` stops it before the game is stopped (the
check was piped into `tail`, and `/bin/sh` has no pipefail -- so was
`toc-restore`'s); the way back is made before the game is stopped,
and a deploy that cannot make it stops there with the game still
running; and any failure between stopping the game and starting it
rolls back through an EXIT trap. A stop that fails part way installs
nothing: both services are started again on the code they were running
and their health checked (`restart_unchanged`). `disrupted` says a stop
was asked for and `installing` that files may have changed; the trap
reads them in that order. Its exit status says how far it got -- 10
rolled back and healthy, 11 rolled back and still unhealthy, 12 new code
unhealthy and left alone, 13 nothing installed and the old code healthy
again, 14 nothing installed and not healthy, anything else stopped
before the game was touched -- and `toc-auto-deploy`'s status line says
the same.

**A rollback puts back code, never state** (redesign, 2026-10-25). The
way back is `/srv/toc/rollback-code-<stamp>/`, a copy of the live tree
made by `sync_code` -- the very function, and so the very exclude list,
the install uses -- with unchanged files hard-linked to the previous
snapshot and a `.snapshot-ok` marker written last; the two before it
are kept. Rolling back is `sync_code` from the snapshot over the live
tree, and rsync's `--delete` never removes an excluded path, so players,
corpses, notes, bans, max-load counts, `custom.are` and `area/built/`
stay exactly as the game left them. The tar of `merc src area webadmin`
it replaced held all of `area/`, runtime files included, so a rollback
rewound every note, ban and builder's room written since the deploy
began. `toc-deploy --rollback` restores the newest snapshot by hand
(`TOC_ROLLBACK_SNAPSHOT` names another) after an exit 12.
`tests/test_deploy_install.py` runs snapshot, install and rollback on
real trees and checks every piece of state survives.

**A rollback names the code it put back** (review, 2026-10-26: it left
`log/deployed-commit` naming the code it had removed, so recovery would
have rebuilt that and the auto-deployer thought it live). The install
writes `.code-revision` in the live tree -- `<commit> <sha256 of merc>`;
`sync_code` never copies it or `.snapshot-revision` -- and a snapshot
records the running tree's identity as `.snapshot-revision` before its
`.snapshot-ok`, only when it is a full commit id and the merc beside it
is the binary it was written with (`code_identity`). Rollback writes the
snapshot's identity to both places (`put_file`: aside, then renamed),
healthy or not, since recovery rebuilds what the record names; a legacy
snapshot or a copy that did not finish is recorded as `unknown`, and
both `toc-auto-deploy` and `toc-game-recovery` then wait for a person.
The commit rolled back from is appended to the auto-deployer's
`rolled-back` list (`TOC_AUTO_DEPLOY_STATE`), which holds it and its
ancestors until newer code lands. `toc-game-recovery` refuses to build
when the tree's `.code-revision` and the record disagree, and keeps the
identity's checksum current when it swaps the binary (`note_binary`).
`toc-restore` writes the identity too. `tests/test_deploy_rollback_identity.py`
runs three real deploys, rolls back to the newest, an older and a legacy
snapshot, and asks both scripts what they would do after each.

**Healthy means the game answered, not that a port opened.** The game
binds its port before it loads the world (`init_socket`, then
`boot_db`), and the dashboard's `"merc":true` is only a TCP connect, so
the old check passed for a game still booting -- or hung while it did.
`healthy()` now also asks `toc-game-probe` for a count, which only the
running game loop gives, and waits up to ninety seconds for it.

**Recovery rebuilds what is live, never the tip of main.**
`toc-game-recovery`'s second stage used to fetch `origin/main`, build it
and install the binary -- untested code, shipped because the game was
down. It now rebuilds the commit in `log/deployed-commit`, and with no
record there builds nothing and says it needs a person. Newer tested
code reaches a down game through `toc-auto-deploy`, which deploys when
the probe says `down` (`tests/test_game_recovery.sh`).
**`toc-game-recovery` takes the deploy lock** (`/run/toc-deploy.lock`,
non-blocking, after its own) and leaves the game alone while a deploy
holds it: a deploy stops the game on purpose and builds in the tree
recovery would reset.

**It runs on Always Free resources in a Pay As You Go account** (since
2026-11-29, when the trial's end stopped the instance -- see "The Oracle
stop of Nov 29, 2026" below). Pay As You Go is what exempts an idle Always
Free instance from being reclaimed; within the free allowances it costs
$0. A host loss would lose nothing anyway: the state sync (above) and
`toc-restore` rebuild the game on a fresh box -- Oracle, Linode, anything
Debian-family -- in minutes, so a host loss here is an outage, not a data
loss. That is the whole point of the backup design.

**The old deploy appliances are gone** (removed 2026-11-11, with
`zStartup/`, `archive/`, the Pi and Hyper-V wiki pages and the dashboard's
"Update ToC" button). The Pi advanced its checkout with
`git merge --ff-only` (a tracked file the game rewrites would block that
merge). Neither the VM nor
Oracle works that way: `toc-deploy` resets the build tree and rsyncs it
over `current/`, and live state travels through the GitHub sync above.
Do not resurrect the Pi updater, `toc.local` or
`/run/toc2026/update.request` against any current host.

## Watching A Player

`log <name>` sets `PLR_LOG`, and what it records is the point of the
feature: somebody is watching that character because of a suspected bug
or a suspected cheat.

Two things it used to get wrong, both found by reading the first
session anyone captured. All ten directions are `LOG_NEVER`, so every
step wrote a line with nothing after the colon -- **82 of 296 lines**.
And an unrecognised command was not logged at all, because the write
sat inside `if ( found )`, although a command the game refused is
exactly what a cheat hunt wants to see.

`LOG_NEVER` was doing two unrelated jobs: *too noisy for the global
log* (movement) and *must never be written down* (`password`,
`resetpwd`, `delete`). Only the second is a rule, and reading both off
the one flag was itself the second bug: `command_hides_arguments()` in
`interp.c` now holds the secrecy list -- `password`, `resetpwd`,
`delete`, `delet`, `remort`, whose syntax is
`remort <password> <class> <guild> <race>`, `pkill` (confirmed with the
password; missing until 2026-11-30, so a watched player's PKILL line was
logged whole) and `alias` -- while `LOG_NEVER` goes
on meaning only "keep it out of the global log". Before that split,
every step a watched character took logged
`south (arguments withheld)`, claiming something was hidden where
there was nothing to hide and burying the handful of lines where
something really was: 800-odd of them in one session. The watched
write also has to happen **before** `logline` is blanked, or movement
loses its argument the way it originally did. For a watched
character `interpret()` now records every command with the room vnum,
refusals included, and for the second kind logs the command's **name
with its arguments dropped** -- so a password change is visible and the
password never is.

Recording refused input means a password typed at the wrong moment can
reach the log. That is the cost of the feature doing its job; the logs
are already handled as sensitive.

**Every player is watched by default** (owner, 2026-10-04, while the
changes settle): `fLogAll` starts true, and `player_is_watched()` --
flagged by name *or* covered by LOG ALL -- is the one test, used by
`interpret()`, `watch_log` and `char_to_room`. For a character watched
only by the default, `command_is_private()` withholds the words of
TELL, REPLY, GTELL, NOTE and the commands that read them back: `log/` is published, and AGENTS' rule on private
messages holds. One flagged with LOG <name> is recorded in full.

**A watched line names no room the black market dealer or the treasure
goblin stands in** (`room_hides_from_log()` in `interp.c`; the room is
written `-`, and an arrival into or out of such a room names neither).
Their own lines never logged where they are now, but every player is
watched, so a buyer's `buy cake` beside the room vnum published him all
the same (review, 2026-10-21). A new line that writes a room must go
through `watch_room_tag()` or ask the helper.

**`watch_log(ch, fmt, ...)`** is the hook for everything a command log
cannot see. It returns immediately unless that character carries
`PLR_LOG`, which is one bit test, which is why it can sit somewhere as
hot as `char_to_room`. Add to it rather than open-coding another
`log_string` behind an `IS_SET(ch->act, PLR_LOG)`; every line it writes
carries the room vnum in the same shape, so one grep finds a whole
session.

It is wired where a bug or a cheat shows itself:

- `char_to_room` -- where they ended up. A portal, a teleport or a
  recall ring moves a character with no command to account for it, so
  the command log alone cannot reconstruct a route.
- `advance_level` -- `level 34 -> 35`, and whether it was an advance or
  a restore.
- Every purse change -- `adjust_coin_balance` (picking up, looting,
  splitting, giving), `gain_copper`, `spend_copper` and `add_money`.
  Coin from nowhere is the oldest exploit there is. Until 2026-10-08 only
  `gain_copper` was watched, and three weeks of watched play logged no
  coin at all: nothing players do much goes through it.
- `raw_kill_internal` -- both sides of a death, so a death has a cause
  and a kill has a victim. Not `raw_kill`: `damage()`, every ordinary
  combat death, calls the internal one directly, and with the hook in
  the wrapper not one combat death was ever logged.
  `tests/test_watch_log_events.py`.

Staff actions that change shared state should reach `log_string` and
not only `wizinfo`: wizinfo tells whoever is online at that moment and
nobody afterwards, which is no use when the question is asked a week
later. `REPORTS CLEAR` does both.

## The Play Journal

`src/playlog.c` (owner, 2026-10-21: "really advanced logging for players
who play to help identify potential bugs through gameplay"). The watch
log says what a player typed; the journal says what happened, in columns
`tools/log_report.py` reads:

- **`log/play.tsv`**, tab-separated: epoch, kind, name, level, room,
  area, then the kind's fields. `cmd`/`refused`: position, hp%, ms,
  fight, command, args, and the first `PLAY_REPLY_LINES` (3) lines the
  game answered, joined with ` // ` -- not `|`, which SCORE and every
  boxed display draw with -- skipping lines of nothing but rules and
  borders. `bug`: the BUG message and what was running. `anomaly`: what
  and the numbers (hit points over max also says what the maximum was a
  tick ago). `report`: BUG/TYPO/IDEA, the text, hp, the last
  `PLAY_RECENT` commands. `session`: at QUIT, link loss and shutdown,
  what the sitting came to, then `coin: loot 3p, quests 162p, ...` --
  the session's coin by source -- and (2026-11-05) two more columns:
  `spent on: stash 1550p, heal 5g` (each loss by the character's own
  command, else what `playlog_coin_as` named, else `other`) and
  `exp: kills +12034, flee -10, capped:kills +900` (`playlog_exp`, from
  every way out of `gain_exp` and the two exchanges outside it; a caller
  names the source with `playlog_exp_as` just before -- kills, death,
  flee, recall, drained, skill use, exchange -- and every `gain_exp`
  spends it; a gain refused at level 50 or the remort cap is
  `capped:<source>`). Each tally keeps `PLAY_TALLY_KINDS` labels, the
  last `other`; a new `gain_exp` caller names its source. Trimmed past `PLAY_JOURNAL_MAX` lines to the newest
  `PLAY_JOURNAL_KEEP`, like the channel journal; the whole of `log/`
  reaches git with the state sync and CI ignores it.
- **play.tsv, progress.tsv and hyrule.tsv share one writer**
  (`telemetry_append`, `TELEMETRY_LOG` in merc.h; review, 2026-11-12: a
  row that never reached the disk was counted as written and nobody was
  told). A row is formatted whole and written with one `write()`; a short
  write is cut back off the file (`ftruncate`), so the next row never
  lands on a torn one. Only rows that reached the file are counted
  (`rows`); one that did not is `lost`, and toc.log hears of it at most
  once a minute (`TOC_TELEMETRY_REPORT_SECS` for tests): "Telemetry:
  log/progress.tsv: N rows not written since the last report (why); M rows
  counted in the file", and "writing again" once it recovers -- never the
  row. The trim is one sequential pass in 64K blocks, counting from the
  start only when the count is unknown (the first row after a boot),
  refuses a file that is not regular (`/dev/full` reads zeros for ever),
  never replaces a file holding fewer rows than counted, logs "trimmed
  from N to M rows in X ms", and after a failure waits a minute instead of
  rescanning the file every row. A new telemetry file uses the writer
  (`tests/test_telemetry_writes.py`). Rows a trim cuts are in git: the
  state sync commits `log/` every minute and a trim comes every
  `max - keep` rows, so no aggregate file is kept.
- **`interpret()` is now a wrapper** round `interpret_body()`: it times
  the command, snapshots `d->outtop`, and after the body finds the
  descriptor again (QUIT frees it) before reading the answer from
  `d->outbuf`. Only the outermost call for a player is recorded, so AT,
  FORCE and ORDER do not double up. `play_note()` in the body is where
  the command, its shown line and its privacy are decided: **a private
  or password command's words and answer are never written, watched in
  full or not, and an unknown word is written alone** -- `log/` is
  public, and a password typed at the wrong moment is an unknown word.
  A room holding the dealer or the goblin is `-`. **A command whose
  answer can hold somebody else's private words is private too**:
  HISTORY and REPLAY read tells back, and once the journal kept three
  lines of an answer, `history tell` published a tell (audit,
  2026-10-22; `command_is_private`, `tests/test_playlog.py`). A new
  command that shows tells, notes or anything else said in private goes
  on that list.
- **Every `BUG:` line says what was running** -- whose command, which
  room, or the update phase (`playlog_phase`, set in `update_handler`)
  -- and lands in the journal too. Not at boot, where FILE/LINE says it.
- **`log/crash.log`**: `playlog_boot()` (after `boot_db`) opens it and
  installs a handler for SEGV, BUS, FPE, ILL and ABRT that writes the
  last `CRASH_RING` commands and the phase with `write()` only, then
  re-raises. Nothing in the handler may call stdio, malloc or
  log_string. It is not installed under AddressSanitizer, whose report
  is worth more. `tests/test_playlog.py` crashes a live server with
  SIGSEGV and reads the file.
- **Coin by source** (`playlog_coin`, owner 2026-10-22). The four
  purse functions -- `adjust_coin_balance`, `spend_copper`,
  `gain_copper`, `add_money` -- report every change: a pile picked up,
  looted or handed over is loot; otherwise the command running for that
  character decides (AQUEST quests, SELL sales, the casino's commands
  gambling), `playlog_coin_as("dailies")` around a payment names it, and
  anything else is other. Every loss is spent. DEPOSIT, WITHDRAW,
  CONVERT and BALANCE move coin within the character's wealth and are
  left out. A new purse function must call it too.
- **Watch-log lines a command log cannot show**: `affects off: titanic;
  max hp 5474 -> 924; hp 5474 -> 924` from `char_update`'s expiry, one
  line a tick, after the clamp; and `quest assigned: kill <mob> (mob N,
  level N) in <area file>, N minutes, ordinary|rush|emergency|daily`
  from `quest_log_assigned()` -- the area, never the room.
- **Anomalies** (`playlog_tick`, from `char_update` each tick): hit
  points far over max, negative coin, practices or trains, fighting
  nobody or across rooms, and -- not for staff -- level past the remort
  cap, more than three levels of experience or two thousand kills of
  coin in one tick. One line per kind per player per ten minutes, to the
  journal and to toc.log as `ANOMALY:`.
- **Outcomes, truncation and state** (review, 2026-11-03: a known
  command that failed inside its handler read as an ordinary `cmd`, and
  53 SCORE rows in a day held only the header). `cmd`/`refused` rows
  carry two columns after the reply, so a reader that stops at the
  reply reads them all: the outcome a handler gave with
  `playlog_result(ch, result, reason)` -- `success`, `refusal`,
  `partial`, `failure`, `pending` or `uncertain`, then a short reason
  (`refusal:frozen`, `failure:owner-save`), `-` when none was given --
  and `+` when the reply kept is only the start of what was said.
  `playlog_outcome(ch, op, result, reason, op_id, detail)` adds an
  `outcome` row: the op, result, reason, the recovery ledger's
  operation id (or `-`) and the before/after numbers as key=value words.
  Wired at STASH TAKE, SPLIT, REPAIR, quest completion, the craft audit,
  PRESTORE's gives and ACCEPT (quest completion's detail names the kind
  -- ordinary, rush, emergency, daily -- the points `offered` to the
  gamble, the coin, one `kill` at the questor's level, the streak, level
  and target vnum, so a quest's pay reads in kills); a frozen-trade refusal sets
  `refusal:frozen` or `refusal:other-frozen`. SCORE writes a `state` row
  of the sheet's numbers (`playlog_state`). Never put private words,
  addresses or a hidden room in a detail.
- **Wizinvis staff leave no trace in the journal** (owner, 2026-11-09).
  `play_hidden()` -- a player with `PLR_WIZINVIS` -- makes
  `journal_write` and `progress_write` write nothing: no command, state,
  outcome, craft, item, death, session, report or anomaly row and no
  progress line, named or anonymous. Where a row is about something else
  the name and room go too: a BUG line's context says "during a
  command", and a stall row's slowest command is not theirs. **Their
  commands are not kept at all** for later (review, 2026-11-09): not in
  the crash ring, nor in the recent commands a BUG/TYPO/IDEA report
  carries once they are visible again -- a blank name left the words,
  which can name somebody or a room. A new journal writer passes the actor to
  `journal_write` and never `NULL` for a hidden one. The watch log in
  `toc.log` keeps its own rules (`tests/test_playlog.py`).

- **Deep bug rows** (2026-11-05: what players report and nothing wrote
  down). `stall`: a pulse past `STALL_MS` (250, one pulse) -- the total,
  the slowest stretch (`input`, one of update_handler's phases, `output`)
  and the slowest command, players online, and how many stalls the
  `STALL_QUIET` minute left out; update_handler times its phases with
  `playlog_phase_enter()`, never by setting `playlog_phase`, and the game
  loop calls `playlog_pulse_begin`/`_end` around the pulse. `death`: a
  player's death from `raw_kill_internal` -- the killer (`mob <vnum>
  <short>`, `player`, `self`, `none`), then key=value words: the last
  blow (`playlog_blow`, recorded where hit points come off in `damage()`)
  with the hit points before it and its age, the biggest blow of the last
  minute, max hp, foes on them, wimpy, a death-trap room, sanctuary,
  linkdead, and last `cause=` -- `playlog_how`: the victim's command,
  another's, a reason (`puzzle-trap`, set around the manipulation trap's
  kills) or the phase. A blow older than `PLAY_DEATH_BLOW_SECS` (60;
  `TOC_PLAY_DEATH_BLOW_SECS` for tests) is written as none (`last=0 -
  hp_before=0 from=0 age=-1s`), and the burst past `PLAY_BURST_SECS` as 0
  (players' logs, 2026-11-23: a puzzle trap's death named a trip from
  fifteen minutes before; `TrapDeathTests` in
  `tests/test_playlog_deep.py`). A new way of killing a player with no
  killer sets a reason around it. `item`: an object a player held, at any depth, leaving the
  game through `extract_obj` (`playlog_obj_gone`, asked before it is
  taken from its holder) -- vnum, short description, type, level, worn,
  timer, condition, what was inside, and why: the holder's command,
  another's (`<cmd> (another's)`) or the update phase. Quitting frees a
  player's things through `extract_obj_player`, which never asks, so a
  row is a real loss; food, potions, pills, scrolls, coin, herbs,
  components and cakes are left out. `outcome` `quest-failed`
  (`timeout` or `abandoned`): the kind, target, how many of it the world
  holds (`alive=0` is a quest nobody could finish), its area and whether
  the questor was in it, and the streak. `tests/test_playlog_deep.py`.

- **`log/progress.tsv` is the balance feed** (2026-10-22; rebuilt
  2026-11-10, owner: "log everything in a way that'll allow you to balance
  the game learning from players who play"). Numbers and vnums only: the
  character's **serial, never a name** (the file Id before 2026-11-12,
  below 65536 and shared by some characters -- such old rows can merge
  two; see Characters Are Known By Serial), the **area file, never a room**,
  nothing typed or said; immortals by level (`IS_IMMORTAL`, never trust:
  owner, 2026-11-12, a mortal trusted with staff commands is a player and is
  counted), wizinvis
  players, the dealer and the goblin write nothing. The common columns
  are epoch, kind, serial, level, class, remorts, hp%, mana%, foe vnum and
  level, area file; the layouts are in `progress_write_raw`'s comment in
  `src/playlog.c` and `webadmin/balance.py`'s docstring. Kinds:
  `engage` (a mobile entering a fight with a player, from `set_fighting`:
  the encounter id `<boot>-<n>`, both sides' hit points and mana, the
  group and pets in the room, a coarse gear tier, buffs -- **and what
  CONSIDER would have said, unasked** (`consider_predict` in
  `act_info.c`, the same function CONSIDER speaks from; owner: every
  fight held to it, whether or not the player asked)); `slain` (**one
  per mobile death** that credits anybody, from `group_gain` before the
  rewards -- the review of c7101e78 found a group kill counted once per
  member -- with the encounter's ms, blow or instant, player or pet,
  players and pets, and the mobile's own ledger, kept on the mobile in
  `damage()` so a melee of several foes is never one total: hit points
  that came off it, of them by pets and by spells or skills, what it took
  off players, the rounds it fought, players' melee swings and those that
  took hit points); `reward` (one per player paid: the old kill row's
  columns, then the kill id, foes on them at the kill -- the player's own
  ledger is the whole melee's when that is more than one -- gear tier and
  hp/mana at the fight's start; a member who never struck writes a zero
  ledger); `flee`/`death` (how much of the foe was left, its max hp, the
  fight's cost, the encounter id); `drop` (what `make_corpse` put in the
  corpse, `vnum:source` -- carried, guardian, ganon, enemy, holiday,
  event -- through `corpse_tag_source`); `loot` (anything a player takes
  out of a mobile's corpse, at any depth, from `get_obj`, joined by the
  corpse's `kill_seq`: coin gross, before an autosplit, which is a
  transfer); `consider` (a typed CONSIDER's prediction); `fled` and
  `parted` (2026-11-14: 35 of the first 125 encounters had no outcome).
  **Every encounter ends in a row** -- slain, flee, death, `fled` (the
  mobile ran, from `do_flee`) or `parted` (its fight stopped otherwise,
  from `stop_fighting` through `progress_fight_stopped`; never for a
  mobile not awake, whose death is the slain row) -- unless it is still
  going or died crediting nobody. **A chase is one encounter**
  (`progress_resume`): a mobile back in a fight with the same player
  within `ENC_RESUME_MS` (two minutes) of its last stopping, healed or
  not, carries on the encounter -- id, ledger and start -- with no second
  engage, so the kill is held to the prediction made before the first
  blow; a slain row wins over a `fled` or `parted` for the same id.
  `tests/test_progress_log.py` chases a fled guard down. Rows before
  2026-11-10 are legacy `kill` rows, one per member: readers count each as
  1/members of a kill and say so. `webadmin/balance.py` joins them into
  per-kill records and per-mobile figures (kill-time quantiles, xp per
  combat minute offered and accepted, xp an hour with the time between
  kills -- `cycles()`: the seconds since a character's previous second
  with a kill, shared among that second's kills, since the journal stamps
  whole seconds and two kills a second read as one before (review,
  2026-11-12) -- coin and gear generated against looted, hit point cost from the
  mobile's ledger, flee and death rate, hit rate, spell share, farming),
  sliced by player level band, solo/group, class and gear tier, and
  compared within five-level bands: generous, poor, risky, rich, farmed
  and **gaps** (fewer than three comparable, reachable choices).
  `tools/balance_report.py` prints it with manual proposals (nothing is
  edited; 2026-11-15: a "poor" mobile whose killers' median level is more
  than `OUTLEVELLED` (5) above it is `outlevelled` -- xp_compute's level
  gap, no change proposed -- and a band with fewer judged mobiles than a
  gap asks for says "too little data"); `tools/consider_audit.py` holds CONSIDER to the fights;
  `/api/leveling`, the website's leveling guide and the Oracle use the
  measured figures from players within five levels when `balance.near`
  trusts them (`MIN_KILLS` by `MIN_CHARACTERS`), and the model, calibrated
  by them, as a labelled fallback; the guide leaves out Hyrule's
  guardians and areas no route reaches and names a Hyrule dungeon's
  prerequisites. The Gear Finder carries `seen_drops`. Trimmed past
  `PROGRESS_MAX` to `PROGRESS_KEEP`. `tests/test_progress_log.py`,
  `tests/test_balance_log.py`.
  **The dashboard reads the feed as it grows** (review, 2026-11-12: a
  full reparse after every row, ~0.35 s on a 40,000-row feed, on the event
  loop). `balance.load` keeps one `_Engine` per file: an unchanged file
  is the last answer; growth is read from where the last read stopped and
  only the mobiles the new rows touch are figured again; another inode
  (the trim's rename), a shorter file, a first or last 64 bytes not as
  read, or a row rewriting a kill or encounter already read starts again
  from the beginning. An unterminated last line is carried, never read.
  The answer must equal `compare(summarize(text))` for the same complete
  lines -- same functions, same order -- and `tests/test_balance_cache.py`
  holds it to that and to the pre-change reader's digests. One lock: calls
  together share a parse. Async routes call `await
  balance.load_async(...)` and pass the result to `near`/`seen_drops`,
  never a path, so no parse runs on the event loop. **A band's gap counts
  reachable equal choices only** (`balance.band_choices`), in
  `proposals()` and in the report's text and `--json` alike; the JSON
  reads the world unless `--no-names` (`tests/test_balance_report_gaps.py`).

- **More journal rows** (2026-11-10, owner: log everything so a lump of
  coin can be traced in minutes): `coin` (every purse change: amount,
  source, command, from where, wealth after; bank interest), `got` (every
  object reaching a player: vnum, name, type, level, cost, command, from
  where -- `playlog_from` names the giver, the shop or the container, and
  a wizinvis giver is "someone"), `level`, `area` (with the time spent in
  the last), `achieved`, `skill` and `quest` rows in `log/play.tsv`;
  `tools/log_report.py`'s activity section reads them
  (`tests/test_playlog_activity.py`).

- **Encounters** (`src/encounter.c`, owner 2026-11-13: "see how often
  players are coming across them ... and which ones they choose to pick up
  or move past"; beta balance wants as much real play data as it can get).
  Rows in `log/play.tsv`, columns in the file's header comment and in
  `log_report.py`'s `ENCOUNTER_KINDS` comment. Herbs, components, eggs, area
  maps and coin on the ground (`life_kind`) are followed one by one: a stint
  on the ground starts in `obj_to_room` (`encounter_obj_floor`: a fresh
  `enc_id`, the time, source `dropped` under a command, else `world`) and
  ends in `obj_to_char`/`get_obj`'s room branch (`encounter_obj_held`: a
  counted player's `picked`, or `cleared` by a mobile or staff),
  `obj_to_obj` or `extract_obj` (`encounter_obj_off_floor`: `cleared`),
  or a day unfound (`moved`, `encounter_obj_moved`; see Scattering Things
  Into The World).
  `laid` comes from the scatterers (`encounter_laid`: `component_scatter`,
  the egg hunt, a goblin's spill), `spotted` from do_look's room view
  (`encounter_room_seen`, arriving or LOOK, only standing in the room --
  clairvoyance borrows `in_room`), once per player per stint (a ring of
  `ENC_RING` ids in `pcdata->encounter`, memory only, freed by
  `encounter_free`), and `passed` when that player looks at another room or
  ends the sitting with it still lying there unpicked. The rare visitors
  (`rare_kind`: dealer, goblin, cartographer, holiday bosses, the black
  dragon, Hermie) get `rare-seen`, `rare-acted` (`encounter_fight`: fought
  or attacked; `black_market_record`: bought) and `rare-passed`. Every
  mobile seen against fought -- and, of those, attacked first, when no
  command of the player's started the fight (`playlog_own_command`) -- and
  every takeable floor object seen against taken are counted per sitting
  and written as `sightings` rows at its end (`encounter_session_end` from
  `playlog_session`). A `census` row every `ENC_CENSUS_SECS` (15 minutes,
  `TOC_ENCOUNTER_CENSUS_SECS` for tests) while anybody plays. Staff by
  level and wizinvis players are never counted. The report's `==
  encounters` section reads it all (`tests/test_encounter_log.py`). A new
  scatterer calls `encounter_laid` after its `obj_to_room`; a new way off
  the ground goes through one of the three hooks. **Privacy** (review,
  2026-11-13): a `cleared` row is not written while a wizinvis player's
  command runs (`playlog_hidden_command`) -- it named the room and "staff"
  -- and the `passed`/`rare-passed` rows about a room the dealer or the
  goblin stands in, written once the player has walked on, carry no room
  either (`playlog_row_unplaced`): the room walked into is one exit from
  him (`EncounterPrivacyTests`).

- **`log/hyrule.tsv`** (`src/hyrulelog.c`, owner 2026-11-10: Hyrule
  logged heavily for balance and trends). Columns: epoch, kind, name,
  level, remorts, class, room, zone (`over`, `L1`-`L9`, `out`), then
  key=value words -- add a field at the end, never rename one. Kinds:
  `enter`/`leave` (from `char_to_room`, `hylog_moved`; a leave carries the
  seconds spent; a session's end closes the zone), `gate` (a refusal said
  aloud, not one met mid-flight), `seal` (`trigger_puzzle_manipulation`),
  `got` (any Hyrule object reaching a playing mortal, from `obj_to_char`,
  with the command that brought it), `claim` (`secret_set`), `engage` (a
  guardian entering a fight, from `set_fighting`, with every mortal in
  the room: levels, classes, hit points, buffs), `guardian-down`, `flee`
  and `death` (the foe's health left -- the number that sizes a
  guardian), `cleared`. Mortals only, by level (a trusted mortal is
  logged; owner, 2026-11-12): immortals and wizinvis are never
  written. A field holding a name is `obj_name`/`foe_name`, never `name`,
  and no field is `level`: the reader keys words beside the columns.
  `how` comes from `playlog_how()`. `tests/test_hyrule_log.py`; the
  report's `== hyrule` section reads it.

- **Every row says why, never an update phase** (2026-11-22: the report
  listed all eight Triforce pieces as found by one player in one second --
  they were Trentlin's own, taken back from his corpse -- and a death read
  "(mobile_update)", a login "(game loop)", a thief's robbery "spent").
  `playlog_reason(why)` names the cause around the code that moves a thing
  or coin with no command to explain it, and returns the old reason to put
  back: `own-corpse` and `own-bag` (get_obj from the character's own corpse
  or carried container), `autoloot`, `autogold`, `death` (raw_kill's
  extract), `login`, `walkto`, `guardian-key`, `stolen` (spec_thief, with
  `playlog_coin_as("stolen")` and `playlog_from` the thief). A phase still
  shown is written without `_update`. A new way of moving things or coin
  outside a command names its reason. Hyrule's `got` row carries
  `from=` (`playlog_from_where`), `flee`/`death` `foe_hit=`/`foe_max=`
  (the percentage read 0 at 40 hit points), `crumbled` `of=` (whose
  dungeon's things: `dungeon=` is where the player stood); the play
  journal's death row `burst=`/`burst_secs=`, what came off in the last
  `PLAY_BURST_SECS` (10). `log_report.py` counts a corpse or bag taken back
  apart from what was found, old rows by `from=corpse of <name>` in
  play.tsv (`own_corpse_gets`, `is_recovery`). `tests/test_log_reasons.py`.

`tools/log_report.py` prints the slowest commands, what the game said no
with (grouped by command and answer -- the cheapest way to find a command
that confuses players), **help that did not help** (HELP X, then X refused
within ten minutes -- it found HELP HEROQUEST teaching commands that did
not exist), repeats outside a fight, events collapsed to one line a kind
with a count (the goblin's drift was 275 lines in two days), quests
assigned by area and kind, anomalies with the buff that wore off just
before, BUG lines with context, reports with their commands, sessions
with their coin by source and crashes. The morning routine runs it.

## The Diary

`src/diary.c` (owner, 2026-11-12: "a diary feature that uses the player
logging system to allow players to see their daily progress and what they
did each day"). DIARY is today, DIARY YESTERDAY, DIARY <yyyy-mm-dd>, DIARY
LIST (a line a day, newest first); staff (`is_staff`, by level) add a
name, `DIARY <player> [list|yesterday|date]`, refused by rank as
`rank_protects` asks (from the file's `Levl`/`Tru`/`Creator` when the
player is not in the game). `tests/test_diary.py`.

- **The journal's hooks feed it.** `playlog_coin` (gained by source,
  spent by what it went on), `playlog_bank` (interest), `playlog_got`,
  `playlog_level`, `playlog_moved` (time in each area), `playlog_skill`
  and `playlog_exp` (never a capped gain) call `diary_*`; beside them
  `group_gain` calls `diary_kill` for every player a kill pays (a boss
  row of the achievements, a Hyrule guardian, a holiday boss, the goblin
  or the black dragon is named), `raw_kill_internal` `diary_death`,
  `achievement_unlock` `diary_achieved`, the three close calls
  `diary_close_call`, and quest completion `diary_quest_done` (a daily's
  points at once; an ordinary quest's when AQUEST GAMBLE settles them,
  `diary_quest_points`). A new journal writer for something a player would
  call progress feeds the diary too. It never reads the journal.
- **Its own file, never the player file.** Today's page is
  `pcdata->diary` (heap, freed by `free_char`), made on a playing
  character's first event of a sitting (`diary_login` from the nanny,
  `diary_tick` from `char_update`) and loaded from the file when they
  played earlier that day; `save_char_obj` writes it (`diary_save`) when it
  changed, so it reaches the disk with every save and at QUIT. The file is
  `#DIARY 1`, then per day `Day yyyy-mm-dd`, `Played`, `Level from to
  gained`, `Exp`, `Kills`, `Deaths`, `Close`, `Quests n pts`, `Dailies n
  pts`, `List <list> a b <name>` rows and `More <list> n`, ending `End`, and
  `#END`; written to `<Name>.tmp` and committed by `temp_file_commit`,
  keeping the newest `DIARY_DAYS` (30). The reader takes whole records only
  (a torn last record is dropped, an over-long line skipped whole, numbers
  through `parse_long`). `player/diary/` is synced with `player/` and
  excluded from deploys with it; its name is lowercase and a directory, so
  nothing that lists characters reads it.
- **A day is the holiday calendar's** (`holiday_date`: the host's
  localtime, or `TOC_DATE`/`TOC_DATE_FILE` in tests). The page turns the
  moment any hook or tick sees the date change: the old day is written and
  the new one begun, while playing.
- **Mortals only, and nobody else in it.** `diary_keeps`: not an immortal
  by level (a trusted mortal keeps one; owner, 2026-11-12), never wizinvis, file read whole -- so a wizinvis immortal leaves
  no page. A page names no giver, no player killer ("another player", or
  "unknown causes" for an unseen immortal), no room (an area, by
  `quest_area_name`, is the finest place: the dealer and the goblin are
  never placed), nothing said or typed.
- **Moving one's own things is not gaining them**: `get_obj` from a
  container the character carries or their own corpse, and STASH's own
  withdrawals, run inside `diary_own_move(true)`. Food, potions, pills,
  scrolls, coin, herbs, components, cakes, corpses, trash and Hyrule's
  bombs are never listed.
- **The name moves with the character**: RENAME moves the file
  (`diary_rename`), DELETE sets it aside as `<Name>.deleted-<epoch>`
  (`diary_retire`) and a new character finding an old diary under its name
  sets it aside as `<Name>.old-<epoch>` (`diary_login`): nothing is read as
  somebody else's, and nothing is destroyed. The archive leaves it where it
  is. In the command table DIARY sits after DIAGNOSTICS, so staff's DIA is
  unchanged; DI is still DIRT.

## Hermie

`spellup` places her; `buff` is how a player asks. She is modelled on
the healer at the pit -- `do_heal` in `src/misc.c` -- except that she
charges nothing, so `buff` sits at level 0. Speech still works and goes
through `spellup_listen()`, the same path as the command, so the two
cannot drift.

`SPELLUP_RESTORE` entries fill a pool outright rather than casting the
spell behind it. The watched session showed why: `refresh` and `heal`
hand out a slice, so a player topping up said `22` nine times in three
seconds and `23` nine times in two, and **every one of them
succeeded**. A free service standing in the temple can simply fill the
pool.

**Her menu has to fit one screen, and that is a correctness rule, not
a taste one.** `page_to_char` stops at "[Hit Return to continue]" and
the next thing the player sends is consumed as that return -- so a
menu that pages silently eats the command after it, and the player
sees their buff simply not happen. Hers ran to three screens (one
spell per line, its full name beside it, and "free" written forty
times) and cost two tests before anyone noticed it was the product.
It is three columns of keywords with the groups on one line now, and
`tests/test_spellup_mob.py` asserts both that it does not page and
that the next command lands. If you add to her list, take something
out of the layout.

Two things the compact version must keep saying, because they are the
whole point of her: that it is **free**, and how long a buff lasts.

Only spells with a real `spell_fun` and a character target belong on
her list. `iron skin`, `psionic armor`, `psychic shield`, `mindbar` and
`levitate` are all `spell_null` -- the same dead-registry state
`dshield` and `baura` were in -- and `detect poison`, `identify` and
`haven` target an object or an exit. `spellup_grant` refuses a
`spell_null` politely, but listing one is advertising nothing.

## Remort Gifts

A remort taken at level L leaves the character with `L - 53` remorts,
so the count and the level are not the same number and the code gates
on the count. They are named rather than written as bare integers:

| count | level | gift |
| --- | --- | --- |
| 1 | 54 | no hunger or thirst |
| 2 | 55 | psionics -- one power from each of four disciplines |
| 3 | 56 | `REMORTS_FOR_LONG_IDLE`, `REMORTS_FOR_BIG_PACK`, `REMORTS_FOR_EXTRA_PSI`, `REMORTS_FOR_SURE_RECALL` |
| 4 | 57 | `REMORTS_FOR_SHADOWMELD` -- the skill at `SHADOWMELD_GRANTED_AT`, and a third power each |
| 5 | 58 | every psionic power, no carry limit, a free choice of class and guild |

`REMORTS_FOR_BIG_PACK` is read by `remort_carry_multiplier()` in
`handler.c`, which doubles both `can_carry_n` and `can_carry_w`. It sits
below the `num_remorts >= 5` branches that lift the limits outright, so
the ladder stays monotonic.

**Psionics stack, and that costs a persisted field.** A remort wipes
`learned[]` wholesale, so re-granting from the sets alone redealt the
hand and could take a discipline a player had spent a life with.
`pcdata->psionic_known` is a comma-separated list of canonical skill
names, saved as `PsiKnown` under **case 'P'**, and `grant_psionics`
re-learns everything in it before awarding anything new. The per-set
target is `num_remorts - 1`, so the third remort holds two of each and
the fourth three. The `is_final` branch is checked **ahead of** an
immortal `grantpsi` spec: the last life gets all 17 whatever else was
asked for. `psionic_sync_known()` seeds the list from `learned[]` when a
player file is loaded, so characters who earned powers before the field
existed keep them across their next remort.

Hunger and thirst are moot in practice: `gain_condition` returns early
for anyone at `LEVEL_HERO` or above, and a remorting character is 54 or
better. A 2018 note complaining that the last remort carries none of
the earlier gifts was checked in 2026-09 and needs nothing.

**`idle_purge_ticks(ch)`** is the only place that decides how long an
idle character has. Both branches in `char_update` use it -- link-dead
and connected-but-idle -- and a test asserts `LINKDEAD_PURGE_TICKS` is
never compared against directly there, so a new branch cannot quietly
skip the bonus.

## Starving And Parched

Owner, 2026-11-12: hunger and thirst "should damage you somewhat as they
get extreme, and maybe prevent you from sleeping". `hunger_thirst_tick` in
`update.c`, after the tick lowers the conditions: each tick at 0 takes
`HUNGER_HURT_FIRST` (2) percent of the maximum, a point more a tick in a
row to `HUNGER_HURT_MAX` (8); thirst `THIRST_HURT_FIRST` (3) to
`THIRST_HURT_MAX` (10); both add. The run is `pcdata->starving_ticks` and
`parched_ticks`, memory only, reset at the first tick the condition is not
0. Hit points come off directly through `pool_scale`, never `damage()` (no
kill, drain or fight), and never below one: hunger kills
nobody, a jailed prisoner included. One line a tick says why, in words
that grow (the tick's own "You are hungry." is silenced for that
character: `condition_change(..., speak)`). Who: `hunger_thirst_applies`
-- a mortal player under `LEVEL_HERO` with no remort, not staff by level;
`hunger_thirst_hurts_here` also spares the link-dead, the idle in the void
(`was_in_room`), Limbo and the Oracle's sanctum, whose ticks neither count
nor reset the run. SLEEP asks `hunger_refuses_sleep` before anything
changes; the tick wakes a sleeper to resting, but not one under
`AFF_SLEEP` -- the SLEEP spell still works on the starving (magic
overrides the body). `tests/test_hunger_thirst.py`.

## The Psionic Awakening

**Psionics awaken between levels 18 and 21 and nowhere else.**
`PSI_AWAKEN_MIN` and `PSI_AWAKEN_MAX` in `merc.h` name the band, and
`do_check_psi()` in `src/stubs.c` is the one place that holds it: one
`number_range(18, 21)` per level *gained* inside the band, granting
when it equals the character's level. Four rolls at one in four, so
about a third of those owed finish the band with nothing. That is the
design and it is not a bug to be smoothed out.

Two ways to be owed psionics: a second remort
(`num_remorts >= 2 && psionic <= 0`), or an immortal's `GRANTPSI`.
Being owed is not receiving -- the band still has to be rolled
through. The exception is **above** the band: there is no level check
left to wait for, so a grant to a character past 21 lands at once,
exactly as though the roll had hit.

**In practice nobody rolls the band any more** (checked 2026-10-20).
A second or later remort pays its powers *at the remort*
(`psionic_remort_grant`, which `do_remort` and `psionic_login` share),
so `psionic` is 1 before the character is level 4, and a remorted
character short of their due is topped up at every login. A GRANTPSI
pays where it was asked to (below). The band roll in
`do_check_psi` is the fallback for a remort-owed character a grant
somehow left with nothing. The "one in three finish the band with
nothing" below describes no path a player can reach today; it is kept
as history, not as a rule to preserve.

**A remorted character holds powers it cannot use yet.** The powers'
skill levels run from 17 (psionic armor) to 28 (transfusion), and
`get_skill` returns 0 below them, so a level 3 holds them at 1% and
can neither use nor practise them until each opens. Salir says so
("You hold mindbar, but cannot train it until level 22.") -- any
trainer does, for any skill held below its level -- where it used to
say "You can't practice that."

**Every power starts at 1% until practised** (owner, 2026-10-04: trained
with Salir, as the awakening message says) -- a new one from
`psionic_learn` and one handed back after a remort alike. The restore
loops -- in `grant_psionics` and `psionic_restore_known`, which runs at
every login and on the first remort -- put back only what the wipe left
at 0, and at 1%. They read "below 75, make it 75", which at every login
raised a power granted at 1% to 75% without a practice spent. `psionic_owed_by_remorts`
tops up, at login, a character with two or more remorts holding fewer
than their due. The long awakening message is for new powers only
(`added` in `grant_psionics`).

**Hermie appears when staff place her, and after a restart that put
mortals off** (owner, 2026-10-27; 2026-11-10: "a play reward for players
who get kicked off due to a restart"). HERMIE is the staff command
(SPELLUP still works and is hidden from WIZHELP). `spellup_boot_update`
(every mobile pulse) writes `log/online.txt` -- the time, how many
mortals are playing, when a mortal last played and how many did then --
when the count changes and once a minute, never once the game is going
down; `spellup_boot_check` reads it at boot, and a count above zero
written within half an hour, **or a mortal who played within
`HERMIE_RECENT` (ten minutes) of the boot**, opens a four-hour window
(owner, 2026-11-11: a level 34 quit at the deploy's warning, 34 seconds
before the boot, and the file read 0)
(`TOC_HERMIE_BOOT_SECONDS` shortens it for tests) in which she stands in
the Oak Tree Square while any mortal plays and steps away while none
does. A restart with only staff or nobody on brings none; a crash with
players on counts. SPELLPURGE ends the window; a Hermie staff placed
there is never removed by it. Logged and on WIZINFO
(`tests/test_hermie_restart.py`). A test or tool that needs her has a
staff fixture type HERMIE (`at 4208 hermie` puts her at the altar), as
`tests/test_journal_frictions_oct22.py` and `tools/class_bench.py` do
with SPELLUP. Test worlds start with no `log/online.txt`, so no Hermie.

**A staff GRANTPSI is a promise; a remort's owing is a chance.** The
dice decide *when* a granted character awakens, but if they miss at 18,
19 and 20, level 21 pays the grant anyway (owner, 2026-10-04: Alaric was
granted and missed three rolls). The one-in-three who finish the band
with nothing are remort-owed characters only. *Superseded the same
night:* a pending grant now pays on the very next level gained, at any
level, before the band is consulted, and GRANTPSI no longer tells the
player anything.

**GRANTPSI has three forms, and none tells the player anything**
(owner, 2026-10-27; superseding the above). `pcdata->psionic_grant_pending`
is a `PSI_GRANT_*` value, saved as `PsiGrant <n>` under **case 'P'**:
`GRANTPSI <name>` is `PSI_GRANT_BAND` (1) -- certain, at the awakening
check, the first level gained from 18 to 21; past the band it waits until
they reach it again after a remort. `GRANTPSI <name> LEVEL` is
`PSI_GRANT_NEXT_LEVEL` (2) -- the next level gained, any level. `NOW`
grants at once, online or offline (the loaded copy is saved). Nothing
lands at a login; only `do_check_psi(ch, "levelup")` pays a flag. A file
saved before 2026-10-27 with `PsiGrant 1` now waits for the band. The
player hears of it only through the awakening message, as anybody whose
mind awakens on its own. Staff hear the moment any grant lands --
GRANTPSI, a remort or the band roll -- from `grant_psionics` itself: a
WIZINFO (at `staff_notice_level`) and a log line naming the powers
given. `tests/test_dns_and_grantpsi.py` walks a band grant through levels
17 and 18 and a LEVEL grant through one level. **GRANTPSI saves what it
changed and says how it landed** (review, 2026-10-30: a failed offline
save was reported as saved and the copy freed): a failed save of an
offline character keeps nothing and says so, an online grant stays in
effect for the next save to write, and an unconfirmed save is reported,
never undone (`grantpsi_save`, fault point `grantpsi-save`).

Four things were wrong here in 2026-09, all of them from the roll
living in the wrong place -- open-coded as
`chance = number_range(18,21); if (level == chance && psionic < 1)`
at each of two call sites:

- **`psionic_grant_pending` was written to the save file and read by
  nothing.** `GRANTPSI` set it, saved it as `PsiGrant`, told the
  immortal "they will receive psionics on their next level check" and
  the player "your mind tingles with unfamiliar potential" -- and
  then `do_check_psi` tested only the remort count. A level 50
  character carried `PsiGrant 1` for days having been promised it
  twice.
- **A login re-rolled.** The login calls `do_check_psi`, so with the
  roll at the call sites a character inside the band could relog until
  it landed. The login call passes no argument now and only
  `"levelup"` rolls.

**Nothing psionic that speaks runs inside `load_char_obj`.** That
loader also builds characters for GRANTPSI, UNDENY and STASH LINK on a
zeroed descriptor whose output buffer is NULL, so the restore and the
remort top-up crashed the server there -- and for a real login they ran
at the name prompt, telling whoever typed the name. `psionic_login()` in
`stubs.c` does all of it, called from the nanny once the player is in
their room; only the silent `psionic_sync_known` stays in the loader.
The top-up there puts a pending GRANTPSI list aside so it is still the
next level's to pay. `grant_psionics` returns how many powers were new,
and GRANTPSI says so when it is none.
- **A grant above the band waited for ever**, because the band is
  behind you and nothing was checking whether it still could happen.
- **`number_percent() >= chance` in `grant_psionics`** made a chance
  of 100 miss one time in a hundred. `number_percent()` is 1..100, so
  a miss is `roll > chance`. Every caller forces the grant, which is
  the only reason nobody saw it.

And the offline branch of `GRANTPSI` loads a *copy* of the character:
any path that grants and returns without `save_char_obj` **and**
`extract_char` throws the grant away and leaks the copy into the
character list for the life of the process. There is one immediate
path for that reason. `tests/test_psionics.py` pins all of it.

**`psi_log()` writes the arithmetic, not the outcome.** Which power,
out of which set, against which roll, and why that one -- a grant is
rare and irreversible and the hardest thing in the game to argue
about afterwards, and none of it used to be recorded anywhere but the
player's own skill list. It writes one line per decision through
`log_string`, with the room vnum folded in; do **not** also call
`watch_log` from it, because both sinks are the same file and a
watched character then gets every line twice.

## The Remort Class History

Every life must be a different game from the last, so `do_remort` refuses
a class the character has already lived as -- until the fifth remort,
gated on `REMORTS_FOR_FREE_CHOICE`, which is free of it.

**The class is the whole of the restriction. The guild is free.** The
class is what decides how a life plays, so it is what the rule is for.
Guilds used to be barred as well, out of one flat
`had_classes[2*MAX_CLASS]` pool shared with the classes -- and a guild is
stored as its matching class index (`GUILD_MAGE == CLASS_MAGE`), so the
pool conflated the two and having been in the mage guild barred you from
ever living as a mage. A non-monk life also burned two of only six
values, so a reachable history left a player with no legal choice at
their fourth remort: an empty list, stuck at 57, with 59 out of reach for
good. `tests/test_remort_gifts.py` walks every path exhaustively.

**The cap is a ceiling for both levels and remorts.** `gain_exp` stops
at `54 + num_remorts` or above, and `do_remort` refuses a character past
it (owner, 2026-10-04: remort does not work past the point you could
level to) and any immortal. Only staff ADVANCE puts somebody there.

**GAIN sells a spell only inside a group** (`do_gain`'s "You must learn
the full group"); a single name in a trainer's gain list works only for
skills. A spell a class can reach must therefore sit in one of its
groups, which `tests/test_necro_trainers.py` checks for necromancers.
Groups are re-applied by `gn_add` at login, so adding a member reaches
everyone already holding the group.

**A remort ends in the Temple**, and is refused from a jail cell for
that reason: it was allowed anywhere, so a level 54 could remort inside
a no-recall dungeon and be a level 3 among level 55 monsters. Charmed
followers other than the pet or mount are released and wander off, as
raised undead crumble.

**`char_from_room` only takes out a character who is in the room.** A
character loaded offline has `in_room` set but was never put there, and
taking them out drove the area's player count negative -- an area that
believes itself empty resets around the players inside it.

`ListRemorts` is unchanged on disk and is **not** a flat list of numbers.
It is written one life at a time as `<class>` alone for a monk or a necro,
who have no guild, and `<class> <guild>` for everybody else. Read it back
the same way -- class first, and only look for a guild token when the
class was neither monk nor necro -- or the pairs misalign. `none` (-1) is
always a legal guild, which is what guarantees a choice always exists.

## A Landed Blow's Steps Are Shared With CONSIDER

Review, 2026-11-12. After the defences (ducking, parry, dodge, shield
block), `damage()` takes a blow through `blow_before_armor` in `fight.c`
-- the wards (sanctuary, protection against an evil attacker, divine
protection; a mental blow `psionic_mental_reduce` instead), a fire or
frost shield's own element (half again), `alignment_damage_mod`, immunity
-- then the armour's cut, `number_range( blow_armor_floor(), dam )`, then
a Hyrule ring or shield on a player; a shield then burns the striker back
through `shield_burn`. The arithmetic is `combat_rules.h`'s
(`blow_ward_cut`, `blow_element_shield`, `blow_immunity_cut`,
`blow_armor_floor`, `blow_armor_mean`, `blow_reflection`), held by
`tests/test_combat_rules.c` to the inline code it replaced. CONSIDER runs
the same steps through `blow_landed_expected`, averaging the armour roll,
so it cannot drift from the fight: it used to cut the armour first and
then halve for sanctuary, and armour is a fixed cut, so a blow of 100 on
a sanctuaried mobile of armour -20 read 40 where the fight averages 30.
A new step in a landed blow goes into those helpers, never inline in
`damage()` (`tests/test_consider_effects.py` plays CONSIDER against the
arithmetic). The wards ran before the defences until then; nothing there
reads the blow.

## damage() Says Whether A Blow Landed

**Never branch on `damage()`'s result.** It is true for nearly every blow
that connects and for every blow a character deals themselves -- it is
not "the victim died". Reading it that way at more than twenty sites made
every multi-hit spell, trap and flood stop at its first landed blow and
skipped whatever followed a hit: the blindness, the stun, the lag, the
healing, the ingredients. Note the room before the blow and ask
`gone_after_blow(victim, room)` after it -- a killed mobile is extracted
(and freed only at the top of the next pass, so reading one in the same
pass is safe; see "Memory Is The System Allocator's") and a killed player
is in the death room. `tests/test_damage_result.py` fails on any `if (damage(`.

`die_follower()` is stock ROM's again after a year as an empty stub, and
it is what keeps a follower from pointing at a character who has quit.
Raised undead (`MOB_VNUM_ANIMATE`) go with it: `dismiss_undead_servants()`
is called from `die_follower` and from `do_remort`, and `group_gain` pays
nothing for one whatever its charm says.

## The Class Review's Mechanical Fixes

Found by an independent class/guild review (2026-10-26), each verified
against the source first and pinned by a test that fails on the old code:

- **Backstab and smite aim better the better they are known.** The stock
  line `thac0 -= 10 * (100 - skill)` gave anything under about 90% an
  automatic hit and took the bonus away at 100%. `strike_thac0_bonus()` in
  `src/combat_rules.c` is 0 to 10, never decreasing.
- **Crane dance is one curve** (`crane_dance_mean`): 27.5% of a weak foe's
  health to 600, then `165 * sqrt(hp / 600)`, capped at 25 a level of the
  dancer. The old bands fell from about 275 to 125 at 1,000 hit points and
  from 500 to 260 at 4,000, and had no ceiling against a boss.
- **Psionic armor and psychic shield turn mental hit-point damage.**
  `damage()` asked `skill_lookup("psionic_armor")`, which names no skill;
  it now asks `psionic_mental_reduce()` in `magic2.c`, by gsn, as the mana
  and movement drains always did -- once each, since drains never pass
  through `damage()` (`tests/test_mental_defence.py`, in the fixture
  world's arena, room 32706).
- **A destruction attempt replaces the third attack only when it
  shatters a weapon.** A passing destruction check without the quarter
  roll used to lose the blow outright.
- **Undead servants share a budget of 10** (owner, 2026-10-26): skeleton 2,
  wraith 5, vampire 10 (`undead_budget_used`, costed by the name
  `raise_undead` gives each). The head counts of 5, 2 and 1 depended on the
  order of raising (`tests/test_undead_budget.py`).
- **Nerve damage's free failed strike stays free** (owner, 2026-10-26,
  confirming 2026-09): the review proposed lagging it; see below.

`src/combat_rules.c` holds arithmetic with no game state and includes no
`merc.h`, so `tests/test_combat_rules.c` can check it exhaustively; put a
new pure formula there rather than in `fight.c`.

- **GAINLIST reads a group's members as `group_add` does: a skill first.**
  `group_lookup` is a prefix match, so asking it first read "harm" as the
  "harmful" group and listed cause serious and cause critical for builds
  that never get them. Every name lookup in the game is a prefix in table
  order -- the Archmage sells "mage transport" -- and
  `tools/class_balance.py` mirrors that (`skill_lookup`, `group_lookup`).

Balance changes from the same review, each its own commit:

- **HEAL is `heal_spell_amount(level)`**: 100 to 25, two more a level, 168
  from 59 (non-clerics two thirds).
- **Smite strains its weapon** by `SMITE_WEAR_MIN`-`MAX` condition on the
  3% roll; only a weapon worn to 0 breaks.
- **A servant's hit points come from `lasting_max_hit()`**, the caster's
  maximum less positive `APPLY_HIT` affects that will wear off. A new
  creature sized from its maker should use it too.

**The main classes were brought up, not the strong ones cut down**
(owner, 2026-10-27: scale the other main classes up to the more
powerful ones rather than nerf them). Measured in the yard at level 50,
the four ordinary classes sat at 68-180 a round against the monk's 271,
the necromancer's tentacles at 417 and a mage's meteors at 690. Three
levers, all in `combat_rules.c`, each a constant to tune:

- **Weapon mastery** (`weapon_mastery_percent`): a warrior's or thief's
  ordinary weapon blow gains `MASTERY_OWN_GUILD` (4) percent of the
  weapon's own damage a level in the class's own guild,
  `MASTERY_OTHER_GUILD` (3) elsewhere, to level 59. Not a backstab (it
  multiplies itself) and not damroll, added after it, so gear does not
  run away with it.
- **The casters' own attack spells grow a die a level**: flamestrike
  (every cleric's) is level d`FLAMESTRIKE_SIDES` (9), lightning bolt
  (every mage's) level d`LIGHTNING_BOLT_SIDES` (10) -- a flat 8d8 and a
  table that stopped at 64 before. Another class casting them rolls half
  the dice: a warrior in the mage guild has mastery too, and must not
  out-hit the warrior in the warriors' guild. **A mobile keeps the old spell**
  (owner, 2026-10-27): `IS_NPC(ch)` casts 8d8 and the old bolt table,
  because the 99 `spec_cast_cleric` mobiles (median level 22) otherwise
  flamestruck for about five times their level, past harm's cap.
- After them every main-class build sat at 174-256 a round at level 50
  (24-round yard fights, self-buffed, equal gear) -- the monk's band.
  The necromancer and M/M's meteors stay above it on purpose. Faster
  kills for everybody make the Hyrule guardians' calibration (a median
  player loses alone) easier; retune them by the simulation in
  `wiki/hyrule-area.md` if that matters, never by nerfing a class.
  `area/dpsboard.txt` was not reset: the standard fight did not change,
  only who hits how hard.

The tools: `tools/class_balance.py` (`milestones`, `gaps`; the 18 builds'
kits from `const.c`), GAINLIST PREVIEW (the same in game, held to the tool
by `tests/test_gainlist_preview.py`), and `tools/class_bench.py`, which
makes synthetic Z fixtures in disposable worlds -- staff ADVANCE for the
game's own hit point rolls, equal gear, "core" (given skills at 75%) or
"full" (everything learnable at 100%) -- and fights the yard dummy in
`auto`, `self` or `hermie` mode. The yard counts only the player's own
blows, so servants and pets are not in its numbers. A run is one sample
of 12 rounds; differences under about a third are noise. It uses the
repository's `merc` unless given `--binary`; never rebuild that while a
bench runs.

**A level is rolled against gear and EMPOWER, never other spells**
(owner, 2026-11-11: "buffs shouldn't affect leveling, but gear should",
then "i do want empower to boost XP and leveling that was the design").
`advance_level_body` reads `get_level_stat` in `handler.c` -- the
permanent stat, what worn gear lends it (prototype and own affects as
`equip_char` applies them) and EMPOWER's own stat affects (`gsn_empower`,
staff's or crafted), under `get_curr_stat`'s ceiling -- never
`get_curr_stat`, which counts every spell and potion
(`tests/test_level_stats.py`). Levelling in gear, empowered, is meant to
pay. The mana step below is left as it is, since
fixing it is a cut. And every mana range there is
`number_range(int_app[INT].mana_gain, (INT+WIS)/k)` with the lower end
above the upper (40 against 12 at INT 18), so `number_range` returns the
lower end and mana a level is a step function of INT alone, before the
class and guild factors (x1 pure casters, x3/4 hybrids and monks, x1/2
warrior and thief in their own guilds). Swapping the endpoints would
cut every future level's mana by about a third, against the owner's rule
of raising classes rather than cutting them. Leave both, and never
change `number_range` to touch either.

## Damage Costs Lag

**Wherever a command calls `damage()` and then returns, a `WAIT_STATE`
has to lie either before the call or between the call and the return.**
Otherwise the ability can be typed as fast as the player can type and
the damage piles up with nothing throttling it.
`tests/test_damage_lag.py` scans every `do_` function for it.

The exceptions live in that file's `EXEMPT`, each with its reason: the
stock "the victim died, do not touch the pointer" return, where the
fight is already over; `do_concoct`, whose damage lands on the brewer;
and `do_nerve_damage`, where a *missed* strike still deals `dice(4,4)`
and returns free **on purpose** -- a monk fights with no weapon, and
that consolation damage is part of what pays for it. Lagging it was
tried in 2026-09 and reverted. Adding to `EXEMPT` is a balance
decision, not a way to quiet a failure. A failed attempt that deals no
damage is outside the rule as well: it costs mana and nothing else.

Paying the lag before the roll, as `do_kick`, `do_smite`, `do_backstab`
and `do_shoot` do, covers every path below it. The psionics pay it after
instead, which is equally sound because each of their damage paths
reaches one.

One command broke the rule and was fixed in 2026-09: `BOMB`, which
takes half a target's maximum hit points with no roll, nothing consumed
and no lag at all.

**Immortals bypass lag entirely** -- `comm.c` reads
`if ( ch->wait > 0 && !IS_IMMORTAL(ch) )`, and `IS_IMMORTAL` is the raw
level, not trust. A staff character spamming an attack is that rule
working, not a missing `WAIT_STATE`; check the level before hunting for
one. No damaging ability has `beats` of 0 in `skill_table`: every
zero-beat entry is a passive (weapon proficiencies, dodge, parry,
second and third attack, fast healing, meditation).

## Shadowmeld

`AFF2_SHADOWMELD` is **stealth** with the timer removed and the room
nailed down: it holds through sitting, sleeping and everything else, and
ends on leaving the room, on striking, and on VIS.

It exists for two things, and both matter when judging a change to it:
going AFK without being killed for it, and laying in wait in a room
somebody has to walk through. The first is why no mobile may ever see a
melded character; the second is why striking ends it rather than being
forbidden.

It is a real skill. `gsn_shadowmeld` sits in `skill_table` at
**level 3 for every class**, which is deliberate -- a remort restarts at
3, and `get_skill` returns 0 below `skill_level` while `check_improve`
refuses to improve there, so a gift priced at the level it is given at
would be frozen until the character had climbed all the way back. Its
rating must stay non-zero for the same reason. Nothing teaches it: it is
in no group and no guildmaster's `can_gain`, so `do_practice`'s
`learned[sn] < 1` test and `do_gain`'s per-guildmaster list are what keep
it to the fourth remort and `SET SKILL`. `do_shadowmeld` does not look at
the remort count at all -- holding the skill is the gate, which is what
lets a grant work on a character who has never remorted.

`do_remort` reads the practised value **before** the skill wipe and puts
back `UMAX(kept, SHADOWMELD_GRANTED_AT)`, so a later remort never costs
it -- and before the fourth remort it puts back whatever was kept, so a
shadowmeld an immortal gave with SET SKILL survives the next remort too
(it was wiped until 2026-10-20). **GRANTPSI's deferred flag sets the flag
and nothing else**: it also zeroed `psionic` and `last_level`, and the
second sends the next login through `reset_char`'s full rebuild of the
permanent stats. `load_char_obj` grants it to anyone at `REMORTS_FOR_SHADOWMELD` who
holds none, which carries the characters who earned it when it was a flat
flag.

**Stealth and shadowmeld are invisible without holylight -- no roll.**
The owner's rule (2026-10-03). `can_see` used to roll a concealment
chance against the weather on every look, so a stealthed level 20 in
daylight was seen seven looks in ten and blinked in and out between two
LOOKs. Now only holylight and the Triforce, from the shortcut above, see
either; detect hidden does not. Getting the bit is still a skill roll,
made when STEALTH or SHADOWMELD is used, and a stealthed mobile that is
fighting shows itself, as a hiding one does. `tests/test_mob_stealth.py`
pins all of it; do not reintroduce a per-look roll. Faerie fog strips
it, `damage()` breaks it for the attacker (which covers spells, where
`multi_hit` covers only melee), WHERE omits a melded character and
DANGER SENSE counts them, all exactly as they do for stealth.

**The check in `can_see` sits above the `IS_NPC(ch) && IS_IMMORTAL(ch)`
shortcut, and must stay there.** That shortcut hands every mobile of
immortal level perfect sight, so below it an aggressive high-level
mobile would walk in and kill somebody who had stepped away -- which
is the one thing the gift exists to prevent. `aggr_update` chooses its
victims with `can_see`, so that placement is the whole of the
protection. Against players it behaves like hide, so detect hidden and
holylight still find them.

**Limbo is not AFK protection** (owner, 2026-10-23). An idle player is
moved to Limbo and any command brings them back (`stop_idling`), an
anti-idle client trigger included -- Alaric's client answered the void
with WHO and WORTH and walked him back into the Korzath maze, where a
Shadowman killed him. That is working as intended: staying safe while
away is shadowmeld's, rope trick's and haven's job. Do not make
commands answer from the void without returning the player.

`shadowmeld_break()` is called from `char_from_room`, which is every
way a character leaves a room. It must run **after** that function's
`in_room == NULL` check, and it guards its own `act()` as well: it is
reachable from extraction paths where there is no room to speak to.

## The Stash

Storage at `ROOM_VNUM_ALTAR` (4208), one room west of where RECALL
lands. Items go in from anywhere and come out only there, which is the
whole design: it stores loot without becoming a way to carry it.

The objects live in `ch->pcdata->stash`. They are **not** in
`ch->carrying`, not in a room and not in a container, so:

- `extract_char` never sees them and they need `stash_extract()`, or
  they leak on every quit.
- `obj_update` never runs their timers: STASH refuses anything with a
  timer, and an object in no room and on nobody at any depth
  (`obj_held_nowhere`) keeps its timer anyway -- a file can bring a timed
  one in, and one that expired there was extracted while the stash still
  held it, and a bottle "shattered" with nobody to open it (review,
  2026-11-12; `tests/test_untested_paths_nov12.py`).
- They weigh nothing and count against nothing the character carries.

They are written to the player file under a `#STASH` marker **after**
everything else, including the pet. The marker puts `fread_obj` into
stash mode for every `#O` that follows, so nothing of the character's
own may ever be written after it. `stash_max` saves separately as
`StashMax` under **case 'S'**, and forgetting it means a bought upgrade
evaporates at the next login -- worse than not selling it at all.

Every deposit and withdrawal calls `save_char_obj()` immediately. A
stash written only at quit is a duplication bug waiting for a crash.

**STASH TAKE from a linked partner is a receipted transfer**
(`stash_take_commit`, review 2026-11-03: two unchecked saves copied or
lost the object). A pending `transfer` record in the recovery ledger
(`stash:<seq>`, naming the vnum, the object and both characters) or
nothing moves; the owner is saved without it first -- FAILED puts it back
where it was -- then the taker with it -- FAILED gives it back to the
owner and saves them again; if that fails too it stays in whoever's
memory can still save it (the taker's when the owner is an offline copy)
and the receipt says `retry`. UNCERTAIN is never undone. The order means
a crash between the saves leaves the object in neither file, never in
both, with the pending receipt naming it for a PRESTORE STASH from the
owner's snapshot; that window is not closed automatically, because
objects carry no identity a boot could match.

Fifty slots to start, twenty-five per purchase at `250 * n^2` gold, to
a ceiling of 500. The whole road is 527,250 gold, which against the
coin a level 50 mobile carries is something over four hundred kills.
`set player <name> stash <n>` grants room without the coin and refuses
to shrink a stash below what is already in it, which would strand
items nobody could reach.

`set` also answers to `player` now, not only `mobile` and `character`.

**A death keeps the stash; only leaving the game frees it.** `extract_char`
freed `pcdata->stash` on every call until 2026-10-10, and a death calls it
with `fPull` false while the player stays in the game, so the next save
wrote an empty stash. Alaric lost 51 objects to one death and 65 more to
the next, after re-stashing his gear for a remort in between. The free
sits under `fPull` now, and `tests/test_stash.py` slays a character and
checks the bag is still there, at once and after a fresh login.

**The death snapshot is the way back.** `player_snapshot_milestone(victim,
"death", true)` runs before the dead are extracted, so a `before death`
copy in `player/versions/<Name>/` holds the stash as it stood at the
moment of death. `PRESTORE <player> <stamp|number> STASH`
(`prestore_stash` in `act_wiz.c`, `stash_restore_from_file` in `save.c`)
reads only that copy's `#STASH` section with the loader's own `fread_obj`
-- enchantments, Hyrule levels and nesting included, laid out by the
snapshot's own `Vers` line, not the live character's -- and adds it to
whatever the stash holds now, changing nothing else. It works on a
player who is online (the live stash, saved at once, and they are told)
or offline (a loaded copy through `offline_player_load`, saved and
freed), takes a `stashrestore` copy first, and may push the count past
`stash_max`, which only refuses deposits until it fits. "Restored 35
objects" counts top-level objects, as the stash does; the 30 inside a
pack came back inside it. The whole-file restore would have taken a new
life's levels with it, which is why this exists. Alaric's two stashes
were put back this way on 2026-10-11 and survived his next death.

**Pick a snapshot by its stamp when the player is online.** Every save
adds a snapshot at the top of the PRESTORE list and renumbers the rest,
so a number typed a minute after listing can name the wrong file; the
list prints `stamp 20261010_162657` beside each entry and PRESTORE takes
it, or a unique prefix. Eight or more characters is always a stamp
(`20261010` alone is digits, and a list number is never that long); a
whole file name, `20261010_162657.death`, beats an untagged copy taken
the same second.

## The Note Board

`note_list_filtered()` in `src/act_comm.c` backs LIST, UNREAD and
SEARCH. Keep it that way: **the number it prints is the note's place in
the character's full list, not its place in the filtered one.** A
player who searches, sees `2)` and types `note read 2` has to get that
note. A filtered view that renumbers is worse than no search at all.

REPLY and FORWARD build an ordinary draft in `ch->pnote` through
`note_start()`, so everything downstream -- `note +`, `note show`,
`note send` -- is unchanged. REPLY does not stack `Re:`.

**A test world must not inherit the live board.** `tests/live_mud.py`
copies `area/` wholesale, and a working copy still holds `notes.txt`,
`bugs.txt`, `typos.txt` and `ideas.txt` even though they are untracked
now -- so a test that wrote its own note found it numbered 23 behind a
thousand real ones from the year 2000. They are excluded from the copy.
Clearing them after `__enter__` does not work: notes are read into
memory at boot and written back from there, so the file has to be
missing before the server starts.

## Player Reports

`bug`, `typo` and `idea` append one line each to `area/bugs.txt`,
`area/typos.txt` and `area/ideas.txt`, and always did nothing else. The
files reached 135, 106 and 500 lines on the live server because nothing
announced a report and nothing read one back.

`report_login_notice()` in `src/act_comm.c` now says at login how many
notes are unread -- for everybody -- and, for staff, how many reports
have arrived since they last looked. `REPORTS` reads them and
`REPORTS CLEAR <kind>` renames the file with a timestamp rather than
deleting it: those files are the only record of what a player said.
`pcdata->reports_seen[]` holds the per-character read position and
saves as one `ReportsSeen` line under **case 'R'** in `fread_char`.

Most of what is in them is not a report. A player who types `bug` and
their next command on one line files the command, so the files are full
of `wear all`, `here` and `short sword`. Clearing is therefore part of
the feature, not a nicety: a backlog nobody can clear is a backlog
nobody reads. Anything genuine in there is worth turning into work --
see the `title` command, teleport on oneself, and a Gang Land room
describing an exit it does not have.

**The archives reach git; a cleared file leaves it.** The state sync
copies every `<file>.<stamp>` REPORTS CLEAR leaves on the host, and
removes a report file from the repository once the host no longer has
one (`REPORT_FILES` in `toc-state-sync` -- the report files only; a
missing `custom.are` must never be deleted by a sync). Until 2026-10-03
the archives lived on the host alone and a cleared file stayed in git,
where `toc-restore` would have laid the cleared reports back down. The
old hosts' backlog, worked through in October 2026, is
`area/bugs.txt.20260929-151146` and `area/typos.txt.20260929-151146`.

REPORTS itself is typed by trust, like any command. The login banner and
the mail addressed to `immortal` are staff's, by level: `report_login_notice`
and `is_note_to()` ask `is_staff()`, so a mortal given trust may read
REPORTS but is not told of new ones and receives no staff mail (owner,
2026-11-12, reversing the staff-trust sweep of 2026-10-05; see Permission
Helpers).

Other deploy facts:

- A deploy never takes player state from git. `toc-deploy` excludes
  `player/`, `gods/`, `heroes/`, the logs and the area runtime files and
  ships only code; **`toc-restore` is the only thing that lays live state
  down from git**, and only onto a fresh box in a disaster.
- `MUD_HOST` is where the web service dials (loopback, 127.0.0.1).
  `MUD_PUBLIC_HOST` is what the dashboard shows players; on Oracle it is
  set to `timesofchaos.com` in `/etc/toc/web.env` (by `toc-web-proxy`;
  also the default).
- The admin token lives in `/etc/toc/web.env` (mode 600, root) and is read
  with `sudo grep '^WEB_ADMIN_TOKEN=' /etc/toc/web.env`. Generate a
  replacement on the host with `openssl rand -hex 32` so the value never
  leaves it, then restart `toc-web.service`. Never paste it into a commit,
  an issue or a conversation.

## Compare And The Gear Finder

`src/gear_compare.c` (COMPARE) and `get_best_gear` in `webadmin/server.py`
(the website's Gear Finder) answer the same question -- which gear makes
you hit harder -- and must keep agreeing on what counts as gear:

- **Damage first.** COMPARE scores damage change plus a quarter of the
  toughness change (`GEAR_TOUGH_WEIGHT`). A caster's damage is mana to cast
  with, because spells cast at `ch->level` and gear changes only how many
  casts there are. `tests/test_gear_finder.py` pins the website's version
  of the same order in both directions.
- **One slot per item, the one WEAR picks**: the first of its wear flags in
  `wear_obj`'s order, and a light is always a light.
- **Race flags name everyone an item suits** (`wear_requirements_met`), and
  apply only when `ITEM_RACE_RESTRICTED` is set.
- **Obtainable means a G or E reset on a mobile**, minus rot-death gear,
  inventory-flagged gear on a non-shopkeeper, staff rooms, and Mud School
  past newbie level. A level -1 prototype comes out at the carrier's level
  less two (a shopkeeper's by item type), capped at 52, with
  `dice_thrown`/`dice_size` dice -- the dashboard keeps its own copy of
  those tables. A chest's P reset counts when its key can be had.
- **Or a death makes it** (review, 2026-11-10: the Aquamentus coat and helm,
  30650/30651, were missing from a level 25 warrior's list). No reset shows
  what is made at a death, so `webadmin/gear_drops.py` mirrors the C that
  makes it, each piece with its source, where, the chance a kill, what the
  way there needs and the holiday if it has one (`drop_sources` on a Gear
  Finder entry; the Oracle's gear and "where does X drop" lines say the
  same): a Hyrule guardian's drop table (three of its 10 or 11 pieces a
  kill, `hyrule_boss_drops`), Ganon's relic (one of three), the two
  boomerangs a cleared room lays (`hyrule_clear_rewards`), the holiday
  bosses' drops (`event_boss_drops`) and Midsummer's firework
  (`holiday_corpse_drop`) -- **a holiday's items only while it is on** --
  and the black market's rarities, which a treasure goblin's sack and the
  black dragon's hoard also roll (`black_market_rarity`). Their other gear,
  `black_market_gear_for_level`, is a reset item already and is not added
  twice. `tests/test_gear_drop_sources.py` holds every mirrored number to
  the C, merc.h and the generator: change a drop table there and change it
  here. COMPARE UPGRADES lists the guardians' tables and Ganon's relics too
  (`gear_find_guardian_drops`, "dropped by ... about 3 kills in 11"), but
  not the boomerangs, the holiday items or the rarities, and names no
  prerequisite.
- **COMPARE UPGRADES never calls `create_object`.** It builds a stack
  `OBJ_DATA` from the prototype, because a real object joins `object_list`
  and raises its prototype's count, all for a figure.

## Quest Contracts

A quest request rolls for a contract before it settles the timer, and
the order is the whole of the exclusivity:

| | chance | timer | points |
| --- | --- | --- | --- |
| Emergency | `QUEST_EMERGENCY_CHANCE` (5%) | 5 minutes flat | x5 |
| Rush | 20% of what is left (~19%) | 5-8 minutes | x2 |
| Ordinary | the rest | 10-30 minutes | x1 |

**A quest is one or the other, never both.** The emergency is rolled
first and the rush is its `else if`; writing them as two independent
rolls would let a quest pay ten times. The multiplier likewise
*replaces* the rush one rather than stacking with it. The streak bonus
applies on top of whichever landed, as it always has.

**`questemergency` is cleared everywhere `questrush` is** -- six sites
-- because a flag left standing pays five times on the *next* quest.
Neither is saved: a mid-quest logout strips `PLR_QUESTOR` in `save.c`,
so there is no persisted state to migrate and no `fread_char` case to
get wrong. `tests/test_aquest_system.py` walks every `questrush`
clear and fails if one of them leaves the emergency flag set.

**An emergency lost to the clock keeps the streak** (owner, 2026-11-13: a
streak of 45 went to an emergency in the sewers, reached from Dresden with
21 seconds left). Its five minutes take no account of the distance, so the
timeout branch of `quest_update` spares `queststreak` when
`questemergency` is set; an ordinary or rush timeout, ABORT and quitting
still end it (`tests/test_aquest_system.py`).

`complete_automatic_quest` reads both flags into locals at the top,
before anything clears them. Reading `ch->questemergency` later in that
function is reading a flag that has already gone.

## The Questing Streak

`quest_streak_bonus()` in `src/quest.c` is the whole of it, and it used
to be one line: `URANGE(0, ch->queststreak, 5) * 10`. That stopped dead
at five, so the sixth quest in a row paid exactly what the fifth did and
a run of fifty was worth no more than a run of five -- nothing rode on
keeping a streak alive past the first few, which is the opposite of what
a streak is for.

It climbs in shallower and shallower steps now, so a longer run is
always worth more without the reward running away:

| streak | each | total |
| --- | --- | --- |
| 1-5 | +10% | 50% at five |
| 6-15 | +5% | 100% at fifteen |
| 16-30 | +3% | 145% at thirty |
| 31-50 | +2% | 185% at fifty |
| 51+ | +1% | to `QUEST_STREAK_BONUS_MAX` (300%) |

**Superseded Dec 3, 2026:** the owner set the bonus back to +10% a quest, at most +50% (five in a row), matching AQUEST INFO; `QUEST_STREAK_BONUS_MAX` is 50. The curve above is history.

Two rules if you touch the curve. **The first tier stays as it is** --
changing it would make somebody's existing streak worth less than it
was yesterday. And **the cap is load bearing**: `queststreak` is a
`sh_int` that only resets on a failure, so without one a streak nobody
breaks pays an unbounded multiple. The bonus applies to the quest-point
reward, not to the coin.

The bonus is read *before* `queststreak++`, so the message naming
"streak of N" is paying the bonus for N-1. That is how it has always
worked and changing it is a reward change, not a display fix.

## What The Quest Master Will Not Ask For

`automatic_quest_target_is_suitable()` in `src/quest.c` decides the
pool, and `quest_area_is_excluded()` keeps **Hyrule** out of it.
`QUEST_EXCLUDED_AREA` in `merc.h` names the file, not a vnum range: the
area is generated, so its vnums belong to the generator, but
`hyrule.are` is fixed. The reason is size and newness -- 443 rooms,
most generated, with no-recall dungeons, so a quest aimed seven floors
down is a half-hour march through content the player may never have
seen.

Exclude another area by name there rather than by adding a second
mechanism. `tools/log_report.py`'s "quests by area" section pairs each
`quest` row with its questor's next outcome and flags an area that loses
half of three or more (`QUEST_WATCH_GIVEN`, `QUEST_WATCH_LOST`): read it
before adding one. **Areas players turn down go in `quest_unwanted_areas[]`**
beside it (owner, 2026-11-15: "remove the quests in areas players
consistently abandoned"): Azeroth (four of seventeen quests given up,
each within twenty seconds) and Descent to Hell (three of four lost) on
the logs from 2026-09-17; no other area lost more than two. The Keep of
Mahn-Tor (three of three) and the Voyage Across Sea (two of two, one a
42-quest streak timed out in the ship's maze) joined them on 2026-11-23.
Add one only
on that kind of evidence -- the quest-failed outcome rows name the area --
and say so in HELP AQUEST (`tests/test_aquest_system.py`).

**Summon immunity is not a reason** (2026-10-20): `AB` is the builders'
default and refusing it left five areas in the pool. It had also been
the only thing keeping out mobiles nobody may fight -- The Watcher, level
55, stands in the Temple where `is_safe` refuses every blow -- so the
filter now asks `is_protected_npc()`, refuses anything standing in the
Temple or at the altar, and names Hermie, the dealer, the goblin and the
holiday bosses. A quest for a mobile that cannot be killed is a quest
that can only time out.

## Hunters And NO_MOB

A hunting mobile stops at the edge of a `ROOM_NO_MOB` room exactly as
it stops at a `ROOM_SAFE` one (`hunt_victim` in `src/hunt.c`).
Wandering has always refused NO_MOB; hunting asked only about SAFE, so
city guards hunting a WANTED player -- `spec_guard` attacks one on
sight, and a guard that has fought somebody hunts them -- followed
their quarry to the Temple altar, which is NO_MOB and not SAFE, and the
Temple filled with guards. `tests/test_hunt_no_mob.py`.

## Scattering Things Into The World

`random_scatter_room()` in `src/db.c` is how anything picks a room to put
something in, optionally inside one area. **Do not guess a vnum.** The
component scatterer did -- `get_room_index(number_range(0, 65535))` in a
loop that gave up after a hundred tries -- and with 7,781 rooms spread
over 65,536 vnums the inner loop failed about nine times in ten, so herbs
and spell components had barely existed for years while the command that
placed them reported success.

**A random room or mobile prototype is drawn, never guessed** (review,
2026-11-12). `random_room_index()` and `random_mob_index()` in `db.c` draw
from dense lists of every world room and every mobile prototype, kept by
`room_index_link`/`mob_index_link` -- the only places a prototype enters
its hash -- and `room_index_forget` from `extract_room`. TELEPORT and
`get_random_room` (through `random_room_candidate`, which still takes
`TOC_RANDOM_ROOM` first), EXPLODE and a bounced object (`do_bounce`) all
draw from them, keeping each caller's own tests; a random portal (value[0]
1, made in `create_object` and moved in `obj_update`) picks with
`random_room_where(ok)`, a reservoir over the rooms its predicate accepts.
They guessed `number_range(0, top_vnum_room)` and vnums are sparse, so one
room at 1,000,000 made two hundred guesses all miss about one time in
five: TELEPORT fizzled, a misfire fell back to the Temple and a portal
opened on nothing (or on the last room it had rejected) with eligible
rooms to spare. Every room is as likely as before; a pocket room (rope
trick, haven) is not a world room and is never drawn, and
`random_scatter_room` walks the same list. A new room or mobile prototype made after boot goes
through those link functions (`tests/test_sparse_room_draw.py`).

Component rates live in `component_scatter()` (`component_update()` is
its tick, from the `pulse_point` block: a herb or two at 60% and a
component at 50% a tick; staff COMPONENT lays every time):
`HERB_CEILING` (150) and `COMPONENT_CEILING` (100) in `merc.h` count only
what lies on the ground (`count_components`), and `telnet_count_players()
< 1` stops the world filling up while it is empty. **They never rot**
(owner, 2026-11-13): laid with timer 0, and `obj_update` clears an old
twelve-hour clock on any `is_forage_obj` carried from before; the ceiling
on the ground is what keeps a long uptime from filling the world. **What
nobody picks up in a day moves on** (owner, 2026-11-14: "if a component
isn't picked up in 24 hours they should shift locations"; two components
and one herb of nearly four hundred laid had been picked up):
`forage_relocate_stale()` in `update.c`, first in `component_update` and
in staff COMPONENT, takes one the world laid (`enc_source` "scatter" or
"moved", never one a player dropped) that has lain `FORAGE_MOVE_SECS`
(a day; `TOC_FORAGE_MOVE_SECS` for tests) to a room of another area
chosen as the scatterer chooses one, never from under a player standing
with it, at most `FORAGE_MOVE_MAX` (20) a round. `encounter_obj_moved`
writes a `moved` row (`log/play.tsv`) and starts a new stint with a new
id, so its time to be found counts from the move
(`tests/test_encounter_log.py`). A round that moved anything is announced
by `forage_announce` (owner, 2026-11-15): a `Forage: moved ...; scattered
...` line, with the counts on the ground, to `log/toc.log` and WIZINFO,
and an INFO line to players with no room or area. Uptime only: a restart
lays the world afresh.

## Monster Wards

`dshield` and `baura` are in the skill table but belong to mobiles: level
72 for every class, above MAX_LEVEL, so nothing can learn, practise or
gain them. They stay in the table because it is also the affect registry
-- the type, the duration and the wear-off message all live there.
`spec_dominion_ward` in `src/special.c` is what casts them, and any
builder can put it on a mobile.

**An immunity granted by an affect goes on the affect,** through
`APPLY_IMMUNITY`, so `affect_remove` lifts it. `iron skin` is the model.
These two used to set `imm_flags` from a sweep in `update.c` that ran when
any unrelated affect expired and tested "still affected" rather than "no
longer affected" -- it would have stripped the immunity while the ward was
standing, had anything ever granted one. **And it lifts only what nothing
else still gives** (review, 2026-11-22): `immunity_lift` in `handler.c`
keeps every bit the race (a player's `imm_flags` is never saved: a login is
the race plus the affects), a mobile's prototype, another affect or a worn
object still grants. The bare `REMOVE_BIT` it replaced took a mobile's own
piercing immunity for good when its iron skin wore off (mobiles cast iron
skin), and a baura's magic immunity from under a standing dominion shield.
`affect_remove` asks while the affect is still linked (one occurrence of
it is passed over); `unequip_char` after the object is off. A new source
of immunity is counted there too (`tests/test_review_nov22.py`, the iron
statue, fixture mob 32701). **`immunity_sources(ch, leaving)` is that list**
-- race or prototype, every `APPLY_IMMUNITY` affect, worn gear, and the
Hero Quest (`on_quest`: magic) -- and **`immunity_rebuild` gives every
source its bit again at load** (end of `load_char_obj`, the pet too): a
player's `imm_flags` is never saved and the loader links affects and worn
objects without applying them, so an iron skin that had drawn slashing, or
the Hero Quest's magic, came back from a reconnect immune to nothing
(review of 32d65755). The quest's two endings ask `immunity_lift( ch,
IMM_MAGIC, NULL )` after clearing `on_quest`, never a bare REMOVE_BIT. A
new source of immunity goes into `immunity_sources`
(`tests/test_immunity_reload.py`). The Hero Quest itself is out of play:
its commands are commented out of the command table and no reset places
its master (mob 7551).

`set skill <char> all` skips abilities no class can reach, which is what
kept these two out of players' skill lists.

## Jail Sentences

`src/jail.c` (owner, 2026-11-12: a mortal must not escape an active
sentence; death, farslay, suicide, travel, items, remort, disconnecting,
relogging and rebooting do not release them -- only staff release or the
expiry of a timer staff set). `wiki/operator-guide.md` has the command.

- **The sentence confines, never the room.** Every travel check used to
  ask `ROOM_JAIL`, so a prisoner in a cell given an exit or stripped of
  its flags walked out, and `raw_kill_internal` skipped the whole death
  (no `extract_char`, no deaths log) only while the room carried the
  flag. Now `char_to_room` asks `jail_hold_room(ch, room)` at every
  placement: a prisoner (`is_jailed`: a player with `PLR_JAILED`, staff
  included) put anywhere but `ROOM_VNUM_JAIL` is put in the cell
  instead, logged `JAIL: <name> kept in the cell`. That covers the death
  room (every death -- combat, SLAY, FARSLAY, the Farslay rite and its
  backfire, death rays, poison, traps -- is a whole death, and lands in
  the cell), recall, portals, spells, login placement and anything added
  later. A missing cell holds nobody and says so with `bug`.
- **Refuse before starting, so the boundary undoes nothing.**
  `jail_refuses(ch)` -- "You are serving a jail sentence..." -- is asked
  first by `move_char` (riding included), `recall_travel` (the prayer,
  the ring, the link-dead rescue), ENTER, the manipulation objects,
  PROJECT, SWITCH, ROPE TRICK, HAVEN, PRAY (before any audience); REMORT
  and DELETE (both steps: a confirmation asked for before the sentence
  dies with it) refuse a prisoner too, and `travel_spell_refuses`,
  teleport, word of recall, summon, ACCEPT and RAISE DEAD ask
  `is_jailed`; so does `travel_target` of the one sought, so GATE, the
  portal spell, earth travel and astral walk never reach a prisoner (a
  gate took its caster into a cell that had a door and no flags,
  2026-11-12). TRANSFER, ITRANS and DRAG refuse a prisoner unless the
  destination is the cell (`jail_refuses_staff_move`). There is no
  override that keeps the sentence and moves the prisoner: JAIL RELEASE,
  logged, is the deliberate act. A new way of moving a character asks
  `jail_refuses` before it starts anything the cell would undo.
- **Representation** (pcdata, **case 'J'**): `Jw_Timer` is the absolute
  release time, `JAIL_INDEFINITE` (-1) for none, 0 when free -- read with
  `fread_long` (it was `fread_number`, so a deadline past 2038 refused the
  whole character); `JailInfo <since> <added> <by>` is written only while
  jailed: `JAIL_ADDED_NOCHANNELS`/`NOTITLE` say which restriction this
  sentence turned on (it turns on only what was off), and the release
  takes off only those. NOCHANNELS or NOTITLE toggled by staff
  during a sentence clear the matching bit (`jail_restriction_touched`):
  from then on it is theirs. MUTE is its own bit (2026-12-01) and touches
  neither. Jail never touches the title, WARNED or
  EXCON (it overwrote the title with " . (JAILED)", cleared both flags,
  and release wrote "the Jailbird." and cleared every channel ban).
- **Migration**: a file with `PLR_JAILED` and no `JailInfo` is
  `JAIL_LEGACY` (`jail_load_fixup`, end of `load_char_obj`): nothing
  records what that sentence imposed, so its release lifts neither
  restriction -- staff do it by hand -- and a `Jw_Timer 0`, which the old
  code wrote for a sentence with no deadline, is indefinite, never one
  that expired in 1970. A legacy " . (JAILED)" title goes back to the
  class title at release.
- **Who jailed them is the immortal, never the body** (review,
  2026-11-13): a switched immortal's JAIL wrote the mobile's keywords
  ("lieutenant comm") into `JailInfo`, whose last field `fread_word` reads,
  and "comm" was then read as the Comm key and the file refused for good.
  `do_jail` acts as `desc->original`; the writer puts a word of letters or
  `-` there (`jail_by_word`), and the reader discards the rest of the
  line, so a file written that way loads.
- **A released prisoner's corpse leaves the cell with them**
  (`jail_release_corpses`, every release, online or not): nothing else
  reaches the cell, and TELEKINESIS leaves what lies there to the
  sentence. An ownerless (WANTED) corpse stays.
- **Saved at once, reported as it landed.** JAIL and RELEASE change
  memory, save (`jail_write`; fault point `jail-write-<Name>` -- no
  "save" in it), and on `DURABLE_FAILED` put everything back and say
  nothing changed; on `DURABLE_UNCERTAIN` keep the change and say it is
  not confirmed. Only then does an online prisoner move (forced back from
  a switch or projection, out of a fight and a walk, off a mount). A file
  saved free but in room 3 logs in at the Temple (`jail_login_place`).
  **An offline sentence and an offline release move the saved room**
  (review, 2026-11-13): the copy `offline_player_load` makes is in no
  room's people, so the save wrote the room the file already named, and a
  player jailed and released while away logged in where they had stood
  before the sentence. `jail_offline_place` points the copy at the cell
  (a sentence) or the Temple (a release) before `jail_write`, by pointer
  only -- never `char_to_room`, which would raise an area's player count
  -- and the undo puts it back if the save fails
  (`tests/test_jail_offline_room.py`). A file released offline before
  this still names its old room; nothing records that it was jailed.
  **The pet beside them moves with them both ways** (review, 2026-11-12):
  `save_char_obj` writes a pet only from its owner's room, so one left in
  the cell at a release was dropped by the next save. `jail_take_in` leads
  it in and `jail_release_move` (staff release and expiry alike) leads it
  out after the release's save -- which already holds it, both being in
  the cell, and a crash before the move logs them in at the Temple with
  the pet beside them. A rider remounted in the cell goes out mounted, the
  mount with them, as TRANSFER moves one; a rider whose mount is not
  there is dismounted (`release_mount`). A saddled mount is saved with its
  saddle (see "A Saddled Mount Is Saved"), so one led out of the cell
  survives the quit too. SHIFT asks `jail_refuses` of
  the caster and `is_jailed` of the target before any cost: its room
  tests read the cell's flags (`tests/test_jail_companions.py`). Its
  destination test is the target's: `travel_spell_refuses( victim,
  ch->in_room )`, and a mobile is kept out of a `ROOM_NO_MOB` caster room
  (review, 2026-11-12: it asked `travel_spell_refuses( caster, target's
  room )`, astral walk's question, and pulled anybody into a guild hall
  whose guard turns them away; `tests/test_shift_destination.py`).
- **Expiry** is elapsed wall-clock time, never ticks: `jail_update` once
  a second (`update_handler`, beside the memory sweep) releases a timed
  prisoner past the deadline, link-dead too, with nothing typed;
  `jail_login`, after `corpse_registry_login` and before the first LOOK,
  releases one whose term ran out while away. A failed release save
  leaves them jailed and retries in `JAIL_RETRY_SECS` (10).
- **The command**: `jail <player> status | <30m|2h|7d|days> | indefinite
  | release | 0`, online or offline through `player_in_game` and
  `offline_player_load` (a login in progress refused), `rank_protects`,
  a duration from now replacing the old term, at most `JAIL_MAX_SECONDS`
  (30 days); anything malformed, zero, negative, too long or followed by
  more words changes nobody. Logged `JAIL: ...` and WIZINFO at
  `staff_notice_level_pair`. `tests/test_jail_confinement.py` (the stock
  cell and a cell given an exit and no flags), `tests/test_jail_sentence.py`,
  `tests/test_jail_paths.py` (a mount, SUMMON, GATE and portal both ways,
  RAISE DEAD, a death trap's door, TRANSFER and saved room, a poison death
  in the cell). Hunger and thirst hurt but never kill (see "Starving And
  Parched"), so nobody starves in a cell or anywhere; that test holds a
  starving, parched prisoner at one hit point through a tick to show it.
  A mount jailed under its rider is led in unridden and stays their pet;
  RIDE takes back a mount that is already the rider's own (its master is
  them), so they may sit it in the cell and go nowhere.

## A Saddled Mount Is Saved

2026-11-12. RIDE puts the rider's saddle on the mount (`WEAR_BODY`) and
makes it their pet, and `save_char_obj` wrote no pet that carried
anything, so a ridden mount and its saddle were destroyed at every quit.
`pet_saveable(pet, &saddle)` in `save.c` is the one test: a pet carrying
nothing, or only its own saddle, worn and holding nothing. `fwrite_pet`
writes the saddle as `Saddle <vnum> <level>` in the `#PET` record (case
'S' of `fread_pet`); `fread_pet_saddle` makes it again at the record's
`End` -- never part way, so a refused record leaves none -- and puts it on
(a vnum that is no saddle now is left out with a bug line, one the pet's
alignment refuses goes to the owner's pack). A second `Saddle` refuses the
character through the loader's trap ("has a pet record with two saddles"),
as a second pet does; a malformed number refuses it as any does. Only the
vnum and level are kept: the saddle comes back as its prototype makes it.
**Nobody comes back riding**: `load_char_obj` clears `mounted` when no
ridden pet came with the file (a loaded pet never is), before `jail_login`
or anything at login asks, and the nanny clears it again. The rider enters
on foot, the mount saddled beside them; RIDE lets anybody mount their own
pet and needs no saddle in the pack when the mount wears one. A pet's carry
limit is 0 (`can_carry_n`), so only RIDE ever puts anything on one, and a
pet carrying anything else is still not written. DISMOUNT lets the mount
go (not the pet any more, not saved), as it always did.
`tests/test_mount_persistence.py`, `tests/test_jail_companions.py`.

## Where RECALL Goes

`recall_room(ch)` in `src/act_move.c` is the one place that answers it.
`ch->pcdata->recall_vnum` holds a player's chosen room, or 0 for the
Temple, and the stored vnum is rechecked on every use rather than trusted
from the player file -- an area edit can take the room away or make it
no-recall under a saved character, and the honest answer then is the
Temple. `room_allows_recall_point()` is the test for whether a room may be
chosen, and it is deliberately the same test recall applies on the way
out. `spell_word_of_recall` goes through the same helper, so the spell and
the skill cannot disagree.

Moving the point waits `RECALL_MOVE_COOLDOWN`, and `RECALL DEFAULT` is
exempt on purpose: a character who cannot reach their own recall point has
no other way to reset it. Recall itself is not rate-limited -- the point
of the feature is a standing shortcut to one room.

**A recall point is refused by flags, never by who is standing there.**
`room_allows_recall_point()` used to include `room_is_private()`, which
made it stricter than recall itself -- the way out tests `ROOM_NO_RECALL`
and `ROOM_JAIL` and nothing else -- and made it unstable, because
privacy is an occupancy count. A player at the quest giver was told the
gods would not hear them: the room is `ROOM_PRIVATE` and the questmaster
and the player together made two. And since the stored vnum is rechecked
on every use, a point set in a quiet moment would have reverted to the
Temple the next time somebody else walked in. Jail, death traps,
no-recall, implementor-only and gods-only still refuse it.

**Only the skill uses the chosen point, and only the skill is stopped by a
curse.** `recall_travel()` takes an `own_prayer` flag for exactly these two
differences; `recall_char_to_temple()` is the door for everything else --
the Recall Ring in `handler.c`, the link-dead rescue in `fight.c`, the
drunk who announces he is leaving in `update.c` -- and
`spell_word_of_recall` keeps its own copy of the same rules. A scroll or
potion of recall is that spell, so it inherits them. The result is a
second way home that does not move and still answers when the gods will
not hear you, which is the whole reason to carry one. `ROOM_NO_RECALL`
blocks all of it: that flag is how an area keeps you inside, and it is a
property of the place rather than the traveller. A new way of sending a
character home goes through `recall_char_to_temple()`, not `do_recall`.

## Reading An Offline Character

`do_finger` and `do_mirror` in `src/act_wiz.c` both read a player file
directly rather than going through `load_char_obj`, which would drag in
room placement, pets and mail. The format is line-oriented for this
purpose: `#O` opens an object, `Vnum`, `Nest` and `Wear` are always
written, and nest zero with a wear location is something the character had
on when they saved. Anything new that needs to look at an offline
character should follow that rather than loading them.

MIRROR forces the kit on: the three `ITEM_ANTI_*` flags are cleared on
each copy, so an item that would zap itself off the immortal goes on
anyway, and both equip loops run from `MAX_WEAR - 1` downwards so a
two-handed weapon does not knock the shield back off. `ITEM_ACTION` is
the one exception and stays off, because `equip_char` fires those and one
of them kills you.

`mirror restore` puts the borrowed kit in a pack and the immortal's own
gear back on. What came off is remembered in `pcdata->mirror_worn` as
**vnums, not pointers** -- an object can be dropped, sacrificed or purged
between the two commands, and a stale pointer to one is a crash where a
stale vnum is merely a piece that does not come back. Neither field is
saved; a relog ends the mirror. The pack is filled before the immortal's
own kit goes back on, and `mirror_find_carried` only considers items at
`WEAR_NONE`, so a mirrored copy of something the immortal owns one of too
cannot be picked up in place of the original.

## Mining The Watch Log For Gaps

Two cheap sweeps find real gaps, and both were run on 2026-10-20
(`tests/test_help_keywords.py` pins what they found): every `help <x>`
a watched character typed, checked against the keywords of the topics a
mortal may read (an exact keyword wins in `do_help`, then a prefix, so
`help quest` reached QUESTION until QUEST was a keyword of AQUEST); and
the first word of every logged command, checked against the command
table and the socials -- a word refused many times is a command players
expect (`chat`, nine times). Alias names are logged as typed before the
expansion, so a short word repeated hundreds of times (`oe`) is somebody's
alias, not a refusal. Public channel lines in `log/channels.tsv` are the
third sweep: a shopkeeper saying "I don't trade with folks I can't see"
twice in three days is why the keeper now says what is hiding you.

**Two tools do those sweeps now** (2026-10-21), both reading the synced
files from `origin/main` after a `git fetch`, both from the repository
root, both stripping addresses from what they print:

- `python3 tools/log_report.py [--since 2026-10-20] [--player Name]` --
  players, `BUG:` lines with the commands before them, refused words
  (frequent ones listed apart as likely aliases), the same command five
  or more times running, deaths, black market and goblin events, coin
  picked up, and public chat. Never tells; they are not in the logs.
- `python3 tools/audit_players.py [--json] [--no-objects]` -- every
  mortal file against the game's own tables (`const.c`, `fixes.c`,
  `retired_objects`, the area files): a group or skill the class cannot
  hold, out-of-range values, a level past the remort cap, objects whose
  vnum is gone, and login fixes not yet applied. It exits 1 on any
  finding but a pending fix. The creation bug that handed every new
  character the mage's groups would have shown here weeks before a
  player asked about it in chat. Only files named 2-12 letters are
  characters; `Kyrus.Bu` and the like are hand-kept copies.

A routine runs both each morning in a fresh cloud session and reports
without changing anything. `tests/test_ops_tools.py` holds the table
parsing to the source.

## The Black Market

`src/blackmarket.c` (owner's design, 2026-10-20). Vesh the Smuggler, mob
29940 (`MOB_VNUM_BLACK_MARKET`) in `seasonal.are` with a shop that buys
nothing, is **a rare spawn, in the world about one hour in ten**: a visit
of twenty to forty minutes, three to six hours away, the first visit ten
minutes to six hours after a boot. His long description opens `(Rare)`
and his LOOK says plainly what he is and how he trades. While he is
about, `black_market_update()` (every mobile pulse) moves him every 45-75
seconds -- a step through an exit, or one move in eight a vanishing to a
random room -- never into a room `bm_room_ok()` refuses: guild halls
(`guild_hall_rooms()` in `special.c`, `guild_closed_rooms`' walk with
nobody admitted), staff, newbie, hero, private, no-mob, death-trap and
exitless rooms, and Hyrule, the yard, `seasonal.are` and `quest1.are`.

**One find, one customer** (owner, 2026-10-20: so several people cannot
buy from him in one place, but whoever finds him has time to buy one of
everything). A mortal standing with him has `BM_BROWSE_MAX` (90 s) to
start buying before he moves on. The first purchase opens a sale window
for that buyer alone -- `BM_SALE_FIRST` (60 s) plus `BM_SALE_MORE` (30 s)
per further purchase -- and anyone else is told he is with a customer.
When the window closes, the buyer leaves his room, or the buyer has had
one of everything, he vanishes to a random room with a line to the room.
His stock stays the same for the whole visit.

**Edge cases, checked 2026-10-20.** `black_market_sees()` wants the
looker in the room's `people` list, not just `in_room` pointing there:
CLAIRVOYANCE sets `in_room` to a friend's room for its LOOK, and showed
him. SCAN does the same on purpose and is let through by its own `scan`
flag. `can_see_obj` asks the holder (`black_market_holder`), so a copy
staff MLOAD does not read the real dealer's room. That copy is not the
market either: `black_market_buy_refuses` sends anyone away from a
keeper that is not `black_market_dealer`, so it cannot open a sale
window or record a purchase against the live stock. **He never dies**:
`black_market_cheats_death()`, asked first in `raw_kill_internal`, sends
him off whole to a random room (a staff slay sends him off the world
instead, so no corpse ever holds his stock), and `black_market_forget`
gives any other exit the away time, so he cannot come straight back with
a fresh stock on his old leaving time. A fight somebody started with him
is stopped each pulse, and his moves are topped up so a walk never
strands him. `add_hate` and a backstab's fatality refuse him and the
goblin both.

**Ten minutes in one area and he crosses the world** (owner,
2026-10-20): `bm_area_stale()` times the area he stands in, and at
`BM_AREA_MAX` he vanishes to a room in another (`bm_random_room_away`)
-- only when nobody is with him and no sale is open. The treasure goblin
does the same at `GOBLIN_AREA_MAX` while nobody is with or after him.

**Logged -- but never where he is now.** `log/` reaches a public
repository within a minute, and he stays twenty to forty minutes, so a
logged room was a map to him (found in review, 2026-10-20: the synced log
named his room within minutes). Arrivals (stock size, how long),
every stock in full (`bm_log_stock`, from `black_market_restock`: each
item's name, vnum, level and price; owner, 2026-11-02: always log what he
carries) and purchases (buyer, item, vnum, price) go to the log without a
room;
WIZINFO, which only staff online see, carries the room as well.
Departures and vanishings log the room he *left* and why, never where he
went, and a staff summons logs who called him, not to where. The goblin
follows the same rule. `bm_where()` writes a room the same way wherever
one is allowed.

**Rooms he never stands in**, beyond the list above: sky, deep water and
under water (`SECT_AIR`, `SECT_WATER_NOSWIM`, `SECT_UNDER_WATER`), which a
walker cannot follow into and the goblin could not run out of -- the logs
had him on a cloud, the Dragon Sea and a whirlpool; `ROOM_TELEPORT` and
`ROOM_RIVER`, which carry mobiles too (one drops on the Temple altar,
one in a no-mob death trap), and any room holding another shopkeeper --
`find_keeper` takes the first in the room, so he took over the shop.
Nobody may FOLLOW him or the goblin (`do_follow` asks
`is_unfindable_mob`): it walked a follower after every step and every
flight. His goods are seen by anyone with him who is not blind, dark
room or not (`can_see_obj`), since he wanders into night fields where
LIST otherwise said nothing was for sale.

**He is seen in his own room and nowhere else.** `can_see` asks
`black_market_sees()` after the wizinvis test and before the immortal-mob
shortcut: staff see him anywhere, nobody else from another room, and
PROJECT's stand-in (`MOB_VNUM_PSIONIC_PROJECTION`, now in `merc.h`) never.
Every remote finder -- `get_char_world`, `travel_target`, WHERE,
clairvoyance, TRACK, summon -- goes through `can_see`, so they all miss
him; `can_see_obj` hides his goods (`black_market_holds`), which is what
LOCATE OBJECT asks, and `oracle_can_see_char` refuses him by name. SCAN
steps the scanner into each neighbour, so it sees him one room out, and
skips him further out. A new way of finding a character elsewhere must go
through `can_see` or ask `is_black_market_dealer` itself. TELEKINESIS
only pulls what lies in rooms, so his pack is out of its reach anyway.

**The stock is chosen from the world, at run time, and the pool is
hundreds deep** (owner, 2026-10-20). `bm_build_gear()` marks every object
a G or E reset puts on a mobile outside the skipped areas and staff rooms,
then keeps, for each wear slot (`wear_obj`'s order) in each band of five
levels **from `BM_GEAR_MIN_LEVEL` (29) up** (owner, 2026-10-20: best in
slot from 29, and below that only what is otherwise rare or
unobtainable), the three highest scorers (`BM_PER_SLOT`): damroll,
hitroll and stats first, then hit points, armour and a weapon's average
blow -- up to 294 pieces; BLACKMARKET reports how many the world fills.
The rarities below come at any level. No-drop, no-remove, rot-death and
quest-token items are never sold. **He
carries `BM_STOCK_MAX` (five) things at most**: a holiday boss's drop at
40%, a training cake at 30% (the two holiday cakes) and a lucky clover
at 30% (Valhalla's 9943 and 9944) are
rolled first, and the rest is drawn from the pool, each made with
`create_object` at a negative level so nothing is randomised.

**Nothing progression-based, ever** (owner, 2026-10-20). `bm_progression()`
refuses Hyrule's whole object range (`BM_HYRULE_OBJ_FIRST`-`LAST`,
30200-30999: the Triforce and its pieces, the Master Sword, the
guardians' keys and treasures), every `ITEM_KEY`, and any object a door
or a container in the world takes as its key; both the gear table and
`bm_stock_one` ask it, so a hand-written rare list cannot slip one in.

**Prices.** The standard price is sixty kills of the item's level
(`bm_kill_value`, the averages of `mob_index_set_wealth`) or three times
its cost, whichever is more, and a cake forty level-50 kills. **Anything
no reset puts on a mobile costs `BM_RARE_MARKUP` (five) times that**
(owner, 2026-10-20: black market stuff is expensive and hard to get) --
the holiday drops, the cakes, the clovers. Rounded to whole coins, never
haggled. Because the standard is anchored to the item's level, a low
level rare piece stays cheap even marked up: the level 5 clover is about
fifteen gold.

**One of each, per character, per stock.** The stock's id is the time it
was rolled; `pcdata->black_market_stock` and `black_market_bought` (the
vnums) save as `BlackMarket <id> <vnums>~` under **case 'B'**, written
at the purchase. A new visit is a new allowance. `extract_char` calls
`black_market_forget`, so a PURGE cannot leave a dangling pointer, and
`is_safe` already refuses any shopkeeper. `TOC_BLACK_MARKET_STILL` holds
his wandering, his browsing limit and his departure for the live tests;
the sale window still runs, so the tests can watch it end.
`tests/test_black_market.py`.

## The Treasure Goblin

`src/goblin.c` (owner's design, 2026-10-20, after Diablo's). Mob 29941
(`MOB_VNUM_TREASURE_GOBLIN`) in `seasonal.are`. **There is always one**:
`treasure_goblin_update()` (every mobile pulse) spawns one at boot and
another a minute to three after a death, at a room `gob_room_ok()`
allows -- the black market's rooms (`black_market_room_ok`) less safe
rooms, the Temple and the altar, because a goblin nobody may strike is a
goblin nobody can finish. He is a sentinel to `mobile_update` and does
his own wandering under the same rule. **He is hidden as the dealer is**:
`is_unfindable_mob()` covers both in `can_see`, SCAN and the Oracle.
`TOC_NO_GOBLIN` stops the automatic spawn and `tests/live_mud.py` sets
it by default; `TOC_GOBLIN_STILL` holds his wandering and his portal.

**The chase.** `damage()` asks `treasure_goblin_blow()` before its
message: a landed blow takes a share of his health set by how hard it
hit -- one thirteenth for 160 damage and up, one eighteenth below 15
(owner, 2026-10-20: a level 50 must not finish him in a few blows, and
a low level must still be able to) -- so hit points never decide who
can kill him and the floor is twelve flights. After the blow, if he
lives, `treasure_goblin_struck()` spills coin and sends him through a
random exit with `move_char`, after `stop_fighting(gob, true)`, so a
caller's `ch->fighting != victim` check stops the swings that follow;
`gone_after_blow()` reads him as gone. **Nothing holds him** (owner,
2026-10-21: immune to stuns, always flees after a hit):
`gob_shake_off()` strips a stunning blow, sleep, confuse and maze and
stands him up, in `_struck` before every flight and every pulse in
`treasure_goblin_update`, and `do_confuse` refuses him outright through
`treasure_goblin_refuses_daze()` before any mana is spent -- confuse
deals no damage, so it never made him run, and a confused mobile's
step is picked at random by `move_char`, past `gob_pick_exit`'s choice
of a room he may stand in. `multi_hit` returns at once for him: he never
strikes back. His own poison and plague do nothing to him. His hit
points are clamped each pulse so a tick's regeneration cannot undo a
chase.

**The portal.** As in Diablo, a chase has to be kept up: `GOBLIN_ALONE`
(60 s) without a blow and he starts a portal, through it a pulse later
to a random room, wounds kept; a blow while it opens collapses it.

**The money is counted in kills.** Spills are four to eight, and the
hoard about two hundred, of `black_market_kill_value()` at the striker's
or killer's level (a pet's master's), so it is worth chasing at every
level. `treasure_goblin_slain()` runs in `raw_kill_internal` before
`make_corpse`: the hoard goes into his purse with `gain_copper` and out
into the corpse as piles, with half the time
`black_market_gear_for_level()` -- the best placed piece for a random
slot within five levels below the killer's -- and a tenth of the time a
black market rarity.

**An instant kill is a hard blow.** `treasure_goblin_cheats_death()`,
asked first in `raw_kill_internal`, turns a death ray, a fatality or a
farslayer into one blow of the largest share (a thirteenth) and a flight;
only a death `damage()` already decided (`POS_DEAD`) or a staff slay kills
him -- and the blow is a share of where the last real blow left him:
a farslayer sets his hit points to 1 before `raw_kill`, so
`cheats_death` puts back `gob_hp` before subtracting. Healing does not
help him either: `treasure_goblin_blow` and `_struck` hold him at or
below `gob_hp`, or a cleric healing between a partner's blows kept him
spilling coin for ever. His moves are topped up so he never runs out.
**One share a flight** (`gob_floor()`): his hit points may not fall
below one hardest share for every flight so far and one more, so he
cannot die before his twelfth flight; a blow that would take more
takes nothing, and he still runs. History, so nobody brings it back:
for one night bash, trip and stunning blow *held* him, and a hold let a
fighter's rounds land shares with no flight -- Trentlin's bash wore one
down that way on 2026-10-21 and Misery finished it in two blows. Flights
are counted (`gob_flights`) only when he leaves the room; the kill line
says how many. A copy staff MLOAD runs and spills like him but leaves the real
goblin's chase clocks alone, and his hoard is capped where `long` is 32
bits. Appearances go to the log and WIZINFO, the room to WIZINFO only;
kills to both with the room (he is dead); escapes and drifts to the log
with the room he left. Staff command GOBLIN.
`tests/test_treasure_goblin.py` chases one down live.

## Exploration Maps And The Fog

`src/maps.c` (owner, 2026-11-12: the Mudlet map shows only rooms a character
has been to, unless they hold the area's map; Dresden and the starting areas
always). The game decides and the package only draws:

- **Known** is `map_room_known`: an immortal by level (`map_sees_all`,
  never trust: owner, 2026-11-12, a mortal trusted to build explores like
  anyone) knows everything; an area in
  `map_always_known_files` (dresden, school, limbo, dummy -- the one table);
  the room the character stands in (a built area's never reaches the
  achievements' set, and Map.Known left out the room Room.Info had just
  named, so the package fogged it; review, 2026-11-13);
  a room in the achievements' `rooms` set (walked into); or the room's
  **region** held. A region is an area (`achievement_area_id`), except that
  each Hyrule dungeon (its `hyrule_dungeon_gate` range) is its own
  (`map_region_id`, a hash of `hyrule.are#dungeon-N`), so an area map of
  Hyrule shows the overworld. A region is held when it is in the new set
  `map-areas` (`AchSet`, case 'A'), or, for a dungeon, when its NES map's bit
  is in `AchMaps` (`achievement_hyrule_maps`, set on getting the map since
  October) -- so dungeon maps already found count, and nothing new is saved
  for them.
- **GMCP `Map.Known`** (`gmcp_send_map_known`, from the prompt block in
  `comm.c` beside `gmcp_send_room`): the known rooms as vnum runs, in parts
  of at most `MAP_KNOWN_PART_BYTES`, `"all": true` for an immortal by level. It is sent when
  `d->gmcp_map_known_sent` is false -- a new connection or GMCP (reset in
  `gmcp_reset_snapshots`) and `map_known_changed(ch)`, which every map
  learned calls (`map_grant_region`, and `achievement_note_object_vnum` when
  a Hyrule map bit is new). A room walked into needs no message: the package
  reads `Room.Info`. A new way to learn a map goes through
  `map_grant_region`.
- **The package's fog** (1.5.12, corrected in 1.5.13 and 1.5.16): the room
  the player stands in (`tocMudlet.lastRoom`) is never fogged; a fogged
  room's special exits and those into it are kept in its record and put
  back with it, and the published links (`tocMudlet.links`, from
  `directions.json`) are laid again after every pass (`tocMudlet.relink`);
  the record is saved on `sysExitEvent` (`tocMudlet.flushFog`), not only
  five seconds after a pass. Played against the fake mapper only, not in
  real Mudlet (review, 2026-11-13).
- **The package's fog** (1.5.12, corrected in 1.5.13): unknown rooms are
  deleted from the profile's map and kept, with coordinates, area, name,
  terrain, mark, doors and both ends of every exit (with the door on the
  exit into it), in `toc-fog.lua` (`getMudletHomeDir()`, `table.save`/
  `table.load`); `tocMudlet.unfog` puts one back and relinks it.
  `Room.Info`, `Hyrule.MapRoom` and a new `Map.Known` unfog, and a smaller
  `Map.Known` (GRANTMAP ... REVOKE) fogs again; a new map in the profile
  (`tocgui atlas confirm` or `force` after its own `loadMap`, or `sysMapDownloadEvent`, which
  Mudlet raises only after its own map download -- the GMCP `Client.Map`
  one -- has parsed) starts the fog afresh. The atlas itself still holds
  every room it did: the fog is the client's, never the generator's.
  **Mudlet's rules, read from its source** (`TLuaInterpreterMapper.cpp`,
  `TRoom.cpp`, `TRoomDB.cpp`, `TMap.cpp`, 2026-11-12) and played by the
  fake mapper in `tests/mudlet_fog_spec.lua`: `getRoomExits` names exits
  "north" ... "down"; `setExit`/`setExitStub` take short or long names;
  **doors are keyed "n" ... "nw", "up", "down"** -- `setDoor(id, "u", n)`
  is refused as a special exit, so `doorKey()` maps u/d (up and down doors
  were never drawn before 1.5.13) -- and `setDoor` needs an exit or a stub
  in that direction; **`deleteRoom` takes the doors off its neighbours'
  exits into the room** (`removeExitExtras`), so a fog pass reads every
  record before deleting any, and leaves an exit stub with its door on a
  room still drawn where an exit went into the fog.
- **Map items**: one prototype, `OBJ_VNUM_AREA_MAP` (96, limbo.are, level 0),
  `ITEM_MAP` with `value[0]` `MAP_ITEM_AREA` (92 -- never 0, which `save.c`
  drops) and `value[1]` a room of its region; `map_item_create` names it.
  READ learns it and extracts it (`map_item_read`, from `do_read` after the
  Hyrule tools); one already known is left whole. `make_corpse` gives a
  slain mobile's corpse its area's map `MAP_DROP_PER_MILLE` (5) in a
  thousand (`map_corpse_drop`; never in Hyrule, for a pet or a charmed one;
  `TOC_MAP_DROPS=always` in tests), tagged `map` for the balance feed.
- **The cartographer** (mob 29942, `seasonal.are`): a twenty-to-forty-minute
  visit every two to five hours (`cartographer_update` beside the goblin's),
  in a room `black_market_room_ok` allows, not safe, outside Hyrule, in a
  mappable area; scaled to the mean level of the area's mobiles; walks the
  area himself (sentinel). Hidden as the dealer is (`is_unfindable_mob`),
  arrival logged without a room, WIZINFO with it; `cartographer_forget` from
  `extract_char`; `cartographer_slain` from `raw_kill_internal` puts the map
  of where he fell into his pack before `make_corpse`.
  `TOC_NO_CARTOGRAPHER` (set by `tests/live_mud.py`) and
  `TOC_CARTOGRAPHER_STILL` are for tests; staff CARTOGRAPHER calls him.
- **Explored**: every room of an area that counts (`map_room_countable`:
  `achievement_room_counts`, not a death trap, newbie or hero room, not in a
  guild hall, entered by some other room's exit) walked into, for an area of
  `MAP_EXPLORE_MIN_ROOMS` (10) or more: the set `explored-areas`, checked by
  `map_room_visited` when a room is new and by `map_login` at login from the
  rooms already saved (the file proves it). The per-area lists are rebuilt
  when `top_room` or `top_vnum_room` moves.
- **Staff**: GRANTMAP (L5; online or offline, `rank_protects`, saved, logged,
  WIZINFO at the pair's level) and CARTOGRAPHER (L5). `GRANTMAP <player>
  <map|all> REVOKE` takes maps back under the same rules
  (`map_revoke_region`, `map_revoke_everything`, through
  `achievement_set_remove`/`_clear`): only what the `map-areas` set holds;
  rooms walked stay known, a dungeon's NES map bit (`AchMaps`) is the
  achievements' record and is kept, and no achievement is taken back. It
  calls `map_known_changed`, so the client gets the smaller list at the
  next prompt (`tests/test_grantmap_revoke.py`). Player: MAPS (last in
  the command table, so no shorter word moved). Achievements `maps-*`
  (`ACH_REQ_AREA_MAPS`, `map_held_count`), `explored-*`,
  `cartographer-slain`, `master-cartographer` (cohort `cartography`).
  `tests/test_exploration_maps.py`.

## Alignment

`src/alignment.c` (owner, 2026-10-21: rebuilt to be "more modern"; the
design was chosen from four options -- a tiered single axis, kills plus
Temple deeds plus quests, tier perks plus an XP bonus plus shop prices,
and existing values kept). The number is unchanged on disk (`Alig`) and
`IS_GOOD`/`IS_EVIL` still start at 300/-300, so the 615 anti-good,
anti-evil and anti-neutral items and every spell that reads a side mean
what they did. The rules:

- **Every change goes through `alignment_shift()`.** It clamps, tells a
  DAMAGENUMBERS player the small moves, tells everyone a change of tier
  and logs it with `watch_log`. Do not write `ch->alignment` anywhere
  else in gameplay code; SET and the loader are the exceptions.
- **You are what you slay** (`alignment_kill`, from `xp_compute`): the
  side opposite the victim's, a point per hundred of its alignment, half
  eight levels down, nothing fifteen down; neutral and `ACT_NOALIGN`
  victims (every school monster, by race) move nothing. The old rule
  pushed you away from every victim, so -1000 and 1000 were one-way doors.
- **No kill pays less** (`alignment_xp_percent`): 100%, plus 10% a tier
  for slaying the other side, 10% for the balanced slaying either.
- **Perks are for players only**, at three hooks: `alignment_damage_mod`
  before `check_immune` in `damage()`, `alignment_drain` inside the block
  where hit points really come off (so the dummy, which absorbs, feeds
  nobody), and `alignment_regen` at the end of `hit_gain`.
- **Shop prices** go through `alignment_price()` at all five `get_cost`
  call sites in `act_obj.c`; the black market is exempt. A new price
  shown to a player must be wrapped the same way. **Nothing may pay a
  player above list or sell below worth**: no shop's buyback exceeds 100,
  so that is what keeps buying at one shop and selling at another from
  being a loop -- and **a haggled sale is capped at worth** for the same
  reason, from the unadjusted list price. The first draft paid a tenth more to a keeper's own side,
  which opened thousands of them; `test_alignment.py` brute-forces the
  floor and checks every shop's buyback.
- **`alignment_shift(ch, delta, loud)`**: loud reports small moves to
  DAMAGENUMBERS and takes off gear when the side changes. A vampiric
  weapon's point a hit is quiet -- a line a swing was spam, and zapping
  the weapon mid-swing pulls it out from under the blow. Tier changes are
  always announced. GMCP `Char.Status` carries the `tier`, resent only when it changes.
- **The dark's drain** counts only the hit points the victim had and
  never the treasure goblin, whose damage is a share of his health.
- **Gear checks** are `alignment_rejects_obj()`; `test_alignment.py`
  fails on an open-coded `ITEM_ANTI_EVIL && IS_EVIL`.
- **DEVOTE** is a Temple deed (4207 or the altar 4208): `ALIGN_DEED_SHIFT`
  for `ALIGN_DEED_KILLS` kills' coin, `ALIGN_DEED_COOLDOWN` apart, saved
  as `AlignDeed <epoch>` under **case 'A'**, clamped to one wait on load.
- `alignment` and `devote` sit after `alias` and `deposit` in the command
  table, so `al` is still ALIAS and `de` still DEPART.

## Rested Experience And Daily Quests

Both after World of Warcraft (owner, 2026-10-20).

**Rested** lives in `src/rested.c`. `rest_xp_on_quit()` runs in `do_quit`
before the save and asks `rest_room_ok()`: safe, hit point or mana
regeneration rooms, the Temple, the altar (the pit healer) or the
character's `recall_room()`, never a jail; an idle character already moved
into the void is judged by `was_in_room`. `rest_xp_on_login()` runs in the
nanny beside `psionic_login` -- a real login only, never a reconnect -- and
banks `REST_PERCENT_PER_HOUR` (5) of a level per hour since `last_logout`,
to `REST_CAP_PERCENT` (150). `group_gain` adds `rest_xp_bonus()` to each
kill: as much again, while the pool lasts, and nothing where `gain_exp`
would refuse it (level 50, the remort cap). Saved as `Rested <pool>
<eligible>` under **case 'R'**. Less than `REST_MIN_AWAY` (15 minutes)
away is a relog, not a rest, and banks nothing; the minutes are capped at
what fills the pool before they multiply a level's span, which a hero's
span times a long absence would otherwise overflow in a 32-bit `long`.
`rest_xp_clamp()` holds the pool to a level and a half **of the level
the character is now**, at login and at every draw: the cap used to be
applied only when rest was added, so a hero's pool carried through a
remort doubled about ten levels of a level 3's kills. The login line for
somebody who did not quit somewhere safe says they come back unrested,
not that they "slept rough": a crash, a lost link and a file from before
rest existed all land there too.

**REMOVE CURSE leaves Hyrule's bound items alone** (`hyrule_bound_object`
in `hyrule.c`: a NODROP object in `HYRULE_OBJ_FIRST`-`LAST`). Triforce
pieces and the old men's gifts are NODROP so one character cannot carry
another through, and the spell stripped NODROP from anything; the pit
healer now refuses an uncurse, free, when `remove_curse_has_work` finds
nothing to lift. **REPAIR ALL** mends everything worn and carried,
cheapest first, as far as the purse goes (`repair_all`, `repair_mend`).

**Dailies** live in `quest.c`, beside the ordinary quest and apart from
it: `ch->questdaily` marks one, cleared on the line after every
`questemergency` clear (`tests/test_rested_and_dailies.py` checks), and
`complete_automatic_quest` hands a daily to `complete_daily_quest`, which
pays coin and daily points and never touches the gamble, the streak or
`nextquest`. **The prices are a promise** (owner, 2026-10-20: every daily
for a month buys about one train): a point a daily, one for the set, and
`daily_streak_bonus()` for days in a row with all three; a train is
`DAILY_TRAIN_COST` (160) against a perfect month's 162, which
`tests/test_rested_and_dailies.py` recomputes from the constants. Change
one and check the month still lands on a train. Abort, timeout and logout spare a daily the streak and the
cooldown. **Giving a daily up costs `DAILY_GIVE_UP_WAIT`** (ten minutes
before the next daily, saved as `DailyWait <epoch>` under **case 'D'**
while it runs): without it, abandoning and asking again rerolled the
target until it stood next door. A request that finds no target puts
`nextquest` back as it was, since `generate_quest` sets it. GMCP's quest
feed sends the target room's `num` to staff only, as WALKTO QUEST is;
the Mudlet client falls back to walking to the area. **The ordinary
cooldown runs while logged out too** (`quest_login_cooldown`, from the
nanny): `quest_update` only counts characters in the game, and Trentlin,
back after nine hours, was told to wait fourteen minutes. `quest_update` decrements the cooldown and a quest's countdown
side by side -- they were an if/else, which froze a daily taken during a
cooldown. Saved as `Daily <points> <day> <done> <streak> <last full day>`
under **case 'D'**, the day
being `current_time / 86400`. **The day does not turn under a daily
that is out**: `quest_daily_rollover` waits for `questdaily` to clear, and
a finished set's streak is judged by `daily_day`, the day it was taken --
otherwise a third daily finished at five past midnight UTC counted toward
the new day and cost the set and the streak. **Read each saved value into a local
before clamping it**: `UMAX`/`URANGE` evaluate their argument more than
once, and a `fread_number` inside one reads the file twice and desyncs the
loader -- the first draft of these keys hung the login.

## The Oracle's Sanctum Is No Inn

SLEEP in room 8 (`ROOM_VNUM_ORACLE`) is refused by
`oracle_refuses_sleep()`, asked first in `do_sleep` (owner, 2026-10-20:
kick them out immediately). Her supplicant's audience ends through
`oracle_dismiss(TRUE)`; anyone else goes to `oracle_saved_room()`'s
answer. Staff are exempt. `tests/test_oracle_sanctum_live.py`.

**Only a player killer comes back dazed** (owner, 2026-11-13: "the oracle
should have no stun for players that are not pkill"), and **PRAY waits out
trouble instead** (owner, the same day: "prevent players from fleeing and
then immediately praying just to get away from a mob or a pkiller"):
`pcdata->pray_after` (memory only) is set by `oracle_note_flight` on a
successful FLEE (`ORACLE_FLEE_WAIT`, 3 minutes; `ORACLE_PK_WAIT`, 10, from a
player) and by `oracle_note_pk_fight` every round of a fight between players
(beside the battleticks), and `oracle_is_hunted` counts any character whose
`hunting` is them, a player's TRACK too. `TOC_ORACLE_FLEE_WAIT` shortens
both for tests. A question put to her raises `ACHIEVEMENT_EVENT_ORACLE_ASKED`
(Seeker of Answers) and tells the tutorial (`tutorial_oracle`).

**Coming back from her is a minute's daze on the clock, never lag**
(owner, 2026-10-27: it looked like the mud was lagging). It was
`WAIT_STATE` for a tick, and lag counts down only while a command waits,
so the first command typed sat unanswered for a minute.
`pcdata->oracle_daze_until` (memory only) is set by `oracle_come_back`;
the input loop asks `oracle_dazed()` before running any line and refuses
all but QUIT and a blank line, saying how many seconds are left;
`oracle_daze_update()` (every pulse) says when it ends. `TOC_ORACLE_DAZE`
shortens it for tests. **A prayer said in a `ROOM_SAFE` room comes back
with no daze** (owner, 2026-10-27): `oracle_come_back(ch, prayed_from)`
is given the room prayed in -- the altar (4208) is safe, the Temple floor
(4207) is not.

**The game never waits on an Oracle spool, and loses nothing to one**
(review, 2026-11-12: `F_SETLKW` on `oracle.ask` and `oracle.queryresult`
held the whole game while the web process kept the lock, and
`oracle.query` was emptied before its results file was opened). Every
spool lock in `oracle.c` is `oracle_try_lock` (`F_SETLK`). A question or
control record is built at once and held in memory (`oracle_held`, at
most `ORACLE_HELD_MAX`; past that the supplicant is told the mists are
closed), and `oracle_spool_flush` -- at the ask and every pulse, from
`oracle_process_queries` -- writes all held records or none, cutting a
failed write back to the spool's size. Lookups take both locks without
waiting, write their findings with `write()`, and empty `oracle.query`
only after; a failure cuts the results back and keeps the requests, so
each is answered once. A spool that stays shut logs one line a minute,
counts only (a lock, only once held past `ORACLE_BUSY_QUIET`, 5 s: the
poller takes it for a moment every few seconds). **A question goes only after its save landed**: the poller
reads the asker's gear from their file, so `DURABLE_FAILED`
(`oracle-save` for tests) refuses it -- measured at 1-3 ms a question
with 1,700 objects carried, so the save stays.
`tests/test_oracle_spool_live.py` holds each lock from Python, makes the
files directories and `/dev/full`, and counts the records.

## Disasters And The Black Dragon

`src/disaster.c` (owner, 2026-10-23: fix them, rework them, and let the
black dragon carry you off to a fight you choose). `disaster_update()`
runs every six or seven seconds from `update_handler`; an occupied area
other than Mud School and Limbo is struck two times in ten thousand per
cycle (`DISASTER_CHANCE`). The rules:

- **A disaster warns before it hurts.** The cycle that starts one only
  tells the area (`disaster_warning`); `disaster_warned` is set on the
  next cycle, which strikes, and every cycle after that ends it half the
  time or strikes again. Fire, tidal wave and the dragon strike once.
- **It never kills.** `disaster_harm()` leaves one hit point and takes
  them off directly -- not through `damage()`, which would make the
  victim their own attacker and feed the dark's drain and a vampiric
  weapon from their own wounds. An earthquake knocks the character down
  (`POS_SITTING` and a round of lag); nothing sets `POS_STUNNED`, which
  lasted to the next tick.
- **Shelter** is `disaster_spares()`: NPCs, staff (by level),
  characters below `DISASTER_MIN_LEVEL` (10), and the Temple, the altar,
  safe rooms and arenas (the training yard). A flood sweeps through real
  moves (`move_char`), so guards, private rooms and Hyrule's gates still
  refuse it.
- **The weather decides two of them**: a flood needs rain, a lightning
  storm `SKY_LIGHTNING` (it needed clouds). Staff DISASTER ignores the
  weather.
- **The dragon** (mob 4474) is created per encounter: `dragon_snatch()`
  takes one character in the area who is a mortal of level 10 or more,
  outdoors, linked, out of a fight and not in a no-recall room or jail,
  to another outdoor room of the same area (`dragon_landing`: no NO_MOB,
  safe, private, teleport, river or death-trap room, nothing
  `travel_spell_refuses`, no other player) and lands beside them,
  `dragon_scale`d to two levels above them with three times
  `dummy_typical_hp` at that level. It is not aggressive and has no spec
  fun (the old `spec_kidnapper` was removed, 2026-11-11). It leaves
  `DRAGON_WAIT` (180) seconds after landing, or `DRAGON_PREY_GONE` (15)
  after its prey leaves, never during a fight. Killed, its hoard goes
  into its purse before `make_corpse` (`disaster_dragon_slain`, from
  `raw_kill_internal`), as the goblin's does: `DRAGON_HOARD_KILLS` kills'
  coin and **always a piece of gear** from `black_market_gear_for_level`
  at the level of the one it took (`dragon_prey_level`, kept even if they
  quit; owner, 2026-10-23), with a rarity on top `DRAGON_RARE_CHANCE` in
  a hundred or when the level finds no gear. `extract_char` calls
  `disaster_dragon_forget`; the quest master never picks it.
- **Logged without the room it waits in**: who was taken and from which
  area file; WIZINFO carries the rooms. `TOC_DRAGON_WAIT` shortens the
  wait for the live test (`tests/test_disasters.py`).

## The Creator's Dice

Owner, 2026-11-17: whatever is luck, the creator alone (trust 72, `CR`)
may decide on demand, and nothing of it reaches the public changes list.
`src/fate.c`: FATE <player> MISRECALL [vnum] | EMERGENCY | RUSH | MAP |
DISASTER <kind> | CLEAR sets `pcdata->fate_*`, never told to the player,
and FATE <player> LUCK <hours> [points] | LUCK OFF gives or ends the timed
`luck` affect (see The Holiday Calendar; not a fate spent by a roll, and
CLEAR leaves it),
saved as `Fate <misrecall> <room> <contract> <map> <disaster>` under
**case 'F'** (written only when one is set, each read into a local and
held to its range) so it waits across logins; a player not in the game is
loaded with `offline_player_load`, fated, saved and extracted (owner,
2026-11-17: offline and queued). A misrecall may name a death trap -- the
creator is warned, the tick's death trap kills. Each is spent by the code
that makes the roll it replaces --
`fate_take_misrecall` at `recall_travel`'s misfire (own prayer only; a
refused prayer leaves it waiting; it beats sure recall and clover luck),
`fate_take_contract` at the questmaster's contract roll, `fate_kill_map`
after `make_corpse` (`map_corpse_drop_sure`; an area with no map keeps
it), a fated disaster in `disaster_update` (`disaster_strike_sure( NULL,
...)` every cycle the player is playing, out of a fight and a shelter,
where the kind reaches). DISASTER <kind> <player> at somebody offline
queues the same fate (`fate_queue_disaster`). DISASTER <kind> AREA <area> and DISASTER <kind> <player> are the
creator's too (`get_trust >= LEVEL_CREATOR` inside DISASTER, which stays
L5): the area form begins a disaster where somebody stands; the player
form is `disaster_strike_sure` -- no saving throw or dodge (`strike_sure`),
nobody else, never staff or a shelter, never what the sector rules out
(`disaster_reaches`), no survival achievement. GRANTPSI moved to `CR`, so
its live tests' staff fixtures carry `Creator 1`. Each is logged with
`Fate:`/`Disaster:` and WIZINFO at `LEVEL_CREATOR`. A new luck the creator
should command is a FATE word spent where its roll is made
(`tests/test_creator_luck.py`).

## The Holiday Bosses

The Headless Horseman (29910) and Father Winter (29911) in
`area/seasonal.are` are **not aggressive and do not wander** (owner,
2026-10-20): `ABGV`, sentinel and stay-area. They were `AFGV`, so a
boss announced in the square had walked off by the time anyone arrived
-- the undead race's departure line read as fleeing -- and attacked
whoever it met on the way. Their drop tables are `horseman_drops` and
`father_winter_drops` in `season.c` (`EVENT_DROP`: vnum, percent, role),
read by `make_corpse` to roll the loot and by `show_char_to_char_1`
through `event_boss_show_drops()` so LOOK tells the player what falls
and how often; the FALLBACK row is added when nothing else fell. Change
a drop in the table, nowhere else. `tests/test_event_boss.py`.

## Wizinvis Leaves No Trace

`wizinvis_hides(wch, looker)` in `handler.c` is the one test for whether
a wizinvis player is hidden from somebody: `PLR_WIZINVIS` at a level
above the looker's `sight_trust()`. `can_see` asks it first, and
`act_new` in `comm.c` asks it to **drop** a wizinvis actor's `TO_ROOM`
and `TO_NOTVICT` messages for anyone it hides them from, rather than
deliver them with "someone" in the name's place (owner, 2026-10-20:
nobody below the level sees anything). `PERS()` says "someone" for
anyone unseen; it used to say "An Immortal" for an unseen immortal,
which announced every wizinvis recall to the room. Messages aimed at a
victim (`TO_VICT`) still land, and name an unseen immortal "an
immortal" (owner, 2026-10-23: a poke or a tell from staff says so; a
poof stays unseen): `pers_acting_on()` in `handler.c` decides it, for
`act()`'s `$n` in `TO_VICT` and for TELL, REPLY and GTELL. What a room
sees stays `PERS()`, "someone". `act()` capitalises the first letter
past any leading colour escapes, so "An immortal pokes you" is not
"an immortal" behind a social's colour code. The per-recipient
loops that bypass `act()` were audited on 2026-10-20 and each already
asks: `do_goto`'s bamf loop (trust against `invis_level`), WHO and the
GMCP online feed (`online_can_list`), `show_char_to_char`, `do_count`,
`do_where`, `do_scan` and the GMCP room list (`can_see`). `do_say` tells a
wizinvis speaker when nobody below the level heard, and its chat-pane
loop skips them too; a new per-listener loop that bypasses `act()` --
as `do_goto`'s bamf loop and the GMCP feeds do -- has to ask the helper
itself. `tests/test_wizinvis.py` walks, speaks and recalls past a
mortal both ways. **A staff notice naming somebody goes out at their
`staff_notice_level`, and one naming two at the higher of the pair's**
(`staff_notice_level_pair`): resurrection, EMPOWER, TITANIC (staff and
crafted) and GRANTPSI named a wizinvis participant to every builder until
2026-10-26. A spell's spoken words reach each listener by `TO_VICT`, so
`say_spell` skips anyone `wizinvis_hides` the caster from
(`tests/test_notice_visibility.py`).

## Connections: Lookups Off The Loop, And The Guard

**Every waiting connection is taken in one pass** (review, 2026-11-12).
`init_socket` listens with `SOMAXCONN` on a non-blocking socket, and
`init_descriptors` accepts until `accept` says EAGAIN, at most
`ACCEPT_BURST_MAX` (64) a pass; `init_descriptor` still runs the guard and
the lockout on each one. The backlog was 3 and the loop took one a pass:
four clients connecting before any logged in -- every live module does
that -- lost a greeting (macOS reset the connection; Linux left it
silent). `tests/test_connection_burst.py` opens 24 at once. **Keepalive**
is `src/tcpkeep.c` (no `merc.h`): TCP_KEEPIDLE, or TCP_KEEPALIVE on macOS,
which has no TCP_KEEPIDLE; every setsockopt is checked and a failure
logged once a boot (`tests/test_tcpkeep.py` reads the options back from a
real socket and builds the macOS branch on any host).

Found by the play journal's stall rows (2026-11-06): every slow pulse
lined up with an outside connection, because `new_descriptor` called
`getnameinfo` on the single game thread. **Nothing on the game loop may
wait on a resolver.** `src/dnsasync.c` is a worker thread with two bounded
queues and no game state (it includes no `merc.h`); `connection_spoke()`
in `comm.c` submits a lookup at a connection's first line -- after a
PROXY header has named the real address -- and logs `Sock.sinaddr` then,
so a silent scanner costs neither. `dns_collect()` runs at the top of
each pulse, gives a name only to the descriptor still holding its
`dns_serial` (`close_socket` zeroes it), refuses a name that is not plain
host characters (`host_name_clean`), and asks `check_ban` again, closing a
connection banned by name. Both builds link threads (`-pthread`,
`Threads::Threads`). `DNS <address>` by hand still blocks, deliberately.
`TOC_DNS_LOOPBACK=1` looks loopback up and `TOC_DNS_DELAY_MS` slows the
worker, for tests. Two workers (`DNS_WORKERS`), so one slow resolver
does not hold every lookup behind it; `close_socket` cancels a queued
lookup (`dns_async_cancel`), a job queued past `DNS_JOB_MAX_AGE` is
dropped, and staff DNS shows the counters (`dns_async_stats`: asked,
named, nameless, queue full, cancelled, expired, stale, average and
slowest ms). There is no cache and no per-lookup deadline: `getnameinfo`
cannot be interrupted safely, and a thread is never cancelled.

**A connection's address is not its host name** (review, 2026-11-06).
`d->addr` (`NET_ADDR`, `src/netaddr.c`: family and bytes) and
`d->addr_text` (canonical text) are set at accept or by the PROXY header
and never change; `d->host` is display only, and `d->host_resolved` says
whether it is a name `dns_collect` gave. `d->ip` is the 32-bit guard and
throttle key (`net_addr_guard_key`: IPv4 itself, an IPv6 /64 folded into
240.0.0.0/4) -- internal, never shown as an address. **Anything that asks
"is this the same address" or "is this banned" reads `d->addr`**:
`check_ban(d, type)` matches an address ban by bytes (`net_addr_equal`)
whatever DNS did, and a host-name ban only against a resolved name;
`wizinfo_same_host` compares `d->addr`, exact (not the /64); SOCKETS IP
and DNS LIST show `addr_text`. The host string used to be what all of
them compared, and the resolver rewrites it: a numeric ban stopped
matching once a PTR name came back, one address went unreported as
shared while only one connection had resolved, and two addresses with
one PTR name were reported as one. BAN and ALLOW store an address in its
canonical spelling (`net_addr_canonical`), so an IPv6 ban typed whole
matches the compressed form the web bridge sends. A parsed address is
the whole string (`net_addr_parse`): a numeric prefix is no address.
Staff listings of connections ask `staff_may_see_descriptor` (SOCKETS's
rule: the body and, switched, the original) and leave a hidden row out
whole; DNS LIST had shown a creator SOCKETS hid. `new_descriptor`
refuses a descriptor at or past `FD_SETSIZE` before it is one.
`tests/test_client_addresses.py`, `tests/test_guard_addresses.py` (the C
harness for `netaddr.c` and `guardstore.c`).

**The connection guard** (`src/connguard.c`; owner's rules, 2026-11-06:
never auto-ban an address a player uses; staff BAN still applies; staff
hear of every automatic action). **A paused address is reset at
connect with no reply** (owner, 2026-11-13, superseding the same day's
"a pause stops new characters, never a login": "prevent them from even
establishing a connection at all when paused", "i'm not sure paused
should get any notification"). `conn_guard_admit` sets
`d->guard_reset` for a pause or a flood, and `init_descriptor` and the
PROXY path then write nothing and `close_socket` closes with
`SO_LINGER` 0 -- an RST, as a closed port answers. The kernel completes
the handshake before the game sees it; refusing that needs a firewall. A
player's address is never paused, so a player is refused only on an
address the guard does not know; DNS ALLOW lets them in, and a login
already at the prompt when a pause begins still lifts it.
`conn_guard_new_char()` still refuses creation from a pause that began
mid-connection. **Pauses survive a restart** (owner, the same day):
`log/guard_pauses.tsv` -- address, paused until, pauses this week, last
pause, flood until, strike window, strikes, refused in all -- written
aside and renamed in at once when a pause starts or ends and within
`GUARD_SAVE_SECS` of a strike, read at boot by `guard_pause_load` (whole
records, nothing past the longest pause ahead; a file there and not read
whole is never written over, as `login_lockouts.tsv`), so a pause keeps
its length and doubles across deploys. **Every connection that goes
nowhere is logged with its address** -- `<addr> closed without a word
(strike n of 6 in 6 hours)`, or `(...; not counted)` with the reason --
and refusals by address, the first at once and then a line a minute
with how many came since and the total refused. An address is
paused after `GUARD_STRIKES` (6) strikes in `GUARD_STRIKE_WINDOW` (6 h) or
`GUARD_BURST` (20) connections in a minute, `GUARD_BLOCK_BASE` (6 h)
doubling per pause in a week to `GUARD_BLOCK_MAX` (7 days). **A strike is
counted at close** (`conn_guard_closed`, from `close_socket`) for a
connection that reached no password prompt (`d->guard_named`, set at the
old character's password prompt and at a new name's confirmation) -- and
never for one the login prompt timed out (`guard_idle_closed`: a client
left open reconnects by itself), one that asked for MSSP (`guard_mssp`,
the listing crawlers) or one through the web bridge (`guard_proxied`: a
reload is a connection). Only a flood -- `GUARD_FLOOD` (60) in a minute --
is refused before the greeting, by `conn_guard_admit()` in
`init_descriptor` (and again after a PROXY header), for
`GUARD_FLOOD_SECS` (an hour) flat; so is a connection past
`GUARD_PENDING_MAX` (8) not yet playing from one address. **An address a
player logged in from within `GUARD_TRUST_DAYS` (90), or is playing from
now, is never counted, limited or paused**: `login_note_success` and the
new-player path call `conn_guard_trust(&d->addr, who)`, kept in
`log/player_addresses.tsv` by `src/guardstore.c` (no `merc.h`; an
address, IPv4 or IPv6, and the last login from it; the newest line
wins; rewritten past `GUARD_TRUST_FILE_MAX`). **A row keeps two times**:
`last`, the newest login seen, and `persisted`, the newest the file is
known to hold; a write is due a day after the last line that *landed*
(`guard_store_due`), never a day after the last login -- measured from
the last login, a player who logged in more often than daily postponed
the write for ever and a restart read back their first login. Every
`fprintf`/`fflush`/`fclose` is checked; a failed write leaves `persisted`
alone and is tried at the next login and every five minutes by
`conn_guard_tick`. **The file is the record**: once it exists the
journals are never read to repair it. With none, `guard_load` starts it
once from `log/logins.tsv` connect/reconnect/new rows and `toc.log`
`Name@host has connected/reconnected/new player.` lines whose host is a
numeric address (`guard_seed_login_row`, `guard_seed_log_line`), and
nothing else: a host-name login ties no address, and a `Sock.sinaddr`
line is never joined to a later login by nearness -- the old seeding
did, and an interleaved connection gave the trust to the wrong address.
A player missed is reset at connect only once their address is paused,
and DNS ALLOW lets them in. **The file is read whole or
not trusted** (review of f1388da0): `guard_store_load` returns
`GUARD_LOAD_ABSENT` only for ENOENT -- the one case that starts the
record from the journals -- and `GUARD_LOAD_UNREADABLE` for a file that
is there and could not be read whole (permission, `ferror`, a failed
close), which makes the store `read_only`: what was read is used and
nothing is ever appended or rewritten over the file until a reboot
reads it (DNS GUARD says so). A record counts only whole: an address, a
tab, digits that do not overflow, above zero and no more than
`GUARD_CLOCK_SKEW` (a day) ahead of now, and a newline; lines that fail
are counted (`bad_lines`) and the next rewrite drops them. An append
first ends an unfinished last record with a newline (`ends_whole`), so a
torn line and the new one are never read as one record with a
far-future time -- which had made trust permanent. Every write error is
sticky (`finish`: the flush, the stream's `ferror`, `fsync` only after a
good flush, the close always), and a rewrite renames nothing after any
failure; `tests/test_guard_addresses.c` injects a first flush that
fails and later ones that succeed (`-DGUARD_STORE_FFLUSH`).

**A login is noted only once it is one** (review of f1388da0).
`login_note_success` -- trusting the address and clearing its failures --
runs after the reconnect, or after `login_reload_character` and
`creator_arrives_unseen`, and after a "connect anyway" reconnect; never
straight after the password matched the copy loaded at the name prompt,
which the file could then refuse (a password changed meanwhile).
`login_password_current` asks the live character's password too, before
anything else: that copy carries the password as it was, so "connect
anyway" took over a playing character whose password had changed since.
**Guard and DNS notices that name somebody go out at their
`staff_notice_level`**: `guard_say(text, level)` (an address-only notice
at `LEVEL_IMMORTAL`), `conn_guard_trust(addr, why, level)`, and DNS
ALLOW and DNS ON/OFF name `staff_actor(ch)` -- a switched immortal's own
character -- at that character's level. A wizinvis creator lifting a
pause by logging in was named to every immortal. The log still keeps
the name, as every notice's does. **Staff hear it** through
`guard_say()` (log and WIZINFO): each pause and flood, a pause lifted by a
login, and -- once an address in `GUARD_NOTICE_SECS` -- a new character or
waiting connection refused; the hourly summary goes to WIZINFO when
anything was refused or paused. Loopback is exempt (`TOC_GUARD_LOOPBACK=1`
for tests -- apart from the login throttle's `TOC_THROTTLE_LOOPBACK`,
whose tests make many failed connections; `TOC_GUARD_STRIKES`,
`TOC_GUARD_BURST`, `TOC_GUARD_FLOOD` lower the limits). Silent connections
(closed with no line) are counted into one `Connection guard:` log line an
hour, not logged one by one; "EOF encountered on read." is logged only for
a connection that spoke. `login_idle_sweep()` closes a connection not
playing after `LOGIN_IDLE_SECS` (600; `TOC_LOGIN_IDLE_SECS`) without input
(`d->input_at`). Staff `DNS GUARD`/`DNS ALLOW <address>`. A test that
needs an untrusted loopback after creating a character stops the server,
writes an empty `log/player_addresses.tsv` (a comment line) -- deleting
it starts the record again from the journals, which hold the world's own
logins from 127.0.0.1 -- and boots again. A test of the start deletes it
and writes the journals it wants read. `GUARD_GLOBAL_PENDING` (200;
`TOC_GUARD_GLOBAL_PENDING`) caps connections not yet playing across the
game, for untrusted addresses only.

**Wrong passwords are `src/loginlock.c`** (owner, 2026-11-06: "if the
wrong password is entered over x times I want to ban the IP for x time.
Increasing with warning"; it replaced the old throttle in `comm.c`).
Every password refusal goes through `login_wrong_password(d, ch)` -- the
name prompt's copy, the live-password check and `login_reload_character`
-- which counts it, writes "Wrong password." and what comes next, and
leaves the close to the caller; `login_lock_remaining`/`login_lock_refusal`
refuse a locked-out address before the greeting and again after a PROXY
header. `LOCK_THRESHOLD` (5) in any `LOCK_WINDOW_SECS` (15 min) -- a
rolling window, `src/lockwindow.c` (no `merc.h`; each failure leaves it,
with the name it carried, fifteen minutes after it was made, and
`tests/test_lock_window.c` holds it to a synthetic clock; it used to be
cleared only by a fifteen-minute gap, so five failures fourteen minutes
apart locked an address out; review, 2026-11-09) -- locks out for the
next rung of `lock_ladder` (15 min, 1 h, 6 h, 1 d, 7 d) by lockouts within
`LOCK_MEMORY` (a week); a guard-trusted address is capped at
`LOCK_TRUSTED_MAX` (an hour) -- exempt from the scanner guard, never from
password limits. Lockouts are kept in `log/login_lockouts.tsv` (written
aside and renamed; read at boot by `login_lock_boot`, whole lines only).
**A lockout file that is there and cannot be read whole is never written
over** (review, 2026-11-09: it was taken for an absent one, and the next
lockout replaced it): only ENOENT is absence; an open that fails otherwise,
a read error or a failed close sets `lock_read_only`, logs it, keeps
lockouts in memory, writes nothing until a boot reads the file, and DNS
GUARD says NOT KEPT (fault point `lockfile-read`).
`login_lock_success`, from `login_note_success`, forgives the window's
failures that named the character that logged in and keeps every failure
at anybody else (`lock_window_forget_name`), and tells them
of attempts on them (`lock_names`: per character, across addresses;
WIZINFO at their `staff_notice_level` at `LOCK_ACCOUNT_ALERT` (10) in an
hour). Its words never say "wrong password": a client -- and
`tests/live_mud.py`'s `login()` -- reads that as its own login failing.
`TOC_THROTTLE_LOOPBACK=1` counts loopback; `TOC_LOGIN_LOCK_SECS` sets the
first rung and scales the rest, for tests. DNS GUARD lists lockouts, DNS
ALLOW lifts one. `tests/test_login_throttle.py` (a serial module).
`tests/test_connection_guard.py`, also in `SANITIZE_MODULES`.

## Staff Invulnerability

`is_invulnerable(ch)` is the one test, and it asks `is_staff(ch)` --
**level, not trust** (owner, 2026-11-12: "let trusted players act as
mortals across the board"). A mortal whose trust reaches INVULN may type
it and is told it is an immortal's; nothing is set, and a bit left from
before is read as nothing, so they are hurt like anyone
(`tests/test_wards_and_invuln.py`, `tests/test_trusted_mortal.py`). Until
then it asked trust, so a builder trusted to immortal rank was invulnerable
at a mortal level. A switched immortal is not protected: `PLR_INVULN`
shares a bitfield with the `ACT_*` flags, so the `!IS_NPC` guard is load
bearing and a mobile's own bit must never be read as this one. `damage()` honours it in three places: an
early return for `PLR_INVULN_ABSORB`, the `damage_eq` call, and the
subtraction from hit points -- and a fire or frost shield's reflection,
which takes hit points outside `damage()`, asks it too (review,
2026-11-04: `ch->hit -= dam1` burned an invulnerable attacker): ABSORB
reads as immunity, DAMAGE as a blow that takes nothing
(`tests/test_drain_and_reflection.py`). Leaving the subtraction as the chokepoint is
deliberate -- everything above it, `dam_message` included, still runs, so
the default reading of a blow is the ordinary one and only the loss is
skipped. Nothing displays the flag: not `score`, not the room. That is a
deliberate difference from WIZINVIS and CLOAK.

## Switched Characters

SWITCH (`do_switch` in `act_wiz.c`) hands an immortal's descriptor to a
mobile; PROJECT's stand-in (`psionic_switch_into`) does the same for one
command. `d->original` is the player's own body, left where it stood with
no descriptor, and **`get_trust()` reads a switched mobile's trust from
`desc->original`** -- so anything that makes a mobile run a command for
somebody else runs it at the immortal's trust. Rules (review, 2026-11-13;
`tests/test_switch_review.py`):

- **Nobody else commands a mobile somebody is in.** A level 40 mortal
  charmed the guard an immortal was in and ORDERed it to ADVANCE them to
  45, live. CHARM PERSON refuses a mobile with a descriptor -- in `do_cast`
  before the mana and the provocation, and in the spell for scrolls and
  wands -- and ORDER skips any follower with one, `order all` included. A
  new way of making a mobile run a typed command asks `victim->desc`
  first. FORCE already compares rank with the borrowed trust. **A mobile's
  descriptor only** (`IS_NPC(victim) && victim->desc`): every player in
  the game has one, and asking it of anybody made every connected player
  uncharmable and unorderable (caught before it shipped, 2026-11-14).
- **QUIT returns, SAVE saves the player.** Both did nothing and said
  nothing for a mobile. A switched QUIT returns to the body (RETURN needs
  immortal trust, which a demoted immortal no longer has), and SAVE saves
  `desc->original`. Autosave already followed the descriptor.
- **A body made to quit takes its player with it.** FORCE or DENY quitting
  a body whose player was switched extracted it under them; `extract_char`
  cleared `d->original`, and the player was left in the mobile with no
  RETURN and a silent QUIT until their link dropped. `do_quit` returns that
  descriptor to the body first, and a connection still left in a mobile
  with no original is let go by QUIT.
- **Handled already, and to keep**: `extract_char` of a switched mobile
  (killed, purged, bottled) returns first; `close_socket` returns before
  marking anyone link-dead; "connect anyway" finds a switched session by
  `d->original`'s name and closes it (which returns it) before
  reconnecting; the idle purge skips a switched body
  (`body_is_switched_from`); every GMCP feed guards an NPC character;
  SWITCH stops a walk the body was on (`walkto_clear`).
- **Possession is staff's, by level** (2026-11-14, the owner's best
  judgement call): SWITCH refuses anybody `is_staff` does not name before
  anything moves -- a mortal given trust acted through any mobile at that
  trust, past the PK rules, with kills credited to it -- unless they hold a
  werewolf shape (lycanthropy, `LYCANTHROPY_ENABLED` 0). That disabled
  path is made safe: its room is checked before `char_to_room`, and
  RETURN of a beast leaves the extraction to `extract_char` when called
  from it (`extract_char_returning`), which extracted the beast twice.
  `victim->comm` is copied from the immortal at SWITCH and nothing is
  copied back at RETURN, on purpose: it is stock ROM, and copying back
  would hand the immortal the mobile's settings.

## Charm, ORDER And Following

Review, 2026-11-14 (`tests/test_charm_order.py`). CHARM PERSON on a
player needs both to be player killers (`is_safe_spell`), and lasts a
few ticks; what the charm hands its master is ORDER.

- **One test decides who obeys**: `order_refusal(ch, och)` in
  `act_comm.c`, for ORDER <name> and ORDER ALL alike -- ORDER ALL asked no
  rank and ran a command at a follower's own trust that ORDER <name>
  refused. An order runs at the follower's trust (`interpret` asks
  `get_trust` of whoever runs it), so nobody obeys who holds authority
  the master lacks: an immortal of rank, a player trusted above the
  master, a mobile somebody is in.
- **A charmed player obeys in the room only.** `do_order` sets
  `interp_ordered` for that one `interpret`; `interpret_body` then takes
  the words as typed (no alias of the follower's expands) and refuses
  whatever `order_refuses_command()` names, matched by `do_fun` so every
  name of a command is the same answer: the account and its settings
  (ALIAS, PASSWORD, QUIT, the toggles, NOSUMMON, NOLOOT, PKILL...), words
  past the room (TELL, the channels, NOTE, BUG), and what was saved or a
  choice for good (STASH, WITHDRAW, GAIN, TRAIN, DEVOTE, the casino,
  RECALL with an argument). An ALIAS planted in a charmed player's name
  outlived the charm; STASH LINK gave the master a key once the victim
  linked back. Fighting, moving, GIVE, DROP, SAY and socials obey as in
  stock ROM. A new command that outlasts a charm or speaks past the room
  goes on the list.
- **Charmed, you follow.** FOLLOW SELF is refused, and NOFOLLOW was the
  way round it: `die_follower` lets go of your own master, which strips
  the charm. NOFOLLOW sets the flag and, charmed, lets go only of your
  followers (`release_followers`, the second half of `die_follower`).
- **A mobile's flag is asked of a mobile.** `act` holds ACT_ bits on a
  mobile and PLR_ bits on a player, and the same letter means different
  things: ACT_MOUNTABLE is PLR_LOG (a player staff watched with LOG could
  never be charmed), ACT_AGGRESSIVE is PLR_AUTOSAC (SHOVE refused anyone
  with AUTOSAC on as an aggressive monster), ACT_NOSHOVE is
  PLR_INVULN_ABSORB and ACT_NOALIGN is PLR_AFK (an AFK victim counted as
  no side for kill experience). Guard any `IS_SET(x->act, ACT_...)` that
  can see a player with `IS_NPC(x)`.

## The GMCP Feeds

`src/gmcp.c` owns the JSON; `telnet_proto.c` owns negotiation. Three
feeds carry game state to the Mudlet package, and each has a rule that
is invisible when it is broken.

**No GMCP string carries colour.** `gmcp_json_append_quoted()`, which
writes every one, drops `{HH` tokens: the client draws GMCP text in its
own windows, and a coloured gossip reached Mudlet's chat pane as
"{0Bshiny" (2026-10-23). A change to the package's Lua bumps
`TOC_MUDLET_PACKAGE_VERSION`, `config.lua` and `tocMudlet.version`
together, or installed packages never fetch it. The escaping is one
function, `gmcp_json_char`, under both the fixed-buffer writer and
`gmcp_dstring_append_quoted`.

**`telnet_send_gmcp` drops anything past its 2,048-byte frame, silently.**
A feed whose payload can grow is built in a bounded `DString` and sent with
`telnet_send_gmcp_large( d, package, json, max )` (three writes, no copy),
and its snapshot is marked sent only when that returned true. **Char.Items**
is (review, 2026-11-12: seventy-two 45-letter names overflowed the old
4,096-byte array, the cut JSON was dropped and the snapshot marked sent):
worn things whole within `GMCP_ITEMS_WORN_BYTES`, then carried things,
whole entries only, at most `GMCP_ITEMS_MAX_ENTRIES` and within
`GMCP_ITEMS_MAX_BYTES` with room kept for the worn list and the counts;
`inventory_total`, `equipment_total`, `truncated` and `equipment_truncated`
say what was left out, and the package's Items pane shows the cut. Its
"changed?" signature (`gmcp_items_signature`, the fast path at every
prompt) hashes each object's vnum, wear slot, **name bytes** and
**`can_see_obj`**, never a name pointer: RESTRING frees and `str_dup`s, and
the allocator may hand back the same address. A new field the pane shows
goes into the signature too (`tests/test_gmcp_items.py`).

**A Room.Info for the room you stand in is not an arrival** (package
1.5.15). The game resends it when a door opens or a service changes;
`tocMudlet.onRoomInfo` redraws doors, exits and buttons either way but
calls `onWalkArrival` only when the room number changed, or a walk that
opened a door on its route stopped one step short. Exit buttons and the
walker step through one helper, `tocMudlet.move` (opens a door `Room.Info`
calls closed or locked, says how to pass a locked one); the walk's
watchdog retries a compass step once with OPEN and takes a step already
landed as an arrival (`tests/mudlet_ui_spec.lua`).

**Mudlet's extras** (2026-11-07; formats read from Mudlet's own source,
since its wiki is unreachable from a cloud session). `gmcp_note_supports`
keeps what `Core.Supports.Set/Add/Remove` named: **Client.Media** gets
`Client.Media.Default` (the repository's `mudlet/media/`) and
`gmcp_play_sound(ch, name)` plays `toc-<name>.wav` -- six sounds, generated
by `tools/build_sounds.py` (`--check` in the tests; never a borrowed file),
not to a player with `COMM_NOSOUND` (SOUND OFF); **External.Discord** gets
`External.Discord.Status` (game, "Name, level N Class", "In <area>" or
"Somewhere unseen" for wizinvis, starttime), sent when its hash changes from
`gmcp_send_room` and the Char.Status branch; **Char.Login** gets
`Char.Login.Default {"type":["password-credentials"]}` once at the name
prompt. `Char.Login.Credentials` is never logged: the name is typed for the
player at the top of the next input pass (`gmcp_login_start` -- not inside
the read, which writes its own bytes over `d->inbuf`), the password at the
password prompt (`gmcp_login_after_nanny`), and `Char.Login.Result` says how
it ended (`login_wrong_password` says "Wrong password."); the password sits
on the descriptor only between the two and is wiped at close. Every check
a typed login meets still applies. **TTYPE/MTTS** (`telnet_note_ttype`)
and `Core.Hello` fill `client_name`/`client_term`/`client_mtts`; DNS LIST
shows them (`client_describe`), and `color_code` gives a client whose MTTS
lacks 256 colours and true colour the nearest basic colour for a 256-colour
name. New characters are told TOCGUI OFF/ON (Mudlet's listing requires it).
`tests/test_mudlet_extras.py`; `mudlet/listing-submission.md` has the
listing status.

**`Room.Info`** carries `exits`, and since 2026-09-30 also `doors`
(per direction: open, closed or locked), `flags`, and `services` --
what the room is *for*, being a shop, questmaster, guildmaster,
trainer or healer. The doors loop must keep every guard the exits loop
has: `EX_SECRET` and `can_see_room`, or the map draws a door the
player cannot see. `services` reports roles and not occupants, so a
mobile wandering through does not churn the payload hash.

`ROOM_DT` is in `flags` and is not the spoiler it looks like:
`Room.Info` describes the room you are standing in, and a death trap
kills you on the way in, so the only character who ever receives that
flag is one it has already killed. What it buys is a map that
remembers.

**`Char.Affects`** is de-duplicated by skill. Several spells are two
`AFFECT_DATA` sharing one name -- bless carries a hitroll affect and a
saving-throw affect, both called "bless" -- and a list that says so
twice reports the implementation rather than the character. The walk
is bounded, and shadowmeld is listed by hand for the same reason
`do_affect` lists it by hand: it is a bare bit with no `AFFECT_DATA`
behind it.

**`Comm.Channel` is emitted where the text is delivered, never from
one central place.** This is the important one. The tempting shortcut
is a single emit from `channel_history_add()`, the register the
HISTORY command uses -- but that register knows the channel and the
speaker and *not the audience*, and the audiences differ: yell reaches
one area, the staff channels are rank-gated, and every channel honours
its own deafness flag. A chat window built on a second guess at the
audience shows people things they did not hear. So there are two calls
per channel, one beside the speaker's own `send_to_char` and one
inside the loop that writes to each listener, and correctness comes
free from standing in the same place. Tells go through
`tell_history_add`, which is already called once per recipient.

**A say is journalled and never put in a ring.** `do_say` calls
`channel_journal_record()` and emits to everyone in the room, and
deliberately does not call `channel_history_add()`. HISTORY hands its
rings to whoever asks, including somebody who was nowhere near, and
nothing remembers who was standing where -- so a say can be recorded
for staff and shown live to the room, but it cannot honestly be
replayed. Do not "fix" this by adding say to `channel_meta_table`.

`tests/test_gmcp_payloads.py` counts the emit sites against the number
of channels, so a channel added without its two emits fails the same
way one added without its history call does.

## Channel History

`HISTORY` reads back what was said. It exists because a player's Mudlet
chat capture stopped part way through a session and nothing on the
server could recover the lines.

- **In memory for the in-game command, on disk for the dashboard.**
  The rings behind HISTORY are still memory-only and still go on a
  reboot: that is a scrollback for somebody who missed something.
  Since 2026-09-29 each line is *also* appended to
  `log/channels.tsv` -- `<epoch>\t<channel>\t<speaker>\t<text>`, the
  same shape as the login journal -- because the dashboard is a
  separate process and cannot read the game's memory, and the owner
  asked to see the history there. `channel_journal_record()` in
  `act_comm.c` writes it and trims at `CHANNEL_JOURNAL_MAX` back to
  `CHANNEL_JOURNAL_KEEP`, and it is called from inside the shared
  register so the file cannot drift from the rings.

  **Tells are not in that file and must never be put in it.** They do
  not pass through the shared register, and that separation is the
  whole reason a global channel journal is safe to write: `log/` is
  committed to a public repository within a minute, so what lands
  in there was said to a room full of people. A private message is a
  different feature with different consequences.

  `/api/channels` reads it, token-gated like the other player views,
  and filters by channel and by text. The Chat view in the dashboard
  is that endpoint.
- **`channel_meta_table` in `act_comm.c` is the register.** A new
  channel that sends without calling `channel_history_add()` is a
  silent hole; `tests/test_channel_history.py` counts the call sites so
  one cannot be added or dropped unnoticed. The four channels that go
  through `channel_say()` are covered by the single call inside it; the
  five that walk the descriptor list themselves each record their own.
- **Reading a channel back needs the rank that hearing it needs.**
  `history_may_read()` compares `staff_trust()` against the same
  `hear_level` the live channel uses, and a channel the character
  cannot read is never gathered and never listed.
- **Tells are never in the shared rings.** Each character keeps their
  own in `pcdata->tell_history`, which is not saved and is freed in
  `free_char`. Putting them in a global ring would have leaked private
  conversation to anybody who typed HISTORY.

**Nothing is pushed at a player on arrival.** That was tried and taken
out: a login notice showing what was missed is noise somebody has to
read past. `history_print()` draws a
`--- while you were away ---` line instead, at `pcdata->last_logout`,
so HISTORY answers the question only when it is asked.

`last_logout` is saved as `LastOut` and is set **both** in `do_quit` and
in `close_socket`'s link-dead branch -- setting only the first means a
dropped player's marker sits at their last clean quit instead of at the
drop.

`HISTORY` with no argument, or with a number, merges everything the
character may read and sorts it by the clock, so the tell history needs
its own `tell_history_when` -- a formatted line with the time baked in
cannot be sorted against the channels.

## IGNORE

`do_ignore` in `src/act_comm.c` (owner, 2026-11-11: "fix ignore command";
it had been a stub). `pcdata->ignore` holds capitalised names one space
apart, at most `IGNORE_MAX` (20), saved as `Ignore <names>~` under **case
'I'** only when not empty; the old `Ignoring` key every file carried is read
into the same list and cleaned, so lists players set years ago apply again.
`is_ignoring(listener, speaker)` is the one test, and a staff speaker is never
ignored. It is asked by TELL/REPLY (the sender is told), GTELL, every channel
loop beside its GMCP emit, HISTORY, `is_note_to` (so an ignored player's
notes leave the board and the numbering stays whole), and by `act_new` for
messages sent through `act_speech()` -- SAY, EMOTE and POSE -- and nothing
else: blows, spells and socials still land. A new way of speaking to other
players asks it too (`tests/test_ignore.py`). A name a RENAME gave up is
read as the name it became, at load and at IGNORE itself, and the file
keeps names (see "RENAME saves the new name", above).

## One-Person Rooms

`ROOM_SOLITARY` closes a room at one occupant and `ROOM_PRIVATE` at two.
Two rules, both learned from one incident where an idle immortal in the
quest room shut questing down for the whole mud:

- **Only mortal players count towards the occupancy.**
  `room_is_private()` skips NPCs and staff (`is_staff`: immortals by
  level; a mortal given trust counts like any player). A mobile
  that lives in the room filled a slot for good -- the quest giver's
  room is `ROOM_PRIVATE`, so the questmaster plus one player was already
  two, and a solitary room with a resident mobile admitted nobody at
  all. The flag exists to stop players walking in on each other, not to
  let a mobile or a staff character close a room by standing in it.
- **`can_enter_private_room(ch, room)` is the one place that decides
  who may walk in anyway.** Every caller used to ask
  `ch->level < 69` -- a number rather than a rank -- so an ordinary
  immortal was refused. It lets staff in by `is_staff` (level), never a
  mortal's trust. `ROOM_IMP_ONLY` is not an occupancy limit and keeps its
  own `GOD` bar inside that helper, asked of `staff_trust`.

`tests/test_private_rooms.py` pins both, including that no caller reads
a raw level again.

## Permission Helpers

**Staff are immortals by level; trust is command authority** (owner,
2026-11-12: "i think trusted characters should actually be logged also.
just not immortals", "no let trusted players act as mortals across the
board", "staff-only should ONLY apply to actual immortals level 60+"). It
reverses the 2026-09 staff-trust sweep, which made every staff test ask
`get_trust` so a builder trusted to immortal rank counted as staff
everywhere. The helpers:

- `is_staff(ch)` (handler.c) -- **the one test for "is this person
  staff"**: an immortal by level (`LEVEL_IMMORTAL`, 60, and up), asked of
  the original character behind a switched mobile, never a mobile on its
  own (`IS_IMMORTAL` would call a level 60 mobile staff), and always the
  creator. Every gameplay exemption or perk (invulnerability, private and
  newbie rooms, travel rules, hunger, loot, eating anything, the
  repeat-command kick, the black market and the goblin, Hyrule's order --
  `hyrule.c` asks `IS_IMMORTAL` -- jail placement, the Oracle's sanctum,
  login fixes) and every exclusion from play's bookkeeping (achievements'
  `ACH_STAFF`, quests, dailies, the diary, the journals, the hero rolls,
  the audit tool) asks it. Never `IS_TRUSTED(x, LEVEL_IMMORTAL)` or
  `get_trust(x) >= LEVEL_IMMORTAL` for that question;
  `tests/test_staff_trust.py` sweeps for both.
- `staff_trust(ch)` -- **the rank a staff-only view, channel or notice
  compares**: `get_trust` for staff, the level for anybody else. WIZINFO's
  listeners (`>= UMAX(level, LEVEL_IMMORTAL)`, so no mortal hears it at
  all), the staff channels and HISTORY of them (`channel_say`,
  `history_may_read`), `sight_trust` (wizinvis and cloak: a trusted mortal
  sees no wizinvis immortal), WHO's switched rows, ECHO's and PECHO's
  prefix, GOTO's bamfs, MEMCHECK's event names, the IMP_ONLY rooms. A
  staff-only answer inside a command anybody may type (CHANGES' staff
  entries, DIARY of another, HOLIDAYS' staff lines, WALKTO <vnum> and
  WALKTO QUEST's room, the GMCP quest room, the dummy board's removals)
  asks `is_staff`.
- `get_trust(ch)` -- **command authority and rank, and nothing else.**
  `interpret()` gates every command on it, so a mortal given trust may
  type the commands it reaches (GOTO, STAT, IMMTALK...) -- and inside them
  a staff-only effect is by level: INVULN is refused, IMMTALK may be
  spoken but not heard. Rank comparisons of who may act on whom stay
  trust's: `rank_protects`, TRUST's own limits, SNOOP's recheck, LOAD's
  and CLONE's tiers, a command's own `get_trust(ch) < MAX_LEVEL` that
  mirrors the command table, help pages' levels (`do_help`), the creator's
  72. Never read `ch->trust` directly: it is 0 unless explicitly set.
  None survive: SWITCH's last one went on 2026-11-14 (possession is
  staff's by level; see Switched Characters).
- A command a trusted mortal can start and that then refuses them a
  staff-only effect by level is expected, not a bug. Holy light is the one
  exception kept: HOLYLIGHT's sight (not of wizinvis, which is
  `sight_trust`'s) works for whoever has the bit, because the Farslay
  scroll lends it to mortals for a moment.

`tests/test_trusted_mortal.py` plays a level 20 trusted to 65 against a
level 65 immortal: GOTO and STAT work; INVULN, IMMTALK, WIZINFO, staff
CHANGES and wizinvis sight do not; achievements are paid.
- `rank_protects(ch, victim)` -- whether rank stops `ch` acting on `victim`.
  Implementors are exempt, because `get_trust(victim) >= get_trust(ch)` reads
  `70 >= 70` at MAX_LEVEL and locked implementors out of twenty-two commands
  aimed at exactly their peers. The exemption covers peers and those below: trust
  71 and the creator outrank every implementor (next section). Commands that should not target the user
  keep their own `victim == ch` guard; rank is a separate question.
- `is_loopback_ip(ip)` -- one place that knows what 127/8 means, used to
  keep the healthcheck's two-minute probe out of the log and to decide
  whether a PROXY header may be trusted.

## The Creator And Trust 71

Owner, 2026-10-22. Levels still stop at `MAX_LEVEL`; above it are trusts.

- **The creator is a saved flag** (owner, 2026-10-22): `pcdata->creator`,
  written `Creator 1` under **case 'C'** only when set. `is_creator` is
  true for it and, always, for the founder, Killuminati
  (`is_creator_founder`, by name, `is_killuminati` in `oracle.c`).
  `get_trust()` returns `LEVEL_CREATOR` (72) for a creator, through a
  switch too, whatever their level; WHO shows the level. CREATOR
  (`do_creator`, at CR) lists the creators online, and the founder alone
  grants or takes the rank, online or in an offline file
  (`offline_player_load`), with a `creator` snapshot first, a log line
  and a creator-only WIZINFO. Nobody takes it from the founder, and
  `rank_protects` lets no other creator act on him, though they share 72.
  Taking it brings the WIZINVIS level down to the trust that remains.
  **Nothing else asks the name.** The rank asks `is_creator`; the
  protections that come with it ask `is_creator_in_person` (his own body,
  never a mobile he has switched into): he cannot die -- `damage()` holds
  him at one hit point like an immortal at any level, so a blow records
  no kill and costs nothing, and `raw_kill_internal` turns every instant
  death aside -- SLAY and FARSLAY strike down whoever throws them,
  `is_divinely_warded` covers him against fatalities and death rites, and
  his deaths take no snapshot. A creator granted the flag has all of it.
- **TRUST gives up to `LEVEL_TRUST_MAX` (71)**, limited to the giver's
  own trust, so only the creator gives 71; `get_trust` caps any stored
  trust at 71. TRUST refuses a target who outranks the giver. 71 outranks
  every implementor and is outranked by the creator.
- **Creator-only commands** sit at `CR` in `interp.h`: SHUTDOWN, REBOOT,
  LOG, SNOOP, BAN, ALLOW, WIZLOCK, NEWLOCK, DENY, UNDENY. Leave FSAVE and
  ANNOUNCE alone: `toc-deploy` sends them through the webadmin queue at
  trust 70. A live test that needs one of these uses a synthetic
  Killuminati -- the creator is a name, and test worlds start with an
  empty `player/`.
- **WIZINVIS defaults to the character's trust**, so his is 72 and hidden
  from everyone; WIZI 71 lets trust 71 see him. **He always logs in
  wizinvis**: at 72 unless he left wizinvis at a level he chose, set in
  the nanny right after `login_reload_character`, before the first
  notice. Arrival, departure,
  lost-link, reconnect, shared-address and TRUST notices go out at
  `staff_notice_level(ch, level)` -- no lower than the subject's WIZINVIS
  level -- and `wizinfo` picks listeners by `staff_trust`, staff only.
  Every one is
  still written to `log/toc.log`, which is published.
- **Never test trust for exactly 70.** Write `get_trust(ch) < MAX_LEVEL`
  or `>= MAX_LEVEL`; `== 70` locks out 71 and 72. Object levels stop at
  `MAX_LEVEL`: LOAD's default is `UMIN(get_trust, MAX_LEVEL)`.
  `tests/test_creator_rank.py`.
- **From the independent review (2026-10-22)**: TRUST 71 asks
  `is_creator`, not only the giver's trust, or a 71 passes it on;
  ADVANCE, SET CHAR and SET SKILL ask `rank_protects` for a player other
  than the caller, before the snapshot; SET CHAR ... DENY and PARDON ...
  DENY are the creator's, like DENY and UNDENY -- a creator-only command
  with a second route through another command is not creator-only; a
  notice naming two people goes out at the higher of their
  `staff_notice_level`s; and WHO and SOCKETS ask `can_see` of the
  original as well as the body, because a switched character is listed by
  the original's name. A new listing that prints `d->original` asks the
  same.
- **From the review of 2026-10-23**: RESETPWD asks `rank_protects` of
  the loaded target before freeing it -- two trusts of 72 compared by
  hand let a granted creator reset the founder's password. **PRESTORE
  never restores a creator flag**: the copy is line by line, drops the
  snapshot's `Creator` line and writes the character's current flag
  before the player section's `End` -- a snapshot from before CREATOR
  OFF handed the rank back. CREATOR alone changes it. **A snoop is
  rechecked at every forwarding** (`snoop_still_allowed` in `comm.c`:
  SNOOP's level from the command table, and `rank_protects`), so losing
  the rank ends one in progress. SLAY and FARSLAY ask `rank_protects`
  beside their own tests, after the creator's backfire. The creator's
  arrival unseen is `creator_arrives_unseen()`, called after the password
  on a fresh login and in `check_reconnect`, before either's notices.

## The Training Yard

`src/dummy.c`. Mob 2400 in room 2419 (`area/dummy.are`), reached on
foot: down from the centre of the Oak Tree Square to the Entrance to
the Hall of Heroes (4649), then south. North walks back out. Every rule
below was either asked for by the owner or found broken live; keep
them.

**Check a public place by walking it as somebody who is not in a
guild.** The yard first opened through a portal in the Grand Knight's
Sparring Room, inside the Citadel of War, where a Guild Guard
(`spec_guild_guard`, mob 4400) turns away everyone who is not a
warrior. `tools/build_directions.py` does not model guards, so it
published a route nobody else could walk, and the route looked fine.

- **One fighter at a time.** The yard is `ROOM_SOLITARY` with
  `ROOM_ARENA`. `room_is_private()` counts mortals only and
  `can_enter_private_room()` lets immortals in, which is the rule.
  Walking in goes through `move_char`, which asks it and tells a second
  mortal somebody is training. `do_enter` asks it too, **before a
  portal's fare** -- portals used to be the one way into any private
  room in the world that never asked.
- **North is the way out**, and the yard is not `ROOM_NO_RECALL`.
- **A run never heals.** Hit points, mana and moves are snapshotted
  at the first blow and put back at the stand-down -- never set to
  max, or the yard is a free heal for anybody who walks in half dead.
  `dummy_left_yard()` in `char_from_room` puts them back on any way
  out mid-run, because a snapshot carried out could be cashed in later.
- **It cannot die, by any route.** The guard in `damage()` only covers
  blows; a fatality, a death ray or a slay goes straight to `raw_kill`,
  and a fatality backstab killed it. `raw_kill_internal` refuses the
  dummy and stands it back up, and backstab never rolls a fatality on
  it, because `fatality()` pays `group_gain` before it kills.
- **Nothing is learned there.** `check_improve` returns in the yard.
- **The dummy never holds a grudge.** `add_hate` refuses it, and the
  stand-down ends only this player's fight (`stop_fighting` with
  `fBoth` froze a grouped partner's run).
- **Damage is recorded at the subtraction** in `damage()`, beside
  `is_invulnerable`, and blows turned aside by the four defensive
  checks just above it, through `dummy_defended()`.
- **The default is a fair fight, and the default is what you get.**
  Twenty-five rounds and a bell, against a dummy at your level that
  dodges, parries, blocks and hits back. `DUMMY DEFENDS NO` and
  `DUMMY FIGHTS NO` take its part out for measuring damage alone --
  separate settings, said yes or no, never toggled. The settings are
  shared statics, so `dummy_left_yard()` puts them back to standard
  when the yard empties of players; otherwise the next person to walk
  in and simply attack inherited the last fighter's endless,
  defenceless setup.
- **Every change says whether runs still count.** `do_dummy` is a thin
  wrapper that watches the configuration counter around
  `dummy_command()`, so a new setting cannot forget to say it.
  `dummy_unstandard_reason()` is the one list of what "standard" means,
  one named reason per setting.

The **benchmark board** is `area/dpsboard.txt`: every character's best
standard run, one line each. The standard run is the dummy exactly as
DUMMY RESET leaves it, at the runner's own level, reaching the bell at
`DUMMY_BENCH_ROUNDS` (25) rounds, against a dummy that defends itself
and fights back; a configuration counter noted at the first blow refuses a
run during which anybody changed the dummy. Immortals are not ranked
-- **by level, not trust**, the one deliberate exception to the rule
under Permission Helpers: a player trusted with staff commands fights at
their own level and pays lag like anyone else, so their run is real.
The board file starts `#standard N` (`DPSBOARD_STANDARD`); a board
written under another definition of the standard fight is set aside on
load rather than ranked against runs it cannot be compared with. Bump
it whenever the standard changes. The file is runtime state and has to be named as such in
**five** places -- `.gitignore`, `toc-state-sync`'s `STATE_FILES`,
`toc-deploy`'s `runtime_txt`, `validate.yml`'s `paths-ignore`, and the
copy filter in `tests/live_mud.py` -- and a test checks all five.

HELP DUMMY's walking directions are pinned to the generated route by a
test, so moving the yard and forgetting the help fails the build. The
area is named Training Dummy Yard so the Mudlet walker's name match
finds it from WALK DUMMY.

The quest master excludes the yard by file name beside Hyrule
(`QUEST_EXCLUDED_YARD`): the dummy cannot die, so a quest to kill it
could never finish.

## Memory Is The System Allocator's

Owner, 2026-11-11 (modernization project 4). ROM's pools -- alloc_mem's
size-class free lists and a free list per type (characters, pcdata,
objects, descriptors, affects, extra descriptions, notes, bans, wizlist
entries) -- handed a freed block to the next thing created, so ASan never
saw a use after free or a double free in any of them. They are gone:

- **`alloc_mem` is `calloc`, `free_mem` is `free`.** The size classes
  stay: a request past 32,704 bytes still aborts, and an ordinary build
  still allocates the class's size, so slack is as it was. Under ASan
  (`__SANITIZE_ADDRESS__`) a request is allocated at its exact size.
- **Permanent memory is never freed.** `alloc_perm` registers its blocks
  and `free_mem` leaves a pointer into one alone (`is_perm_memory`), as
  `free_string` leaves the boot string space and `str_empty` alone. That
  is what keeps an instance's prototype strings (shared by pointer, see
  `str_perm`) and a prototype's affects safe from extraction. Instance
  data that is freed later -- `create_object`'s random affects, notes,
  bans, an object's own extra descriptions -- comes from `alloc_mem`.
- **"Is this pointer in that block" is asked on integers**
  (`src/memrange.c`, review 2026-11-12). C defines `<`/`>=` only between
  pointers into one object, and the pointer asked about is usually an
  ordinary heap allocation, so `is_perm_memory` ordering it against
  alloc_perm's bounds and `free_string`/`str_dup`/`str_perm` against
  `string_space` were undefined (ASan `-fsanitize=pointer-compare`,
  `detect_invalid_pointer_pairs=2`: invalid-pointer-pair). The perm blocks
  are a `MEM_BLOCK_SET` of `uintptr_t` bases; membership is
  `addr - base < size` in unsigned arithmetic (`mem_addr_in`), interior
  pointers in, one past the end out; `in_string_space()` in `db.c` is the
  one string-space test. Never write `p >= block && p < end` across
  allocations again; `tests/test_memory_ranges.py` fails on it and runs
  `tests/test_memrange.c` under that sanitizer.
- **Characters (with their pcdata), objects and descriptors are released
  to `src/recycle.c`** (`char_data_release`, `obj_data_release`,
  `descriptor_data_release`) and freed by `recycle_flush()` at the top of
  the game loop, beside `flush_container_lists()`, once their quarantine
  is over (see Memory Safeguards; at once under ASan): the game reads one it
  has just extracted or closed in the same pass, and that read stays
  valid. A read in a later pass is a real use after free, and ASan says
  so. A second release, `free_char` or `extract_obj` of the same thing is
  refused with a bug line (`next_free` is non-NULL only while released).
- `tests/test_memory_pools.py` fails on any free list coming back.

## Memory Safeguards

Owner, 2026-11-11: with the pools gone, a stale pointer that survives
into a later pass reads freed memory, so any left in live play must be
**seen at once and survived**, to be fixed at the next check-in.
`src/recycle.c`, `src/memtrack.c` and `src/memguard.c`;
`tests/test_memory_guard.py`, `tests/test_memory_ranges.py`.

- **Liveness by address, never by reading** (`src/memtrack.c`, review
  2026-11-12). Every CHAR_DATA, OBJ_DATA and DESCRIPTOR_DATA is
  registered in an address set (open addressing, O(1)) by
  `char_data_new`/`obj_data_new`/`descriptor_data_new`, marked dead by
  its release and forgotten by `quarantine_free_block` before the
  `free`. `char_liveness`/`obj_liveness`/`desc_liveness` answer
  `MEM_STATE_LIVE` (NULL, or made and not released), `MEM_STATE_DEAD`
  (in quarantine: whole, its own fields safe to read) or
  `MEM_STATE_FREED` (anything else -- freed, the address now holding
  another kind, or never made here) **without touching the memory**;
  `*_is_live` is "LIVE". The checks used to read `mem_magic`, and once
  the window was over or the cap passed that read was itself a use after
  free (`tests/test_recycle_liveness.c`, cap saturation). `mem_magic`
  (`MEM_ALIVE_*`/`MEM_DEAD_*`) is still written, for a debugger, and
  decides nothing. A second release -- or a release of a stand-in -- is
  refused by the set.
- **Serials: an address reused by the same kind** (2026-11-12). Every
  registration -- each allocation, and each stand-in -- gets a 64-bit
  serial, never 0 and never repeated, kept in the set's slot (not in the
  block, which `*ch = ch_zero` and the like overwrite). The long-lived
  pointers keep a `MEM_REF` beside them -- the pointer as set and the
  serial of what it named then: on CHAR_DATA `fighting`, `master`,
  `leader`, `pet`, `hunting`, `reply`, `questgiver`, `desc`, `in_object`;
  on OBJ_DATA `trapped`; on DESCRIPTOR_DATA `character`, `original`,
  `snoop_by`; and each hunter-list slot's `ch`. **They are written only
  through `SET_CHAR_REF`, `SET_OBJ_REF` and `SET_DESC_REF`** (merc.h:
  holder, field, value; the holder is evaluated twice), and
  `tests/test_memory_serials.py` fails on any raw `->field =` for them in
  `src/*.c`. `mem_ref_liveness(p, ref, kind)` (recycle.c) answers
  `MEM_STATE_REUSED` when the address is live or dead under another
  serial than the ref's -- one probe, never reading `p` -- and memguard's
  `mg_ref` asks it for every one of those fields, in the sweep and in the
  hot spots. A field found written without its ref (`ref.ptr` is not the
  pointer: a raw write the source test missed, or memory copied whole) is
  checked by address as before, its ref taken from it then if it is live,
  counted ("written without their serial" in MEMCHECK) and logged once a
  field a minute. **What serials do not cover**: the list links
  (`carrying`/`next_content`, `contains`, room `people`/`contents`,
  `next_in_room`, the character, object and descriptor lists), an
  object's `carried_by`/`in_obj`, `resurrect_corpse`,
  `gmcp_last_character`, the stash, and any pointer not on that list --
  each still checked by address alone, so a stale one whose address the
  same kind has reused reads live. Those are either kept consistent by the
  list code itself or cleared where their target goes; a new long-lived
  field should get a `MEM_REF` and a setter, and go into `mg_ref`.
- **Stand-ins are registered while in use** (2026-11-12):
  `mem_standin_begin(p, kind)` and `mem_standin_end(p)` around the use,
  on every way out -- `offline_player_load`'s descriptor (begun at its
  `memset`, ended before each return: the loaded character never keeps
  it), gear_compare's two stack candidates, `corpse_file_read`'s static
  vessel. A registered stand-in reads LIVE, has a serial a ref can keep,
  and is refused by every release (`memtrack_dead` refuses it; the
  `*_data_release` functions say "a stand-in"), so it is never queued or
  freed. `mem_standin_end` ends only a stand-in, never a real block. The
  sweep never runs inside a command, so one still registered when it runs
  is a missed end: it is logged once a minute and counted in MEMCHECK's
  `Stand-ins` line. The zero templates (`ch_zero`, `obj_zero`, `d_zero`)
  and recycle.c's `next_free` sentinels are never pointed at by a checked
  field and stay unregistered; never store a pointer to a stack or static
  object in a checked field unless it is registered for as long as it is
  stored.
- **Quarantine.** A released block is kept whole (never poisoned, so a
  stale read behaves as the old pool did) for `MEM_QUARANTINE_SECS` (60;
  `TOC_MEM_QUARANTINE_SECS` overrides, 0 to 3600) and at most
  `MEM_QUARANTINE_MAX` (8192) blocks, then freed oldest first by
  `recycle_flush` at the top of the game loop -- never mid-pass, so the
  cap may be passed until the next flush. **Under ASan the window is 0**
  unless the environment sets one, so the sanitizer still reports a use
  after free itself (in the game's own code; the guard's checks no longer
  read, so they report "freed" instead); a test that needs the sweep to
  find a block still dead sets the window (`test_memory_guard` uses 30,
  and 0 for the freed case). Each entry keeps a label written
  at release from what is still safe to read: a player's name
  (`recycle_label_char`, called by `free_char` before the strings go), a
  mobile's or object's prototype, a descriptor's socket number -- never
  an address. Never read a dead block's strings: they are freed.
- **The sweep** (`memguard_sweep`, first thing in `update_handler`, once
  a second) walks the character list, the object list, every room's
  people and contents, the descriptor list and the hunter list, and
  checks fighting, master, leader, pet, hunting, reply, questgiver, desc,
  in_object, carrying, the stash, resurrect_corpse; trapped, contains,
  carried_by, in_obj; the room lists; a descriptor's character, original,
  snoop_by and gmcp_last_character. A dead target writes
  `MEMORY: stale <field> on <who> -> dead <kind> (<label>)` to toc.log
  (ten a field a minute, then a count), a **nameless** BUG row to the play
  journal, and a WIZINFO once a field a minute at the holder's
  `staff_notice_level`; a freed one writes `-> freed <kind> (gone from
  quarantine; not read)` -- nothing is known of it, so there is no label
  -- and MEMCHECK counts those apart. Measured at about 2 ms a run on a
  full test world (5,556 characters, 6,013 objects, 85,000 pointers),
  with or without the serial comparison (one probe either way).
- **Repairs**, each the least that leaves the game consistent:
  fighting is cleared *then* `stop_fighting(ch, FALSE)` resets the
  position (stop_fighting would write the dead opponent's battle ticks);
  hunting leaves the hunter list by `delete_from_hunter_list`, never
  `do_stop_hunting`, whose notice reads the prey's freed name; a dead
  hunter-list slot is emptied; a dead master also lifts charm and
  `ridden`; a dead pet unmounts; a dead desc leaves the character
  link-dead; a list link to a dead object or character is unlinked
  through the dead block's own link, and a list reaching a **freed** one
  is cut there (its link cannot be read) and `mg_relink` puts back what
  followed from the other side -- an object's `carried_by`, `in_obj` or
  `in_room`, a character's `in_room`, a playing character's `desc` --
  logging how many it found; a stash's objects keep no owner, so what
  followed a cut there is lost to it (PRESTORE STASH), as is a descriptor
  past a cut whose character is not in the game yet; an object whose holder or container
  is dead goes to the floor of Limbo (room 2) rather than being
  extracted, since it may be a player's -- the log line names its vnum;
  a character in a dead bottle goes as `captive_dispose` sends it (a
  mobile extracted, a player to the altar). A descriptor whose character
  is dead goes back to its `original` if that lives, else is marked
  `write_failed` and the output loop closes it. resurrect_corpse and
  gmcp_last_character are compared by pointer only, and are cleared
  where their target goes -- `resurrect_forget_corpse` from both
  extract_obj paths, the descriptor walks in `extract_char` and
  `free_char` -- so a catch of either is a real bug and is reported
  (review, 2026-11-11: they were left to go stale "by design", and the
  sweep itself then read the purged corpse once the quarantine had freed
  it -- an ASan heap-use-after-free in `obj_is_live` with no quarantine,
  whenever the sweep ran a pass after the purge;
  `tests/test_memcheck_purge.py`). Since 2026-11-12 the sweep no longer
  reads a pointer to learn whether it is dead, so it survives one past
  the window -- but it can only say "freed", or "reused" for a field kept
  with a serial, and an address reused by the same kind behind any other
  field it cannot see at all: a field that is meant to outlive its
  target must still be cleared at the target's extraction, never left
  for the sweep. A reused target is repaired exactly as a freed one and
  logged `-> reused <kind> (its address now holds a newer one; not
  read)`; nothing is known of the old target, and the quarantine label at
  that address, if any, is the newer block's, so it is not shown.
- **Hot spots ask first**: `violence_update` (`memguard_fighting_ok`),
  `hunt_victim` (`memguard_hunting_ok`), `hunting_update`
  (`memguard_hunter_slot_ok`), the output loop
  (`memguard_descriptor_ok`, before the `write_failed` check) and
  `do_reply` (`memguard_reply_ok`). A new timer that follows a stored
  pointer asks too; a new pointer field goes into the sweep.
- **MEMCHECK** (IM, after MEMORY so MEM is still MEMORY): quarantine,
  live counts, the address set's live and quarantined counts (and the
  limit above), sweep cost, catches by field (how many were already
  freed, and how many relinked), the last five events. Each
  event keeps the trust that may read it -- the higher of the holder's
  and the dead target's `staff_notice_level`, the target's taken at its
  release (`recycle_label_char`) -- and MEMCHECK shows a viewer only the
  events at or below their trust (review, 2026-11-11: a level 60 read a
  wizinvis 70's name). Counts are not names and are shown to all.
  `MEMCHECK SELFTEST` works only with `TOC_MEMCHECK_SELFTEST=1`: it
  aims the caller's REPLY at a mobile in no list, which the next sweep
  retires straight through `char_data_release` (`mg_selftest_retire`), so
  the sweep after it is the first to look, across at least one flush:
  "dead" inside a window, "freed" with `TOC_MEM_QUARANTINE_SECS=0` (or
  "reused", should a reset hand the freed address to a new mobile before
  the sweep looks). `MEMCHECK SELFTEST REUSE` instead ends the mobile's
  registration and registers its address again as a new character -- what
  the allocator does -- without freeing it, so the next sweep must say
  "reused" by the serial while the address alone reads live
  (`tests/test_memory_serials.py`; the C harness's `reuse` mode also plays
  real glibc reuse, without ASan, in `tests/test_memory_ranges.py`).
- **crash.log has a backtrace**: the handler writes the build (first word
  of `../.code-revision` or `../log/deployed-commit`, read at boot) and
  `backtrace()`/`backtrace_symbols_fd()` under `__GLIBC__` (warmed once
  in `playlog_boot` so libgcc is loaded). Both builds link `-rdynamic`
  (Makefile LDFLAGS on Linux, CMake `ENABLE_EXPORTS`) so frames are named.
- `tools/log_report.py`'s `== memory` section counts MEMORY lines by
  field, prints the newest, and shows crash.log's backtraces; the morning
  check-in reads it. Any MEMORY line is a bug: find who leaves that field
  pointing at something extracted and clear it in `extract_char`,
  `extract_obj` or a `*_forget` hook.

## Contracts From The October 2026 Audit

An outside audit (2026-10-21) found these; each is fixed, and each has a
test that fails on the old code. Keep them.

- **Build a replacement string before freeing the old one.** `do_stash`
  freed `stash_links` and then read it to build the new list; the pool
  reuses a freed block's first bytes, so a second LINK wrote allocator
  bytes before the first partner's name and locked them out
  (`tests/test_stash_link.py`). ASan could not see this through the
  pool; since 2026-11-11 there is no pool, and it would.
- **Changing a worn piece's armour values: `+= apply_ac` at the old
  values, change them, `-= apply_ac` at the new** -- `unequip_char` adds
  and `equip_char` subtracts. Heat metal and acid breath had the signs the
  other way round and left a permanent AC bonus; heat metal also filed a
  removable piece down before unequipping it. Unequip first, then file
  (`tests/test_armor_bookkeeping.py`).
- **`is_safe_spell` refuses the Temple, the altar and `ROOM_SAFE` exactly
  as `is_safe` does.** Both tests were commented out, so poison landed
  where MURDER was refused (`tests/test_safe_room_spells.py`).
- **After anything that can kill, ask `gone_after_blow(ch, room)`, never
  `in_room == NULL`.** A slain player is moved to the death room, not
  extracted, so a lethal trap on the way out let the dead walk through
  the exit (`tests/test_trap_movement.py`; every `room_affect` call in
  `act_move.c` and `update.c`).
- **Damage is condition, never worth.** A dent, a heat or an etch files
  armour down and takes `REPAIR_DENT_WEAR` condition, so REPAIR sees it;
  `obj->cost` is left alone, and a shop pays a third for an
  `ITEM_DAMAGED` piece in `get_cost`. Repair restores condition and armour
  values, never worth: raising `obj->cost` to the prototype's undid the cap
  a discounted purchase sets, and bought low and sold high
  (`tests/test_repair_gear.py`, `tests/test_gear_damage.py`).
  `repair_needed` also counts armour filed below its prototype, which is
  how a shield dented before this reads.
- **A playing character's save writes `LastOut` as now**
  (`saved_last_logout` in `save.c`); memory keeps the previous logout for
  HISTORY's marker. A shutdown saved everyone before `close_socket`
  stamped the departure, so a restart counted the sitting as time away
  and cleared quest cooldowns (`tests/test_rested_and_dailies.py`).
- **A command's privacy is its inner command's.** `line_privacy()` in
  `interp.c`: ALIAS is secret (its body may hold a password, and `alias
  <name>` answers with it), and AT, FORCE and ORDER take the privacy of
  the command they carry. Every log sink -- the journal, the watch log,
  the unwatched LOG_ALWAYS line -- asks it (`tests/test_playlog.py`).
- **MCCP drains until the flush is done, and DONT COMPRESS2 finishes the
  stream** (`Z_FINISH` to `Z_STREAM_END`) before any plaintext; a stream
  that cannot finish closes the connection rather than writing plaintext
  into it. `tests/test_mccp.c` runs the real `telnet_proto.c` and
  `tests/test_mccp.py` decodes it with zlib.
- **HISTORY TELL is tells only** (`HISTORY_NO_CHANNELS`,
  `tests/test_channel_history.py`).
- **The Oracle's answer cache keys on everything per-player that changes
  the answer**: the guild in `_oracle_cache_key`, and a digest of the
  asker's ABILITIES in `oracle.poll_once`, the one place that has them
  (`tests/test_oracle.py`). **And a cached answer is built from nothing
  else** (review, 2026-11-12): a keyed question gets
  `_oracle_context(shared=True)` -- no name, no worn gear, no live
  lookup, no corpse, no Hyrule state -- and the prompt says "A player
  asks", so it never names its first asker to the next. The key carries
  `balance.version(PROGRESS_LOG)` when the context quotes the feed (the
  leveling guide, the gear finder's drop counts: `_oracle_wants_*`, the
  context's own tests) and the holidays on for the gear finder. The
  shared context is a callable `consult` builds only on a miss. A new
  context line that reads the asker belongs in the personal context only,
  or in the key (`tests/test_oracle_cache_sharing.py`).
- **Full PRESTORE finds its target with `player_in_game`, never by
  sight**, refuses a login in progress, rank-checks an offline target
  from a loaded copy, and refuses a snapshot without `#END` before
  disturbing anybody (`tests/test_prestore.py`). Snapshots are written
  to `.partial` and renamed into place, so a crash mid-copy leaves
  nothing PRESTORE offers. **The chosen snapshot is pinned
  (`player_snapshot_pin`) until PRESTORE returns**: its own safety copies
  -- the forced pre-restore snapshot, the online target's save, the STASH
  form's milestone -- each rotate the directory, and at the limit the
  oldest copy, the one being restored, was deleted before it was opened.
  `do_prestore` is a wrapper that unpins on every way out.
- **Cross-room SHOOT goes through `damage()`** and undoes the fight it
  starts between rooms (`tests/test_ranged_shot.py`).
- **Leaving password mode clears the field** in both browser consoles
  (`tests/test_secret_input.js`).
- **Remort** (report, 2026-10-21; `tests/test_remort_report.py`): a pet
  at its owner's side goes to the Temple with them; OUTFIT fills each
  empty slot, from a matching starter item already carried where there
  is one; practices and trains saturate at `SHRT_MAX`, never cut.
  OUTFIT takes only a carried piece `wear_requirements_quiet` (the WEAR
  checks, silent) accepts and confirms `equip_char` kept it, so a broken
  or heated piece is left in the pack and a new one made; and a monk's
  hand to hand gets the same `STARTING_WEAPON_SKILL` floor as the weapon
  a class starts with, since a monk who kept a sword has no dagger.
  OUTFIT also asks `shield_hand_free()`, WEAR's own test, before a
  shield: `equip_char` takes a shield off for a two-hander but never
  refuses one beside it, so a remort keeping a two-handed sword was given
  the school shield too (review, 2026-10-22).
- **No output may reach `alloc_mem` or the buffer ceiling whole.**
  `alloc_mem`'s largest block is 32,704 bytes and a larger request
  aborts the game; a descriptor's buffer stops at 32,000. CHANGES ALL
  grew past both on 2026-10-21: with paging on the pager asked for one
  block that size (a crash anyone could type), with paging off the
  connection was closed. `write_to_buffer` now sends what is queued and
  carries on, and `page_to_char` writes text too big for one pager block
  unpaged (`tests/test_changes.py`). Keep both when touching either: a
  bounded `DString` (C Change Rules) leans on them.
- **The dashboard's player-file parser tracks sections**: the player
  block ends at its `End`, `#PET` and `#STASH` are not the player's, so a
  character carrying nothing no longer reads their pet's stats as their own
  (`tests/test_player_file_parser.py`).

## Contracts From The 2026-10-22 Audit

A second audit (2026-10-22) found 29 bugs; the 28 fixed after it are in
`tests/test_audit_{connections,saves,gameplay,tooling}.py`, each failing on
the old code. The rules they leave:

- **No write blocks the game loop.** `write_raw_to_descriptor` waits on
  a full socket at most `WRITE_STALL_MS` without progress and
  `WRITE_STALL_MAX_MS` in all, then sets `d->write_failed`; the output
  pass closes that descriptor. The budget is also the connection's:
  `d->write_stalled_ms` adds up the waiting across writes until one goes
  out without waiting, and past `WRITE_STALL_BUDGET_MS` (2 s) the client
  is let go (2026-10-26) -- a client whose kernel took a trickle could
  otherwise cost a second on every write for as long as it typed. **No
  close blocks it either**: the listening socket's `SO_LINGER` (30 s) is
  inherited by every accepted connection, so `close()` on one holding
  unsent output -- exactly the client just dropped for not reading --
  held the whole game for up to thirty seconds. `new_descriptor` turns
  linger off on each connection, and `close_socket` resets one dropped
  for `write_failed` (`test_audit_connections`; found in CI only, by
  reading the stuck server's syscall: `close`). Never close a descriptor from inside
  `write_to_buffer` -- its callers are still using it.
- **A login enters with the file as it is now.** CON_GET_NAME's copy is
  only for the password check: `login_reload_character` frees it and
  reads the file again once the password is accepted, then re-checks
  password, deny, ban and wizlock. A quit, an idle purge or a PRESTORE
  while somebody waits at the prompt otherwise duplicated items or undid
  the restore. **A connection not in the game is never saved**
  (`save_dropped_player`): hanging up at the password prompt saved the
  stale copy over the file. A new name another connection holds is
  refused, at the name and again at entry.
- **A PROXY header counts only as a connection's first line**
  (`first_line_read`), and the web bridge always sends one (TCP4, TCP6 or
  UNKNOWN); a bridged player's address is then put through the login
  throttle, which saw only loopback before.
- **A file written to a temp name is renamed over the real one only if
  the write finished** (`file_write_finished`, `temp_file_commit` in
  `save.c`; `replace_area_file` for areas): a full disk once left a 0-byte
  area file and a 0-byte player file from RESETPWD. Tests inject the
  failure with a `/dev/full` symlink, which needs no root.
- **PRESTORE STASH is all-or-nothing**: the snapshot's `#END` is checked
  first, the `#STASH` section is validated without reading anything into
  the game (no `fread_number` exit), objects are read aside and spliced in
  only if all came back.
- **Worn gear is checked at load** (`unwear_illegal_at_load`, end of
  `load_char_obj`, before `reset_char`): a slot the object cannot take, a
  second object in a slot, a second unique ring, or (mortals) an object
  above the character's level comes back carried. Checked against the
  961 character files on 2026-10-22: 2 of 10,910 worn objects affected.
  The name-prompt copy logs nothing; the copy that enters does.
- **REMORT re-equips through `wear_slot_allowed_quiet`**: WEAR's own
  requirements, the wield weight, a hand for a shield, and SECONDARY's
  rules (`secondary_weapon_refusal`) for the off hand.
- **`obj->enchanted` means the enchant spells worked on it**, and they set
  it now. It no longer changes which affects count anywhere -- equip
  always applied the prototype's too (its stock ROM test is commented
  out) and COMPARE now does the same. SECONDARY refuses an enchanted
  weapon and any single hit or damage bonus over 5, the prototype's or the
  weapon's own; a bonus `create_object` rolled is not an enchantment.
- **A shop never sells for less than a copper or hands over an item it
  was not paid for**: haggling discounts the price already computed (a
  part-used wand is priced by charges), and the sale stops if
  `spend_copper` fails. SELL pays before the item moves.
- **REPAIR restores only what was lost**: a level -1 armour piece is
  compared against the least `create_object` can roll at its level
  (`repair_armor_floor`), not its prototype.
- **Moving someone through an object asks what ENTER asks**
  (`manipulate_move_refuses`: fighting, private rooms, `can_see_room`,
  travel rules, newbie rooms, Hyrule gates); CRAWL and JUMP are
  POS_STANDING. **LOOK IN a portal only points `in_room` at the far room
  and back**, as CLAIRVOYANCE does, so no arrival hooks fire.
- `tests/test_damage_result.py` also catches a variable assigned from
  `damage(` and then branched on (meteor swarm did that).
- Tooling: `toc-deploy` turns HUP, INT and TERM into exits so its EXIT
  trap rolls back; migration is resumable through `state/.migrating`; a
  native PID is trusted only if its command line is the game's or the
  dashboard's; `uninstall --purge` refuses a state path that is the
  checkout, holds it, `/` or `$HOME`; `.env` values have one level of
  matching quotes stripped, as Compose does; `update` ignores the state
  folder wherever it is, its pre-restore copy and restore leftovers.
- **The audit's leads, followed up** (`tests/test_audit_leads.py`): NOTE
  is a private command (`command_is_private`), exactly as TELL is: its
  words and answers never reach the journal or the plain log line, the
  "posted a note" line names no subject, and a character staff flag with
  LOG <name> is recorded in full, as their tells are
  (`tests/test_playlog.py` pins both); RESETPWD ranks its target by
  `get_trust` on a loaded copy (`offline_player_load`, as PRESTORE does),
  so a `Tru`/`Trust` above the level counts;
  a faded ENCHANT ARMOR keeps the piece, damaged, instead of taking it out
  of the inventory into nowhere; RESETPWD checks the name with
  `prestore_name_ok` and the target with `player_in_game`, refusing a
  login in progress; STASH refuses a container holding anything on a
  timer (`stash_holds_timed`); an overlong input line is cut short without
  discarding the lines queued behind it; `close_socket` frees the
  descriptor's `outbuf` and pager text, and `write_to_buffer` ignores a
  descriptor whose buffer is gone; ANEW checks its write; a quest or daily
  reward the purse refuses is said and logged, never announced as paid;
  dashboard queue payloads are ASCII (typographic punctuation is
  transliterated, anything else refused); every shell writer appends to
  the queue under the fcntl lock the game takes while it truncates it,
  through `python3` -- where there is none (a Docker host without it) the
  append is plain and best-effort, since failing a backup or a deploy for
  want of a lock would be worse than the rare lost line;
  and `toc.ps1 update` finishes in the newly pulled launcher, as `toc.sh`
  does. PROJECT already calls `do_return` (lead U10 was wrong).
- **Nothing the game keeps is rewritten in place** (owner, 2026-10-22:
  "use your best judgement"). The note board, the ban list, the wizlist
  and the trims of the channel, login and play journals write
  `<file>.tmp` and go through `temp_file_commit`, so a crash or a full
  disk mid-write keeps the old file -- a truncated `ban.txt` lifted every
  ban. A new writer of a whole file does the same.
- **`toc-state-sync` copies nothing while a deploy holds
  `/run/toc-deploy.lock`**: it takes the lock shared and non-blocking for
  the copy alone (opened read-only, since `toc-deploy` creates it as
  root), skips the run if a deploy has it, and lets go before the push.
  A rollback extracting over the live tree could otherwise be copied half
  written. Snoop showing alias bodies and LOG <name> recording a
  character in full are staff tools working as meant (owner, 2026-10-22).

## Contracts From The 2026-10-22 Gameplay Review

A post-fix gameplay review (G1-G6) and the views added beside it. Each fix
has a live or behaviour test that fails on the old code.

- **BOMB spends a carried bomb, once, before anything goes off**
  (`tests/test_hyrule_bombs.py`). Usable means carried at any depth
  (`find_bombs_in`, `hyrule_bombs_usable`); the stash still counts against
  the bag (`hyrule_bombs_carried`) and is never spent from afar --
  `hyrule_no_bomb_to_use` says which. Combat refuses unless
  `hyrule_use_bomb` succeeds. A puzzle is checked with
  `puzzle_manipulation_ready` (no change, no cost), then a bomb is spent,
  then `trigger_puzzle_manipulation` opens it; a refused target or puzzle
  costs nothing.
- **Armour damage is a ledger, and REPAIR puts back exactly it**
  (`tests/test_gear_damage_ledger.py`). Heat metal, acid breath and a
  shield's dent go through `gear_file_armor()` in `handler.c`: worn AC off
  at the old values and on at the new, a point per value into
  `obj->armor_lost[4]`, `REPAIR_DENT_WEAR` condition. It saves as
  `ArmorLost a b c d` under **case 'A'** of `fread_obj`, only when
  non-zero, and PRESTORE STASH's scanner knows it. `repair_armor_target()`
  is value plus ledger, never below `repair_armor_floor` -- the floor is
  the backstop for pieces damaged before the ledger, so **an old file
  repairs exactly as it did** (no free upgrade, nothing lost). A ledger,
  not a recorded baseline, so staff tuning and spells that change values
  are never taken for damage. A new armour-filing effect calls the helper.
- **A rider sets off the arrival trap once**, after the look, with
  `rev_dir[door]`, as a walker does (`tests/test_trap_movement.py`); the
  source test no longer pins a count of `room_affect` calls.
- **Heat metal counts an effect when it lands**, cursed branches included,
  before the blow (`tests/test_audit_leads.py`).
- **The dashboard's `/api/config` resolves off the event loop**
  (`asyncio.to_thread(public_game_host)`, lookups coalesced under
  `_PUBLIC_IP_LOCK`), and **the log and event followers track file
  identity** (`FollowedFile`: device and inode with the offset, a carry for
  half-written records, an incremental UTF-8 decoder)
  (`tests/test_webadmin_followers.py`).
- **Views share the predicates of the thing they describe**
  (`tests/test_staff_views.py`): `devote_plan` decides DEVOTE, DEVOTE
  PREVIEW and ALIGNCHECK's forecasts; `quest_request_refusal` decides
  AQUEST REQUEST, AQUEST DAILY REQUEST, AQUEST INFO, DAILY STATUS and
  QUESTDIAG; `repair_armor_target`/`repair_cost_copper` decide REPAIR,
  REPAIR QUOTE and GEARDIAG. A preview that computes its own answer will
  drift. QUESTDIAG, GEARDIAG, HYRULESTATUS and ALIGNCHECK are L5,
  read-only, online targets, `rank_protects`, and sit below every command
  a shorter word already means.
- **Test gotchas found on the way.** `test-parallel.sh` runs modules as
  background jobs, which start with SIGINT ignored, and POSIX forbids
  trapping a signal ignored on entry: a test that signals a child shell
  must give it SIGINT back (`preexec_fn`). Under the sanitizer build a
  reply can land on the prompt's line, so a parser of command output
  strips a leading `<...>` prompt.
- **Worn to 0 is broken** (owner, 2026-10-22): `damage_eq` shatters a
  piece at `condition <= 0`, as heat metal sets 0 and the flag together.
  The five prototypes authored at 0 (condition letter R -- a pentagram,
  a rotted jacket, bagpipes and two others) stay as made; the rule is
  about wear (`tests/test_gear_damage.py`, a source assertion: damage_eq
  is a 10% roll on a random slot, too rare to play).
- **A vampiric weapon drinks only from what a blow takes** (owner,
  2026-10-22): `one_hit` sets `vampiric_blow`, `damage()` takes it at
  entry, and the twentieth and the point toward the dark come where hit
  points really come off, beside `alignment_drain` -- never the overkill,
  never the goblin, never the dummy (`tests/test_vampiric_landing.py`).
  **So does VAMPIRIC TOUCH** (review, 2026-11-04: it healed from the
  rolled number before the blow): `damage_drain_next(2)` before its
  `damage()`, and the caster drinks half of what came off, in the same
  place by the same rules. A new draining spell does the same
  (`tests/test_drain_and_reflection.py`).
- **Lag counts down every pulse in a fight** (owner, 2026-10-22):
  `fight_lag_update()`, beside `walkto_update` in `update_handler`, takes
  a pulse off a fighting player's `wait` when nothing is typed. Without
  it a player who typed KILL and watched kept a round of lag all fight,
  and `damage()`'s wimpy test (under half a round) never passed: WIMPY
  never fired. A typed command is still the input loop's, a walker
  WALKTO's; bash and trip lag still hold wimpy off until they wear away
  (`tests/test_wimpy_idle.py`).

**Hyrule tells a player what its rooms can do** (players' logs,
2026-11-13; `tests/test_hyrule_discoverability.py`, and "What A Player Can
Find By Looking" in `wiki/hyrule-area.md`). The generator adds a LOOK
detail for each of thirteen nouns a room's description names (crack, wall,
door, shutter, block, statue, grave, bush, tree, rock, water, fire,
stairs) unless its prose covers it, naming the command that works there or
saying that nothing moves -- a test holds that no detail promises a
command the room cannot do -- and writes them ahead of the prose's own, so
a hand-written detail answers first. The crossings (30538-30540) answer to
gap, water, ledge and the like; bomb seals to the surface words of their
rooms, and BOMB finds a seal by keyword or direction after any creature
by that name. LIST in a Hyrule cave with a bystander and no shopkeeper
explains the cave from the tables it uses. **A LOOK detail wins only on a
whole word** (`do_look`): "look w" looks west, never at "walls".

## The Tutorial

`src/tutorial.c` (owner, 2026-11-13; "use all your best judgement with what
you know from existing players"). Hints tied to events, one at a time,
never a timed stream or a quest. TUTORIAL ON|OFF|STATUS|NEXT, last in the
command table (the staff NEWBIE command is another thing).

- **Only the room stood in** (second review, 2026-11-13): CLAIRVOYANCE and
  LOOK IN a portal point `in_room` elsewhere for their look, and a peek
  into Mud School marked its station seen -- and could award Schooled.
  `tutorial_room_seen` asks the room's people. **Only an unknown word**
  counts toward the HELP hint, never a command refused for the position.
  **The banner comes first**: no station is said while `tutorial_last` is
  0 (before `tutorial_login` ran this sitting). **Bits no step or station
  names are dropped at load** (`tutorial_load_fixup`), and compile-time
  checks hold the steps below `TUT_FINISHED_BIT` and the stations to 31.

- **Who has it.** `tutorial_new_character` (nanny, after the outfit) turns
  it on for every character made; `Tutorial <on> <done>` is written for
  everyone (case 'T' of `fread_char`), so only a file from before it lacks
  the line, and reads as off. `TOC_NO_TUTORIAL` (set by
  `tests/live_mud.py`) makes new characters with it off, so hints never
  land in other tests' replies; `tests/test_tutorial.py` unsets it.
- **Steps are bits of `tutorial_done`**, saved: append to the enum, never
  renumber; bit 30 (`TUT_FINISHED_BIT`) says the tutorial was finished,
  so Schooled is awarded and counted once. **Waiting steps are bits of
  `tutorial_pending`** (`TutPending`, saved): bounded by the steps there
  are, so no milestone is dropped, and a quit keeps them (review,
  2026-11-13: a four-slot memory queue dropped a fifth event -- the
  diploma, the level 6 guild -- and a quit dropped the rest). They are
  said by `tut_priority`, the guild deadline first; `tut_priority`'s size
  is checked against the enum at compile time.
- **A hint is learned early only by succeeding** (review, 2026-11-13: a
  command's name alone used to mark it): `tutorial_learned` where CONSIDER
  found somebody and WALKTO set off; worn count, WIMPY, hunger, thirst and
  a held diploma compared before and after a command
  (`tutorial_command_begin` from `play_note`, `tutorial_command`). Any
  other hint is simply shown once.
- **TUTORIAL ON and a login read the character** (`tut_seed`): a guild
  still open (the choice, or at level 5 the deadline), a diploma carried
  but not held, a level above 1 (the level and Oracle steps), PKILL from
  15, the altar or the oak they stand in. Never a step seen, never a guild
  step to a monk, a necromancer or a member.
- **Finished means the core set**: MOVE, CONSIDER, ITEM, WEAR, FIGHT,
  KILL, LEVEL, WALKTO, ORACLE and DIPLOMA -- never DEATH or PKILL, and
  nothing that depends on level, so it cannot be unfinished later.
- **Events**: do_look's room view (`tutorial_room_seen`: moving, a Mud
  School sign, a creature worth CONSIDER, leaving Mud School, the altar,
  the oak below the questmaster), `obj_to_char` (`tutorial_got`), a command
  run (`tutorial_command`) or refused twice (`tutorial_refused`),
  `set_fighting`, `group_gain`, a player's death, a closed door in
  `move_char`, "You are hungry/thirsty", `advance_level_body`
  (`tutorial_level`: level, the Oracle, the guild steps, PKILL at 15).
- **Mud School, walked through to the diploma** (owner, 2026-11-13: "walk
  through to getting the MUD diploma, which is an invaluable piece of
  leveling gear"): `school_route[]`, one step per room from the entrance
  (3700) to the End of Mud School (3721), where the educated goblin (mob
  3720) holds the diploma (object 3715, +10 INT/WIS/CON held, counted by
  `get_level_stat` at each level). A station not yet seen is shown on
  arrival, ahead of the queue and only while the player still stands
  there; a bit a station in `tutorial_school`, saved as `TutSchool` (case
  'T'). The diploma reaching them is `TUT_DIPLOMA` (core, never offered
  by NEXT); HOLD DIPLOMA marks it known. Change the route with the school.
  The entrance (3700) has a sign of its own (`E sign`), so its "LOOK SIGN"
  works.
- **Delivery** is `tutorial_update`, once a second, when `tut_safe` (in
  the game in their own body, out of a fight, awake, not paging, not on
  WALKTO or BUILD) and `TUTORIAL_GAP` after the last (`TOC_TUTORIAL_GAP`
  for tests). A Mud School step is said with its room view, without the
  gap (`school_now`), or the moment it is safe while they stand there or
  come back -- each room once, however fast they walk.
- **Guild steps** are for a mage, cleric, thief or warrior in no guild,
  levels 3-5; level 6 gives the class's guild free (`advance_level_body`)
  and the tutorial says so. **PKILL** is optional and lasting in its words,
  never a password, never turned on (a test greps for an assignment).
- Seeing it through raises `ACHIEVEMENT_EVENT_TUTORIAL_DONE` (Schooled);
  counts, never names, go to `log/play.tsv` as a `tutorial` row an hour
  (`TOC_TUTORIAL_CENSUS_SECS`).
- **Making a character**, HELP at the class and alignment questions reads
  without choosing (`creation_help`, `creation_class_menu`,
  `creation_alignment_menu` in comm.c), as the race question always did.

## ADVENTURE

`src/adventure.c` (2026-11-15): a read-only "what next" view a player asks
for, last in the command table. It keeps no state and writes nothing --
`tests/test_adventure.py` fails on a save, an award, a tutorial step or a
quest field in the file -- and every line reads an existing predicate: the
tutorial's guild window and diploma lookup (`tutorial_guild_choice_open`,
`tutorial_diploma_state`), the quest master's own refusal
(`quest_ready_phrase` over `quest_request_refusal`), WALKTO's published
areas against the achievements' entered and explored sets
(`walkto_adventure_areas`: in range, not Hyrule, not a death trap or a
newbie room past 10, a name `walkto_find` resolves to that area alone,
and a route WALKTO's own search finds from where they stand), AchKills,
and the group. Its errand line is one line whatever the mix: jobs under way
first -- an expedition, errands taken, which count at any level -- then
"more on offer" (`errand_jobs`). The questmaster is four UP exits above the
Oak Tree Square (2401, 2410, 2411, 2414, 2497); CLIMB works an object, so no
direction to him says climb (`tests/test_errands.py` walks it as a mortal).
It names no quest target, room or other
player (company is a count). With every section shown it is 19 lines, under
`PAGELEN`: a view that pages eats the next command, and the test fails on
"Hit Return". A new section must fit, or another must give way.

## HUNTING

`src/hunting.c` and `webadmin/hunting.py` (2026-11-15): up to five
creatures to hunt at a level, one an area, each with its WALKTO. The figures
are the website's leveling guide's: `leveling_guide()` in
`webadmin/server.py` is what `/api/leveling` answers and what
`write_hunting()` writes, every mortal level, into `area/hunting.txt` beside
the game's queue (`_hunting_loop`, at start and when the balance feed or the
parser changes; written aside and renamed, only when it changed). The file
is numbers only -- `level vnum M|E xp_per_hour kill_seconds risk_permille
aggressive area_file` -- and a row measured from fewer than
`HUNTING_MIN_CHARACTERS` (3) characters is left out, never shown as an
estimate. `pick()` takes one creature an area among the viable (40% of the
level's best), and always the best, the safest and the least hunted. The
game rereads the file when its size or time changes, checks every word,
skips shopkeepers, trainers, the yard's dummy and the rare wanderers, a
creature no reset places outside Hyrule and safe rooms, and an area WALKTO
cannot walk the character to now (`walkto_area_reachable`, the walk's own
search -- ADVENTURE asks it too); with no row it estimates from the world's
resets. `area/hunting.txt` is runtime state: in `.gitignore`, left behind by
`tests/live_mud.py`, and kept by `toc-deploy` (its `area/*.txt` exclusion).
A host without the dashboard gets the estimates. `tests/test_hunting.py`.

## ERRAND

`src/errand.c` (2026-11-15). Three starter errands, taken by choice
(`ERRAND TAKE`), up to level 10, each paid once: Mud School kills (any
creature whose room is in `school.are`, from `errand_kill` in `group_gain`
beside `diary_kill`), Melancholy's letter (mob 2429) to the questmaster
(mob 201) -- ERRAND with them in the room moves it on -- and four landmarks
(`errand_room_seen` from do_look's room view, the room stood in only). From
level 5 an expedition: a WALKTO-published, reachable area whose name's range
holds the level, and two or three distinct creatures `hunting_area_prey`
finds there (hunting.c's prey rules), slain in that area; once a day
(`current_time / 86400`), ten minutes' wait after giving one up. Pay is a
tenth (errand) or a quarter (expedition) of `exp_per_level` and five or
fifteen kills' coin (`black_market_kill_value`), through `gain_exp` and
`gain_copper` with `playlog_exp_as("errand")`/`playlog_coin_as("errands")`,
then a save; staff by level take none. Saved as `Errand <done> <taken>
<kills> <letter> <seen>` and `Expedition <area id> <mob> <mob> <mob> <got>
<day> <wait>` under **case 'E'**, each read into locals and masked. ADVENTURE
gives it one line (`errand_jobs`: under way first, then on offer). Last in
the command table.
`tests/test_errands.py`.

## LFG And HELPER

`src/lfg.c` (2026-11-15), both opt-in. LFG is `pcdata->lfg_until` (memory
only, an hour) and reads as off while the player is in a group with another
player (`player_lfg`); GROUP forming one clears it for both (`lfg_group_formed`
from `do_group`), so leaving the group, being removed or a groupmate's lost
link never brings an old mark back (`tests/test_lfg.py`); HELPER is `pcdata->helper`, saved `Helper 1` under
**case 'H'** only when set, and counts from level 10 (`player_helper`). WHO
tags them `(LFG)` and `(Helper)`. LFG LIST and the helpers' notice show only
whom WHO would (`online_can_list`) and never across an IGNORE either way
(`lfg_may_meet`). Turning LFG on tells the helpers once, then not again for
`LFG_NOTICE_GAP` (ten minutes) -- the only thing either sends unasked.
ADVENTURE's company line counts them (`lfg_counts`). `tests/test_lfg.py`.

## SCREENREADER And Map Notes

`do_screenreader` (act_info.c, 2026-11-15): `pcdata->screenreader`, saved
`ScreenReader 1` under **case 'S'**. While on, `color_is_enabled` and
`color_code` answer no colour (the prompt's escapes come from `color_code`,
so both must ask), and `send_to_char`/`page_to_char` pass the converted text
through `reader_simplify` (color.c): a line only of rule characters at least
four long is dropped, a run of four of one rule character goes, a boxed
line loses its borders, blank runs become one -- never a word or a number
(`tests/test_screenreader.py` reads SCORE, ACHIEVEMENTS, WHO, AUTOLIST and
CHANNELS both ways and compares their words). GMCP `Char.Status` carries
`"reader"`; the command marks the snapshot stale. Mudlet package 1.5.17:
`tocgui note`/`notes` (kept in `toc-notes.lua`, applied as room user data,
never listed while the fog holds the room, set again by `unfog`) and
`tocgui reader on|off`; see `mudlet/README.md`.

## JOIN SWITCH

`guild_switch` in `src/abilities.c` (2026-11-15), reached through the guild
clerk's `spec_guild_clerk` (JOIN SWITCH <guild> [CONFIRM]): once a character
(`GuildSwitched 1`, **case 'G'**), first life, level 15 or below, a mage,
cleric, thief or warrior in one of those four guilds. What only the old
guild gave goes: its own group, and every group or single skill a trainer
sells to (class, old guild) and none sells to (class, new guild) -- asked of
`guildmaster_table` with `gm_serves_build`, GAIN's own rule (`sold_to`) --
with its rating in trains back and practices spent past 1% back at today's
intelligence. Everything else held (creation picks, class trainers' skills,
staff grants) keeps its percentage; the class, race and new guild's skills
come back through `apply_class_and_guild_skills`; Heroic Grip follows
`grant_heros_grip`. The preview runs the same change and puts every field
back (learned, group_known, guild, train, practice), so it cannot differ
from the result; CONFIRM takes a `guildswitch` milestone first
(`player_milestone_required`) and saves. `tests/test_guild_switch.py`.

## SOUVENIRS

`do_souvenirs` in `src/maps.c` (2026-11-15): a keepsake per area walked end
to end, read from the explored-areas set and the area's counting rooms
(`map_info`), picked by `player_serial` -- the same each time, different
between characters. Nothing saved, no object, no stats; it names only rooms
of an area its owner has walked every counting room of.
`tests/test_souvenirs.py`.

## Answering Player Reports

Owner, 2026-11-22: "when players report bug reports, reply to them with
the fixes also". A fix made for a player's BUG, TYPO or IDEA carries its
reply in the same commit: an entry in `area/bug_replies.dat`,
`@ <id> <yyyy-mm-dd> <Player>` then the text (a blank line is a
paragraph break; the next `@` ends it). `bug_replies_post()`
(`src/bugreply.c`, from `main` after boot, never `--check-area`) posts each
entry dated within 30 days whose id is on no note yet as a note from the
Immortals to that player, subject `Re: your report [<id>]`, and logs it
(`Bug replies: posted ...`); a name that is no character's is skipped and
logged. The board is the record -- notes never expire and the state sync
carries `notes.txt` -- so a reply is posted once, at the boot of the
deploy that ships its fix, and the player sees it as an unread note at
login. Ids are never reused; say what was wrong, what changed and where
to read more, in a player's words, and never name another player
(`tests/test_bug_replies.py`). **A reply is posted only once there is no
note from the Immortals to that player with exactly its subject**
(`bug_reply_posted`, review 2026-11-22: any note whose subject held the
"[id]" -- a player's own -- kept it from ever going out), the date is read
strictly (`holiday_parse_date`: no Feb 31), an entry dated more than a day
ahead waits for its day, and no character may be named Immortals
(`check_parse_name`).

## The Logs Are Bounded, And What Is Cut Is Summed

Review and owner, 2026-11-22 ("compress by moving to a summary of useful
data"). `log/toc.log` and `log/webadmin-events.tsv` only ever grew -- toc.log
23 MB by then, about 2.5 MB a week -- and the state sync commits both whole;
GitHub refuses a push holding any file over 100 MB, after which no save
reaches GitHub. `src/logtrim.c`: past `log_trim_limit()` (`GAME_LOG_MAX`,
32 MB; `TOC_LOG_TRIM_BYTES` for tests) each is cut to its newest half by
`log_file_keep_tail` (asked every 256 lines by `log_string`, every 64 events
by `write_web_admin_event`), and every line cut is first counted into
`log/toc-summary.tsv` -- `day, source, kind, key, count`, kinds login,
commands (typed commands, socials and refusals only), level, quest (by
area file), death, kill, watch (the watch log's other events -- arrivals,
coin, items, alignment, affects, the Oracle -- by a fixed word:
`watch_event_word`), bug, anomaly, memory, event, guard, other (review of
32d65755: every watch-log line was a "command", arrivals most of all, and
"killed X" a death). **A key never holds an address, host name, path or
mail address** (`summary_safe_key`: digits are `#`, any word with `.`,
`@`, `/`, `\`, `=` or an inner `:` is `*`; address and connection lines,
`input spamming`/`input overflow` included, are `guard` with key `-`,
asked before BUG; logins keep the name before the `@`) -- a host's
`input spamming!` line had kept its host name. **A trim is idempotent**:
the tail is copied aside, then the cut lines are written as one batch
ending in `#batch <source> <dev> <inode> <bytes> <fnv64> <epoch>`, flushed
to disk, and only then is the copy renamed over the log. A rename refused
or a crash after the batch leaves the log whole, and the next trim, finding
the marker naming the same inode whose first `<bytes>` still check, sums
only what follows; rows no marker closes are a batch cut short, cut off
before the next batch and never counted by readers (`summary_rows`). A
failure before the batch lands sums and cuts nothing; a failed cut waits
`LOG_TRIM_RETRY_SECS` (ten minutes; `TOC_LOG_TRIM_RETRY_SECS` for tests),
and `log_string` sets its handle NULL before trimming, since a failed
commit logs through it. Fault points `logtrim-commit`, `logtrim-crash`,
`logtrim-torn` (`tests/test_log_trim_recovery.py`, which holds each cut
line to once: still in the log or in one closed batch). The full lines stay
in git's history. `tools/log_report.py` reads the file (`summary_rows`,
"summed from trimmed logs"). `toc-state-sync-check` also warns staff of any
committed file past `BIG_FILE_MB` (50) and of memory under a tenth of the
total (`MEMINFO`, `MEM_MIN_AVAIL_MB`), beside the disk warning
(`tests/test_review_nov22.py`, `tests/test_host_actions.py`).

## The Players' Logs Of 2026-11-13

A read of three weeks of logs found these; each is fixed and played by
`tests/test_player_log_frictions_nov13.py`:

- **`$d` is the door's noun** (`door_noun` in `comm.c`): the first of
  door, gate, trapdoor, hatch, portcullis, grate... among the keywords,
  else the first word. "The locked is closed." came 32 times from Hyrule's
  "locked dungeon door".
- **"stash" where a container goes means the stash** (`stash_meant`): GET X
  STASH, PUT X STASH and LOOK IN STASH forward to STASH unless a real
  container by that name is here (the altar's decorative chest 4250 answers
  to "stash" and was "not a container"). STASH GET ALL and ALL.<name>
  exist, STASH BUY takes a count.
- **An object named in more than one word is the whole phrase**
  (`object_phrase`): DROP's single-object form, EAT and QUAFF. `is_name`
  wants every word; DROP POT PIE used to drop potions.
- **Manipulation verbs skip LEVER, SWITCH and BUTTON before a name**
  (`manipulation_argument`): PULL LEVER 5 is PULL 5.
- **CROSS is ENTER**, last in the command table; `command_hints` answer
  CHANGELOG, TRAINS and LAND. `ROOM_VNUM_OAK_TOP` (2414) tells AQUEST
  that the questmaster is one more climb up; his room (2497) is named for
  him.
- **`PLR_NOGAMBLE` (Z)**: AQUEST GAMBLE NEVER collects every offer at once
  (`quest_gamble_collect`), ASK clears it. Abandoning a quest still costs
  `quest_abort_rest` and the streak; the logs showed it waited out, not
  abused, so it is unchanged.
- **A third identical TRAIN, PRACTICE or STASH BUY says it takes a
  count** (`d->repeat == 2`).

## Operations Hand-off, 2026-11-23

Where things stood at the end of the 2026-11-23 backup rollout, checked on
the host and on GitHub rather than inferred. A new session -- Claude or
Codex -- should read this before touching backups, monitoring or access.

**What is live.** `toc-auto-deploy` ships main itself once Validate's
`deploy-gate` passes on a push and nobody is playing, then installs the
support units (`toc-heartbeat.timer` among them). Nothing needs a manual
deploy. `ssh toc-oracle` reaches the host from the owner's Windows desktop
and Mac ("Connecting and shipping from a new session").

**Where player data lives -- every copy plaintext, none needs a key:**

1. The host: `player/`, its snapshots and milestones, corpses, the ledger
   (`wiki/player-backups.md`).
2. The public repository, within seconds of every save (`toc-state-sync`),
   append-only, never force-pushed.
3. The private mirror `jeremydbean/toc2026-player-backups`, `main`: the same
   commit, pushed right after (see "Backups Say How They Went").
4. The game's own `.tar.gz` archives in `backups/`, on the host only.

There is no encrypted backup and no age key in use; do not add one
without reading "Backups Say How They Went". What each failure costs, and
what zero loss would take, is `wiki/disaster-recovery.md` "Recovery
matrix" and "How near zero loss this gets" -- the honest figure for
losing the whole host is one tick of a character's play (40-80 s) plus
about 40 s to reach GitHub, measured 2026-11-24.

**What watches it.** `toc-ops-summary` every five minutes, served at
`/api/ops-summary`; a review reads `log/ops-summary.json` first. UptimeRobot,
alerting the owner by e-mail, all HTTP monitors sending HEAD:
"Times of Chaos game" (`/api/ready`), "Times of Chaos backups"
(`?only=public_sync,game_archives,disk,recovery,units`) and "Times of
Chaos mirror" (`?only=mirror`), plus port monitors on `timesofchaos.com`
and `:9000`. All five were Up at the end of the day. The summary also
reads the newest game archive through, judges the mirror by the host's
configuration, and names a sync that pushed but was incomplete.

**Keys.** On the host, `/srv/toc/.ssh/`: `id_ed25519_state_sync`
(`SHA256:EYHlyx7l+OF/Kmju2Qb1d4bJX/5DRcspxISSdRVgioM`), the public repo's
deploy key; `id_ed25519_github_mirror`
(`SHA256:SO0crPNGLGuPvKz3t7ymrUSQkXbdIXpgsoF/kAXetBc`), the mirror's only
deploy key. Both exist **only** on the host; a rebuilt host needs new
deploy keys made and added on GitHub, which costs no data. The owner's
Mac holds no backup key any more.

**Still open, and the owner's:**

- `jeremy-desktop` (`SHA256:rIEuBB+6/lRC7YNqQrMvWvyJP8K8qZxS0l6bykcG8k0`)
  is in `/home/ubuntu/.ssh/authorized_keys` and was not accounted for.
- No copy is held **off** GitHub yet: losing the account loses both
  repositories. The procedure is documented and rehearsed with synthetic
  data (`wiki/disaster-recovery.md` "When GitHub is unavailable"). The
  owner deferred a scheduled mirror (2026-11-23) until an always-on machine
  is added to hold it; then it is a `git clone --mirror`, an hourly
  `remote update` and a check of the newest player commit's date.
- The last minute of unsaved play is not yet covered: a per-change journal
  would close it (`wiki/disaster-recovery.md` "How near zero loss this
  gets"). Saves already reach GitHub within seconds.
- The owner's Windows machine may still run the old encrypted-backup task;
  with "ToCPi" deleted it can no longer push and fails harmlessly. Turning
  it off there is tidy, not urgent.
- `~/toc-preserved-backup-2026-09-16/` on the Mac is an age archive no key
  the owner holds opens; `~/toc-age-identity.key` was pasted into a chat
  and is treated as exposed. Neither matters to recovery.

**What the day taught, as rules above:** HEAD on monitored routes; a root
job naming its clone with `-c safe.directory`; a failed oneshot is a
problem but the summary never judges its own unit; a test skipped on macOS
is not verified; a failed push's commit is never reset away; the drop guard
judges each part; a partial success says so; a restore is staged; an
archive counts when it is whole; a rename's rollback agrees with its
ledger. And for the workflow:

- **Prove a defect before fixing it.** Each fix of the day's data-safety
  review has a test that fails on the old code for the stated reason, and
  passes after -- and two of those tests first failed for the *wrong*
  reason (a rename target not online; a fault on a directory that stopped
  an earlier step), which proves nothing. Read why a test fails.
- **Run deploy-script tests on the Linux host, not a Mac.** `/bin/sh`,
  `stat` and `rsync` differ there; copy `tests/` and `deploy/` to a scratch
  directory on the host, run as `ubuntu`, delete after. The Mac's CMake is
  broken (an x86_64 cmake against arm64 tools); build both trees on the
  host.

- **A push to main delays the deployer and can cancel a run.** Validate
  cancels an in-flight run on a new push, and `toc-auto-deploy` waits on
  CI for the newest code commit. While a fix is waiting to deploy, hold
  further pushes.
- **Two agents may be pushing to main.** Run `git checkout -- log/`, then
  fetch and rebase immediately before every push.
- **`test_progress_log`'s chase test is flaky** (a 30-second live-combat
  timing test). When it is the only failure and the change does not touch
  `src/`, re-run the failed jobs; do not change code for it.
- **Read exit codes, not pipelines.** `git push ... | tail` reported success
  for a push GitHub had dropped.

## Restore, Rename And Sync Lag Review, 2026-11-24

A review of main from `40e40712`. Each defect below had a test that failed
on the old code, run on the Linux host with synthetic data only.

- **A restore holds the maintenance lock.** `toc-restore` and
  `toc-restore-state` checked only `toc-game`, `toc-state-sync.timer` and
  `toc-state-sync.service` -- not `toc-state-sync.path`, the recovery timer
  or auto-deploy. Reproduced: the real sync, started by a stand-in rsync
  while `player/` was half laid, pushed 11 characters of 12 (under the drop
  guard) and deleted the twelfth from GitHub
  (`test_a_sync_mid_restore_never_pushes_a_half_laid_tree`). Now both take
  `/run/toc-deploy.lock` (waiting up to `TOC_RESTORE_LOCK_WAIT`, 300 s;
  `TOC_DEPLOY_LOCKED=1` when the caller holds it). Every other writer already
  defers to that lock: the sync skips, auto-deploy waits, recovery neither
  starts the game nor turns timers back on. `toc-restore` takes it before
  it touches `/srv/toc/build` (toc-deploy's checkout too) and stops
  `toc-game` and `toc-web` itself, under it; nobody stops anything first.
  Run it from a copy in `/tmp`, since it fetches into the checkout it lives in.
- **A restore is atomic.** The code was copied into `current/` before the
  state step could refuse; the helper moved the old state aside, then
  copied, with no rollback. Now: refusals first (before the clone); the new
  tree -- code and state -- is built in `/srv/toc/.restore-stage-<stamp>/`
  and compared; under the lock the old tree's runtime files are carried in,
  `current/` is renamed to `pre-restore-<stamp>/` whole and the stage
  renamed into its place, `backups/` moved across. Any failing step puts
  the old tree back and restarts what was stopped. `RestoreSwapTests`
  inject a failure at each step; `TOC_RESTORE_DRILL=0` with
  `TOC_RESTORE_SKIP_SERVICES=1` runs the live path in a scratch prefix
  (and the latter is also how to restore on a host already wired).
- **Identity decisions fail closed** (`src/renames.c`). `rename_load()`
  ignored `rename_remember()` failing and marked the ledger read; an
  unreadable ledger answered "nobody's old name". Now a record the table
  cannot hold (fault point `rename-hold`) leaves the ledger unknown, and
  `rename_ledger_known()` gates the name prompt (`comm.c`, "Names are not
  available right now"), new-character names (`rename_retired()` is true
  while unknown) and RENAME (`act_wiz.c`). Notes, IGNORE lists and replies
  are moved along again at each load and need no gate. Trade-off, chosen:
  while the ledger cannot be read nobody can log in.
- **The real recovery point** (measured; `wiki/disaster-recovery.md` "The
  recovery point, measured"). systemd 255 drops a path change made while
  the sync runs, so a save just after a copy waited for the next minute's
  tick (up to ~80 s, a minute more if that tick met the lock). Now the sync
  goes round again when anything it watches is newer than its copy (at most
  `TOC_SYNC_MAX_ROUNDS`, 3), waits up to 15 s for a brief lock hold
  (`TOC_SYNC_LOCK_WAIT`) instead of skipping, gives up on a dead network in
  15 s (ssh `ConnectTimeout`; it hung 133 s per git command), and the timer
  fires on the minute (`AccuracySec=1s`). A tick is 40-80 s, not 60, so the
  worst loss of the whole host is one tick plus ~40 s: about two minutes.
- **Not verified here, needs the live host:** a real `toc-restore` on
  `/srv/toc` (only the scratch-prefix live path was run); that the
  `toc-web` dashboard copes with `current/` being renamed under it (it is
  stopped first); that the new timer setting and the rounds behave under
  real load after the deploy; disk space for a staged tree plus the
  `pre-restore-<stamp>/` each restore leaves behind.

## A Knocked-Down Boss Is Still Fighting, 2026-11-24

Ganon and the Level 7 and 8 guardians heal a tenth of their health a
mobile pulse out of a fight. `spec_ganon` and `spec_hyrule_guardian` in
`src/special.c` read "out of a fight" as `fighting == NULL || position !=
POS_FIGHTING`, so a boss whose own bash missed (`fight.c` sets
`POS_RESTING` and a wait state), or who was tripped or bashed, healed every
pulse it lay on the floor -- to full, mid-fight, on the live game. Now only
`fighting == NULL` heals; down but fighting, the special does nothing until
the boss is up. Ganon's stunned-at-one-hit-point rule is unchanged.

- Anything that asks "is this mob in a fight" should read `fighting`, not
  `position`. Position below `POS_FIGHTING` is a knockdown as often as it
  is peace.
- To hold a mob on the floor in a live test, `set char <mob> timer 500`
  first: `damage()` stands a downed victim back up only while its timer is
  4 or less (an NPC's timer counts down a pulse and extracts it at zero,
  so 500 is about half an hour). `tests/test_guardian_knockdown_regen.py`
  does this with a staff `bash`.
- `set char <mob> hp` takes up to 1,000,000,000 now, not 30,000; Ganon has
  67,501 and a maximum below that leaves him whole.

## Boxes And Comparison Colours, 2026-11-24

- **Bordered output goes through `src/textbox.c`** (`tbox_new`, `tbox_rule`,
  `tbox_row` + `tbox_cell(label, fmt, ...)`, `tbox_text`, `tbox_send`). It
  sizes columns and the frame from the values, never narrower than 62
  columns, so no number breaks the border. Rows with the same number of
  cells share column widths across the whole box. Do not hand-pad a box
  with printf widths again: a width is only a minimum. SCORE is the user.
- **Widths are visible widths**: `color_strlen()` (color.c) skips `{XY`
  tokens and `\x02` markers. Use it wherever a coloured string is padded or
  wrapped (`gear_list_add` wraps by it).
- **Colour categories** `better` (COL_BETTER 17, token `{11`) and `worse`
  (COL_WORSE 18, token `{12`) carry good and bad news; COMPARE uses them via
  `GEAR_GOOD`/`GEAR_BAD` in `gear_compare.c`. Put colour tokens outside
  printf field widths. A new category needs a `col_table` row and a
  `COL_` number up to `COL_MAX`; load sets every category to -1 first so
  old files get the default, not grey.
- The other bordered displays (heroes plaque, remort tablet, wizlist art,
  TOPTEN) hold only names, which are capped at 12 characters, so they were
  left with fixed widths.

## The Connection Guard And UptimeRobot, 2026-11-24

Measured from the live `toc.log` (2026-09-17 to 11-24): of the ~34
untrusted addresses that connected nearly every day without logging in, 30
were UptimeRobot's own checkers (`checker-*.uptimerobot.com`, AWS and
Hetzner ranges). Each port check closes without a word, so each was a
strike; they were paused up to nine times and refused, which the monitor
can report as the game being down. The rest were a dozen or so scanners
(visionheight, Linode, Shodan, Shadowserver, ipip).

- `src/connguard.c` now asks an address's name before counting a strike
  or refusing a paused address (at most once in 6 hours, on the
  `dnsasync.c` worker, whatever DNS ON/OFF says). A name under a domain in
  `guard_monitor_domains` (`uptimerobot.com`) whose forward lookup leads
  back to the address is an uptime monitor for two days: never struck,
  never paused, and a pause on it is lifted (WIZINFO says so). A PTR record
  alone proves nothing; one that does not lead back is logged and ignored.
  Not persisted: the first strike after a restart asks again.
- Pauses now double for each pause in the last 30 days, to a 30-day cap
  (were a week and a week, so a weekly scanner restarted at six hours
  each time). `GUARD_SLOTS` is 1024 to hold that history. Log lines say
  "pause N in 30 days" instead of "pause N this week".
- To add another monitor, add its domain to `guard_monitor_domains`.
  `TOC_GUARD_MONITOR_DOMAIN` adds one for tests; the live tests use
  `localhost` and skip where 127.0.0.1 does not resolve to it.
- Player addresses are untouched: a trusted address (a login in 90 days)
  is still never paused.

## Restore, Guard DNS And Wrap Review, 2026-11-24

Second review of 40e40712..b9035602. Confirmed and fixed, each with a test
that fails on the old code:

- **`deploy/toc-restore-state` defaulted to not live.** Run by hand into
  `/srv/toc/current` it swapped state with the game and sync running and no
  lock. Now `TOC_RESTORE_LIVE` defaults to 1; `TOC_RESTORE_LIVE=0` is only
  for `toc-restore`'s staging call and is refused when the target resolves
  to `TOC_LIVE_TREE` (`/srv/toc/current`). Tests that stand in for the
  staging call pass `TOC_RESTORE_LIVE=0` explicitly (`RestoreStateTests.restore`).
- **Pre-restore names collided.** Both scripts named the aside by the second;
  an existing one took the moved tree inside it. `toc-restore-state` makes
  its aside with `mkdir` (no `-p`) and tries `-2`, `-3`...; `toc-restore`
  picks a free name under the lock and checks the rename did not nest. A
  rollback only moves back an aside this run made (`aside_made`).
- **No free-space check.** Both now check `df -Pk` for what they will write
  plus `TOC_RESTORE_RESERVE_MB` (512) and exit 5 before stopping anything.
- **Bare-host restore ignored enable failures.** `deploy/toc-restore-verify`
  now proves the game and backup units active and enabled (exit 4,
  "RESTORE NOT COMPLETE" otherwise). Keep the literal
  `systemctl enable --now toc-auto-deploy.timer` line: `test_auto_deploy`
  reads it.
- **Guard DNS never retried.** `dnsasync.c` returned no answer for a check
  that found no name, and `connguard.c` marked the address asked for six
  hours on queueing. Now every check is answered with a `DNS_CHECK_*`
  outcome (`dnsasync.h`); queueing holds `GUARD_NAME_RETRY` (5 min,
  `TOC_GUARD_NAME_RETRY`), a real answer `GUARD_NAME_RECHECK` (6 h), and
  `EAI_AGAIN`/`EAI_MEMORY`/`EAI_SYSTEM` count as transient. The flood paths
  ask too. `TOC_DNS_CHECK_FAILS=N` makes the first N checks fail as a
  timeout, for tests. Forward confirmation is unchanged.
- **`tbox_bytes_for` counted raw `\x02` markers.** Text rows wrapped early
  and could split a marker from its slot byte. Now it skips them as
  `color_strlen` does; `tests/test_textbox.c` is a standalone harness
  (textbox.c, color.c, dstring.c, string_safe.c and four stubs).
- **The sync's second round used `$0`** after `cd`; started by a relative
  path it could not re-open itself. It now re-runs `$SELF`, resolved at start.
- Owner request, same day: **UptimeRobot's checks are not logged.** A
  confirmed monitor's connection writes no line and is left out of the
  hourly "closed without a word" count; finding one writes nothing (lifting
  a pause on one still does). A strike's line is held while its address's
  name is being asked (`strike_unlogged`) and written when the answer comes
  -- unless the answer is a monitor -- or at once if the strike pauses it.
  A monitor's name is asked again quietly in the second half of its hold.
- Owner request, same day: a questmaster's (`ACT_QUESTM`, no descriptor)
  says are not journaled, and `webadmin/server.py` hides `say` lines from
  `QUIET_SPEAKERS` ("questor thews") already in `log/channels.tsv`.

Reviewed, no bug found: the Hyrule knockdown change (a downed boss with a
fighter set neither heals nor casts; out of the fight it heals as before),
SCORE/COMPARE colour and widths (a box wider than 80 columns is possible
with very long values: by design). Risks left, not bugs: `toc-restore-state`
proves the game stopped through systemd only (a `merc` started by hand is
not seen); the sync's round-two flock can lose to a child process still
holding fd 9 (the save then waits for the timer); a periodic sync gives no
zero-loss guarantee (`wiki/disaster-recovery.md`, "How near zero loss").
The state-sync round tests (`test_a_save_after_the_copy_goes_round_again`
and kin) fail on macOS before and after this change; they pass on Linux CI.

## Slow DNS, Held Strikes, Questor History, Backup Verdict, 2026-11-24

Third review (b9035602..74298b64), each with a test that fails on the old code:

- **A pause waits on a name being asked** (`connguard.c`). Checks faster
  than the resolver paused a real monitor before its name came back. Now,
  while an address's name is pending (`name_pending`, at most
  `GUARD_NAME_GRACE` 45 s, `TOC_GUARD_NAME_GRACE`), reaching the strike
  limit sets `pause_due` instead; the answer takes the pause (or, for a
  monitor, drops it). Bounds: the grace (`conn_guard_tick` settles expired
  ones), twice the strike limit (paused at once), and the burst and flood
  limits in `conn_guard_admit`, untouched.
- **Every held strike line is kept**: `held`, `held_first`, `held_prompt`
  (up to `GUARD_HELD_MAX` 32), written in order by `guard_flush_held` when
  the answer comes, the grace ends, the window resets, or a pause is taken.
- **The website hides only Questor's patter**: `QUESTOR_PATTER_FORMATS`
  in `webadmin/server.py` (quest.c's printf formats; `test_channel_speaker`
  fails when quest.c gains a line the list lacks -- add it). A switched
  immortal's say under the name is shown unless it is word for word patter.
- **Restore verdicts are two**: `toc-restore-verify --backup-key K
  --backup-remote R` prints `GAME:` and `REMOTE BACKUPS:` and exits 3 when
  only the second fails (no key, or a dry-run push refused); `toc-restore`
  then exits 6, "GAME RUNNING, BACKUPS NOT VERIFIED".
- **A hand-started merc is seen**: both restore scripts read `/proc`
  (`TOC_PROC` in tests) for a `merc` whose cwd is in the tree. No `/proc`,
  no check: a documented limit.

## The Silver Arrow Only Finishes Ganon, 2026-11-24

Owner: "the silver arrow should only kill ganon at the end of the fight -
not do any abnormally high damage during the fight". `damage()` no longer
floors a landed Silver Arrow blow at a thirty-fifth of his health (about
1,928 of 67,500; a live test measured 9,512 taken in two rounds before).
The arrow keeps `HYRULE_SILVER_ARROW_GANON_SKILL` (full mastery, so an
exotic weapon nobody trains still lands) and does its own 4d14 damage.
SHOOT GANON at the collapsed Ganon passes what he has left, and
`hyrule_silver_arrow_finish` keeps armour and relics from turning that shot
to nothing. The thirty-fifth is now only the instant-kill share
(`HYRULE_GANON_INSTANT_KILL_DIVISOR`). **No one fighter overwhelms him** (owner, 2026-11-24,
after a best-geared mortal finished the 12,000 alone; 15,000 on 11-25,
owner: "maybe 25%"): `ganon_round_share`
in `damage()` lets each player -- pets and servants counted with their
master, by `player_serial` -- take at most `max_hit /
HYRULE_GANON_ROUND_SHARE` (50), never under `HYRULE_GANON_ROUND_FLOOR`
(100, so a Ganon SET to a few hit points still dies), a combat round (`violence_round`, counted in
`violence_update`); a blow past it returns false with no message, and
nothing tells the player (owner, 2026-11-25: no line about it). Never for the finishing SHOOT.
CONSIDER caps each player's side at `hyrule_ganon_round_cap`
(`gear_consider_fight`). Median groups (about 100 a round each) are under
it, so the measurements still hold (`tests/test_ganon_party_tuning.py`). The arrow's description is in both
`area/hyrule.are` and `scripts/build_hyrule_area.py`. Ganon's hit points went
from 67,500 to 22,500 the same day (owner: "so 3-4 players can still beat
him"), an estimate; measured later that day with
`tools/hyrule_playtest/ganon_group.py` (which now records his lowest
health in a lost fight) it was far too many, and with the owner's "maybe
ganon shouldn't hit as hard?" he was 12,000 with fireballs of 200-245 (15,000 since 2026-11-25) --
`BOSS_STATS`, `BOSS_VOLLEYS`, `area/hyrule.are` and `GANON_FIREBALL_*` in
`src/special.c`, which a test keeps equal. A buffed trio of median level
59s wins about half, four win; unbuffed median players lose at every
setting tried (wiki/hyrule-area.md, "Measured, 2026-11-24").

## The Giant Turkey Of Pilgrim's Bounty, 2026-11-24

Owner: the dragon disaster becomes a giant turkey for Thanksgiving, common
enough that players see it but never twice for the same player, level 40+,
scaled to the player with scaled gear, and funny. All in `src/disaster.c`:

- `turkey_season()` is `holiday_key()` == "pilgrim". In it the random
  disaster roll never starts the dragon; `turkey_update()` visits each
  mortal of level 40+ once a holiday, after `TURKEY_GRACE` (600 s) online,
  one in `TURKEY_ODDS` (150) per cycle -- about a quarter of an hour --
  one turkey at a time, `TURKEY_GAP` (90 s) apart. `pcdata->turkey_year`
  (saved as `Turkey <year>`) is what makes it once; a staff `DISASTER
  DRAGON <player>` in season brings the turkey without using it up.
- It is the dragon's machinery (`dragon_snatch`, `dragon_update`,
  `disaster_dragon_slain`) with `dragon_is_turkey` set: it can take you
  from indoors (`turkey_can_snatch`, `dragon_landing(vch, true)`), has twice
  a mobile's hit points rather than three times, `spec_giant_turkey` for
  the gags (one pulse in three, `TOC_TURKEY_GAGS` for tests; two cost the
  target a moment, one some movement), and no dragon achievements.
- Its drop is `turkey_gear()`: one of mob 29850's five objects
  (holidays.are 29851-29855), its level, weapon dice or armour and its
  affects all set from the prey's level, plus a 25% second piece and a
  plate of roast turkey. Nothing else drops them.
- Tests: `tests/test_giant_turkey.py` (`TOC_TURKEY=on` runs visits in a test
  world). HELP 'GIANT TURKEY' in `area/commands.are`.

## Turkey Durability, Backups As toc, The CMake Game, 2026-11-24

Fourth review (74298b64..85f7731e), each reproduced with synthetic state
first, with a test that fails on the old code:

- **The turkey's visit is saved when it lands** (`dragon_snatch` calls
  `save_char_obj`): a SIGKILL a second after the visit used to lose
  `turkey_year` and give a second visit. `save_char_obj` writes a temp
  file, `durable_close`s it and renames it, so a failed save leaves the old
  file; the failure is logged and the next autosave records it.
- **A staff turkey is a show**: `DISASTER DRAGON <player>` in season uses up
  nobody's visit, so its kill now gives only the plate of roast turkey --
  no hoard, no purse, no gear (`show` in `disaster_dragon_slain`). The
  dragon's own staff path still pays its hoard, as before.
- **Backups are verified as the sync is run**: `toc-restore-verify --as
  toc --home DIR` (root asks through `runuser`, with the sync's own ssh
  options), and `--sync-receipts DIR --since EPOCH` verifies only by a
  `last-success` receipt written since the restore began; push access
  alone is reported as push access. `toc-restore` runs one sync
  (`sync_once`) before judging, on the bare-host path and the
  `TOC_RESTORE_SKIP_SERVICES=1` path alike (exit 6 when not verified).
  Its swap tests opt out with `TOC_RESTORE_BACKUP_CHECK=0`.
- **A hand-started game is `merc` or `rom`** (the CMake build's `bin/rom`)
  in both restore scripts' `/proc` check.

## Stability And Player-Log Fixes, 2026-11-27

Each reproduced with synthetic state, each with a test that fails on the
old code:

- **QUIT saves first** (`quit_save_first`, act_comm.c): not saved, the
  player stays -- nothing announced, the quest kept -- and is told; in
  place but unconfirmed, they go and staff hear. A save refused on purpose
  (`save_char_obj_was_held()`: an unreadable file never written over, a
  death's file waiting for its corpse) still lets QUIT go on; every other
  caller still sees those as DURABLE_FAILED. Do not add a DURABLE_* value
  for it: stash, GRANTPSI and PRESTORE test `== DURABLE_FAILED`.
- **Only the current socket speaks** (client.js, app.js): every handler of
  the game, events and log sockets returns unless its socket is current.
- **Pocket rooms** (`pocket_room_new`, magic2.c): vnum found first, the
  room owns its down exit, `extract_room` frees it after
  `room_index_forget`; expiry moves floor objects out with the people.
  `TOC_TICK_PULSES`, `TOC_POCKET_TICKS` are test-only.
- **Restore** lets go of its own maintenance lock before `sync_once`, judges
  a receipt only from after the swap, and `toc-restore-verify --state-repo
  --tree` proves the remote holds the restored state (RestoreSyncDrillTests
  runs the real sync against a scratch bare remote).
- **Reports**: `append_file` returns whether the line is stored and says
  nothing; BUG/TYPO/IDEA and the Oracle's WRONG say so. Journal copies past
  the field are marked as excerpts.
- **Corpse registry**: the ten-minute refresh marks `refresh`, written one
  a pass; changes are `dirty` and written that pass. Slow passes log a
  breakdown. `TOC_CORPSE_REFRESH_SECS`, `TOC_CORPSE_WRITE_DELAY_MS` are
  test-only. The strict C17 CMake build has no POSIX: no `nanosleep`
  outside files that define `_POSIX_C_SOURCE`.
- **SACRIFICE** says floor-only; a nonempty corpse or container needs ALL.
- **log_report.py** repeat runs end at a session row or 15 minutes, and are
  labelled refused/succeeded/mixed.
- **SCREENREADER COMBAT full|brief|quiet** (`act_blow_dam`,
  `combat_blow_wanted`): only dam_message's blow lines are thinned.
- **ADVENTURE RETURN** and **TUTORIAL <topic>**; **RESURRECTION** for a
  cleric by class or by guild.

## Completion Standard

A task is complete only when the requested behavior or documentation is
implemented, relevant tests pass, the diff is reviewed, and any limitation or
unrun test is reported. Do not leave required long-running test/server sessions
unattended at final response.

## AFK, idle players and pickpockets (Nov 28-29, 2026)
- **What counts as play:** `src/act_comm.c` `afk_note_command` is called from the comm.c dispatch for every line a playing descriptor types. It hashes the line (case and spacing aside) against the player's last `AFK_RECENT` (6) different lines. A line unlike them all is play and sets `pcdata->played_at`; repeats are not, so an anti-idle trigger cycling a few commands never counts. `afk_playing_within(ch, secs)` is the shared "really at the keyboard" test.
- **Auto-AFK:** `afk_auto_check` (update.c tick, mortals with a link) sets PLR_AFK with `pcdata->auto_afk` after `AUTO_AFK_SECS` (600; `TOC_AUTOAFK_SECS` in tests) without play, never mid-fight. The next new line clears it ("Welcome back").
- **A player's own AFK** lifts on a new line, on a typed movement (a direction, `ne`/`nw`/`se`/`sw`, WALKTO; being led by a group does not count), or on a tell. AFK itself still toggles. PLR_AFK is session-only, as before.
- **Pickpockets** (`spec_thief`) skip anyone with PLR_AFK. With the rule above, AFK protects only someone really away.
- **The giant turkey** skips anyone without play in `TURKEY_IDLE` (180 s, `TOC_TURKEY_IDLE`). `turkey_refund_unseen` gives back `turkey_year` when it takes off unfought, with its prey still where it dropped them and no new line since the snatch. Play in the first `TURKEY_REACT` (2) seconds after it does not count: such a line was typed before the player could see the turkey, and reached the game after it (CI, 2026-11-30).
- **Tests:** `tests/test_auto_afk.py`, `tests/test_thief_afk.py` (25 thieves beside an AFK player, then the same player back) and `tests/test_giant_turkey.py`. Test with varied commands: repeats are deliberately not play.
- A level 57 was carried off while idle on 2026-11-27 and 11-28; the owner had their turkey marker cleared on the host both times (backups in /tmp on the host).

## GAIN, and Pilgrim's Bounty 2026 (Nov 29, 2026)
- GAIN refused for want of training sessions says the cost, what you have, and GAIN CONVERT. It used to say "You are not yet ready for that skill", which a level 10 monk read as a level gate and reported as a bug. GAIN LIST ends with sessions and practices; GAIN CONVERT short of practices says how many you have. `tests/test_gain_trains.py`.
- `src/holiday.c` `holiday_extensions[]` adds days to one year's window, by the year the window starts. Pilgrim's Bounty 2026 runs to Dec 2 for the outage (below). Add or remove rows the same way for later outages; `tests/test_holidays.py` and `tests/test_holiday_lifecycle.py` (`EXTENSIONS`) pin the dates.

## Answering player reports -- the workflow (Nov 29, 2026)
When the owner asks about bug reports, typos or ideas:
1. **Read:** `python3 tools/reports.py list` shows unanswered reports from the last 30 days (`--all` for every one). `tools/reports.py show <id>` shows the character, the room, the last commands and what the game said back, from the synced `log/play.tsv`. `backlog` shows the older report files. Ids are `<yyyymmdd>-<hhmmss>-<player>-<kind>` (UTC).
2. **Fix:** reproduce with synthetic characters, fix, test.
3. **Reply:** `tools/reports.py reply <id> "short answer"` appends to `area/bug_replies.dat`. Commit it with the fix, and it is posted as a note from the Immortals when that deploy boots (`src/bugreply.c`). `--now` also sends it to the live game at once through the admin queue (`reply|<id>|<player>|<text>`, comm.c), under the same id, so the boot posts nothing twice. Staff can answer in game with `REPORTS REPLY <player> <text>` (`bug_reply_now`).
4. **Owner's rule:** replies are short and simple -- what was wrong, what changed, what to do now, in a few sentences. The tool refuses over 400 characters without `--long`. Mention any compensation the owner grants (e.g. trains added to the player file on the host, with the player offline).
- `tests/test_reports_tool.py` runs the tool on a throwaway repo; `tests/test_bug_replies.py` covers REPORTS REPLY, the queue and boot-time posting.

## The Oracle stop of Nov 29, 2026, and the protections since
- **What happened:** the free-trial promotion ended at 08:42 UTC, and Oracle's system stopped the instance at 09:11 (Audit: an `InstanceAction` stop with every identity field null and a `SYSTEM-` grouping id). It was a hard power-off: the journal simply ends at 09:10, with no shutdown. Starts were refused with "Too many requests for the tenant" (429) until the owner upgraded the account to Pay As You Go. The host came back about 17:08 UTC, and every unit, the game and the site recovered on their own.
- **Not a breach:** "database_preprod" in the tenancy's audit log is Oracle's own service principal (another tenancy, auth type service, read-only ListCompartments).
- **Monitors after a boot:** UptimeRobot's backup and mirror monitors read `/api/ops-summary?only=...`. That is 503 for the first heartbeat after a boot (the game still starting) and 200 from the next one.
- **Crash-safe sync (code):** `toc-state-sync`'s `harden_clone` sets `core.fsync=all` and `core.fsyncMethod=fsync` on its clone, after every clone and reclone and at each run, and reads them back. A failure goes to the journal and to the receipt's `partial`, which the operations summary reports. `all` because, per git-config(1) for git 2.43, `committed` is only `objects`; `reference` (the branch a push moves) and `index` are separate components. The power cut had left the clone's objects broken; it recloned itself at the next boot (the `state-repo.broken-auto-*` copy).
- **Journal (code):** `deploy/windows-vm/journald-toc.conf` is installed by `toc-install-units` as `/etc/systemd/journald.conf.d/toc.conf` (kept on disk, written every 10 s; journald restarted when it changes). The power cut had lost the journal's last minute.
- **Account and backups (owner, in the OCI console -- not code in this repository):** Pay As You Go, so no more end-of-trial or idle stops. A budget named `monthly-1-dollar-cap` emails the owner when actual spend reaches $1 in a month. Despite its name it is not a cap: Oracle Budgets are alerts only and stop nothing. The boot volume has a `toc-weekly` backup policy (incremental, Sundays 10:00 UTC, 20 days kept) plus a manual full backup `toc-boot-2026-11-29`, at most 4 of the 5 free. The reserved public IP `toc-server-ip` stays attached across stops.
- **Auto-start:** considered and dropped (owner): it needed a separate Oracle user with an email of its own. UptimeRobot notices a stopped instance, and it is started by hand.
- **Build lesson:** CI's gcc refuses things a Mac's clang allows (`-Werror=format-truncation`, `-Werror=arith-conversion`). For C changes, a strict build in a scratch directory on the host (gcc 13, flags from `scripts/validate.sh` with `TOC_STRICT_CONVERSION=1`) catches them before CI. Copy only sources, never `*.o`.

## The GitHub Wiki (Nov 29, 2026)
- github.com/jeremydbean/toc2026/wiki is a separate repository (`toc2026.wiki.git`). It was last rewritten in April 2026, so most of its pages are older than `wiki/` here. `In-Game-Building` and `area-building-guide` there mirror `wiki/building-guide.md` and `wiki/area-building-guide.md`. Each starts with a note naming the repository copy as current, and links to other repository pages point at github.com/.../blob/main/wiki/. When either guide changes here, re-copy it: clone the wiki repo, regenerate the two pages, and push to `master`.

## Deploys do not wait for staff (Nov 29, 2026)
- The game's MSSP reply sends MORTALS (players who are not staff, `telnet_count_mortals`, through a switch) as well as PLAYERS (every playing descriptor, unchanged for listings). `toc-auto-deploy` asks `toc-game-probe --mortals`, so the owner or other staff online no longer hold an automatic deploy; toc-deploy's own announce and save still reach them. A game too old to send MORTALS is answered with PLAYERS, never taken for empty. `tests/test_probe_mortals.py`.

## Review fixes (Nov 29, 2026, evening)
- **A tilde in a note could stop the boot.** A mortal's `note + a~b`, or a `~` in a subject, REPORTS REPLY or a queued reply, saved a notes.txt field that read as ended early, and `load_notes` exited. Now:
  - `save_notes` writes every field through `note_put_field` (a `~` becomes `-`), and every input path smashes tildes.
  - `load_notes` reads the board a line at a time. A malformed board keeps every note: a text's tail cut short by an early `~` is put back, and a missing field is left empty. The file as it was is kept as `notes.txt.malformed-<seconds>`, and a clean board is written.
  - `tests/test_note_tilde.py` covers these across real restarts of a disposable world.
- **Archives:** `toc-ops-summary`'s `verify_archive` reads the whole gzip stream, so its CRC and length are checked as `gzip -t` does, then every member to its end. The cached verdict is keyed by name, size, mtime and SHA-256, and expires after `TOC_ARCHIVE_REVERIFY_MIN` (360).
- **Mirror:** healthy only when its receipt's commit equals the full `remote_commit` of `last-success`. There is a `TOC_MIRROR_GRACE_SEC` (180) window after a public push, while the mirror catches up.
- **`tools/reports.py --now`:** each remote command is a single `shlex.join` string, because ssh hands its words to the remote shell unquoted. The queue path is an argument, and the reply goes on stdin.
- **`toc-game-recovery`:** healthy means `toc-game-probe` got an MSSP answer, not just an open port.
  - A running game that misses is probed again after `TOC_PROBE_RETRY_SEC` (5), then counted in `probe-misses`.
  - It is restarted only after `TOC_PROBE_MISSES` (2) runs in a row, with `systemctl restart`, since `start` does nothing to an active unit.
- **Deploy logs:** `toc-deploy` and `toc-restore` write their build and world-check logs to fresh `mktemp` files, kept only when a step fails. A fixed `/tmp/toc-deploy-*.log` left by a test run as `ubuntu` on the live host blocked the root deploy on 2026-11-29: `fs.protected_regular=2` stops root writing another user's file in a sticky directory. **When running tests on the live host, use a scratch directory and set `TMPDIR` inside it.**
- **Lines that ran together (owner, 2026-11-29):**
  - A mobile's long description that lacks its own line end (19 in the area files, prison.are's gangster among them) is now ended when shown (`show_char_to_char_0`).
  - A command answered after a later prompt went out starts on a line of its own. The descriptor counts `prompts_sent`, `prompts_at_input` is copied when input arrives, and `answer_newline` lets `write_to_buffer` add the leading `\n\r`, as it does for unprompted output.
  - `tests/test_layout_lines.py`.
- **Staff-only WIZINFO:** `wizinfo()` also writes `log/webadmin-events.tsv`, which the state sync publishes, so the black market dealer's arrival room had been reaching the public repository.
  - `wizinfo_unpublished()` reaches staff online only. Use it for anything that says where something is right now: the dealer's arrival, and his new room when he jumps (also new), the treasure goblin's arrival, and the room where the turkey or dragon waits.
  - Past events ("slain in", "bought in") stay published.
  - The dealer moves every 45-75 s; `BLACKMARKET` shows where he is now.

## Review fixes (Nov 30, 2026)
- **`save_notes` returns bool.** It is true only when notes.txt on disk now matches memory. Check it before telling anyone a note went out:
  - NOTE SEND puts the note back as the player's draft.
  - NOTE REMOVE puts the note back.
  - `bug_reply_now` (REPORTS REPLY and queued `reply|...`) takes the note off with `note_unpost` and returns false, so no one is told.
  - `bug_replies_post` at boot takes back that pass's notes, and the next boot tries them again.
  - `load_notes` repair puts the original file back if the clean board cannot be written.
  - To test a failed write, make a directory at `area/notes.txt.tmp` in a disposable world (`tests/test_note_board_repair.py`).
- **Notes loader:** the file is read into lines first. Inside a text, a whole header (`notes_header_at`: Sender, Date, optional Stamp, To and Subject lines each ending in `~`, then a bare Text line) ends a text whose `~` was lost. Body lines can never end in `~`, since every writer turns it into `-`, so the check is unambiguous.
- **RESURRECTION** is in `cleric basics`, so `apply_class_and_guild_skills` gives every class cleric 1% at each login. The trainer test practises it at David (`goto david`, then `transfer`) with no `Sk` line injected.
- **Activity:** `pcdata->afk_activity` counts each new command line and each step a player's own command takes.
  - The game loop sets `afk_typed_mover` around the player's own `interpret`, and WALKTO sets it around each step.
  - `move_char` calls `afk_note_moved` only for that character and never for a shove, so followers and FORCEd characters do not count.
  - The turkey's unseen-visit check compares `afk_activity`.
- **ADVENTURE:** `adventure_group` always calls `lfg_counts` when the player is not grouped, so a helper at any level shows up.
- **toc-state-sync:**
  - `remote_holds` checks our commit against the commit `ls-remote` showed, not the fetched tip, and sets `VERIFIED_COMMIT`. `last-success` records it, and `mirror_push` pushes it (fast-forward only).
  - `REMOTE_COMMIT` keeps its old meaning in `last-attempt`, including on failure.
  - The tests stub `git` in `$PATH` to move the public branch during `ls-remote`, and to kill the run at the mirror push. In the kill stub use `kill -9 -PGID`: dash rejects `--`.
- **Copying to the host for tests:** set `COPYFILE_DISABLE=1` for macOS `tar`, or delete `._*` afterwards. AppleDouble files fail `test_ops_units`' unit check.

## Idle timeout and WIMPY AFK (Nov 30, 2026)
- **Idle timeout:** `idle_purge_ticks` is `LINKDEAD_PURGE_TICKS` (30) + `IDLE_TICKS_PER_STEP` (2) × level/`IDLE_LEVELS_PER_TICK` (5). It is doubled at `REMORTS_FOR_LONG_IDLE`, and immortals are exempt. `tests/test_shadowmeld.py` pins the table.
- **WIMPY AFK:**
  - `pcdata->afk_escape` is 0, `AFK_ESCAPE_FLEE` or `AFK_ESCAPE_RECALL`, saved as `WimpAfk`.
  - `afk_escape_attack(victim, attacker)` in `act_comm.c` is called at the top of `multi_hit` (before the swings, because a parried blow never reaches `damage()`). It is also called in `damage()` in place of the ordinary wimpy check, for spells.
  - It calls `set_fighting` first if the victim is not fighting yet and the attacker is in the room, for RECALL as for FLEE (review, Dec 2: the first blow's recall cost 0 XP; now 25, 50 linkdead, as a typed recall out of a fight). Struck from another room while in no fight, FLEE does nothing and RECALL is an ordinary recall. Then it runs the normal `do_flee` or `do_recall`. AFK stays on.
  - The "you fled / you recalled (WIMPY AFK)" line comes only after the command, and only when `in_room` changed and the death count did not (a trap on the way out says nothing). Otherwise "WIMPY AFK could not get you away." -- after the command's own refusal (PANIC, "The Gods have forsaken you.").
  - Not tried at all (returns false) under a bladestorm, FREEZE, petrify or `in_object` -- what stops every typed command stops this too. Every other refusal (no-recall, curse, jail, stasis, battleticks, hamstring) is the command's own.
  - `tests/test_afk_escape.py` (first-blow cost, no-recall room, a room with no exits).

## Staff restrictions, old shout bans and the rank rule (Dec 1, 2026)
- **Each restriction is its own bit, and MUTE is one of them.** NOCHANNELS, NOTELL, NOSHOUT (`COMM_SHOUTBAN`), NOEMOTE and MUTE (`COMM_MUTE`) are set and cleared only by their own command. MUTE used to set the other four and UNMUTE cleared them, so NOSHOUT, MUTE, UNMUTE lifted the shout ban. Every check those bits guard asks `COMM_BARRED(ch, bit)` (merc.h: the bit or MUTE): say, shout, yell, tell, reply, gtell, every channel (`channel_may_speak`, gossip, question, music), emote and socials. A new speech path asks `COMM_BARRED` for the bit that fits. `tests/test_review_regressions.py` sweeps act_comm.c and interp.c for a check that does not.
- **An old mute keeps its four bits through UNMUTE.** A file muted before 2026-12-01 carries NOCHANNELS, NOTELL, the shout ban and NOEMOTE beside `COMM_MUTE`, and nothing says which staff set on their own. UNMUTE leaves them, as it leaves one set separately, and tells staff which are still set ("Still set on X, each lifted by its own command: ..."). Erring that way keeps a restriction staff meant; the other way silently lifts one.
- **Old shout bans: evidence, not a blanket conversion.** `COMM_NOSHOUT` was both the ban and SHOUT-alone's shouts-off until b66e84967; it is only the second now. Nothing on file records who set it: NOSHOUT writes no ledger, warning or penalty line (the recovery ledger is snapshots; WARN's `WarnLog` and jail's `JailInfo` do not mention shouts), and the command log is bounded and on the host. The bits only staff set are the evidence: `COMM_MUTE` (MUTE set NOSHOUT with it), `COMM_NOTELL`, `COMM_NOEMOTE`, and `COMM_NOCHANNELS` unless a sentence may have set it (`JAIL_ADDED_NOCHANNELS` or `JAIL_LEGACY`). The login fix `20261201-shout-ban` (fixes.c, staff too) moves NOSHOUT to `COMM_SHOUTBAN` when any is set, clears the shouts-off the player never chose, tells them, and logs "Shout ban: X's saved NOSHOUT stood with ...". A plain NOSHOUT alone is indistinguishable from the preference, so it is kept and logged and WIZINFOed once ("Shout ban check: X has shouts off ...") for staff to re-issue NOSHOUT. The fix id is the one-time marker; it runs at login, before the player can type SHOUT, which is the only way the old bit could be lifted.
- **`victim_outranks` is `rank_protects`.** act_wiz.c's helper for DISCONNECT, TRANSFER (and ALL), DRAG, DUEL, GATHER, STRING CHAR, EMPOWER, TITANIC, ITRANS and DUMP compared trust with `>`, so equal-rank staff below implementor could act on each other. It now resolves a switched victim to the original, exempts mobiles nobody is in and the caller's own body, and returns `rank_protects( ch, who )`: equal ranks protected below implementor, implementors exempt among peers, the founder protected from everyone else.
- **A hostile spell changes nothing before its checks.** SLOW took `OFF_FAST` before `is_safe_spell`; it is after now, with the self/groupmate haste branch still first.
- **A pet that travels leaves its fight.** EARTH TRAVEL, GATE and ASTRAL WALK call `stop_fighting( ch->pet, true )` before `char_from_room`, as RECALL does; the pet arrived still fighting someone left behind and `set_fighting` refused it any new fight until the next combat round tidied up.

## New Abilities: Round Effects, Silence, Cooldowns, The Launch Grant (Dec 1, 2026)
Phase 1 of the owner's new abilities: fifteen skills and spells (HELP NEW ABILITIES lists them with class, level and trainer). The machinery is meant for phases 2 and 3.
- **Where:** `src/abilities_round.c` holds the abilities, round effects, silence, cooldowns, the ward hooks and the AFFECTS/COOLDOWNS text. The launch grant is in `src/abilities.c` beside the GAIN rules it reuses. Pure formulas (`blow_bulwark_cut`, `blow_ward_permille`, `blow_absorb_room`, `headsman_percent`, `circle_multiplier`) are in `combat_rules.c`.
- **Tables:** `skill_table` entries follow luck (slots 603-607; MAX_SKILL 250). Each new spell is its own one-spell group (`mending`, `warding`, `angelic watch`, `spellguard`, `corpse craft`; MAX_GROUP 64). Skills are sold and practised by the class guildmasters in Dresden (mobs 51 and 52), so any guild can learn them; monks use the Silent (4802). Spells: 53 (cleric), 54 (mage), 4701 (necro). MAX_GAIN is 12, because the Silent's list was full. Rating 0 where a class has no level.
- **Round effects:** `AFFECT_DATA.rounds` > 0 makes an affect last combat rounds. Set it **only** with `affect_to_char_rounds(ch, &af, n)`. `affect_to_char` never copies `rounds`, so the stack `AFFECT_DATA` every spell fills field by field cannot carry garbage into it.
  - `violence_update` calls `round_effects_update(ch)` once a round for every fighting character. It counts down and removes at 0, printing `msg_off` unless it starts with `!`. Renewal heals there.
  - Out of a fight nothing counts rounds: `char_update` skips a round affect only while its bearer fights (`round_affect_holds`), so its tick `duration` applies. Duration 0 means it ends at the next tick. Renewal uses duration 2 and also heals at each tick out of a fight (`round_effects_tick`).
  - Round affects are never saved (save.c skips them for players and pets).
  - AFFECTS prints them as "Throat Jab: silenced, 2 more rounds." (`ability_round_line`). GMCP `Char.Affects` adds `"rounds"`.
- **Silence:** `is_silenced(ch)` is the affect-only skill `silence` (level 72, like luck). It refuses CAST (do_cast, before mana) and returns false at the top of every `spec_cast_*`, every `spec_breath_*` and `dragon()`. Throat Jab gives it for 2-3 rounds. `TOC_SILENCE_ROUNDS` (tests only) makes it longer.
- **Hold:** Hamstring sets `AFF2_HOLD` (round affect, DEX -2). `do_flee` refuses anyone `is_held`, so typed FLEE, WIMPY, a mobile's wimpy, WIMPY AFK and despair's answering flight all stop.
- **Wards and the cap:** in `blow_before_armor`, `ability_bulwark_ward` cuts what sanctuary, protection and divine protection let through by 40% (needs a shield still worn). The result is never below `WARD_FLOOR_PCT` (25) of the unwarded blow. The share let through goes back as `ward_permille`. In `damage()`, after the armour roll, Ganon's share and Hyrule's turned blows, `ability_absorb` lets Aegis, then Mana Ward (2 mana a hit point), take at most `blow_absorb_room`. So all four together always let 25% land. Not on Hyrule's exact blows or the Silver Arrow. CONSIDER sees Bulwark (same helper), but not the absorbs.
- **Guardian Angel:** `guardian_angel_save` in `damage()` runs after the hit points come off and before the immortal hold and `update_pos`. A lethal blow leaves a quarter of max HP, once.
- **New strikes go through `one_hit`/`damage()`**, so Ganon's per-round cap and every defence hold. Circle uses `circle_multiplier` (half a backstab, no enhanced damage or mastery). Headsman's Blow uses `headsman_percent` (only under 20% health), and a kill gives back half its lag, never all (owner: nothing without its delay). Every ability pays its `skill_table` beats through `WAIT_STATE` once it is attempted -- a missed roll included; only a refusal that does nothing (no target, cooldown, no corpse) is free. Skills: 24 (two rounds) for the strikes and Provoke, 12 for Bulwark, Tumble, War Cry and Still Mind; spells take do_cast's lag (12). `tests/test_new_abilities_phase1.py` holds every new ability to nonzero beats.
- **Safeguards:** Throat Jab, Hamstring and Despair on players follow the ordinary PK window -- `strike_refused`'s `is_safe`, nothing more (review fix, 2026-12-01: `pvp_level_gap_refuses`, blindness's "more than five levels below", stacked on it so no PK attack could ever use them; it is gone, and blindness/sleep/plague keep their own rule). `hyrule_native` mobiles are immune to both. Nothing holds the treasure goblin (owner): Hamstring asks `treasure_goblin_refuses_hold` (goblin.c, beside `treasure_goblin_refuses_daze`) before any cost, and Provoke skips him -- a new hold or pin asks it too. Provoke moves mobiles only. Every command refuses an NPC (mobs never use these). Behind a bulwark, `bulwark_refuses` (called in `interpret` before spec procs) refuses the offensive skill commands in its list. Add new offensive skill commands there.
- **Cooldowns:** `pcdata->cooldown[MAX_COOLDOWNS]` holds `{sn, ready}` with wall-clock `ready`. They are saved as `Cool <epoch> '<skill>'` (case 'C', read with `fread_skill_name`, so a name with an apostrophe is safe), so a wait runs on while logged out.
  - `cooldown_start`/`cooldown_refuses`/`cooldown_left`. Lengths are in `ability_cooldowns[]`: bulwark 90 s, tumble 60, still mind 120, war cry 600, guardian angel 900.
  - A spell's cooldown is checked in do_cast before mana (`ability_spell_refuses`, which also refuses Renewal or Aegis already on the target and Corpse Burst with no corpse).
  - COOLDOWNS (and CD, level 1, any position) and the end of AFFECTS list them ("Bulwark   ready in 1m 40s"). GMCP `Char.Affects` has `"cooldowns":[{"name","seconds"}]`, and Mudlet 1.5.19 counts them down in the Buffs pane.
- **The launch grant:** `new_ability_table[]` in abilities.c is one row per ability with the release it came in, and `NEW_ABILITIES_VERSION` (merc.h) is the current release. The player file keeps `AbilVer` (case 'A', always written).
  - At login (`abilities_launch_login`, after the login fixes) a character with `AbilVer` below the release gets each row of a newer release that its class and guild could GAIN (`ability_sources_build`, GAIN's own rule) and whose class level it has reached. Each is set to 20% (`LAUNCH_GRANT_PERCENT`), with its one-spell group marked known. Then it is shown the notice and saved.
  - New characters and staff are only marked. The mark is never reset, so a remort does not grant again.
  - **Phase 2/3:** append rows with version 2 (3), raise `NEW_ABILITIES_VERSION`. A version-1 character then gets only the new rows. Update HELP NEW ABILITIES, `tests/test_new_abilities_phase1.py` (or a phase module) and changes.dat.
- **Tests:** `tests/test_new_abilities_phase1.py`. The fixture world has a level-2 `spec_cast_mage` mobile, 32702 (a hedge mage), for watching a silenced caster.

## Immortal Kit, Travel To Areas, Shorter CHANGES, DUEL (Dec 1, 2026)
- **Immortal full kit:** `has_full_kit(ch)` (handler.c) is a player whose own `ch->level` is `LEVEL_FULL_KIT` (66, SET's level) or more -- never trust. `grant_full_kit` sets every named `skill_table` entry to 100 at login (comm.c, after the launch grant) and in `advance_level`. Every gate asks it: `skill_level_reached(ch, sn)` replaces the hand-written `ch->level < skill_table[sn].skill_level[ch->class]` in `get_skill`, `spell_known`, do_cast and the fight.c skill commands; stone skin's monk/necro refusal and `heros_grip_holds` let the kit through. do_cast figures the mana of a spell above the caster's level as at their own level (the old sum divides by zero at level + 2). A new class, guild or race gate on using a skill must ask `has_full_kit` too. Displays (SKILLS, SPELLS, PRACTICE) are unchanged. A demotion below 66 undoes it (see "Kit, DUEL And The PK Window" below). `tests/test_immortal_kit.py`.
- **Areas by name:** `walkto_area_entrance(argument, name, size)` (walkto.c) is WALKTO's 'area' rows, matched without the builder's parenthesis (so "Lok" is no area), then an ANEW-built area. GOTO asks it after `find_location` finds nothing. GATE, PORTAL and EARTH TRAVEL go through `travel_destination` (magic.c): `travel_target` first; then, if a player the caster can see answers to the name, nothing (a player's name always wins); then the entrance, through `travel_room_refuses` -- the room half of `travel_target`'s checks, shared, so a new room rule there covers both. Staff PORTAL (IS_IMMORTAL) takes an area without checks, as it takes a character. `tests/test_area_travel.py`.
- **CHANGES:** at most `CHANGES_NEWEST` (10) entries still within the old rule (two weeks, seen fewer than three times), each in full the first time (`changes_full`) and as a headline after (`changes_line`: number, date, `change_headline` = the first sentence in one line); then "N older changes". CHANGES ALL is one numbered line an entry (about 30K, so paged); CHANGES <n> reads one and counts as a showing. Numbers count only the entries this character may see. Ids may be 47 characters (`%47s`; `tests/test_changes.py` holds every id to it). Keep a player entry's first sentence short: it is the headline.
- **DUEL:** `pcdata->duel_with` (the other's name, not a pointer; never saved). It no longer touches `pk_state` at all (see "Kit, DUEL And The PK Window" below). `duel_check` at the end of `stop_fighting` ends it once neither is fighting the other; `duel_end` from `extract_char` (quit, death's extraction) and close_socket's link loss ("The duel is over."). QUIT is refused mid-fight, so the test covers link loss. `tests/test_duel_pk.py`.
- **Tests touched by this batch:** the travel source tests (`test_no_recall_travel`, `test_class_skill_coverage`, `test_psionics_system`, `test_travel_targets`) read `travel_target` with `travel_from_refuses`/`travel_room_refuses`; `test_heros_grip` and `test_log_frictions_oct25` use level 65 where a check must not have the kit; `test_trusted_mortal` looks for "(staff) " in CHANGES ALL. `tests/test_psionics.py`'s brace scanner pairs apostrophes even in comments: an odd number of `'` added to act_wiz.c after `do_grantpsi` breaks it.

## Phase 1 Review Fixes (Dec 1, 2026)
Fixes to the new abilities after the phase 1 review. `tests/test_phase1_review_fixes.py` has a source check for each and live checks where a world shows it.
- **Round bits are never saved:** a round affect was skipped by the save, but its bitvector stayed in `AfBy`/`AfBy2`, so a save mid-hamstring (autosave, the death snapshot in raw_kill, a quit after a fight, a pet) left `AFF2_HOLD` for good. `affect_bits_for_save(ch, &p, &s)` (handler.c) is what fwrite_char and fwrite_pet write: the bits less any that only a `rounds > 0` affect gives (race, the mobile's index, worn gear and saved affects keep theirs). fwrite_pet also takes a round affect's stat modifier out of `AMod` (pets have no reset_char). At load `hold_repair_at_load` (players and the pet) clears a hold with no hamstring and logs it. `is_held` needs the hamstring affect too. A new round affect with a bitvector needs nothing more.
- **Guardian Angel, Renewal, Aegis:** `ability_target_refused` (CAST before the mana, and the spells themselves for wands and scrolls) refuses `hyrule_native` targets for all three, and for the angel any mobile that is not a pet or charmed follower in the caster's group. `guardian_angel_save` asks `angel_may_watch`: never a mobile other than a player's pet or charmie, never Hyrule's. (On Ganon the angel undid the Silver Arrow.)
- **Headsman's Blow** gives lag back only for a kill (`blow_killed`: extracted, `POS_DEAD`, or a player's `session_deaths` moved), not a foe that fled.
- **Mana Ward** collapses whenever mana is under 2 (`mana_ward_dry`, at every blow), not only when a blow drains it.
- **Provoke** asks `is_safe` (which says why) for another player's pet or charmie outside the group, and `check_killer` for every mobile it turns.
- **Corpse Burst** hits mobiles fighting the caster or the group only, as Sweeping Strike; what the corpse held goes through `progress_loot_from` (act_obj.c, shared with GET from a corpse) and its potions/scrolls lose the corpse timer.
- **spec_dominion_ward** returns at once while silenced.
- **Monks and necromancers:** the guild clerk refuses JOIN for both classes. `own_guild_login` (abilities.c, comm.c before the launch grant) moves a monk or necro of level 6+ (not staff) in another guild to their own, with a "Guild:" log line; what the other guild gave stays.
- **Cooldowns:** `cooldown_ready_clamped(sn, ready)` holds a ready time to now + the ability's length and drops one with no cooldown; the `Cool` reader, `cooldown_set_ready`, `cooldown_left` and COOLDOWNS go through it, so no int cast can wrap.
- **AbilVer:** a new character's mark is saved at once (it was written only at the next save).
- **GMCP/Mudlet 1.5.20:** each cooldown in `Char.Affects` has `"ready"` (epoch) as well as `"seconds"`; only names and ready times are hashed, so the payload is not re-sent every prompt while a cooldown runs. The package pins a deadline per ready time (`tocMudlet.pinCooldowns`, from the seconds when the payload is fresh) and `refresh()` keeps it. Rebuild with `scripts/build_mudlet_package.py`.
- **Help:** GUARDIAN ANGEL says ordinary blows only (no death trap, Farslayer, death ray, fatality) and whom it takes; HAMSTRING says RECALL still works; RENEWAL/AEGIS refuse Hyrule's; CORPSE BURST and PROVOKE say whom they reach.

## The Bestiary (Dec 1, 2026)
Owner: an achievement per area for slaying every kind of creature in it, holiday bestiaries, a BESTIARY command, and back-credit from the play log.
- **The lists:** `area/bestiary.dat`, generated by `tools/build_bestiary.py` (`--check` fails when stale; `tests/test_bestiary.py` too). An area's kinds are the distinct vnums its M and H resets load in rooms reachable from 2401, 4207 or 3700 (build_directions' world, portals and moving rooms; death traps and staff rooms are no way through; locked doors are) that are not safe, the Temple, the altar, a jail or a pet shop's storeroom. Left out by index: shops, `ACT_TRAIN/PRACTICE/GAIN/IS_HEALER/QUESTM/NOKILL/PET`, charmed, ghosts, the specs in `PROTECTED_SPECS`, the constants in `PROTECTED_CONSTANTS` (Oracle, Herbie, Hermie, dummy, goblin, cartographer, dealer, dragon, Hyrule's people) and Hyrule's bubbles and blade traps. seasonal.are and holidays.are are holiday-only. Holidays (ids fixed in the generator, never renumber): the seasonal copies' mobiles whose short description changed (`renamed`) or that exist only in the copy (`only`), plus the visitors (`MOB_VNUM_EVENT_HORSEMAN`, `_FATHER`, `MOB_VNUM_GIANT_TURKEY`). `copies` is the M/H resets of the vnum in the area, capped by the world limit. Regenerate after any change to mobiles, resets, shops, specials or room flags.
- **The game:** `src/bestiary.c`. `bestiary_boot` (db.c, after walkto/changes, before any player) reads the file, then `achievement_catalog_build` makes the rows. Seen and slain are achievement sets `bestiary-seen`, `bestiary-slain` (vnums), `bestiary-holiday` and `bestiary-holiday-seen` (holiday id * 100000 + vnum; a holiday's unique kind is named only once seen in that holiday), saved as `AchSet` ranges and untouched by remort. Seen: `bestiary_arrival` in `char_to_room` (a player arriving, or a creature arriving where players are, `can_see`, awake, playing), `show_char_to_char_0/1`, CONSIDER and `set_fighting`. Slain: `bestiary_record_kill` from `achievement_record_kill`, to the credited player and their group in the room (mortals; staff keep no bestiary). A renamed holiday kind counts for its holiday only while `season_loaded_name()` is that holiday; `only` and visitors always.
- **Achievements:** the table is now `achievement_base_table` (append-only as before) copied into a runtime catalog; bestiary rows follow it, keyed `bestiary-<file stem>`, `bestiary-areas-10/25/50/all`, `bestiary-holiday-<key>`, category Bestiary. `MAX_ACHIEVEMENTS` is 1024. Areas need `BESTIARY_MIN_KINDS` (3). They are checked at a kill and at login (`achievement_check_bestiary`), never by `achievement_check_state`. An `Achv bestiary-*` the catalog lacks (file missing, area gone) is kept in `pcdata->achievement_kept` and written back.
- **Display:** BESTIARY (two columns, one for SCREENREADER; the current holiday on top), BESTIARY <area|holiday>, BESTIARY HOLIDAYS. A remaining kind with one copy is "???" until seen. HELP BESTIARY in commands.are.
- **Back-credit:** `tools/bestiary_backfill.py` reads every host copy of `log/progress.tsv` (live, `progress.tsv.*` rotated or gzipped, and from the state-sync clone every version except one the next version begins with byte for byte -- pure appends; a trim, rotation or rewrite keeps it whatever the sizes -- streamed through one `git cat-file --batch`, the same exact line in two copies counted once) and writes `backups/bestiary-credit.tsv` (never synced: not in STATE_DIRS; excluded from the deploy rsync), first line `# generation N`, atomically. It exits 2 and writes nothing when a source is missing: the state clone (`--state-repo`, default `/srv/toc/state-repo`; `--no-state-repo` to skip) absent, unreadable, with no history of the log or a listed version missing, corrupt or cut short (no generation is written; an existing file is left as it was), no `progress.tsv` in log/, or no rows. Kills: `slain`, `kill`, `reward`; seen: those and `engage`, `consider`, `flee`, `death`, `fled`, `parted`. Ids map through the player files' Serial, or a legacy Id only one file holds. toc-deploy starts it (`start_bestiary_backfill`) only after the game is back and healthy, in a transient `systemd-run` unit at Nice 19 / idle IO with a one-hour cap, `--owner toc:toc`; it starts nothing once the file is at generation `BESTIARY_MIN_GENERATION` (2, = the tool's `MIN_GENERATION`) or above. The state clone is shallow (`--depth 1`, on purpose: 24 GB in full, nearly all other files' blobs), so generation 1 saw only its history: when `git rev-parse --is-shallow-repository` is true the tool makes a temporary bare partial clone of the clone's own remote (`--filter=blob:none`: commits and trees), fetches only the log's listed versions in one `git fetch --stdin origin` of their ids (what git's lazy fetch runs, batched), then unsets the promisor keys so nothing further is fetched lazily (a version still missing is Incomplete), reads it plus the clone's own versions, and removes it. It lives in `--history-dir` (toc-deploy: the unit's `CacheDirectory`, /var/cache/toc-bestiary-backfill); the sync's clone is never fetched into. The deploy runs the unit as `User=toc`, the sync's user, so the clone's remote and key work and root needs no credentials. Under `--history-min-free-mb` (4096) free, a failed or timed-out clone or fetch (`--history-timeout` 1800 s, whole process group killed) or a shallow remote: exit 2, nothing written, and `backups/.bestiary-backfill-failed` is stamped -- no retry for 24 h unless `--force`; a success removes it. A file below generation 2 is gathered again once without `--force`; the game adds only kinds a character lacks, so that rerun never counts twice. `--force` rewrites as the next generation (`--generation N` to set it, never at or below the file's). At login `bestiary_login` (after the launch grant) applies the character's line when the file's generation is above its `BestVer`, adding only kinds it lacks, stores the generation, and says "Your bestiary remembers N slain and M seen." for what was new; with no readable file (or no generation line) nobody is marked; a new character is only marked with the file's generation. `TOC_BESTIARY_CREDIT` overrides the path (tests).
- **Holiday guards:** an `hmob` vnum must be below `BESTIARY_HOLIDAY_SCALE` (100000, merc.h; `HOLIDAY_SCALE` in build_bestiary.py) or it is left out with a bug/stderr line; a holiday with fewer than `BESTIARY_MIN_HOLIDAY_KINDS` (1) kinds gets no achievement row; the AchSet loader keeps only ids of holidays bestiary.dat names in `bestiary-holiday(-seen)` (all ids when no holidays loaded), skipping junk without spending the load budget (`bestiary_holiday_set_next`).
- **Tests:** `tests/test_bestiary.py` (generator, rules on a mutated world, synthetic logs and a synthetic git history, missing sources write nothing, generations, live seen/kill/group/achievement/remort, back-credit once and a generation top-up, the 10-area meta at login, a broken holiday and junk holiday ids, a Hallows End kill); `tests/test_bestiary_backfill_history.py` (a rotation that grew larger, appends, trims, missing/corrupt versions, a shallow clone read through a measured partial clone, fetch failure, the 24 h back-off, on throwaway repos); `tests/test_deploy_failures.py` checks the backfill starts after the game is back.

## The Reviews' Leftovers (2026-12-01)

- **DESPAIR is a command** (`do_despair`, `abilities_round.c`; owner:
  "maybe just typing despair and the mob makes them attempt to flee"). On
  a landed roll the foe named, or the one fought, tries the ordinary
  `do_flee`, which can fail. Refused before any lag: Hyrule's natives, a
  foe in no fight, `strike_refused` (is_safe: the ordinary PK window); a sentinel or training
  dummy "holds its post" after the roll. Lag is `skill_table` beats (24,
  as BASH). FLEE no longer answers with the foe's flight.
  `tests/test_noted_leftovers.py` drives it on the fixture world's
  skittish recruit (32703, the one fixture mobile that is not a sentinel).
- **Fire and frost shield are in cleric elemental** (clerics from 25),
  practised by the High Priest of Breas.
- **A staff command's page is at the command's level**, except HOLYLIGHT
  (58, the Triforce), the players' HERMIE and ORACLE pages, and PLACE
  (shared with RESETS at 68). `test_noted_leftovers` holds it.
- **HELP HERO is HEROLEVELS** for everyone; the channel is `'HERO CHANNEL'`.
  ANGEL is the rank page only. STR/INT/WIS/DEX/CON and STATS reach the STATS
  page, held to `const.c`'s `*_app` tables; ATTRIBUTE is the command.
- **ENERGY DRAIN no longer kills a level 1-2 victim outright**: it takes
  the damage roll, and nothing else.

## Stage 3a: Escapes, Hero Powers, Heroism (Dec 1, 2026)
Fifteen hero abilities (HELP NEW ABILITIES), all in `src/abilities_hero.c`, on the phase 1 machinery above.
- **Teacher:** Freddy the training guru (mob 59, `MOB_VNUM_TRAINING_GURU` in merc.h) has a `guildmaster_table` row (CLASS_ANY, GUILD_ANY; written as `59` so the Python table parsers read it). `hero_trainer_refuses` makes GAIN and PRACTICE <skill> at him refuse below LEVEL_HERO; a bare PRACTICE there is the usual list. MAX_GAIN 16 (his list is 15). They are skills (spell_null) so GAIN sells them singly; the caster ones refuse while silenced. SET SKILL ALL stops at level 51, so tests set the 52+ ones by name.
- **Free-running round effects:** `round_affect_free_running` lists stage 3a's affects (escape grace, tomb, refuge, cowering, last stand, spellsurge, hymn, shadow dance, bladestorm, karma, army, heroism). `round_effects_pulse` (top of `violence_update`) counts them for every character, fighting or not; `round_effects_update` skips them; `round_affect_holds` keeps the tick off them. End hooks there: Spellsurge drains 20% max mana, Last Stand clamps hp, Army skeletons are extracted after the walk. Hymn heals and Karma's per-round cap resets there. Bladestorm's sweep is `hero_round_strikes`, called in violence_update after `round_effects_update`, which then re-reads `ch->fighting`.
- **Escapes:** `escape_refused` (no fight, a `hyrule_native` in it, or for Vanish a `hyrule_foe` in the room) before any cost; `escape_warn` names ACT_AGGRESSIVE mobiles in the fight; `escape_finish` = `stop_fighting(ch, true)` + the `escape grace` affect for the escape's own rounds + 2. `escape_grace_holds` is asked by aggr_update (victim choice), hate_update, hunt.c's attack and check_assist; `is_cowering` (Roar's mobiles, 2 + 2 rounds) by the same and check_assist. The grace also stops a player's AUTOASSIST and damage()'s one-in-eight turn from a charmie onto its master (so Soul Exchange's servant keeps the fight). A new automatic-attack path must ask both.
- **Shelter:** `hero_untouchable` (tomb or refuge) in damage() before anything, is_safe and is_safe_spell; `tomb_refuses` in interpret lets only POS_DEAD commands through. `hero_spell_refuses` (refuge: no TAR_CHAR_OFFENSIVE at others) in do_cast. Vanish is its own stealth affect (`gsn_vanish`, AFF2_STEALTH, 2 ticks); `vanish_break` in damage() (any strike), do_cast at another, VISIBLE, faerie fog, sleep (spell and SLEEP).
- **damage():** `hero_damage_bonus` (Spellsurge +30% on spells, Heroism +10%) after the is_safe block and before parry -- so before Ganon's share, never on Hyrule's exact blows or the Silver Arrow. `hero_blow_landed` after the hit points come off (hymn break 25%, karma share), `karma_reflect` at the very end: through damage() with `gsn_touch_of_karma`, capped below the striker's hp (never a kill), blindness's PvP rule, never the goblin, a static guard against ping-pong.
- **Bladestorm:** `bladestorm_shrugs` in do_bash, do_trip, stunning blow (and its victim lag) and confuse; `bladestorm_holds` refuses do_flee. **Shadow Dance:** do_backstab allows mid-fight and wounded foes, BACKSTAB alone at the current foe, fatality chance 0 mid-fight.
- **Cooldowns** are in phase 1's `ability_cooldowns[]` (escapes, Last Stand, Army, Heroism 600; Spellsurge 1200; Hymn, Shadow Dance, Bladestorm, Karma 300; Seven-Sided 120). Heroism also puts `heroism spent` (10 ticks) on everyone it lifts; spent characters are skipped.
- **Grant:** rows at version 2, `NEW_ABILITIES_VERSION` 2. A character with AbilVer 1 gets the short notice ("New abilities are yours..."), not the banner. MAX_SKILL 270.
- **Tests:** `tests/test_new_abilities_stage3a.py`; fixture mob 32703 (aggressive level-55 cave troll: an immortal-level mobile sees through stealth). `TOC_SHELTER_ROUNDS` (tests only) lengthens a tomb or refuge. Time the grace from the escape's reply, not after a sync (sync waits out the escape's lag while the grace runs), and judge it by the staff's STAT: the hero's screen can show the new fight's prompt before the grace's end line.
- **Review fixes (Dec 1, 2026):** `ReviewFixTests` and `PvpEscapeTests` in the same module.
  - **Escapes against players** (owner): when a player or a player's charmed pet/servant (`players_side`) is in the fight, each escape (and Roar, Last Stand) works `ESCAPE_PVP_PCT` (75) of the time -- `escape_falters` after the ability roll: full cost, cooldown and lag, "Your <x> falters against a determined foe!", fight goes on. `TOC_ESCAPE_PVP_PCT` (tests) sets it. Refused before any cost in a DUEL (`pcdata->duel_with`) or a ROOM_ARENA (`escape_duel_arena_refuses`). A PvP escape keeps battleticks (`pvp_mark`, never cut short); Vanish then gives no stealth while battleticks > 0; the grace only ever stops monsters. Roar peels players (not cowed) on the same roll; Soul Exchange lets players go.
  - Striking or casting harm ends the grace and Vanish (`escape_grace_break` in damage() and do_cast's TAR_CHAR_OFFENSIVE). Shadow Dance needs a fight and lifts BACKSTAB's wounded gate only mid-fight. Bladestorm sweeps only awake and outside ROOM_SAFE; no WIMPY/WIMPY AFK while it lasts (damage(), `afk_escape_attack`). The run-aggro path asks `escape_grace_holds`/`is_cowering`. Army skeletons cost no undead budget.
  - Karma: `karma_exact_blow` makes its damage() exact (no hero bonus, ward, vulnerability, alignment, armour) and clamped to the striker's hit - 1 before the subtraction. Karma's cap and Hymn's dice use the bearer's level; `affect_to_char_rounds` copies `level` (affect_to_char never did).
  - Round bonuses are never saved: `hero_saved_pools` (fwrite_char's HMV/PoolCarry) writes hit/mana without APPLY_HIT/MANA round bonuses and with Spellsurge's drain taken; `hero_effects_settle` in extract_char; reset_char clamps hit/mana to the maximum.
  - SKILLS/SPELLS list levels 0-59 (`SKILL_LIST_LEVELS` = LEVEL_IMMORTAL). Tomb/Refuge help: blows and spells only (not hunger, disasters, death traps).

## Kit, DUEL And The PK Window (Dec 1, 2026)
Three review findings on the batch above. Tests: `tests/test_immortal_kit.py`, `tests/test_duel_pk.py` (both live), and the source checks in `test_new_abilities_phase1`/`test_noted_leftovers`.
- **The kit is reversible.** `grant_full_kit` marks each skill it raises (`pcdata->kit_raised[sn]`, `kit_prior[sn]` = the value before; a skill already at 100 is theirs and unmarked). Saved as `KitSk <prior> '<skill>'` after the `Sk` lines and `KitVer` (case 'K'). `full_kit_revoke` (abilities.c) puts each marked skill back and clears the marks: called by ADVANCE's demotion (right after `level = 1`; passing 66 again on the way up grants afresh with a new snapshot), by remort before it reads shadowmeld, and at login below 66. A remort or guild switch that wipes `learned[]` calls `full_kit_forget`. Nothing can be practised past 100 and GAIN refuses a single skill already held, so the only thing learned while holding the kit that can be told apart is a group GAINed (its `group_known`): its skills come back at 1 (what GAIN gives), not 0. Everything else returns to its prior value.
- **Login:** `full_kit_login` (comm.c, where `grant_full_kit` was) replaces the bare grant. A file with no `KitVer` (before snapshots) goes through `full_kit_legacy` once: `kit_legit_skills` is what the character's class/guild/race could hold without staff (GAIN sources via `ability_sources_build`, rom basics, base/default/guild/race groups, known groups, class weapons, recall, shadowmeld, psionics, a warrior/warrior's hero's grip). At 66+ each kit skill at 100 with no such source is marked the kit's from 0; a sourced one is left as it stands (its prior is unknown; taking it could strip something learned). Below 66, `KIT_REPAIR_MIN` (10) or more unsourced skills at exactly 100 is the kit's mark: they go to 0, a "Kit repair:" log line names them all, WIZINFO notes it, the player is told; fewer are left and logged ("Kit check:"), since SET SKILL gives one too. New characters are only marked.
- **DUEL never touches `pk_state`.** `duel_pair(ch, victim)` (act_wiz.c: each names the other in `duel_with`) returns false from `is_safe` (after the temple/safe-room checks, before the level and PK checks) and `is_safe_spell`, passes KILL's and MURDER's kill-stealing check, and returns early from `check_killer` (no WANTED for a forced duel, as the arena) -- also for a duellist's charmie or pet striking the other duellist, asked of its master before the charm branch. So the two fight each other whatever their PK and levels, and a third PK player gets the ordinary "They are not a pkiller" unless that duellist was PK already. `duel_made_pk` is gone; save.c writes `Pk_State` as it is. A new PK gate must ask `duel_pair` too.
- **New abilities follow the PK window.** `pvp_level_gap_refuses` is deleted; Hamstring, Throat Jab and Despair rely on `strike_refused` (is_safe + kill stealing). Blindness, sleep and plague keep their own castle/level rule in magic.c, untouched.

## The Test Clock (Dec 1, 2026)

- **TESTCLOCK** (`src/testclock.c`, hook at the top of the command lookup in
  `interp_body`) moves game time for the live tests: `ROUND [n]` runs
  `update_round()` (violence_update, which counts round effects), `TICK [n]`
  runs `update_tick()` (weather, char, btick, obj, room affects,
  components), `PULSE [n]` runs `update_handler()` whole. `update_handler`
  calls the same two functions, so a test's round is the game's. `FREEZE` /
  `THAW` (or `TOC_TEST_CLOCK=freeze` at boot) stop the wall clock's rounds,
  ticks and area resets, so only the test moves them; PULSE runs all three.
  (Since Dec 3, 2026 FREEZE holds every game-driven update, aggression and
  mobiles included: see "The Frozen Test Clock Holds Everything".)
  It exists only when the server starts with `TOC_TEST_CLOCK=1|freeze`,
  only for trust 70, is in no command table (no list shows it; "Huh?"
  otherwise), refuses inside `update_handler` or itself, and logs every use
  as `TESTCLOCK: <name>: <args>`. Nothing outside `tests/` and the clock's
  own files may name the variable (`tests/test_test_clock.py`).
- **Harness:** `LiveMud(clock=True|"freeze")`, `advance(staff, rounds=,
  ticks=, pulses=)` (waits for "Test clock: ran ..."), `advance_until(staff,
  client, *wanted, limit=)` (steps of game time, not seconds),
  `client.heard(mark)` (what a connection was sent since a mark, up to a
  barrier). Write a test that waits on rounds or ticks this way, never with
  `drain(n)`/`expect(timeout=)`/`time.sleep`. Converted so far:
  test_new_abilities_phase1, test_phase1_review_fixes, test_afk_escape,
  test_ganon_party_tuning, test_direction_abbrev_and_staff_rolls,
  test_duel_pk's first live test.

  test_ganon_party_tuning, test_direction_abbrev_and_staff_rolls.
- **FREEZE holds the counters too** (Dec 2, 2026): `update_handler` skips
  `--pulse_area`, `--pulse_violence` and `--pulse_point` while frozen
  (`!testclock_frozen() && --pulse_x <= 0`), so the wall clock's pulses do
  not move the next round. Before, they did, and `advance(pulses=228)`
  (three TESTCLOCK commands) held 18 to 21 rounds instead of 19, ending
  SilencedCasterTests' 20-round silence early. PULSE n with n a multiple
  of 12 now always holds n/12 rounds.
- **FREEZE holds wandering too** (Dec 2, 2026): `mobile_update` moves no
  mobile while frozen (`!testclock_frozen()` in its Wander test); spec_funs,
  scavenging and timers still run on the wall clock, and TESTCLOCK PULSE
  wanders as the live game does. A villager walking off (1 in 512 per
  mobile per 4-second pulse) left MindCrowdTests' scream 33 of 34 targets.
  (Superseded Dec 3, 2026: a frozen clock now holds mobile_update whole --
  spec_funs, scavenging and timers too.)
  Also: `until()`/`sync()` already return a command's whole reply up to a
  barrier -- never `sync("time")` (syncing the barrier itself leaves a
  stale barrier answer in flight, and every later sync on that connection
  reads one reply behind: the next scream "never answered").
- **A mark is only as good as the transcript it is taken from.** FREEZE
  holds rounds, ticks, area resets and (since Dec 3) mobile updates, not
  lag: it still runs on the wall clock. A connection that typed nothing
  for a while has unread output in its socket, so `len(c.transcript)` is
  behind; catch it up with `c.heard(len(c.transcript))` before taking a
  mark. SilencedCasterTests failed under load (Dec 2, 2026) because a
  magic missile cast at Zsilwar before the jab's silence was read after
  the mark and counted as a cast inside the silence.
- **Two connections race; read each to a barrier before the other acts**
  (Dec 2, 2026). test_dungeon_scaling's `dress` timed its steps with
  `command(line, 0.5)`: under load staff's PURGE ran before the wearer's
  DROP ALL, a run's loot came back with GET ALL and stayed in the pack
  (CI run 46984784379). It now types each side's lines and reads them to
  one barrier (`batch()` = send lines, then `heard(mark)`), confirms
  stripped/loaded/picked-up counts, and retries 4 times before a clear
  failure. And never build an object keyword from its name by hand:
  `dl_keywords` keeps hyphens ("mahn-tor"), so test_dungeon_loot's
  "sacrifice mahntor" found nothing; `floor_keyword` reads the Name(s)
  from STAT OBJ. A sync reply's first line follows the prompt -- anchor
  `^` regexes past `<...>`.
- **CI re-runs a failed test shard once** (`.github/workflows/rerun-flakes.yml`,
  `scripts/ci/rerun_flakes.py`): on a failed first attempt of a push to main
  or a same-repository PR, still its branch's tip, whose failed jobs are all
  `tests (N)` / `tests-serial` / `sanitize-tests (N)` (plus deploy-gate),
  `gh run rerun --failed`, named in the step summary. Never a failed plan,
  quick, build or build-sanitize. Test artifacts are named `-a<attempt>`,
  downloads pass `run-id`, and `gate.py` counts each shard's newest attempt
  (`latest_attempts`). toc-auto-deploy already reads the latest attempt
  (`run_attempt`, `jobs?filter=latest`), so a green re-run deploys.
  `tests/test_ci_rerun.py` holds all of it.

## CI flake re-run: compare with the newest Validate run (Dec 2, 2026)
- `scripts/ci/rerun_flakes.py` once compared a failed run's commit with main's tip. The host's state sync pushes `[skip ci]` commits to main every few minutes, so every run looked superseded and nothing was re-run. It now compares with the newest Validate run for the branch (`actions/workflows/validate.yml/runs`).
- An empty commit never starts Validate: `paths-ignore` skips a push when every changed path matches, and an empty commit changes none. To re-trigger CI, change a real file.


## Stage 3b: Vesper, Trickery, Pranks (Dec 1, 2026)
The TRICKERY spells and Vesper's pranks, all in `src/abilities_trick.c`, on the phase 1 machinery.
- **Vesper the illusionist** (mob 2410, `MOB_VNUM_VESPER`; dresden.are, reset in the Dark Alley, room 2505; the seasonal copies regenerated with `scripts/build_seasonal_areas.py`): ACT `ABJKV` like Dawn, a `guildmaster_table` row (CLASS_ANY, GUILD_ANY, written `2410,` for the Python parsers) selling `trickery` and practising its four spells, and a `#SHOPS` row (buys nothing, 110/100) whose `G` resets are the prank objects 2404-2412 (`OBJ_VNUM_*` in merc.h). WALKTO VESPER / ILLUSIONIST come from her keywords (`tools/build_directions.py`). Dawn (mob 40) no longer sells trickery or practises ventriloquate. `smokecraft` (thief-only one-spell group) is sold by Tia (mob 52), who practises smoke cloud. MAX_GROUP 72 (the table was full at 64), MAX_SKILL 280, slots 608-610.
- **Refusals before the mana:** `ability_spell_refuses` calls `trick_spell_refuses`, which reads `target_name` (set by do_cast before it): ventriloquate's speaker, lure's direction and mobile, a second disguise, smoke where it may not go or is already. The spells repeat the checks for wands, scrolls and pills (`obj_cast_spell` empties `target_name`).
- **Ventriloquate** moved from magic.c (`gsn_ventriloquate` now). The speaker is `get_char_room` (someone in the room the caster sees), never `staff_body` (staff or a switched immortal), never the caster; a COMM_MUTE caster is refused. The speaker is always told with their own save; staff see "(<Caster>) <Speaker> says"; others save for "Someone makes <Speaker> say".
- **Lure** (TAR_IGNORE, direction in `target_name`): `lure_pick` chooses one mobile in the next room that `lure_may_come` (no sentinel, `is_protected_npc`, pet, charmie, body, rider, fight, lying down; ACT_STAY_AREA stays in its area; not into NO_MOB). `lure_scorned` (hyrule_native, the treasure goblin) never comes and, alone, is named in the refusal. A closed door refuses. Cooldown 15 s. The **lure whistle** is a wand of lure: do_zap asks `lure_whistle_zap` (ZAP <direction>, the same refusals plus Hyrule/jail, the lure cooldown, 12-beat lag, no wands roll).
- **Disguise:** `pcdata->disguise` (1-based index into `disguises[]`, by sex) and `disguise_room`, never saved. `disguise_seen(victim, looker)` is the only reader: show_char_to_char_0 (name and title, and SCAN's list) and show_char_to_char_1 (description, condition line, "is using") use it; everything else (WHO, tells, channels, act's `$n`) shows the name. Staff, the wearer and anyone fighting them see through. `trick_left_room` (char_from_room: every way out) and `trick_fight_started` (set_fighting, both sides) drop it with "<disguise> pulls off their disguise." Cooldown 5 min. AFFECTS shows it (`disguise_show`).
- **Smoke Cloud:** a static table of up to 32 smoky rooms (a pocket room is freed: `extract_room` calls `smoke_room_forget` first -- see "Smoke In A Pocket Room"). Everyone in the room, and anyone who enters (`trick_entered_room` from char_to_room), gets a free-running round affect APPLY_HITROLL -(2 + level/10, 2..8); leaving strips it. `smoke_rooms_pulse` (violence_update, after `round_effects_pulse`, so both count down together) clears the room. do_flee draws `smoke_flee_door` (a random real exit) instead of `number_door` in smoke, so every try finds a way. Refused in Hyrule rooms and the jail. `TOC_SMOKE_ROUNDS` (tests only) lengthens it.
- **Pranks:** `prank_place_refuses` (Hyrule rooms, ROOM_VNUM_JAIL, a prisoner) and `prank_target_refuses` (self, staff, prisoners) before any cost; THROW and HANDSHAKE share the `pranks` cooldown (30 s, affect-only skill). THROW takes only sneezing powder (a free-running `sneezing` round affect, a sneeze a round via `trick_each_round`). HANDSHAKE is plain without a joy buzzer worn on the hands. The whoopee cushion goes off under the next non-staff player who SITs or RESTs from standing in its room (`whoopee_sat`) and is extracted. The rubber chicken uses the new attack_table row 33, "squeak" (MAX_DAMAGE_MESSAGE 33; the guide's table has it). Smoke pellet is a pill of smoke cloud; do_eat lets it past the "too full" check (it is crushed, not eaten).
- **Grant:** rows lure, disguise, smoke cloud at version 3, `NEW_ABILITIES_VERSION` 3. A character who knew `trickery` gets the new spells at load anyway (`gn_add` for each saved group), so the grant only raises them to 20% at their level.
- **Tests:** `tests/test_new_abilities_stage3b.py`; fixture mob 32705 (an alley rat that can wander). Earlier tests' version checks accept 3.
- **Review fixes (same day):** Vesper's `M` reset had been put between Dawn's `M 0 40` and her `G` lines, so Dawn's wands went to Vesper; a reset's `G`/`E` lines belong to the `M` just above them (`ReviewFixTests` checks both lists). Lure now refuses a room no mobile should be dragged into (`lure_room_closed`: NO_MOB, safe, private, solitary, imp/gods-only, newbies-only, jail, Hyrule, Temple, altar, any guild room), never takes a mobile out of its own area, and never brings an ACT_AGGRESSIVE one where a player outside the caster's group stands (`lure_endangers`). Ventriloquate is refused in Hyrule and a jail and never borrows a Hyrule native's or a prisoner's voice; a disguised speaker or caster is named by the disguise (`seen_name`); each line ends `{00`. THROW and HANDSHAKE refuse a target asleep, fighting, AFK or link-dead. Smoke hinders mobiles, the caster, and only players the caster could reach with an area spell (`smoke_may_touch`: `is_safe_spell`, the caster found again by name in the room; with the caster gone, only in an arena); never staff. `webadmin/area_parser.py` knows attack 33. The rat moved to 32705 (stage 3a has 32704).

## Stage 4: Legacy Of Past Lives, New Psionics, Ascendance (Dec 1, 2026)
`src/legacy.c` (LEGACY) and `src/abilities_mind.c` (the three mastery psionics and Ascendance), on the phase 1 and stage 3a machinery.
- **Lives:** `legacy_lives` reads ListRemorts as do_remort writes it ("<class>" for a monk or necro, "<class> <guild>" otherwise), at most `LEGACY_LIVES` (5) and `num_remorts`. `legacy_refresh` (after load and remort) caches each life's class in `pcdata->legacy_class[]`.
- **What a life offers** (`legacy_option`): `ability_class_own(cls, sn)` (abilities.c, cached per class) -- its basics, default and own-guild groups, weapons, and what GAIN sells a pure member of its own guild, never a cross-class group (`cross_class_group`: arcane studies) -- and not `ability_learnable_map(ch)` (what the present class/guild/race is given or can GAIN, level below immortal), not `is_psionic_sn`, not `legacy_gift` (shadowmeld, heroic grip, ascendance, recall), not kept from another life. Build the learnable map once per operation: `ability_gainable` per skill is far too slow.
- **Spells' own class gates ask `legacy_kept(ch, sn)` too** (review, Dec 2: a warrior who kept RESURRECTION from a cleric life was shown it at 100% and refused the cast). `spell_resurrection` (cleric class or guild, staff, or kept) and `spell_stone_skin` (the monk/necro refusal) do; every other refusal stands (the corpse, its owner online, the room, mana). Audited Dec 2: the other hard-coded `ch->class`/`guild` checks in spell_/do_ functions only scale or flavour (cure serious/critical and heal at 2/3 for non-clerics, flamestrike/lightning bolt dice, mana convert's variant, raise dead's words, aggrostab's backstab chance, monk hand-to-hand/parry, weapon mastery); hero's grip (`is_warrior_warrior`) is a `legacy_gift`, never offered. A new spell refusal by class or guild must ask `legacy_kept`. `tests/test_legacy_gates.py`.
- **The gates:** `class_skill_level(ch, sn)` / `class_skill_rating(ch, sn)` replace `skill_table[sn].skill_level[ch->class]` / `rating[ch->class]` in `skill_level_reached` (so `get_skill`, `spell_known`, CAST), check_improve, do_practice, SPELLS/SKILLS and do_cast's mana. A new class gate on a skill should ask them. `legacy_practice_sn` lets any guildmaster teach a kept pick (do_practice skips the class/guild refusals for it).
- **Percent:** `legacy_remort_before` (do_remort, after the affects come off, before the class/count change and the wipe) writes `LegacyLife <n> 1 <release mask>` and `LegacyPct` for the class's own abilities, and returns the picks' percents; `legacy_remort_after` (after the psionics and Ascendance) puts them back, reopens what the new class can learn (`legacy_validate`), announces the new pick. An older life is read once, on demand, from its newest `<Name>.<stamp>.remort` snapshot whose `NumRemorts` is the life's index and `Cla` its class (`legacy_snapshot_read`, plain fgets/strtol parsing); none: source 3, everything 20%. Only true absence is source 3 (finding 10, Dec 2): no snapshot directory (ENOENT) or no snapshot of that life in it. An I/O failure -- opendir/fopen failing for any other reason, a readdir or read error, a snapshot cut short before its `End`, or an unreadable `.remort` newer than every readable match -- logs `Legacy: ... could not be read`, leaves the life at source 0 (never saved), shows the options at the floor with a "could not be read just now" line, and `legacy_keep` reads it again and refuses (the choice stands, CONFIRM retries) while it still fails. Fault point `legacy-read` (TOC_FAULT_FILE); `tests/test_legacy_snapshot_io.py`. Never below 20% (owner, Dec 1): a 0 in a record (never learned, or newer than the record) starts at 20%, like the free grants.
- **The wizard:** an input mode like BUILD's: comm.c hands a typed line to `legacy_wizard_takes` after `build_wizard_active`; it answers its own words (a number, an option's name, INFO, LIST, LEGACY, SKIP, DONE, CONFIRM/YES, CHANGE/NO) and returns false for everything else, which runs as usual -- QUIT closes it first ("unconfirmed ... not kept"); a fight closes it. `legacy_wiz` 1 walks every open pick, 2 is one LEGACY CHOOSE. Session only.
- **Saved:** `Legacy <n> '<skill>'`, `LegacyLife`, `LegacyPct`, `LegacyFlags <reset_used> <noticed>` (case 'L', `legacy_read`). `fread_skill_name` is exported from save.c for it. The login notice (`legacy_login`, after the launch grant) is boxed once (`legacy_noticed`, reset by a remort), a line after; staff and unremorted characters see nothing.
- **Psionics:** `psionic_skill_names` has 20; the mastery three are `psionic_mastery_names`, given in order by `psionic_mastery_due` = remorts - 2 (third: psychic scream, fourth: dominate mind, fifth: psionic storm, as every set gains one a remort), by `psionic_mastery_grant` inside grant_psionics (restore, final, GRANTPSI spec, due), and topped up by `psionic_owed_by_remorts`. The achievement "An Open Mind" still means the seventeen of the four sets (achievements.c has its own list). Salir (row 39) teaches all four new rows; nobody sells them.
- **Scream** (60 mana): mobiles here the caster could harm, not followers; Hyrule's own and the goblin named and spared. A free-running `psychic scream` round affect (2) -- `is_panicked`, which `is_cowering` includes -- and `panic_flee` (do_flee in a fight, else a random open exit a mobile may take); `round_effects_pulse` collects panicked fighters and flees them again after its walk. **Dominate** (80): `dominate_refused` says every refusal first (player, occupied, Hyrule, goblin, follower, is_safe, IMM_CHARM/mountable, above the caster's level, ROOM_LAW, kill stealing, one at a time); the psionic ward (immune always, resistant may) starts a fight; success is add_follower + an AFF_CHARM round affect of 4, ended by `dominate_lapse` after the pulse's walk. **Storm** (100): `is_safe_spell(area)` targets, `damage(..., gsn_psionic_storm, DAM_MENTAL)`, and damage() skips the armour roll for it (`blow_ignores_armour`).
- **Ascendance:** `REMORTS_FOR_ASCENDANCE` 5; `ascendance_grant` at the fifth remort (20%) and the launch grant. 5 free-running rounds; `ascendance_round_strike` (violence_update, after hero_round_strikes) one more `one_hit`; `ascendance_damage_bonus` (25%) inside hero_damage_bonus, so before the armour and Ganon's share; `bladestorm_shrugs` falls through to `ascendance_shrugs` (bash, trip, stunning blow, confuse) and the stunning blow's victim lag asks `ascendance_holds`. Using it strips AFF2_STUNNED affects. Cooldown 1800 s in `ability_cooldowns[]`.
- **Grant:** rows at version 4, `NEW_ABILITIES_VERSION` 4 (3 is stage 3b's). Releases are a mask, `AbilRel` (`pcdata->abilities_released`, bit r for release r): the grant gives every release with rows in `new_ability_table` that the mask lacks, so releases can ship in any order. Stage 3b (rows at 3) went live first, writing AbilVer 3 and no AbilRel: such a file loads as releases 1-3 and is given release 4's rows alone; one at AbilVer 2 is given 3 and 4. A new character is marked 30 (bits 1-4). `abilities_release_load` squares the mask with AbilVer after a load (no AbilRel: releases 1..AbilVer; never a bit above AbilVer; no AbilVer: none), so tests that patch AbilVer down still work. `LegacyLife`'s third field is the record's mask the same way. `new_ability_qualifies`: a psionic held (psionic_login runs first), Ascendance at five remorts, else GAIN's rule; the "later" list names the teacher (`ability_teacher_row`) for those nobody sells. MAX_SKILL 290 (273 rows after 3b and 4; MAX_GROUP stays 72, stage 4 adds no group).
- **Review fixes (Dec 1):** a pick counts only at a past-class level 0..immortal (`legacy_pick_live`; a load with no login skips `legacy_validate`), and SPELLS/SKILLS skip level -1 (petrify in an immortal's kit wrote before the column array). A pick reopened outside a remort keeps its percent only if `ability_held_by_right` (given, or in a known group): else a guild join gave the ability and a new pick. `legacy_remort_before` records the life at its place in ListRemorts (old short lists). ORDER refuses LEGACY; Dominate refuses a charmed caster or one following the mobile (a master circle hung check_killer); PRACTICE prefers the guildmaster's own skill to a kept pick's prefix; in the wizard a command's whole name (SLEEP) runs the command. Beside a shopkeeper the wizard lets a plain LIST through to the shop (LEGACY redisplays the page; the prompt says so). Psychic Scream never moves a `panic_rooted` mobile (sentinel, special, shop, train, practice, healer, GAIN, quest master): it panics in place and the pulse's re-flee skips it (fixture mob 32706, a plain villager, is the one that runs; 32704 is stage 3a's troll, 32705 stage 3b's rat).
- **Tests:** `tests/test_new_abilities_stage4.py`; tests pinning 17 psionics or release 2 now read 20 and `\d+` (test_psionics, test_psionics_system, test_remort_gifts -- a third remort now holds 9 --, phase1, stage3a, stage3b, phase1 review fixes).
- **Ported onto the final stage 3a and 3b (Dec 2):** stage 4 was first built on a draft of 3a. The class gates keep the final 3a/kit rules with `class_skill_level` in them: SKILLS/SPELLS list levels 0-59 (`SKILL_LIST_LEVELS`), `skill_level_reached` (get_skill, spell_known) still opens everything for the full kit at 66, do_cast's mana keeps the kit's level clamp. Scream and Storm reach only whom `is_safe_spell` allows and Dominate asks `is_safe`, the ordinary PK window (there is no level-gap check any more). Ascendance's blow runs in violence_update after Bladestorm's sweep; its affects go through `affect_to_char_rounds`, which carries the level. damage(): Karma's exact blow skips the armour as before; otherwise Psionic Storm skips the armour roll.

## Smoke In A Pocket Room (Dec 2, 2026)
- **The crash:** SMOKE CLOUD cast inside a ROPE TRICK (or HAVEN) pocket kept the pocket's `ROOM_INDEX_DATA *` in `smoke[]` (abilities_trick.c). The pocket ended (`room_aff_update` -> `extract_room` frees it) and, when the cloud's three rounds ran out, `smoke_rooms_pulse` walked the freed room's `people`: SIGSEGV for the whole game (ASan: heap-use-after-free in smoke_rooms_pulse, freed by room_aff_update). Any mortal mage could do it.
- **The fix:** `extract_room` (handler.c) calls `smoke_room_forget( pRoom )` beside `room_index_forget`, before the room is freed. **A table that keeps a room pointer must forget it there**: pocket rooms are the only rooms ever freed. Audit of `abilities_*.c`, `legacy.c`, `testclock.c`: `smoke[]` was the only stored pointer that outlives a call; the target arrays (`targets[]`, `crumble[]`, `panic[]`, `lapse[]`, `cowed[]`) are locals re-checked through `char_data_released` / `in_room != room` within the same call, and `pcdata->disguise_room` is a vnum, dropped when its wearer leaves the room.
- **Tests:** `tests/test_smoke_pocket_room.py` (frozen TESTCLOCK, `TOC_POCKET_TICKS=1`, the normal smoke duration; in `SANITIZE_MODULES`). `test_social_lookup` now expects HAND among the prefix-shadowed socials (HANDSHAKE, stage 3b) and plays HAND (the social) and HANDSHAKE (the command) live.

## Note board: repair without a gap, same-second order (Dec 2, 2026)
- **The repair never leaves the boot without a board.** `load_notes` used to rename notes.txt to `notes.txt.malformed-<seconds>` and then write the clean board; a crash, kill or full disk between the two left no notes.txt and an empty NOTE LIST.
  - Now `notes_copy_aside` copies the original (O_EXCL; `.1`, `.2` if the name is taken), flushes it and its directory, then `save_notes` writes `notes.txt.tmp`, flushes it and renames it over notes.txt (`durable_commit`; UNCERTAIN counts as saved).
  - A failed clean write removes the copy and leaves notes.txt byte for byte.
  - A boot that finds **no notes.txt but an archive** (what an older binary could leave) reads the newest `notes.txt.malformed-*`, keeps it, and writes a clean board from it. So a world that should start with an empty board must not hold archives: `tests/live_mud.py` leaves out `notes.txt.*`.
  - Test fault point: `notes-repair-crash` (TOC_FAULT_FILE) exits 3 after the copy, before the clean board.
- **Notes posted in the same second are each read.** Every note has `seq` (notes.txt line `Seq <n>` after Stamp): its place in the posting order, from `note_next_seq()` at NOTE SEND and `bug_reply_post`.
  - A board without Seq lines is numbered in board order at load (`notes_number`) and is not mended for it (no archive, nothing written: the same board gives the same numbering at every boot until its next save).
  - **The repair never moves a note behind a saved cursor (finding 12, Dec 2; previously live-reproduced).** A Seq read from the board is kept; a missing, bad or repeated one (the later of a pair, in board order) gets a new Seq above the highest; a note after a later-stamped one on the board and in Seq (posted with the clock behind) has its stamp moved up to that one's. Notes only ever move later in (stamp, seq) order. NOTE READ takes the first unread in (stamp, seq) order (`note_next_unread`), never board order: walking the board, a renumbered note ahead of a later note of the same second moved the cursor past it. New notes take `note_next_stamp()` (the clock, never below the board's newest stamp) at NOTE SEND and `bug_reply_post`. Known limit: a reader who had explicitly READ <n> a clock-behind note sees it once more after its stamp moves up. `tests/test_note_seq_repair.py`.
  - A binary older than this reads a Seq line as a stray line. It drops the line and mends the board once, keeping an archive. No note or text is lost.
  - The reader's cursor is `(ch->last_note, ch->last_note_seq)`, saved as `Note` plus `NoteSeq` (written only when it is not `NOTE_SEQ_ALL`). A file with no NoteSeq loads as `NOTE_SEQ_ALL`, meaning everything at its stamp is read, as before.
  - Every unread check goes through `note_unread()` and every advance through `note_mark_read()`: LIST/UNREAD, READ, READ <n>, CATCHUP (up to the board's last note, not the clock) and the login count. A new reader of the board must use them, never compare `date_stamp` alone.
  - `tests/test_note_board_order.py` posts two replies in one pulse (one write of two `reply|` lines to `webadmin.queue`) and checks the order across a restart.

## The Big Update Alert, UPDATE And HELP UPDATE (Dec 2, 2026)

- **Where:** `src/changes.c` (end): `BIG_UPDATE_ID` and `BIG_UPDATE_NAME` (one line, at most 60 characters), `big_update_id()` (`TOC_UPDATE_ID` overrides it -- word characters, `-`, `_`, `.` only; the tests' way to bump it), `update_alert_login`, `do_update`. Called in comm.c's login right after `legacy_login`.
- **Rule:** shown at each login while `pcdata->update_seen` (fixed `char[BIG_UPDATE_ID_SIZE]`, saved `UpdateSeen <id>` only when set, case 'U' in fread_char -- the first 'U' key) differs from the id. Staff included. A new character is marked at creation and saved at once. UPDATE CLEAR / UPDATE OK set it and save; UPDATE alone is `do_help(ch, "update")`.
- **The box** is `tbox_*` (textbox.c): 5 lines, 64 columns; SCREENREADER strips it to three plain lines.
- **Next big update:** change `BIG_UPDATE_ID` to any new word (everyone sees the alert again), `BIG_UPDATE_NAME`, and the HELP UPDATE page (area/commands.are, after ADVENTURE so HELP WHAT still finds 'WHAT NEXT'). Keep the page within one screen (PAGELEN 22; the test checks there is no "Hit Return"), and write HELP refs unquoted (`HELP GEAR FOCUS`): help_audit's HELP_REF never matches a quoted one, so it goes unchecked.
- **HELP DUEL is level 66**, so the page sends players to HELP HAMSTRING and HELP PKILL for the PK changes.
- `tests/test_update_alert.py`.

## Dungeons: wave A (Dec 2, 2026)
Random dungeons, wave A of wiki/dungeon-design.md (its section 12, phase 0 and the core of phase 1). **Shipped switched off**: `DUNGEON ON` (trust 65) opens them; the switch is kept in `area/dungeon_switch.txt` (no file = closed).
- **Where:** `src/dungeon.c` (the game), `src/dungeon_rules.c/.h` (pure arithmetic, no merc.h: the xorshift streams, a floor's layout, the cap and taper, quest point pay, the tuning reader/checker/layering), `src/dungeon.h` (vnums, hooks, wave B's stubs). `tests/test_dungeon_rules.c` (compiled by `tests/test_dungeon_core.py`) checks the arithmetic, 1,000 seeds included.
- **Data:** `area/dungeon.are` (hall 39800 east of the Hall of Heroes entrance 4649, the Sealed Stair 39801; Hollis Vane 39800 and Mirabel Ashgrove 39801, ACT_NOKILL in a safe room; enemy templates 39810-39812; objects key 39800, shrine 39801, chest 39802, light 39803; item stubs 39820-39836 for wave B; gems will take 39900-39969). `area/dungeon/tuning.dat` (the design's block, verbatim; a test holds them equal and the weights rows equal to `CLASS_WEIGHTS`), `themes/crypt.dat`, `names/*.dat`, `gems.dat` (wave B reads the last two).
- **Runtime rooms 40000-59999**, a slot of 160 a run (125 runs), 30 a floor. They go into the room hash only, never `room_index_link`, so random travel never picks one; every one is NO_RECALL and NO_TPORT, and `travel_spell_refuses` refuses magic into or out of a run. No area may use the range (a test checks).
- **Enemies** are the three templates dressed in a world creature's look: `area/bestiary.dat`'s kinds of the theme's races, Hyrule and holidays left out, proper names ("Lazarus, ...") left out. Every one answers to FOE. `CHAR_DATA.dungeon_tag` (run id, floor, role) marks them; `dungeon_death` (top of `raw_kill`) counts them, and the tick recounts a floor (since Dec 2 a PURGEd guardian no longer opens the stair: it stands again -- "Dungeon creatures leave a run only by dying").
- **Stairs:** the guardian's death adds a DOWN exit pointing at its own room; `dungeon_move_refused` (top of `move_char`) makes the floor below the first time a member takes it, at the highest member's level then, and repoints the exit. No UP exit: one way. UP in the boss room after the boss is DUNGEON LEAVE. A floor above is freed at the tick once no player stands on it; its player corpses and dropped things go to the current floor's entry.
- **Collapse** (`dungeon_collapse`): players, pets and player corpses to the hall, the run's creatures and its own objects extracted, `was_in_room` repointed, keys stripped, the rooms freed with `extract_room`. When: boss + `collapse_boss`, nobody inside for `collapse_empty` (a wipe is logged as such), the limit, or staff CLOSE (cooldowns refunded).
- **Saving:** `save.c` writes `dungeon_saved_room()` (any runtime vnum is the hall) and reads through `dungeon_loaded_room()`; `corpses.c` lays a corpse whose dungeon room is gone in the hall. pcdata keeps `Dungeon <run> <cooldown> <qp day> <qp today> <best secs>`.
- **Crash/reboot:** `area/dungeon_runs.txt` journals the open runs; `dungeon_boot_recover` (comm.c, after the corpse registry; never under `--check-area`) logs each as `reason=crash` and remembers its id for 30 days; `dungeon_login` refunds the cooldown of a member of one.
- **Experience** (`dungeon_award_kill`, in `group_gain` before `xp_compute`): a share of the member's own level -- weights 0.2/6/10, the floor's trash share split over however many it had, the level-gap weight normalised -- through `dxp_after_cap` (kill max 1.0, then the taper from 0.8 of the cap: the integral of a linear shrink, so the run never reaches 5). Rested only well below the taper. Heroes are paid `xp.run.hero` a run in XP. Level 50 earns none.
- **Quest points** (`dungeon_pay_qp`: `diary_quest_points` and `watch_log`, never the streak, gamble or quest count): at a floor clear (guardian dead and 75% of trash), below 50 105 a level of that floor's dungeon XP (remort x0.71); at 50+ 50 a floor and 80 the boss through `dqp_hero_capped` (1000 whole, the next 600 at half).
- **Tuning:** tuning.dat (defaults, in git) plus `area/dungeon/tuning.live.dat` (the host's, only differing keys) laid over it at boot and RELOAD, checked whole or refused with the old table kept; a key the defaults lack is dropped. A broken defaults file at boot falls back to `dtune_builtin` (the same numbers). TUNE SET is an experiment (`11+t1`), SAVE writes the overrides, RESET clears them; each is logged and goes to WIZINFO. Runs keep the table they started with; every start/end row carries `tuning=<version>/<hash> overrides=<version>/<hash>`. The overrides file is in toc-state-sync's STATE_FILES, excluded from toc-deploy's rsync, from toc-auto-deploy's deployable paths and from Validate's push trigger, and LiveMud never copies it (nor the switch or journal).
- **Logs:** `log/dungeons.tsv` (start, end, reload, tune, switch rows; players by serial, never by name; test runs and staff left out). The per-run detail file is wave B (`dungeon_log_event` is a stub).
- **Staff:** LIST, STAT (layout hashes), GOTO, CLOSE, SEED, OFF/ON, RUNS, RELOAD, TUNE, CLEAR [all] (slay a floor, no experience), START TEST [level]; HELP 'DUNGEON STAFF'.
- **Wave B fills** `dungeon_roll_loot`, `dungeon_roll_gem`, `dungeon_gear_factor` (0 now: enemies are not gear-scaled yet) and `dungeon_log_event`; Hard mode answers "not open yet".
- **Tests:** `tests/test_dungeon_core.py` (harness, data, deploy, source, and three live worlds: the switch and a reboot inside; a run with experience, quest points, rescaling, death and RETURN, the floor freed, collapse with a corpse and a link-dead member, no PK; hero pay with the daily cap and live tuning). `TOC_DUNGEON_ANY_ADDRESS=1` lets two test clients share 127.0.0.1.
- **Review fixes (Dec 2, `tests/test_dungeon_review.py`):** (1) the smoke cloud table (abilities_trick.c) held room pointers "never freed": a floor freed under a smoke cloud (the tick clearing the floor above, a collapse, an expiring pocket) left the pulse reading freed memory and stalled the game loop. `extract_room` calls `smoke_room_forget` (the pocket-room fix on main serves dungeon floors too); anything else that keeps a `ROOM_INDEX_DATA *` past one call must be told there too. (2) DUNGEON RETURN went in from anywhere (then LEAVE = a recall from NO_RECALL rooms): refused where a recall is (NO_RECALL, Hyrule, stasis, battleticks, jail). (3) LEAVE then JOIN made a fresh member record (a fresh cap and QP count): `dungeon_add_member` takes up the old one. (4) Vault keys left runs in corpses, bags and QUITs: `dungeon_free_floor` strips keys from everything it carries out, and `dungeon_login` strips them unless the character's run is still open. (5) `TOC_DUNGEON_ANY_ADDRESS`: a test fails if any tracked file outside tests/ (and src/dungeon.c, docs) names it, and `dungeon_boot` writes a WARNING bug line when it is set. (6) ANEW, `wiz_free_block` and `wiz_dig_vnum` never hand out 40000-59999; `may_edit_room` refuses a dungeon room (its exits' words are literals). (7) The crypt's looks: `#KINDS` in a theme file keeps only looks whose short description has one of its words, never " of " (a named one), never a seasonal or archived copy; `#RACES` words must be race_table names (const.c) -- ghost, wraith, spider, arachnid, rat and demon are not, and never matched. 59 looks now. (8) The directions data were regenerated (`tools/build_directions.py`): WALKTO and ROUTES know The Dungeons.

## DUEL Charmie Test Flake (Dec 2, 2026)
- `test_duel_pk` `test_only_the_duellists_and_each_ending` failed now and then (CI and locally). Not a game bug: DUEL sets fighting both ways and a charmie joins through check_assist on the next round. The test took a transcript mark on a client nobody had read for several steps, so lines already sent counted as new: a failed CHARM PERSON's hedge mage striking Zduelone ("A hedge mage's magic missile scratches Zduelone") ended the wait at once, and the assertion lost unless the real round landed inside one 1 s drain.
- Now: `marks()` reads each client up to a barrier (`heard`) before marking; the test runs on a frozen clock (`LiveMud(clock="freeze")`) and waits for the charmie's blow with `advance_until(..., limit=3)`; the charm loop has 24 tries (each is 50%). **A mark on a client must come after reading what it was already sent.**

## Dungeons: wave B loot and gems (Dec 2, 2026)
Part 1 of wave B (wiki/dungeon-design.md, sections 4 and 5 and "Aimed at the receiver's class"; phase 1's loot and jeweler rows). Still behind wave A's switch: drops only happen in runs.
- **Where:** `src/dungeon_loot.c/.h` (pieces, gems, sockets, drops, binding, the staff LOOT/GEM commands), `src/jeweler.c` (SOCKET, UNSOCKET). Hooks, each one call and a comment: `dungeon.c` (`dungeon_member_drops` for the guardian, the boss and each vault, `dungeon_drop` for an ordinary kill, the staff dispatch; the loot reads `dungeon_tuning_table()`), `act_obj.c` (`dungeon_loot_refused` and `dungeon_loot_taken` in `get_obj`, `dungeon_has_gems` in `do_sell`, `dungeon_holds_personal` in `do_sacrifice` so nobody sacrifices a corpse holding another member's drop), `hyrule.c` (`hyrule_bound_object` asks `dungeon_bound_object`), `magic.c` (`dungeon_enchant_refused` in the three enchants, whose affect loops skip `gsn_socket`), `blackmarket.c` (`black_market_gear_candidate`), `const.c` (the last skill row, `socket`), `merc.h` (two prototypes), `interp.c/.h` (`socket` just below staff's `sockets`, so SOCK stays theirs and SOCKET typed whole reaches the jeweler through `whole_name_first`; `unsocket` last), CMakeLists.
- **Ceilings** (built lazily at the first roll): per class, 13 slots and levels 1-59, the best mobile-carried, sellable, not race-restricted prototype within 5 levels below (then 10), scored like `gear_item_score` with tuning.dat's `weights.*` rows (= `CLASS_WEIGHTS`); gaps interpolated. Never above the Gear Finder's own best (a test compares). Weapons also keep the world's best dice and armour its best AC as caps for the base.
- **A roll:** aim (receiver's class; tradeable tiers `aim.offclass`% another), slot (casters' weapons and thieves' shields half as often; a monk's weapon roll is fist wraps 60 / arms 40), base, sockets (`sockets` row; epics and legendaries at least one), then the decided option (a): each socket reserves the score the best stone of the best grade the level allows would add for that class there, the base roll's range shifted down by it, and sockets dropped while a full set would leave the base under 30%. Affixes by `affixes.dat`'s class column at 60/80/90/95-100% of the level's amount (pairs at 75% of each half's standard range), trimmed lowest class weight first (a thief's damroll before the dagger's dice), then armour filled with AC. So a piece with every socket filled stays within its quality's top share by construction; SOCKET re-checks.
- **The piece:** template 39820-39836 (fist wraps 39822), `create_object(t,-level)`, level set after, name/short/long overridden, affixes as type -1 affects, the legendary power as a bitvector affect, sockets as `socket` affects, and an extra description keyed `<keywords> provenance` holding "Quality: <q>; made for a <class>." and the finder, floor, run, date and serial. `dl_history_write` writes "Made for a <class>." and `dungeon_item_set_quality` (dungeon_compare.c, the one accessor) turns it into the quality line; `dloot_quality` is `dungeon_item_quality` for pieces only, `dloot_aim_class` reads the class. Consumables are templates 39837 (draught) and 39838 (scroll).
- **Sockets:** an empty socket is a `socket` affect of level 0; a filled one level = gem id (type x 10 + grade, types 1-7), the gem's first bonus as location/modifier; further bonuses are level 100 + id; a gem's weapon flag is a level-200 affect (modifier the flag) so UNSOCKET lifts only what a gem added. All duration -1. `dloot_sockets` lists them filled first, so numbering survives load order (fread_obj reverses affects).
- **Personal drops and binding:** `obj->owner` (memory only) names the member until they take it; `dungeon_loot_refused` refuses anyone else. Epics and legendaries get NODROP on pickup ("binds itself to you"), and `dungeon_bound_object` makes them Hyrule-bound: remove curse leaves them, a rotting corpse destroys them, nobody else loots them from a corpse.
- **Gems:** `area/dungeon/gems.dat` is read at the first use; the 70 prototypes (39900-39969, item type treasure, cost one kill's worth a grade) are written by `scripts/build_dungeon_gems.py` (a test runs `--check`). Drops at most two grades below the level's highest, never exalted or Devotan; type 70% the class's table, 30% any; the boss's is the signature stone.
- **Jeweler:** Mirabel (mob 39801) must be in the room. SOCKET <item> lists, SOCKET <gem> <item> [n] sets free (a filled n swaps for the unsocket fee), UNSOCKET <item> [n] costs `jeweler unsocket` (5) kills' worth at the piece's level and returns the gem whole. Refuses a worn piece, a grade above the piece's level, and a stone past the quality's share. Events go to `dungeon_log_event(0, "jeweler", ...)` (run id 0).
- **Staff (trust 65):** DUNGEON LOOT <level> <quality> [slot|fist] [class], LOOT CHECK [n] (the self-check the tests read), LOOT SCORE <item> [class], LOOT CEILINGS <class> <level>, GEM <type> <grade>.
- **Not built (phase 2 or later, per section 12):** COMBINE, GEMS listing, ADD SOCKET, the gem shop, SALVAGE, Hard-mode rates, the clover's rare streak, loot achievements, (COMPARE, tooltips, gear scaling and the run detail log are part 2's, below). `gem.allowance` in tuning.dat is unused (option (a) measures the reserve); runs read the loot rows from the tuning in force, not the table they started with.
- **Tests:** `tests/test_dungeon_loot.py` (hooks, data, LOOT CHECK at 10/30/50 for every class with and without `loot.level_offset`, the Gear Finder scoring saved pieces against `get_best_gear`, personal drops binding), `tests/test_dungeon_gems.py` (gems.dat, every stone someone's best, prototypes current, SOCKET/UNSOCKET fees and returns, save, reboot, ticks, enchant refusal, the overwhelm refusal).

## Dungeons: wave B compare, scaling, logging (Dec 2, 2026)
Part 2 of wave B (wiki/dungeon-design.md sections 6, 2 "Gear scaling" and 9). Loot, gems and the jeweler (`dungeon_loot.c`, `jeweler.c`) are the other part.
- **Quality, one accessor.** `dungeon_item_quality(obj)` (-1 for ordinary items; takes `const OBJ_DATA *`) and `dungeon_item_set_quality` in `dungeon_compare.c` are the only code that knows how a quality is kept: the "Quality: <q>" line of the item's history, its extra description keyed with "provenance" (a piece's is `<keywords> provenance`, written by dungeon_loot.c). COMPARE, LOOK, GET, the logs, the scaling, the jeweler and the loot itself all ask them (a test holds no other source has a "Quality: " literal, and the interim "@quality" extra description is gone). `DUNGEON GEAR QUALITY <item> <n>` (staff) marks any carried piece, for testing: a non-piece gets a history of its own keyed only `provenance`, so LOOK <item> is unchanged; n outside 0-5 takes the mark off.
- **Compare** (`dungeon_compare.c`): `do_compare` measures as always, then hands a dungeon item (either side) to `dungeon_compare_show` (hook in `gear_compare.c` before `gear_send_item`); everything else keeps today's layout. Three modes from `dq_mode`: colour (name in the quality's raw escape -- grey/white/blue/yellow/purple/orange, brown for orange on a client without 256 colours -- gains `{11`, losses `{12`, unchanged rows dimmed), colour off (`[Rare]` tag, "+1 better"/"-20 worse"), SCREENREADER (a sentence a stat). The colour is put on at display time and only when `color_is_enabled`; it is never stored. `gear_compare_figures` / `gear_char_figures` are gear_compare.c's public bridges (the same profile, worn match, evaluation and score). LOOK (`act_move.c`, 6 spots incl. the extra-description hits) shows `dungeon_tooltip`; GET (`get_obj`, `act_obj.c`) shows `dungeon_upgrade_line`. The card's loot lines are `dloot_card` (dungeon_loot.c): each socket, empty or the stone and what it gives there, the legendary power, Personal (found for whom), Bound/Binds; a gem's own card is its name, grade and level, and what it gives in a weapon, fist wraps, armour and jewellery. `dungeon_upgrade_line` also runs when a personal drop lands ("Found for you: <piece>." then the verdict), for a piece the member does not carry yet.
- **Gear scaling:** `dungeon_item_score` is `gear_item_score` (webadmin/server.py) in C, its weights read from tuning.dat's `weights.*` rows (so live tuning moves them; a missing row means no scaling, never a guess). Marks per class x 15 Gear Finder slots x level 1-59, built at first use (and again when the tuning hash changes) from `black_market_gear_candidate` (blackmarket.c: placed by reset, sellable): within 5 levels below, else 10, else the level below's; median = the lower-middle piece, best = the top. Pair slots count twice; monks skip the weapon. `g = clamp((score-median)/(best-median), 0, 1)`; the party mean and `gearscale` floor/cap are dungeon.c's (`dungeon_party_gear`), applied in `dungeon_mob_new` at each floor's making. Rewards never read gear (a test holds it).
- **Logs** (`dungeonlog.c`): `log/dungeons/<yyyymmdd>-<run>.tsv`, rows `epoch_ms<TAB>kind<TAB>key=value...`, characters by serial only (staff kills logged as killer=0). 64 KB buffer a run, one `write()` at 48 KB, at a `floor` or `end` row and every tick; 4 MB cap a run; folder pruned to 1,000 runs / 300 MB at each run start. Test runs under `log/dungeons/test/`. Begun in `dungeon_new_run`, finished in `dungeon_collapse` (and a failed first floor); a crashed run gets its `end reason=crash` in the same file at the next boot. Rows: `run` and `floor-gen` (with ` g= hp_scale= dmg_scale= members=serial:level:class:remorts:dpr:toughness:score:median:best:g,...`), `kill`, `death`, `loot` (`dungeon_log_item`, `name=` last), `xp`, `qp`, `xp-cut`, `floor`, `shrine`, `band-warning`, `end`. `loot` and `gem` rows come from dungeon_loot.c through `dungeon_log_item_with` (the same formatter as `dungeon_log_item`, the roll's own fields -- aim, offclass, slot, sockets, aim_score, ceiling, ratio; a gem's grade, gem, aimed -- before `name=`). The `gear` snapshot (mortals online, every 30 ticks) goes to the public `log/dungeons.tsv` via `dungeon_summary_row`.
- **Host only:** toc-state-sync's log/ rsync has `--exclude '/dungeons/'`; `tools/dungeon_report.py fetch` pulls the files over `ssh toc-oracle`. Reports: summary, flags, drift (dungeon-equipped vs never-ran at the same 5-level band and class; >10% for 7 days flagged), scaling (deaths and floor time by g), run N.
- **Staff:** DUNGEON REPORT <run>, SIMULATE <seed>|RUN <id> [level] (layouts from the seed under the tuning in force, no rooms), GEAR [player] | MARKS <class> <level> | SCORE <vnum> <class> | QUALITY <item> <n>.
- **Hooks in shared files:** gear_compare.c (include + do_compare branch + bridges at the end), act_move.c (tooltip x6), act_obj.c (include + one line in get_obj), blackmarket.c + merc.h (`black_market_gear_candidate`), dungeon.c (stubs removed; `dungeon_summary_row`/`dungeon_tuning_now`/`dungeon_tuning_table`; log begin/finish; run/floor-gen gear fields; kill/loot/xp/qp rows; tick; staff REPORT/SIMULATE/GEAR), CMakeLists.txt, toc-state-sync.
- **Deferred:** the `fight`, `mob`, `room`, `item`, `idle`, `trap`/`vault` row kinds; rarity colour in inventory lists; `dungeon_report.py simulate --runs` (booting a test server) and `--autotune` (phase 4); quality-rate flags beyond trash drops.
- **Tests:** `tests/test_dungeon_compare.py` (three modes, card, GET line, the mark saved), `test_dungeon_scaling.py` (C score equals the Gear Finder's; g 0 naked and at median, 1 at best for every class; a run's guardian HP x1.4 at g=1 and x1.2 capped at 0.5, the same XP), `test_dungeon_log.py` (rows by serial, test/ folder, REPORT, SIMULATE equals STAT's layout, the gear snapshot by the test clock, the sync exclude, the report tool on a synthetic log incl. drift).

## Dungeon Wave A+B CI Fixes (Dec 2, 2026)
- **Strict warnings (gcc):** `dlog_value` (dungeonlog.c) copied with `snprintf("%.*s", ...)`, which gcc reads as unbounded under `-Wformat-truncation=2`; it is a bounded `memcpy` now. gcc 16 at -O2 also flagged playlog.c's engage row (four `%.1f` doubles, up to 312 bytes each): they go through `format_tenths` like the consider row. Reproduce gcc-only warnings on the Mac with a `gcc` symlink to `/opt/homebrew/bin/gcc-16` first on PATH (test_strict_warnings takes the first `gcc`); in zsh, an unquoted `$FLAGS` is one argument, so hand-run checks need bash or literal flags.
- **No atoi:** dungeon_loot.c's gems.dat/affixes.dat rows and staff LOOT arguments, jeweler.c's socket number and dungeonlog.c's REPORT sums read through numparse (`parse_int`/`parse_long`); a data row with a non-number is logged and skipped whole (`dl_ints`).
- **test_dungeon_gems:** the last "would overwhelm" check named no socket; a 2-socket roll is full by then and Mirabel answered "every socket is filled". It names socket 1.
- **test_audit_gameplay divine protection:** a pre-existing ~8%-a-stab flake: staff know fatality, and a fatality kills the beggar without the backstab line. The test sets fatality to 0 first.

## Open work as of Dec 2, 2026 (paused for usage; pick up here)
State: main carries stages 3b and 4 of the new abilities, the six Dec 2 fixes (smoke-in-pocket crash, HAND social test, note-repair interruption, same-second notes, Legacy RESURRECTION gate, WIMPY AFK cost/messages), the login update alert (UPDATE / HELP UPDATE), deterministic duel and silenced-caster tests (test clock FREEZE now holds the pulse counters), and dungeons waves A+B -- SWITCHED OFF. The live game ran 53270b3ee (stage 3a batch) until this push; check `log/deployed-commit` on the host.
- **Turn dungeons on:** once live and checked, staff type `DUNGEON ON` (persisted in area/dungeon_switch.txt).
- **Check on the host after the deploy:** no crashes/restarts; the bestiary backfill unit (`toc-bestiary-backfill`) ran and wrote generation 2 to backups/bestiary-credit.tsv (the 09:09 deploy used the old installed toc-deploy, so it never started).
- **Review findings -- ALL 16 FIXED Dec 2 (see the review-fix sections below; each has a reproduction test that failed before its fix). #9 is a session policy decision the owner may overturn (pets/charmies get their master's protection); #12 was previously live-reproduced. The original list, for reference:**
  1. Another player can SACRIFICE a loose personal dungeon drop (act_obj.c do_sacrifice checks contents only; corpse-consuming spells spill drops: fight.c, magic2.c). Refuse non-owners, keep the recursive container check.
  2. dungeon_compare.c gear-marks cache: `cap[g]` raised before checking realloc's result (possible heap overflow on OOM); a failed initial window allocation marks the cache built (no retry). Fault-injection tests.
  3. dungeon.c member drops skip members without a loaded character even for DLOOT_VAULT (a QUIT member loses the per-member vault roll if the floor is generated before RETURN). Generate from saved identity or defer; settle the guardian/boss offline rule.
  4. Wave B tuning rows (dungeon_loot.c raw strtod) lack finite/range validation; dtune_validate covers only older fields. TUNE SET can store infinity (cast to int later) or a negative jeweler fee.
  5. Soul Exchange redirects at most 32 attackers (abilities_hero.c). 6. Divine Refuge / Vanish grace miss TAR_IGNORE hostiles CALM, FAERIE FOG, SMOKE CLOUD (abilities_hero.c, magic.c); include dungeon no-PK. 7. Touch of Karma's exact reflection is reduced by relic protection and absorbed by Aegis/Mana Ward (fight.c); keep the nonlethal cap, bypass the reductions, don't consume wards.
  8. validate.yml uploads `ci-durations` under the same artifact name on both attempts (a green rerun can still fail deploy-gate): attempt-qualify it.
  9. POLICY HYPOTHESIS (session decision, owner may overturn): Smoke Cloud debuffs an unrelated player's pet/charmie despite is_safe_spell; proposed rule -- pets/charmies get their master's protection.
  10. legacy.c saves a transient backup read failure as LEGACY_SRC_MISSING (permanent 20%); distinguish I/O failure from absence and retry.
  11. Psychic Scream and Psionic Storm stop at 32 targets (abilities_mind.c).
  12. PREVIOUSLY LIVE-REPRODUCED: note Seq repair can hide a later note with the same timestamp (db.c, act_comm.c); repair without invalidating saved NoteSeq cursors (mixed/duplicate Seq, backward clocks).
  13. Vault locks bypassed by PASS DOOR/ghost and DOORBASH (dungeon.c, act_move.c). 14. A vault key can leave a run on a pet/charmie and opens any run's vault (vnum-only check): strip recursively from followers at LEAVE/collapse/login and bind keys to their run.
  15. toc-state-sync omits area/dungeon_switch.txt and area/dungeon_runs.txt (switch and crash journal lost on disaster restore); back them up without deploying them (keep scripts/ci/classify.py, validate.yml, toc-auto-deploy, toc-deploy excludes in agreement -- test_ci_classify).
  16. DUNGEON TUNE RESET changes live tuning before persisting tuning.live.dat; on write failure it keeps the changes and clears the unsaved count.
- **Before every push:** `make clean && CC=gcc-16 TOC_STRICT_CONVERSION=1 bash scripts/validate.sh build` (Linux CI's gcc catches -Wformat-truncation the Mac misses), `bash scripts/validate.sh quick` (stale Mudlet map/seasonal/directions), `test_ci_classify` when deploy/state lists change, and avoid snprintf of d_name (toc_path_join) and atoi (numparse).

## Dungeon loot review fixes (Dec 2, 2026)
Findings 1, 2 and 4 of "Open work as of Dec 2, 2026" above.
- **1, sacrifice of a loose personal drop:** `do_sacrifice` (act_obj.c, also JUNK; autosac goes through it) asks `dungeon_loot_refused` for the object itself before `dungeon_holds_personal` for its contents, so a drop spilled by BUTCHER / RAISE DEAD / animate (`spill_corpse`) is its finder's (or staff's) to sacrifice. There is no SACRIFICE ALL / all.<keyword>; `get_obj_list` takes one object (ordinals included). Test: `test_dungeon_loot.DropTests.test_spilled_personal_drop_is_its_owners_to_sacrifice`.
- **2, gear marks cache allocation:** `dg_build` (dungeon_compare.c) raises `cap[g]` only after `dg_alloc` returned the bigger block; any refused allocation (the window or a piece list) frees everything the build holds, leaves every mark 0 (no scaling) and `dg_built` false, so the next use builds again; built and the tuning hash are set last. Fault injection: `TOC_DUNGEON_ALLOC_FAIL=N` refuses the build's Nth allocation since boot, once (logged as a WARNING when first read, and "refused ... the window" / "growing from <cap> pieces"); tests only -- `tests/test_dungeon_marks_alloc.py` holds that nothing that starts the game names it (like TOC_TEST_CLOCK). Its live test: N=1 (window) and N=17 (a growth past 64 pieces in today's world; the test asserts the log says so) show all-zero rows, then the next ask equals a normal world's marks. Before the fix the sanitizer build reported a heap-buffer-overflow in dg_build at N=17 and N=1 never rebuilt; run it with `TOC_SERVER_BINARY=<asan merc>`.
- **4, wave B tuning validation:** `dtune_validate` (dungeon_rules.c) now ends with `dtune_validate_loot`, so every path that commits a table (TUNE SET, SAVE, RESET, RELOAD, boot -- all through dungeon.c's `dungeon_tune_commit`) refuses the whole table, keeping the old one, when a wave B number is not a finite number (`isfinite`: inf, nan, 1e999 and words are refused), out of range, or out of order. The table `dtune_loot_fields` names each fixed field: loot.trash chance and loot.trash.extra / tier.* gem chances are percents 0-100, quality weights 0-1e6, ceiling pairs 0-110 with least <= most (most >= 1), gem.allowance 0-100, sockets whole 0-`DTUNE_SOCKETS_MAX` (= DLOOT_MAX_SOCKETS - 1; dungeon_loot.c holds them equal at compile time), gems k/h whole and minlevel 1-59 never going down, jeweler fees 0 or more, cost.kills 0-100, aim.offclass / aim.gem 0-100, weights.all armour and weapon_dice (`<n>x_damroll`) 0-100; the per-class rows (weights.<class> 0-100, aim.base.<class>, aim.gem.<class> incl. the boss tail 0-1e6) must be name/number pairs. A missing wave B row or field is refused like an older one. `dl_field` also ignores a non-finite value. Tests: `tests/test_dungeon_rules.c` `test_loot_tuning` (33 bad cases, 7 good; run by test_dungeon_core's harness test) and `tests/test_dungeon_tuning_loot.py` (TUNE SET refusals leave the hash alone; a bad tuning.live.dat -- negative, inf, nan, a word, 1e999, oversized, an upside-down ceiling -- is refused on RELOAD with the old table kept).

## Ability Review Fixes: Crowds, Hostile Room Spells, Karma, Smoked Pets (Dec 2, 2026)
Items 5, 6, 7, 9 and 11 of "Open work as of Dec 2, 2026". Tests: `tests/test_ability_review_dec2.py` (one class per item, frozen test clock).
- **5, Soul Exchange:** every NPC fighting the necromancer turns on the servant (`do_soulexchange` walks the room with a saved next; set_fighting kills and moves nobody). The list of 32 left the 33rd on the caster. Test: 34 cave trolls.
- **11, crowds:** Psychic Scream, Psionic Storm and the round's re-flight of panicked fighters (`round_effects_pulse`) use `CHAR_SET` (merc.h; `char_set_add`/`char_set_free` in abilities_round.c, a doubling array, false and a bug line on OOM) instead of arrays of 32. A stored pointer is asked `char_data_released` before each use: a character extracted mid-walk (a flight into a death trap, a storm's kill) is released, not freed, until the game loop's `recycle_flush`, so asking within the command is safe. Free the set on every return after it is built. Test: 34 hedge mages panic; 34 villagers flee into the lava pit mid-scream; a storm strikes 34 villagers and kills the 17 at 1 hp mid-walk (ASan run clean).
- **7, Touch of Karma:** the reflected blow (`karma_exact` in damage()) skips `apply_hyrule_relic_damage_reduction` and `ability_absorb` too: no ring or shield cut, no Aegis charge or Mana Ward mana spent. The cap below the striker's last hit point stays. Test: a striker with the Red Ring, an aegis, a mana ward, then all three at low hit points.
- **6, hostile room spells:** `hostile_room_spell(sn)` (abilities_hero.c) names CALM, FAERIE FOG and SMOKE CLOUD. Divine Refuge refuses them (`hero_spell_refuses`, called from do_cast's TAR_IGNORE case); casting one ends the caster's escape grace and Vanish (do_cast, and the spell functions themselves for wands, scrolls, pills and pellets); `hostile_room_spell_spares(ch, vch)` (= `hero_untouchable` or `dungeon_pk_refused`) is asked per target by spell_calm and spell_faerie_fog; `smoke_may_touch` refuses anyone sheltered, whoever threw it. A new room spell that hinders whoever it reaches belongs in `hostile_room_spell`. HELP: the escapes' grace lines and SMOKE CLOUD say so.
- **9, POLICY (owner's session decision, Dec 2, 2026; the owner may overturn it):** Smoke Cloud judges a player's pet or charmie (AFF_CHARM or ACT_PET, master a player) by its master: hindered when the caster is the master, in a mobile's smoke, or where `!is_safe_spell(caster, master, true) && !dungeon_pk_refused(caster, pet)`; with the caster gone, only in an arena. Same rule at the cast and on walking in (`trick_entered_room`); there is no per-round re-application. Test: an unrelated no-PK owner's rat spared, the guard and a PK-attackable owner's rat hindered, both at the cast and on walking back in.

## Dungeon findings 3, 13, 14, 15, 16 fixed (Dec 2, 2026)
Items 3 and 13-16 of "Open work as of Dec 2, 2026" above; `tests/test_dungeon_vaults.py` holds all five (synthetic Z characters, frozen clock).
- **3, vault rolls of a member out of the game:** `dungeon_member_drops` marks `DUNGEON_MEMBER.vault_owed[floor]` for an active member with no loaded character; `dungeon_vaults_owed` (called from `dungeon_return` and `dungeon_enter`) rolls them into each vault's chest at the member's level then. A freed floor takes its owed rolls with it; runs never outlive a reboot, so nothing is journalled. **Guardian/boss rule (settled, in wiki/dungeon-design.md section 4):** their drops go to the members inside the run at the kill (any floor, link-dead too); offline or in the hall, none. DUNGEON STAT now lists each vault: `Vault <vnum>, the door <way> of room <vnum>[, locked]`.
- **13, vault doors:** `dungeon_vault_lock(room, exit)` (dungeon.h) is a run's shut, locked vault door. `dungeon_move_refused` (top of move_char: walk, flee, follow, SHOVE) refuses PASS DOOR / ghost form through one from either side; `do_doorbash` refuses it before the lag. Staff pass. PICK already meets EX_PICKPROOF; no knock/unlock spell exists; NPCs cannot UNLOCK at all (do_unlock). Ordinary and Hyrule doors unchanged.
- **14, keys bound to their run:** a floor's key gets `value[0] = run->id`; `has_key` asks `dungeon_key_fits(obj, ch->in_room)` for OBJ_VNUM_DUNGEON_KEY, so another run's key (or a staff-loaded one, value 0) fits nothing. `dungeon_strip_party_keys` strips the character, `ch->pet` (pets and mounts) and every NPC whose master/leader they are, at any container depth: LEAVE, collapse, login. `dungeon_free_floor` strips anybody carried out of the run altogether. Keys are never saved in pfiles (save.c skips ITEM_KEY) but are in corpse files; the binding makes a crashed run's key in a hall corpse useless.
- **15, state sync:** `area/dungeon_switch.txt` and `area/dungeon_runs.txt` are in toc-state-sync's STATE_FILES and in toc-deploy's and toc_sync_area.sh's `runtime_txt` (both copy `area/*.txt` back by name unless listed there), toc-auto-deploy's excludes, validate.yml paths-ignore and classify.py STATE_GLOBS/DEPLOY_EXCLUDES. A new state file must be named in all of these; `test_dungeon_vaults.StateSyncListTests` and `test_ci_classify` hold them together.
- **16, TUNE RESET:** checked (`dungeon_tune_check`), written (`dungeon_overrides_write(table, ...)` changes nothing in memory and removes its temp file on failure), then committed; a failure leaves the table, hashes and the unsaved count as they were. Fault point `dungeon-tune-write` (TOC_FAULT_FILE).
- **Test-writing notes:** ghost form hides a character from staff without holylight (`stat char`, `transfer` fail): type HOLYLIGHT first. The skill is `'door bash'` (the command is DOORBASH). The pet shop's pony cannot carry; use the fixture sparring guard (32700) as a planted pet with `AfBy` charm (1 << 18) so ORDER works. `owhere 39800` finds every vault key.

## CI: lagging run listings (Dec 2, 2026)
- GitHub's filtered run listings lag: `actions/runs?head_sha=...` and `actions/workflows/validate.yml/runs?branch=...` can miss or misorder a run for many minutes (up to an hour seen). Pushes 1ab2b6d24 and 8ffd74e80 DID get push-triggered Validate runs (1ab2b6d24's was later cancelled by a newer push); watchers that used `head_sha=` simply did not see them. Read the unfiltered `actions/runs?event=push` list and match `head_sha` yourself.
- toc-auto-deploy logs "waiting for CI on <sha> (none|cancelled)" until a run on that commit (or a newer pushed one) finishes; a docs-only commit that changes a non-paths-ignore file starts a fresh run. An empty commit starts none (paths-ignore).
- `scripts/ci/rerun_flakes.py` judges "superseded" by run_number from the unfiltered list (`newest_validate`): only a Validate push run on the same branch with a HIGHER run_number supersedes. A stale listing once skipped re-running 53555fb40 as "superseded by 1ab2b6d2". Re-runs are allowed twice (attempts 1 and 2).

## SPELLS Shows What CAST Charges (Dec 2, 2026)
- `spell_mana_cost( ch, sn )` (magic.c, merc.h) is the one sum for a spell's mana: the caster's class level for it (`class_skill_level`, LEGACY picks included; an NPC's `skill_level[class]`), the full kit's clamp to the caster's level, `UMAX(min_mana, 100 / (2 + level - spell_level))` (50 at a gap of 0, min_mana for an unreached spell's negative gap), then Spellsurge's half (`hero_mana_cost`). `do_cast`, `do_spells` and the gear comparison's "N mana is M casts" (for a spell the character has reached) call it; do not figure a spell's cost anywhere else. `mana_cost()` remains only for the gear comparison's guild fallback.
- SPELLS still groups a full-kit immortal's spells by the lowest level any class learns them (`skill_list_slot`) but once took the mana from that level: a level-66 necromancer read 13 for magic missile, 15 for fireball and 9 for cure light, and CAST took 16 for each. `tests/test_spell_mana_cost.py` reads SPELLS and the mana STAT shows before and after each CAST (clock frozen: no regeneration) for that necromancer and a level-30 mage.

## Dungeon Guardian Fights And Refusal Mana In Tests (Dec 2, 2026)
- **A test that fights a dungeon guardian** calls `weaken_guardian(test, staff)` (tests/test_dungeon_core.py; test_dungeon_scaling and test_dungeon_log import it): SET HP 1 then RESTORE (SET HP sets the maximum through `pool_set_base` and RESTORE fills to it, so this order gives 1/1 -- STAT asserts it; RESTORE first would leave full hit points over a maximum of 1), then armour 2000, leaving only the natural miss. It waits with `advance_until_said(..., fail_on=DEATH)`, which fails the moment the fighter is sent "You have been KILLED" / mortally wounded / incapacitated instead of timing out on a stair that never opens. CI run 46911673942: a fresh level-12 file keeps a level-1 character's hit points, the mortal missed, died, and the wait timed out. RunTests also gives its mortal 30000 hit points, hitroll 100, damroll 50 and hand to hand 100 (staff SET; the experience and quest points do not read them).
- **"Refused before the mana" compares exact mana:** do it with the clock frozen. TrickeryTests (test_new_abilities_stage3b) runs `LiveMud(clock=True)` and freezes from the ventriloquate refusals to the goblin's lure refusal; a tick's regeneration in the 15.5 s cooldown wait raised 2975 to 2993 in CI run 46932653134. The other exact-pool checks in stage3a/stage4/phase1 compare maxima or already run frozen.

## Hostile Room Spells From Objects (Dec 2, 2026)
- **Live-reproduced:** a cleric in Divine Refuge ate a smoke pellet (2404); the refuge held and a guard's hit roll fell 15 -> 11. CAST refused the hostile room spells, but EAT/QUAFF/RECITE/ZAP/BRANDISH go through `obj_cast_spell`, which did not ask.
- **Fix:** `hero_item_spell_refuses(ch, obj)` (abilities_hero.c): a player in a Divine Refuge is refused a pill/potion/scroll (slots 1-3) or wand/staff (slot 3) holding a `hostile_room_spell`. do_eat, do_quaff, do_recite, do_zap and do_brandish (and USE, which hands to them) ask it **before** the item, a charge or the lag is spent: **a refused item is kept** (as CAST refuses before the mana). `obj_cast_spell`'s TAR_IGNORE case asks `hero_spell_refuses` too, for any other caller. Mobiles and benign items unchanged; the grace/Vanish break and the dungeon sparing were already in the spell functions. A Frozen Tomb refuses every command in interpret (`tomb_refuses`). Tests: `test_ability_review_dec2.ObjectHostileRoomSpellTests`.

## Legacy: A Missing Snapshot Directory Is Not Missing (Dec 2, 2026)
- **Live-reproduced:** a hidden `PLAYER_VER_DIR/<Name>` directory made `legacy_snapshot_read` answer ABSENT (opendir ENOENT), `LegacyLife <n> 3` was saved and a pick kept at 20% for good.
- **Fix (src/legacy.c):** ENOENT on the per-player directory is `LEGACY_READ_NODIR`: the life stays unknown (source 0, never saved), a pick may still be kept at the floor, and only a directory that exists with no snapshot of that life records MISSING. `legacy_record_recheck` looks again at a MISSING life (it only ever turns up) and, when the record is found, raises that life's kept pick to the remembered percent (never lowers an earned one), with a line to the player and a log line. `legacy_picks_recheck` runs it for every kept pick at login (`legacy_login`) and LEGACY LIST, and saves if one rose; the options page and `legacy_keep` use it too. So saves already written as MISSING at 20% recover the next login after the snapshot is back. Note: a character's own saves recreate `versions/<Name>/` (plain snapshots), so a hidden directory usually reappears empty of `.remort` files at the next login and the life is then recorded MISSING -- still rechecked at each login while a pick waits. Tests: `test_legacy_snapshot_io.MissingDirectoryTests`.

## CHANGES FULL / BRIEF (Dec 2, 2026)
- `pcdata->changes_brief` (saved `ChangesBrief 1` only when set, case 'C'; zero = FULL, the default). FULL: `do_changes` shows the `CHANGES_NEWEST` newest visible entries via `changes_full(..., fresh)` every time, "(new)" when `seen_count` is 0, and still counts each showing so a switch to BRIEF knows what was read. BRIEF is the Dec 1 path unchanged. `CHANGES BRIEF`/`CHANGES FULL` (prefixes) go through `changes_mode`. `tests/test_changes.py` strips ANSI from CHANGES ALL: the test client cleans colour per socket read, so a code split across two reads survives.

## The Oracle's December 2026 Update Guide (Dec 2, 2026)
- **`wiki/oracle-update-dec-2026.md`** is the player-facing reference for the whole December 2026 update (stage 1 abilities, hero abilities and escapes, Vesper, Legacy, psionics/Ascendance, COOLDOWNS, bestiary, gear help, PK rules, UPDATE, and the dungeons: commands, band, cooldown, floors, scaling, XP cap/taper, quest points, death/quit/crash, loot qualities and rates, binding, gems, SOCKET/UNSOCKET, COMPARE, achievements), with the numbers the HELP pages leave out, taken from the code, `area/dungeon/tuning.dat` and the help. It is first in `webadmin/oracle.py`'s `_DOC_FILES`.
- **Keep it true when the game changes**: a changed ability cost/cooldown/level, a new dungeon rule or a tuning.dat default must be mirrored there. `tests/test_oracle.py` `OracleUpdateGuideTests` holds key tuning numbers to it, sends 16 paraphrased update questions through `_oracle_context` + `consult` (API stubbed) and checks the answering section reaches the model, keeps every section under `_DOC_SECTION_CHARS` (2400; longer is cut when sent), and checks it names no player and holds no secret. Section titles carry the words players ask with (BM25 weighs titles 3x); keep sections short and titled by question.
- **`_game_context()` is never sent to the model** (only `_relevant_docs`' few sections, 6000-char budget, are); it is the answer-cache namespace digest. It is no longer cut at 120,000 characters (the last doc's tail was missing from the digest): `_CONTEXT_MAX_CHARS` 400,000 only stops a runaway file.
- **`_terms` expands players' shorthand** (`_ABBREV`: xp/exp, qp, pk, hp) before the three-letter minimum dropped it, for the doc ranking and the HELP search alike.
- **More references (Dec 2, 2026, second pass):** `wiki/oracle-reference-places.md` (guild halls, every trainer with WALKTO word and route, services, areas by distance), `-mechanics.md` (stat tables, skill success/improvement, practice/train/gain, hit/damage/parry formulas, fatality, regeneration, hunger, carrying, experience), `-progression.md` (hero and remort rules and costs, AQUEST and quest shop, death/corpses/resurrection, stash and bank prices, where to level by band, holidays, channels), `-hyrule.md` (the player-facing parts of hyrule-area.md), plus `gear-guide.md` and `gear-comparison.md`, all in `_DOC_FILES` after the update guide. Staff, hosting, recovery, building, design and review pages are never hers (a test holds the list to that). Sections longer than `_DOC_SECTION_CHARS` are split between paragraphs into "(part n of m)" sections (`_split_text`), and `_DOC_SKIP_SECTIONS` drops the client guide's admin/host sections and her own page. `_terms` keeps two-digit numbers ("level at 30"). `OracleUpdateGuideTests.GAP_QUESTIONS` holds 18 route/formula/cost/levelling questions to their sections, and the privacy test reads every section she can be sent (no player names, keys, tokens, non-loopback IPs, host or sudo commands).
- **Write the references as the game is:** they are source-derived; when a formula, price, route or trainer changes, change the page. The streak bonus is +50% at most (owner, Dec 3, 2026; it was 300% in code while AQUEST INFO said +50%); the bank pays 0.25% a day (player-guide.md said 1%, corrected).

## Dungeons: rarity in item lists (Dec 2, 2026)
Owner asked to see a piece's colour/rarity in chests, on the ground and in corpses; wave B had deferred it.
- **One helper:** `dungeon_item_list_name( ch, obj, plain, out, size )` (dungeon_compare.c, declared in dungeon.h) returns `plain` -- the same pointer, byte for byte -- for an ordinary item (`dungeon_item_quality` -1), else writes the decorated name into `out`: colour mode (`dq_mode`) wraps it in `dq_colour` (the 256-colour orange / MTTS brown fallback included) and `color_reset_code()`; colour off puts `[Rare] ` before it (`dungeon_quality_name`); SCREENREADER puts ` (rare)` after it (`dq_word`), inside a closing full stop ("Frayed boots lie here (junk)."). Too long for `out`: plain back, never a half escape.
- **Junk and common:** as Diablo, every quality has its colour (junk grey, common white). In words junk is tagged (`[Junk]`/`(junk)`, salvage fodder) and common is not (Diablo's white is plain text; a tag on a third of the drops buries the rest).
- **Where:** `format_obj_to_char` (act_info.c: inventory, floor long descriptions, LOOK IN containers/corpses, EQUIPMENT incl. looking at someone, PEEK, the pit list, STASH) and `do_list` (act_obj.c, shop LIST). Differently decorated copies never combine in a `( 2)` count, since the combine compares the formatted strings. Not in `act()`'s `$p` (GET/DROP/PUT/GIVE/SACRIFICE messages): a raw escape at the start of a line defeats act's capitalisation, a reset mid-sentence ends the message's own colour, and tags in every combat/object message are noise -- GET already prints `dungeon_upgrade_line`.
- **Tests:** `tests/test_dungeon_rarity_lists.py` (marked and real pieces, all six colours, the three modes across inventory, EQUIPMENT, floor, bag, corpse and shop LIST; an ordinary line unchanged). HELP LOOT QUALITY says so.

## The Dungeon Herald (Dec 2, 2026)
Owner: "have a dungeon herald run around Dresden yelling instructions", then "don't get annoying, just make it clear."
- **Mob 2411** (`MOB_VNUM_DUNGEON_HERALD`, dungeon.h), "the dungeon herald" (keywords herald dungeon crier), in dresden.are (Dresden's NPCs live there; the seasonal copies regenerated with `scripts/build_seasonal_areas.py`), reset at the Center of Oak Tree Square (2401; 4649 below it is NO_MOB). ACT `AGMVX` (stay_area, noshove, nopurge, nokill; no sentinel: he wanders), immune summon and charm, `spec_dungeon_herald`.
- **Protected:** `dungeon_herald_mob()` is asked by `is_safe` ("under the Dungeon Warden's protection": KILL, MURDER, skills) and `is_safe_spell` (offensive spells, CHARM PERSON: "I don't think so..."), like the Oracle -- he walks unsafe streets, and a NOKILL mobile can otherwise be fought by spell. LURE refuses him through `is_protected_npc` (ACT_NOKILL).
- **Speech** (`src/dungeon_herald.c`): 4 closed lines + a closed yell, 5 open lines + an open yell (`dungeon_is_open()`), each <= 75 characters, no colour of their own (the say/yell colour codes as anybody's speech). Time is his beats (one per mobile update, 4 s), counted only when the test clock is not frozen, so TESTCLOCK PULSE drives him exactly (80 pulses = 5 beats). SAY: one line at most every 60-75 beats, to players in his room only, the next line in turn that somebody there has not heard within 450 beats (30 min), sent only to those. YELL (area-wide, like do_yell, COMM_QUIET respected): at most every 450-480 beats (first one 75-150 beats in), and only if an eligible player in Dresden has not heard one of his yells (`ear->yell`). Never to a player AFK, asleep, fighting, link-dead, or `dungeon_ran_today()` (in a run, or the start cooldown says a run began today by the dungeon day). Memory of 256 players by `player_serial`, oldest forgotten, not saved. A second loaded herald is silent (`herald_is_the_voice`).
- **Help:** `HELP DUNGEON HERALD` (dungeon.are) and a line in HELP DUNGEON; KEYWORDS regenerated.
- **Tests:** `tests/test_dungeon_herald.py` (lines, all three copies + `--check-area` per season, closed/open lines over 1000+ beats with say/repeat/yell spacing, a newcomer bringing the next yell no sooner than 30 minutes, AFK and run-today hear nothing, never leaves Dresden, KILL/MURDER/CHARM/LURE refused). A test that reads a client every chunk must alternate barriers (TIME/WORTH): the same line typed 25 times running is spam and the game QUITs the typist ("PUT A LID ON IT").

## Dungeons phase 2b: the jeweler's trade and the loot achievements (Dec 2, 2026)
Phase 2's jeweler, gem economy and remaining loot achievements (wiki/dungeon-design.md sections 5 and 8). Hard mode, themes, boss affixes and party scaling are phase 2a's.
- **Where:** `src/jeweler.c` (the commands), `src/dungeon_loot.c` ("the jeweler's trade" section: `dloot_combine_fee`, `dloot_socket_max`/`_add`/`dloot_add_socket_fee`, `dloot_salvage_roll`, `dloot_shop_price`, `dloot_gem_gained`, `dungeon_worn_check`, `dgem_type_named`/`_grade_named`/`_plural`). Hooks, one call each: act_info.c `do_combine` (after the recipe loop: `jeweler_combine`, so COMBINE alone and COMBINE TRI... are untouched), act_obj.c `do_list`/`do_buy` (`jeweler_shop_list`, `jeweler_shop_buy` before find_keeper; a real shopkeeper in the room wins), handler.c `equip_char` (`dungeon_worn_check`), interp.c (`gems`, `salvage`, `add` last in the table; AD is still ADVENTURE).
- **Prices** are kills' worth (`black_market_kill_value`) at a level, from tuning.dat: `jeweler combine` one fee a step at the **made** stone's level; `jeweler add_socket` at the piece's level; `salvage <quality> <gems> <kills>` + `legendary_up`; `gem.shop chipped 5 flawed 3` at the stone's level (kill value at level 1 is 1 copper, at 6 it is 612). New rows validated in `dtune_validate_2b` (dungeon_rules.c): combine fees never fall, salvage gems whole 0-`DTUNE_SALVAGE_GEMS_MAX` (10), legendary_up <= the legendary's gems, a shop price never under the stone's worth (`cost.kills gem` a grade). The design's tuning block carries the two rows (test_dungeon_core holds them equal).
- **COMBINE <gem> [count]** (count = stones made, three each, 1-333) and **COMBINE ALL <type>** (lowest grade first, as far as stones and coin go; only the net difference of stones changes hands). Devotan never combines. **GEMS** works anywhere. **SALVAGE**: set stones back first (whole), then gems (grade = a drop's at the piece's level, a legendary's first `legendary_up` one higher, capped at brilliant; type = a set stone's type if any, else the salvager's class table, `bound_salvage_class` for a bound piece) and coin; epic/legendary need `SALVAGE <item> CONFIRM`; `SALVAGE ALL <junk|common|magic|rare>` takes that quality and lower, never worn, never epic+. **ADD SOCKET** never junk/common, up to the `sockets` row's most (a two-handed epic +1). **LIST/BUY** at Mirabel: chipped and flawed of every type.
- **Logs:** jeweler rows now go to the public `log/dungeons.tsv` as `jeweler run=0 serial=<n> action=...` (socket, swap, unsocket, combine, salvage, add-socket, buy) via `dungeon_summary_row`; `dungeon_log_event(0, ...)` was a no-op, so wave B's socket rows were never written.
- **Achievements (14, catalog 442):** loot-magic/-rare (any take), loot-epic/-legendary, epic-5/-25, legendary-5 (counted as the piece binds, so once a piece), early-fortune (a legendary bound at level <= 20), gem-first/-perfect (perfect or finer)/-devotan (`dloot_gem_gained`: taken, combined, salvaged, unsocketed, bought; not GIVE), matched-set (rare+ on head, body, legs, feet, hands, arms, about, waist -- no shield, which two-handers and dual-wielders cannot wear), full-sockets (a worn epic+ with every socket filled), combine-50 (50 COMBINEs = stones made). Counters `dungeon-epics`, `dungeon-legendaries`, `gems-combined`. Hard-mode and theme achievements (hard-first/-10, solo-hard, fast-hard, theme-<name>, theme-all) came with phase 2a (catalog 451 with both).
- **Ids are staff's (owner, Dec 2):** a piece's history keeps "(run N)" and "; serial N" in its saved text, but LOOK shows it through `dungeon_history_shown` (dungeon_loot.c): staff (`is_staff`) see it whole, mortals without the ids, old saves included. Dungeon creatures', rooms', WHERE's and STATUS's words carry no ids.
- **Tests:** `tests/test_dungeon_phase2b.py` (source and harness; live: shop prices and live tuning, GEMS, COMBINE one/ALL/top grade with exact fees, log rows, tuning refused, a reboot; SALVAGE of every quality, CONFIRM, bound, set stones back, ALL, worn refused, ADD SOCKET limits and fees, saved; every achievement fired and saved; ids hidden from mortals and shown to staff). `tests/test_dungeon_rules.c` has the new bad/good rows. Test character names may not contain digits.

## Dungeons phase 3a: Mudlet maps (Dec 2, 2026)
Section 12's phase 3 "GMCP maps" for floors (wiki/dungeon-design.md section 10). Owner's decisions: reveal as you go; a temporary map area per run and floor that the package deletes; never in the saved world map; screen readers unaffected (GMCP only, no text).
- **Where:** `src/dungeon_map.c/.h` (everything). Hooks: `dungeon.c` one marked block at the end ("phase 3a hook: Mudlet floor maps": `dungeon_map_floor` -- run id, floor, floors, the room's index, layout, rooms, theme name -- and `dungeon_map_run_live`; nothing else in dungeon.c knows of maps); `gmcp.c` (`"Dungeon"` in `gmcp_note_supports` -> `d->gmcp_dungeon`; `gmcp_reset_snapshots` clears `d->dungeon_map_run/floor` so the next Room.Info sends a whole floor; Room.Info's `"map"` for a dungeon room via `dungeon_map_place`; `dungeon_map_room_sent( d, room )` right after Room.Info is sent; public `gmcp_json_quote_onto`/`gmcp_sector_text`); `merc.h` (three descriptor fields, two prototypes); CMakeLists.
- **Gate:** only a client whose Core.Supports names `Dungeon` (package 1.5.21 adds `"Dungeon 1"`). Others -- GMCP or not -- get nothing new and an unchanged Room.Info. Messages only follow a Room.Info that changed (gmcp_send_room's hash), i.e. a move or a change to the room stood in (a door, the stair opening).
- **Messages:** `Dungeon.Map {run, floor (1-based), floors, name, area, here, rooms}` when the client holds no map of this floor (arrival, new connection, Supports reload); `Dungeon.Room {run, floor, area, here, rooms}` (the room stood in + any unentered vault/boss chamber next to it) otherwise; `Dungeon.End {run, floor, area, reason}` before them when the held floor is left -- `floor` (same run), `left` (out of the run), `ended` (run gone). Room: `num, name, x, y (= -layout y, north up), z 0, environment, kind (room|entry|stairs|vault|shrine|boss), visited`, plus `exits`/`doors` (Room.Info's format) for an entered room. Area name `Dungeon <run>-<floor>`. Built in a bounded DString, sent with `telnet_send_gmcp_large`.
- **Reveal:** `DMAP_RECORD` per character name (512, a full table reuses a dead run's, then the least recently used): the floor's visited bitmask (30 rooms) and `stairs_found`. Shown = entered, or a vault / last-floor boss chamber an entered room has a layout exit into. The stairs room is kind `room` and its DOWN exit is left out until the character stands in it with the stair open (`stairs_found`). A new floor resets the record; death/RETURN/link loss on the same floor keep it.
- **Package (1.5.21):** `onDungeonMap/Room/End`; `dungeonSweep(keep, full)` deletes every `^Dungeon %d+%-%d+$` area but `keep` and (full) any room 40000-59999 anywhere plus fog records of them -- at install, `sysConnectionEvent` and `sysExitEvent`; `applyFog` never takes a room in the range; `tocgui note` refuses a dungeon room (vnums recur per run); marks E/v/V/S/B; no cecho anywhere in the block.
- **Tests:** `tests/test_dungeon_mudlet_map.py` (source/hook/package checks; the Lua spec; a live frozen-clock run: arrival shows only the entry, steps reveal one room each, a whole re-sent map equals the rooms walked, the stair hidden until found, End(floor) then Map at the stair, End(left) at the hall and the same floor back on RETURN, End(ended) on CLOSE, no Dungeon.* or map key for a GMCP client without `Dungeon 1`, no GMCP at all without GMCP). `tests/mudlet_dungeon_spec.lua` (fake mapper with deleteArea/getAreaRooms).
- **The tattered dungeon map (owner addition, same day):** object 39804 (`area/dungeon.are`, ITEM_MAP, take+hold, value[0] 0 so save.c never writes it, value[1] = run id). `dungeon_map_item_place` (dungeon_make_floor, floor 1 only) gives it to one ordinary enemy chosen on its own RNG stream (`DRNG_MAP` 4, seeded by the run's seed: the same seed, the same carrier; no other roll moves). `dungeon_map_item_found` (dungeon_death) makes it the killer's personal drop (`obj->owner`; `dl_personal` in dungeon_loot.c names it, so GET/SACRIFICE refuse others). Held (WEAR_HOLD, value[1] = this run): `rec->whole` -- every room of the floor with exits, the stairs room kind `stairs`, `"whole":true` on Dungeon.Map and in Room.Info's map (so holding/removing changes the Room.Info hash and the floor is resent; `d->dungeon_map_whole` is what the client holds). LOOK/READ MAP: `dungeon_map_item_look`, called first in `hyrule_look_tool` (covers do_look and do_read): `[x]` rooms, `-`/`|` ways, `+` a vault door, @ E v B V S, 34 columns; with SCREENREADER a sentence per landmark instead. Crumbles via `dungeon_map_item_strip`, which `dungeon_strip_keys` asks of every object (LEAVE, collapse, login, carried out of a freed floor), and `dungeon_map_item_strip_char` at a member's death in the run; QUIT never saves it. Not crumbled: a member TRANSFERed out by staff keeps it until one of those (it does nothing outside its run). Tests: `test_dungeon_mudlet_map.MapItemSourceTests` and `MapItemLiveTests`.

## Dungeons phase 2a (Dec 2, 2026)
Hard mode, four more themes, boss affixes and party scaling (wiki/dungeon-design.md, sections 1-2 and 12's phase 2 row). Mostly `src/dungeon.c` and `src/dungeon_rules.c/.h`; marked one-line hooks in `fight.c` (`dungeon_boss_round` in violence_update after Ascendance's blow; `dungeon_boss_cheats_death` in raw_kill_internal, non-bypass only, after the goblin) and `dungeon_loot.c` (`dl_roll_quality`: a Hard run's boss uses `tier.boss hard_epic/hard_legendary`, via `dungeon_run_hard(dl_ctx_run)`).
- **Tuning (version 12):** eleven new ROWS, never new fields on old rows, so a host `tuning.live.dat` written before them still lays over (an override row replaces a whole row): `party.dmg trash 0 boss 0.1`, `party.cap hp 3 dmg 1.5`, `boss.affixes count 1 2 3 levels 1 20 40`, `boss.affix.weight <six> 1`, `affix.strong dmg 1.3`, `affix.stoneskin ac 4 resist 1`, `affix.fire every 3 burst 0.5`, `affix.vampiric every 2 drain 0.5 heal 1`, `affix.summoner every 4 max 3 hp 0.5`, `affix.frenzied blows 1 below 30`, `themes crypt 1 cave 1 frost 1 ember 1 drowned 1`. All in `dtune_fields` (DUNGEON_TUNING) except `themes` (`dtune_validate_themes`: key/weight pairs, keys 1-15 lower-case letters, weights 0-1000, one above 0). `dtune_validate` now refuses any non-finite wave A number (`isfinite`) and boss.affixes levels/counts that go down. The design doc's tuning block is the file (test_dungeon_core holds them equal); TUNE SET experiments read `12+tN`.
- **Themes:** every `area/dungeon/themes/<key>.dat` is read at boot (`dungeon_themes_load`, opendir + `toc_path_join`, key order; a broken file is logged and left out; none at all falls back to `dungeon_builtin_theme`). The parser and the room words are `dtheme_parse` / `dtheme_room` / `dtheme_look_fits` in dungeon_rules.c (the harness reads the shipped files). New sections: `#NOT` (a look naming one of its words is never used), `#POSE` (the boss's long description: "<boss> waits here, <pose>."). A race of two words is written with `_` (`water_fowl`); never use `unique` (race_lookup's answer for an unknown race). Each theme has its own pool; the boot log says `N looks` (all) and `dungeon_boot: 5 themes: cave 93, crypt 59, ...`. A run's theme is `dtheme_pick(seed)` by the `themes` row (stream DRNG_THEME, so layouts never change); staff `DUNGEON THEME [key]` lists themes or sets the next run's. Layouts do not depend on the theme, so SIMULATE still equals STAT. Frost has no look within 10 levels above 57: the nearest (Blizzard Demon, 47) stands in.
- **Hard mode:** `DUNGEON START HARD` (and `START TEST [HARD] [level]`). Opens to a character with a Normal clear on record (`pcdata->dungeon_best > 0`, which only Normal clears now set) -- every member at START and at JOIN; staff always. `run->hard`: `floors hard` (5), `limit_hard`, creatures at floor level + `hard levels` (the floor's level, and so loot, gems and the band, stay the party's), HP x `hard hp` on top of party and gear scaling, XP from `xp.run.*.hard` with the gap weight judged at the Normal level (else the +3 would pay 1.5x), hero QP x `hard qp`, the boss's hard epic/legendary rates. STATUS says (Hard), WHERE "..., Hard, floor N", LIST [hard], STAT "Theme x, Hard mode, 5 floors".
- **Boss affixes:** `dboss_affix_roll(seed, foe level)` (stream DRNG_BOSS) when the last floor is made; announced to the party, on STATUS ("Below waits ..."), STAT, the `mob`/`boss-affixes`/`end` rows. Strong and Stoneskin are set at creation (dmg x1.3; armour -ac*level and RES_WEAPON); Fire, Vampiric, Summoner and Frenzied act in `dungeon_boss_round` (every check after a blow asks `char_data_released`). Fire skips staff and the dungeon's own creatures. A summoner's add is tag role `DROLE_ADD` (0): no XP (`dungeon_award_kill`), no drop (`dungeon_death` drops only for TRASH), no floor count; DUNGEON CLEAR slays adds with the trash. An instant kill (fatality, Farslay, death ray) is a tenth of a boss's max HP, taken from the HP seen at its last round (Farslay sets 1 first); staff kill outright.
- **Party scaling:** `dscale_enemy(tu, role, party, g, hard)` -- party HP (`party` row) and damage (`party.dmg`) each capped by `party.cap`, then gear, then Hard HP. The party is the members in the game when the floor is made (`dungeon_party_size`), 1-4; +1 creature a room for every two extra as before; trash XP still shared over however many there are.
- **Logs:** `mob` rows (each creature: role, look vnum, level, hp, average blow, hp_mult, dmg_mult, affixes), `boss-affixes`, `affix` (each use: affix=fire|vampiric|summoner|frenzied|instant-kill round= n= amount=); `floor-gen` gains `foe_level= mode= boss_hp_mult= boss_dmg_mult=`; start/run/end carry the real `mode=` and `theme=` (end also `affixes=`).
- **Journal:** each open run also writes `mode <id> <normal|hard> <theme>` on a line of its own, which an older binary skips; `dungeon_boot_recover` looks it up (`dungeon_journal_mode`) and a run journalled before phase 2a closes as `reason=crash` without them.
- **Achievements (section 8's Hard mode and theme rows, 9 more: 437 on its own base, 451 with phase 2b's 14):** theme-cave/-frost/-ember/-drowned (10 each, events THEME_CAVE.. beside THEME_CRYPT, from a key table in `dungeon_complete`), theme-all (30, `ACH_COHORT_DUNGEON_THEMES` = the five theme keys), hard-first/hard-10 (20/40, counter `ACH_CTR_DUNGEON_HARD` "dungeon-hard"), solo-hard (50, `run->ever == 1`), fast-hard (35, under 40 minutes). fast-normal now fires for Normal runs only, as its text says. The merc.h enum hunks, the cohort and counter-name entries are marked "dungeons phase 2a"; merged after phase 2b, whose rows, events and counters come first (2a's appended after them): the catalog is **451** (counts in test_achievements, test_achievement_expansion -- 451 rows, 248 new, 20 cohorts -- README, wiki/achievements.md, wiki/player-guide.md).
- **Tests:** `tests/test_dungeon_phase2a.py` (harness names, theme data and their looks against a Python copy of the pool, hooks, the achievement rows, live: every theme, Hard mode's rules, affixes rolled and applied, party of 1/2/4 with caps and Hard, the old journal, and a mortal clearing all five themes -- the last Hard -- earning each theme's row, theme-all, hard-first, solo-hard and fast-hard). `tests/test_dungeon_rules.c` gained test_themes (every theme x 1,000 seeds x Normal and Hard floors), test_affixes, test_party, test_phase2a_tuning. Character names in tests are letters only (Zpbt..., a digit makes no character).

## Dungeons phase 3b (Dec 2, 2026)
Section 12's phase 3 rest (wiki/dungeon-design.md section 10): the town portal, dungeon items in GMCP, the web admin's Dungeons page, the Oracle's live dungeon context. Phase 3a's maps are above.
- **Town portal** (`src/dungeon_portal.c/.h`; the design named it only, so the rules were filled in): `DUNGEON PORTAL` inside a run -- a member, standing, not fighting, boss alive -- takes them (and a pet beside them) to the warden's hall, once a floor per member. It waits `DPORTAL_MINUTES` (10) **ticks**, counted in `dungeon_portal_tick` (dungeon_update), so `TESTCLOCK TICK` drives it; while it waits `dungeon_portal_holds` counts its member as inside (no "empty" collapse). `DUNGEON PORTAL` or `DUNGEON RETURN` in the hall goes back to the room it opened in (by vnum, never a kept pointer: `dungeon_portal_room` checks the room is still that run's, else the party's floor entry), once. Vault keys and the tattered map (any depth, the pet's too) are left on that room's floor ("stays behind"), not destroyed. STATUS shows the minutes left. Detail-log rows `portal member=<serial> floor= action=open|back|back-entry|expired left=<items left>`. Memory only (runs never outlive a reboot).
- **dungeon.c hooks** ("phase 3b", five marked lines + the block at the end): do_dungeon's PORTAL, dungeon_return's portal path, dungeon_status's line, dungeon_update's tick and the held-open line; the block has `dungeon_portal_member/still_member/room/hall/go` and `dungeon_oracle_state`. `test_dungeon_phase3b.SourceTests` counts them.
- **GMCP items** (`src/dungeon_gmcp.c`, `dungeon_item_gmcp` declared in dungeon_map.h): Char.Items entries of dungeon items gain `"dungeon":{quality, rank, bound, binds, sockets [names, "" empty], power}` or a gem's `{gem, type, grade, level}`, only when `d->gmcp_dungeon` (Core.Supports `Dungeon 1`). `gmcp_items_signature` now takes the descriptor and hashes that flag and each dungeon item's field as sent, so SOCKET, binding or a Supports change resends the list. Mudlet package **1.5.22** (`TOC_MUDLET_PACKAGE_VERSION` too): `tocMudlet.itemColour`/`itemNote` colour the Items pane by quality (junk grey ... legendary orange) and add "(1/2 gems, bound, power)". Rebuild with `scripts/build_mudlet_package.py`.
- **Web admin** (`webadmin/server.py` "dungeons" block, `index.html` `dungeons-view`, `app.js` `loadDungeons`): `GET /api/dungeons` and `GET /api/dungeons/report`, both `verify_token`, read-only. Reads `AREA_PATH/dungeon_switch.txt`, `dungeon_runs.txt` (open runs: members by serial -- no serial->name lookup exists and none was added; the logs keep serials), `dungeon/tuning.dat` + `tuning.live.dat` (rows side by side; an override key the defaults lack is flagged, the game drops it) and `<log dir>/dungeons.tsv` (`DUNGEON_LOG_DIR` env, else LOG_FILE's folder; tail of 4000 lines). The report imports `tools/dungeon_report.py` by path and calls only `read_summary`, `parse_fields`, `flags`, `drift` (phase 4 may grow the tool; keep those four stable), reading run files newest first up to 64 MB (`partial` says when cut).
- **Oracle context:** `oracle_state` (oracle.c) adds `dungeon=open:1|run:1|mode:|theme:|name:|floor:|floors:|level:|cleared:|left:|inside:|party:|levels:|cap:|xp:|qp:|complete:|[boss:|affixes:]|portal:|cooldown:|hard_open:|best:[|qp_today:|qp_full:|qp_half:];` before `hyrule_items=` (nothing at all for a character with no run, no wait, no start today and no dungeon QP today; boss/affixes only once the last floor is made, as STATUS). `oracle.parse_state` reads it into a bounded dict (40 keys, 100 chars); `_oracle_dungeon_lines` makes one line, added only to a non-shared context; `_oracle_provider` returns no cache key for a dungeon question from someone with that state, or for any question asked from a runtime room (40000-59999).
- **Oracle guide:** wiki/oracle-update-dec-2026.md gained Hard mode, themes and affixes, COMBINE/shop, SALVAGE/ADD SOCKET, the town portal, maps, the herald, the later achievements; "not open yet"/"not in the game yet" lines removed. BM25 note: a new section titled with a common word ("Gems", "sockets") pushed "Gems: the seven stones" out of the top 4 for "what are gems and sockets for?" -- title new sections by their own verb (COMBINE, SALVAGE) and check `OracleUpdateGuideTests`.
- **Tests:** `tests/test_dungeon_phase3b.py` (source/hooks, help/guide/package versions, the Items pane's Lua against a stub; live: the portal refused in a fight, keys/map left behind, the run held open then "empty" after expiry, back to the very room, one a floor, the Oracle STATE fields from a member and none from a never-runner, the detail-log rows by serial; GMCP items for a Dungeon client, a socket set resends, the plain client unchanged until it adds `Dungeon 1`), `test_webadmin_api.test_dungeons_page_is_staff_only_read_only_and_by_serial`, `test_oracle.OracleDungeonContextTests` and seven new `OracleUpdateGuideTests.QUESTIONS`.

## Dungeons phase 4: auto-balancer (off) (Dec 2, 2026)
The nightly auto-balancer of wiki/dungeon-design.md section 9 ("A nightly auto-balancer") and section 12's phase 4 row. **Shipped switched OFF**: nothing changes until staff type `DUNGEON AUTOTUNE ON` (trust 65), meant for after two weeks of runs.
- **Where:** `tools/dungeon_report.py --autotune [--dry-run] [--root DIR] [--merc PATH]` (the "autotune" block: `AUTOTUNE_LIMITS`, `autotune_measures`, `autotune_propose`, `autotune_check`, `cmd_autotune`); `src/dungeon_autotune.c/.h` (the switch, the pickup, STATUS, the check mode). Hooks, each marked "phase 4": `dungeon.c` (the include, `dungeon_tuning_autoload` just below `dungeon_tuning_load`, one line after a staff RELOAD's WIZINFO, the AUTOTUNE dispatch below TUNE), `update.c` (`dungeon_autotune_update` after `dungeon_update` in `update_tick`), `comm.c` (`merc --dungeon-tune-check <tuning.dat> <tuning.live.dat>` at the top of main, before anything boots), CMakeLists.
- **The switch:** `area/dungeon_autotune.txt`, first word `on` or it is OFF (no file = OFF); a second line `announced <stamp>` is the last change named on WIZINFO, so a reboot does not repeat it. Runtime state like dungeon_switch.txt: in toc-state-sync's STATE_FILES, toc-deploy's and toc_sync_area.sh's `runtime_txt`, toc-auto-deploy's excludes, validate.yml paths-ignore, classify.py STATE_GLOBS/DEPLOY_EXCLUDES, .gitignore and live_mud's skip list (`test_dungeon_autotune.UnitAndListTests` holds them together).
- **What it may move** (`AUTOTUNE_LIMITS`, the absolute range each stays in): `xp.run.levels` normal/hard 3.5-4.95 (levels a run below 50, finished runs; band 3.5-5, aim the defaults' 4.6/4.9); `xp.run.hero` normal 5000-10000, hard 6000-12000 (hero XP a run from the run files' xp rows; band +/-15% of the defaults' 7250/8700); `role.dmg` trash 0.7-1.3, mini 0.9-1.7, boss 1.0-2.0 (deaths a run over 0.3 or wipes over 15%; only ever eased); `role.hp trash` 0.5-1.2 (median floor seconds outside 405-1215); `role.hp boss` 4-8 (boss fight rounds outside 8-30 -- **dormant**: the boss's `kill` row has no `rounds=` yet; adding it to dungeon.c's kill row wakes it); the rare/epic/legendary weights of `loot.trash` (rare 2-4.5, epic 0.3-0.8), `tier.mini` (5-11, 1-2.5, 0.1-0.5) and `tier.boss` (18-34, 3-8, 2-6) (drops a member a run in Normal runs against 1.4/0.28/0.07, outside 3 standard deviations). Clear rate, quest points an hour and experience an hour are printed, never acted on. A field already outside its limits (staff set it) is left alone with a note; a zero weight stays zero.
- **The rules:** at most 5% of a value a night (rounded toward the old value, 3 decimals; hero XP whole), clamped to its limits; only for a measure out of band with **30 runs** behind it, counted as `end` rows (not `close`/`crash`) whose `tuning=` version equals tuning.dat's (an experiment's `+tN` never counts) and whose `overrides=` version equals tuning.live.dat's -- so the night after a change waits for 30 fresh runs. The proposal (old overrides plus the changed rows whole, version +1, `# autotune <stamp>` and one `# autotune-why <key> <field> <old> -> <new>, ...: <measure> <value>, target <band>, over <n> runs` line a measure) is fed to `merc --dungeon-tune-check` on stdin (the game's dtune_parse/dtune_layer/dtune_validate), then written to `tuning.live.dat.autotune.tmp`, fsynced and renamed over tuning.live.dat. Never tuning.dat. A row `autotune ... result=changed|hold|refused` goes to log/dungeons.tsv.
- **Does nothing:** switch OFF -> exit 0, nothing written (not even a row); thin evidence or all in band -> exit 0, only a `result=hold` row; the game's check refuses -> exit 2, a `result=refused` row, the file untouched; area/dungeon or the file unwritable -> exit 3, nothing written; no executable merc -> exit 4, nothing written. `--dry-run` measures and prints the file it would write, switch or not, and writes nothing.
- **The game's pickup** (`dungeon_autotune_update`, each tick, only while ON): reads tuning.live.dat's `# autotune` stamp; a new one is reloaded as RELOAD does (`dungeon_tuning_autoload`; runs going keep their table) and each `autotune-why` line goes to WIZINFO ("Dungeon auto-balancer: ..."), a `result=loaded how=tick` row, the stamp saved as announced. Held, said once, while an unsaved TUNE experiment is in force (a reload would drop it): TUNE SAVE or RESET, then it loads. A refused reload is said and not retried. A staff RELOAD that loads a stamped file names its reasons too, ON or OFF (`how=reload`). TUNE SAVE/RESET write no stamp, so they are never announced as the balancer's. Undo one change: `DUNGEON TUNE RESET <key>`.
- **Host timer:** `deploy/windows-vm/toc-dungeon-autotune.service` (oneshot, User/Group toc, Nice 19, IOSchedulingClass idle, ProtectSystem=strict with ReadWritePaths area/dungeon and log, `ExecStart=/usr/bin/python3 /srv/toc/current/tools/dungeon_report.py --autotune --root /srv/toc/current`) and `.timer` (04:20 nightly, RandomizedDelaySec 20min, Persistent). On `toc-install-units`' UNITS list (so toc-deploy installs it and enables the timer the first time, like the others) and toc-restore's install loop; not in toc-ops-summary's watched units. The enabled timer is harmless while the switch is OFF: the tool exits at once.
- **To turn it on:** after two weeks of runs, `tools/dungeon_report.py --autotune --dry-run --root /srv/toc/current` on the host (as toc) to see what it would do, then `DUNGEON AUTOTUNE ON` in the game; `DUNGEON AUTOTUNE STATUS` shows the last change and whether it is loaded; `OFF` stops it.
- **Tests:** `tests/test_dungeon_autotune.py` (synthetic trees in temp dirs: OFF writes nothing; 29 runs hold; 40 dying runs move role.dmg exactly 5% and the next night holds until 30 runs under the new version; limits clamp (xp.run.levels to 4.95) and a staff value outside them is left; floor times move role.hp trash; a defaults file the game refuses -> exit 2, nothing written, and `--dungeon-tune-check` refuses `role.hp boss 25`; dry run; read-only dir/file -> 3, no binary -> 4; the units parse (systemd-analyze verify when present) and toc-install-units installs them; the switch on every list; the dungeon.c hook small; live: AUTOTUNE persists across a restart, the tool on the test world, RELOAD and the tick name the change on WIZINFO once, held under a TUNE experiment, OFF leaves a new file alone). `tests/test_ops_units.py`'s UNITS lists the two units.

## Deploys wait for dungeon runs (Dec 2, 2026)
A deploy restart cut a player's level-54 run off at floor 4; owner: "Sure" to holding deploys while a run is going.
- **toc-auto-deploy** (after the CI and player checks, before the warning and the deploy; `[deploy with players]` included): writes `area/deploy_pending.txt` (`<short sha> <UTC time>`), then counts the `open` lines of `area/dungeon_runs.txt` whose test field (`$5`) is 0 (`open_dungeon_runs`; staff test runs never hold). Any open -> status `waiting: N dungeon run(s) in progress; deploying <sha> when they end, or in M minutes at most (...)` + logger, exit 0, not marked attempted, marker kept. The cap is `TOC_DUNGEON_WAIT_MAX` seconds (default 10800) from the first wait for that effective commit (`$STATE_DIR/dungeon-wait`: `<commit> <epoch>`, removed when a deploy is attempted); past it, it deploys and `why` says `N dungeon run(s) still open after X minutes`. `[deploy now]` never waits; a game that is `down` has no run to protect. The EXIT trap removes the marker on every way out except that wait (so after the deploy, and on any tick where nothing is pending). Env overrides for tests: `TOC_DUNGEON_RUNS`, `TOC_DEPLOY_PENDING`.
- **Unknown is not zero (review, Dec 2, 2026):** `open_dungeon_runs` used to print 0 for a missing or unreadable journal (a harness run with two players on and `[deploy with players]` deployed with none), and `deploy_pending` logged a failed write and went on. Now, only while the game RUNS (`players != down`) and without `[deploy now]`: the marker is written to `.tmp`, `sync FILE` (fsync on GNU; fails on a full disk), renamed in and read back, and any failure DEFERS; then `open_dungeon_runs` parses strictly -- `next <id>` first, `open <id> <started> <seed> <0|1> <level> <floors> [serial...]` (all integers), `mode <id> normal|hard <a-z, <=15>` only right after its open line, `crashed <id> <when>`, single spaces, final newline -- and prints the count or `missing` / `unreadable` / `malformed (line N: ...)`; an empty file is 0. Any of these: status `deferring <sha>: open dungeon runs cannot be ruled out -- <why>; deploying anyway in M minutes unless fixed ([deploy now] overrides)`, `logger -p daemon.warning`, one WIZINFO (`wizinfo|60|` on webadmin.queue via `queue_line`/`tell_staff`) per new reason, the marker kept, not attempted, and `dungeon-wait` (the 3-hour cap, for CONFIRMED runs only) neither started nor used. The escalation cap is `TOC_DUNGEON_UNKNOWN_MAX` (default 86400) of continuous unknown for that commit (`$STATE_DIR/dungeon-unknown`: `<commit> <epoch> <reason>`, dropped on any clean read and when a deploy is attempted); past it, it deploys with `WARNING: deployed over unknown dungeon runs ...` in `why`, `logger -p daemon.err` and a WIZINFO. "Missing while running" means something because the game writes the journal at every boot, runs or none (`dungeon_boot_recover` saves on both paths; no C change was needed; `DungeonHoldLiveTests.test_the_game_writes_its_journal_at_boot` pins it). A run whose members are all link-dead stays open (they stand in it; `dungeon_update` counts them present) and holds while the probe counts 0. The harness base class now gives every test a journal (`next 1`): a running game always has one.
- **toc-deploy** by hand is unchanged (staff's call) but, at "who is online", prints a WARNING listing each open run (id, staff test or not, level, minutes in, member serials).
- **Game** (`src/dungeon_hold.c/.h`): `dungeon_hold_refuses(ch)` -- one stat() of `../area/deploy_pending.txt`, only on DUNGEON START (non-test) and DUNGEON JOIN, after the switch checks: "The dungeons close briefly for an update -- try again in a few minutes." A marker older than an hour (wall clock vs mtime; the deployer rewrites it every waiting tick) is ignored, so a deployer that died cannot close the dungeons for good. Runs already open go on; RETURN, PORTAL, LEAVE untouched; staff START TEST returns before the hook. dungeon.c: the include and two marked lines in do_dungeon ("deploy hold (dungeon_hold.c)"). HELP DUNGEON has one line.
- **The marker is ephemeral host state**: toc-deploy's and toc_sync_area.sh's `runtime_txt` (and `area/*.txt` rsync exclude), toc-auto-deploy's `deployable()` excludes, validate.yml paths-ignore, classify.py STATE_GLOBS + DEPLOY_EXCLUDES, .gitignore, live_mud's skip list -- and deliberately NOT toc-state-sync's STATE_FILES.
- **Docs:** wiki/disaster-recovery.md (the auto-deploy paragraph), wiki/new-machine-setup.md (the markers).
- **Tests:** `tests/test_auto_deploy.py` `DungeonHoldTests` (runs the real script on macOS too, with a stand-in flock when none is installed: open run -> waits + marker, test run ignored, run ends -> deploys + marker gone, cap -> deploys over it, `[deploy now]` and `[deploy with players]`, the manual warning; and the unknown states: journal missing (also under `[deploy with players]` with 2 on), unreadable (chmod 000, skipped as root), a directory, twelve malformed shapes, empty -> deploys, marker unwritable (read-only area/), a full disk (a failing `sync` on PATH -- portable, no /dev/full needed), game down -> deploys whatever the journal, link-dead-only run holds, the default 3-hour cap, the unknown cap and its knob, `[deploy now]` in every case) and `DungeonHoldLiveTests` (marker present: mortal START and JOIN refused, staff START TEST allowed, an open run continues and RETURN works; marker removed: START works; a stale marker ignored).

## Dungeons: five more themes (Dec 2, 2026)
Five more themes beside phase 2a's five -- fungal caverns (`fungal`), a dwarven forge (`forge`), a jungle temple (`jungle`), a bandit fortress (`bandit`), the void (`void`) -- a boss pool for every theme, and named uniques. Data in `area/dungeon/themes/*.dat`; parsing and the arithmetic in `src/dungeon_rules.c/.h` (the themes block and the "five more themes" block after it); the game side in `src/dungeon_unique.c/.h` (new, in CMakeLists) and a marked block at the end of `src/dungeon.c`.
- **Theme files:** `#BOSSES` (`name|epithet|flavour`, 3-5 a theme) replaces `#BOSSNAME`/`#EPITHET` in all ten shipped files; an older file with the pair still reads (the built-in crypt does). `#UNIQUES` (`words|short|long|ability|line`, 2-3 a theme; optional). Abilities: `spell:<name>` (only `dunique_spell_ok`'s list -- no energy drain, teleport, maze, charm; the shields are cast on itself, `dunique_spell_self`), `burst:<fire|frost|acid|gas|lightning>` (affix.fire's burst of an average blow on everyone not of the dungeon in the room), `drain` (affix.vampiric's drain and heal), `frenzy` (two more blows). The line may use only `$n`/`$N`. `dtheme_parse` refuses a bad boss or unique line; at boot `dungeon_unique_check` logs a spell the game lacks. Format documented at the top of crypt.dat.
- **Looks** (bestiary kinds via #RACES/#KINDS/#NOT, as 2a): fungal 47, forge 37, jungle 53, bandit 47, void 54. Every floor level 5-59 has a look within 10 in every new theme; thin bands (fewer than 3 within 10): fungal above ~32 (trolls, a giant spider, and the Dwarven Miner (50) standing in for 51-59 -- miners lost in the fungus), forge 32-41 (4-6), jungle above 53 and void above 56 (3-5). The Python copy (`test_dungeon_phase2a.world_mobs`) now skips seasonal/archived copies, which share their town's vnums: limbo_halloween's "elite dwarven vampire" was standing in for limbo's "a dwarven guard" (the game's 37 forge looks against Python's 36).
- **Bosses:** `dtheme_boss_pick` draws one `#BOSSES` entry from the run's naming stream (DRNG_ENEMIES 999, after the run's name); `run->boss_entry`. The flavour is told to the party when the last floor is made (`<boss>: <flavour>`) and leads the boss's description (`dungeon_boss_flavour`). Layouts never depend on any of it (SIMULATE still equals STAT).
- **Uniques:** tuning row `uniques chance 10 max 2 every 3` (chance in a hundred a floor, the most a run, rounds between signature uses; `dtune_fields`, chance 0-100, max 0-5, every 1-20). `dunique_roll(seed, floor, ...)` on its own stream **DRNG_UNIQUE (21)** -- picked high so dx2/dx3's new streams do not collide -- so nothing else draws differently; never an entry twice (`run->unique_seen`), at most `max`. Placed after the guardian in `dungeon_make_floor` (one marked line) in a random eligible room, at the floor's foe level: a DROLE_MINI made from template **39818** (dungeon.are, "dungeon unique") via the `dungeon_mob_unique` pointer, so it has a guardian's strength, a guardian's XP and a mini-boss drop for every member inside -- but `dungeon_death` skips `mini_dead` for it and the tick's guardian recount ignores it (`dungeon_unique_mob`): it holds no stair. `dungeon_boss_round` asks `dungeon_unique_round` first. CLEAR (not ALL) leaves it standing. Announced "Something rare walks this floor: <name>."; STAT shows "Unique: <name> (<ability>) in room N, R rounds fought" or "slain or gone".
- **Logs:** detail rows `theme` (theme= name= boss= boss_entry= bosses= uniques= looks=, at the start), `unique` (floor= entry= key= ability= level= hp= room= met=), `unique-ability` (floor= key= ability= round= n= amount=); mob and kill rows say `role=unique`. Detail files are written out each tick and at close: read rows after one.
- **Tuning version 13** (themes row of ten, the uniques row); tests that named 12 (test_dungeon_core, test_dungeon_vaults, the rules harness) say 13. A host `tuning.live.dat` that overrides `themes` replaces the whole row, so the five new themes would weigh 0 there until `DUNGEON TUNE RESET themes` (the harness checks it still lays over).
- **Achievements (5 more, catalog 456):** theme-fungal/-forge/-jungle/-bandit/-void (10 each, events THEME_FUNGAL.. appended after FAST_HARD); `cohort_dungeon_themes` lengthened to all ten (theme-all's text too) -- an earned row is never revoked, so whoever had theme-all with five keeps it (a live test holds it). Counts in test_achievements, test_achievement_expansion (456 rows, 253 new), README, wiki/achievements.md, wiki/player-guide.md.
- **Help/guide:** HELP DUNGEON lists the ten themes and the uniques; the staff page the uniques row; DUNGEON THEME shows bosses and uniques a theme. wiki/oracle-update-dec-2026.md: the themes section names all ten, a new "Dungeon uniques: named rare foes like Sporemother Ilka" section (three new `OracleUpdateGuideTests.QUESTIONS`).
- **Tests:** `tests/test_dungeon_themes_more.py` (the harness's new checks; a Python port of the RNG held equal to the C's and used to pick seeds; data: ten files, looks at every level, bosses/uniques/spells, achievement rows, help, small marked dungeon.c; live: boot counts, each new theme at levels 8/30/52 -- fitting looks only, boss from its pool with its flavour told and in its description, the theme row; uniques at the shipped rate for a forced seed, none on a missing seed, three distinct over a four-floor run at chance 100, each signature kind every 3 rounds and the kill (role=unique, a mini drop for the member, guardian still alive); all ten themes cleared earning each row and theme-all at the tenth, a veteran's theme-all kept; journal lines of old and new themes close as crash). `tests/test_dungeon_rules.c` gained test_more_themes, test_uniques, test_unique_tuning.

## Dungeons: layouts, secrets, floor modifiers (Dec 2, 2026)
Layout variety, secret rooms, the rare vault level and floor modifiers (wiki/dungeon-design.md section 2). Tuning **version 14** (ten new ROWS after `uniques`; five-more-themes made 13, never new fields on old rows, so an older `tuning.live.dat` still lays over; the design's block and `tests/test_dungeon_core.py`/`test_dungeon_rules.c`/`test_dungeon_vaults.py` say 14). `DTUNE_MAX_ROWS` is 128 (was 80).
- **Where:** the pure part in `src/dungeon_rules.c/.h` (`dlayout_generate` and its carvers, `dlayout_params_of`, `dbonus_*`, `dmod_*`, the rows' fields and checks); the game part in `src/dungeon.c`'s block at the end ("Dec 2026: layouts, secret rooms, vault level, modifiers") with one line marked `Dec 2026` at each hook (make_floor's params/eligible/extras/log fields, the stair and portal arrivals, dungeon_death, the side passage in dungeon_move_refused, the vault level freed with its floor and in a collapse, STATUS, STAT, WHERE, the Oracle, staff MODIFIER). `act_move.c` do_search calls `dungeon_search` first; `dungeon_map.c` maps the new rooms; `dungeonlog.c` SIMULATE uses `dlayout_params_of`. No new .c file: everything that needs a run's internals is in that block.
- **Shapes** (`layout.weight classic 30 winding 14 caverns 14 halls 14 wings 14 ring 14`, stream `DRNG_SHAPE` 22; 21 is DRNG_UNIQUE): classic is wave A's walk draw for draw (all weights 0 -- an older `DLAYOUT_PARAMS` -- gives the old floor exactly; the harness checks it, and a classic floor hashes as before); winding (heading kept 3 in 4, <=1 loop, long), caverns (8-10 grid, grown from random rooms, 5-9 open links that may pass dead ends), halls (a hall east from the entry, chambers N/S 1-2 deep), wings (3-4 corridors off a hub, forking at their ends, no loops), ring (a rectangle corridor closed on itself plus chambers; too small a floor falls back to growth). `DLAYOUT_MAX_GRID` is 10 (classic keeps 8: `DLAYOUT_CLASSIC_GRID`). Every carver ends in `dcarve_fill` so it reaches its count; features (stairs farthest, vault dead ends added if short, shrine, traps) are shared (`dlayout_features`). Rooms stay within `rooms` (secret rooms included; the walk's target is `rooms_max - 2 - secrets wanted`).
- **Secret rooms** (`secret chance 45 second 25 cache 60`, `DRNG_SECRET` 23): features `DFEAT_CACHE` 8 / `DFEAT_HIDDEN_SHRINE` 9 (7 is the themes' boss text), each a dead end off a plain room into an empty cell, added last. `dlayout_secret_host(l, room, &dir)`. In the game both exits are `EX_ISDOOR|EX_CLOSED|EX_SECRET` with an empty keyword (so OPEN cannot find it; EXITS, LOOK, GMCP, walkto, PASS DOOR and ghosts never pass, all existing EX_SECRET handling), the host's description gains "A faint draught stirs along one wall.", a cache holds a chest (3 kills' coin + a DLOOT_VAULT roll per member, owed rolls included) and a hidden shrine the shrine object. **SEARCH** with no argument (or ROOM/WALLS/WALL/HERE) in a run's room is `dungeon_search` (no skill needed; chance 40 + search/2, 5-95; detect hidden or staff 100; PULSE_VIOLENCE lag): found clears both exits' flags, logs a `secret` row. Trash is never placed in a secret room. STAT lists each `Secret <vnum> (cache|shrine), <dir> of room <host>, hidden|found`.
- **Maps:** a secret room is "seen" (sent unentered, kind vault/shrine) only once its way is found; the tattered map's whole floor includes it (its exit still omitted), and LOOK MAP draws `[?]` with no link until found ("? a hidden room (SEARCH)"). The vault level is map area `Dungeon <run>-6`, its hoard kind `vault`; `DMAP_RECORD.vault_visited` keeps it apart so the floor above is whole again on UP (`dmap_record(..., vault_level)`).
- **Vault level** (`bonus chance 6 rooms 5 9 foes 0.6`, `DRNG_BONUS` 24): `dbonus_floor` picks at most one floor a run (never the last) at run start (`run->bonus_parent`); `dbonus_passage` a plain room whose DOWN exit (pointing at itself until a member takes it, like the stair) leads to floor index `DUNGEON_BONUS_FLOOR` (= `DUNGEON_MAX_FLOORS`, 5): the slot's last ten vnums (150-159), `dungeon_run_at` accepts it, member arrays and `run->floor[]` are `DUNGEON_FLOOR_SLOTS`. Made by `dungeon_make_bonus` at the parent's level (layout `dbonus_generate`, floor 40+parent: no vault, shrine, trap or secret): entry retexted with UP back to the passage room, the farthest room the hoard (4 kills' coin + DLOOT_VAULT per member), `foes` x rooms trash that pay **no experience** (award_kill skips floors >= run->floors) but drop as trash; no QP clear. Freed only with its floor (dungeon_update: a player on it keeps the floor; `dungeon_bonus_occupied`) or in a collapse. Logged as `vault-level`.
- **Modifiers** (`modifier normal 30 hard 50`, `modifier.weight` 1 each, `mod.bountiful foes 1.3 drop 40`, `mod.cursed dmg 1.15 regen 1 drop 30`, `mod.haunted foes 0.3`, `mod.treasure chests 2 3`, `mod.echoing draw 2`; `DRNG_MODIFIER` 25): rolled per floor at its making (`dmod_roll`; the vault level has none). Darkness = ROOM_DARK on every room; Bountiful/Haunted = extra trash (round(trash x 0.3), 1-15; Haunted's dressed from the crypt pool); Treasure = 2-3 extra chests (2 kills' coin + a DLOOT_TRASH roll per member); Cursed = damage dice bonus scaled to x1.15 blow + AFF_REGENERATION; Frenzied = AFF_HASTE (guardian and boss too); Bountiful/Cursed also give a trash kill a further DLOOT_TRASH roll at drop% (`dungeon_floor_kill`); Echoing draws up to `draw` idle trash of the floor through open exits next door into the room and sets them fighting the killer (players' kills only -- never staff's CLEAR, which walks the rooms). Announced on a member's first arrival at the floor (`dungeon_floor_arrive`, after the look), in STATUS, STAT, SIMULATE, the Oracle's `|modifier:<Name>` (and `|vault_level:1`) and `_oracle_dungeon_lines`; logged in floor-gen (`shape= secrets= modifier= passage=`) and `modifier` rows (`extra= changed= chests=`), `echo` rows.
- **Tests and staff:** `TOC_NO_DUNGEON_MODIFIERS` (set by `tests/live_mud.py` for every test world, like TOC_NO_GOBLIN; nothing that starts the game names it) stops random rolls so a modifier never lands in another test's way; staff's `DUNGEON MODIFIER <name|none|random>` sets every floor of the next run (one run, as SEED/THEME). Pass `extra_env={"TOC_NO_DUNGEON_MODIFIERS": None}` to roll them. The detail log of a run is written at a tick or its end row: read rows after CLOSE or `advance(ticks=1)`.
- **Tests:** `tests/test_dungeon_layouts.c` (compiled by `tests/test_dungeon_layouts.py`): every shape sound over 1,000 seeds x Normal and Hard (reachable, symmetric exits, one room a cell, counts, vaults/traps, guard, secret rooms dead ends off plain rooms, reproduced), each shape's character, weights drawn, classic identity, vault levels, the passage never on the boss's floor, modifier rates/weights, the new rows' bad values refused. Live: a secret room hidden (LOOK/EXITS/GMCP/walking/whole map) until SEARCH, the tattered map's `?`, found on both sides and mapped after, the `secret` row; the vault level down/up/hoard/maps/freed with its floor/collapse; each modifier applied and announced (counts against the same seed with none, chest rooms, guardian affects, darkness LOOK and room flag, an echo drawn, the Oracle field); SIMULATE equals STAT with modifiers rolled; an older journalled run closes as a crash.
- **Older tests touched:** `tests/test_dungeon_rules.c`'s `params()` fills by field (a positional initializer trips clang's -Wmissing-field-initializers now the struct is longer); `test_dungeon_vaults`' quit-member count adds STAT's `Secret ... (cache)` rooms (a cache rolls as a vault, owed rolls included); `stat mob` names `regeneration` (`affect_bit_name` said "none" for it).

- **Tests:** `tests/test_auto_deploy.py` `DungeonHoldTests` (runs the real script on macOS too, with a stand-in flock when none is installed: open run -> waits + marker, test run ignored, run ends -> deploys + marker gone, cap -> deploys over it, `[deploy now]` and `[deploy with players]`, the manual warning) and `DungeonHoldLiveTests` (marker present: mortal START and JOIN refused, staff START TEST allowed, an open run continues and RETURN works; marker removed: START works; a stale marker ignored).

## Dungeon creatures leave a run only by dying (Dec 2, 2026)
Reported: trap the soul bottled a run's guardians and boss (after staff PEACE took the aggression the spell refuses), and `dungeon_update` took a missing guardian for dead (the stair opened) and a missing boss for slain (`dungeon_complete`: a hero's QP 150 -> 230 with the guardian alive). Live-reproduced on the old binary too: a charmed guardian ORDERed to GIVE its vault key, and the vault opened and its chest was looted with the guardian standing.
- **One predicate:** `dungeon_creature(ch)` (dungeon.c/.h) = an NPC with a `dungeon_tag` (trash, adds, guardians, the boss, anything a later wave tags). `dungeon_creature_kept(ch, victim, msg)` refuses a mortal (never `is_staff`) and says why. Callers: `do_cast` before the mana (charm person, trap the soul), `spell_charm_person`, `spell_trap_the_soul_fixed` (so wands, scrolls, staves and potions are refused by the spell itself), `dominate_refused` (abilities_mind.c). `dungeon_farslay_refused` (spell_vengence, and do_recite before the scroll is spent): refused from outside the creature's run; inside it is an instant kill (a boss takes a tenth, phase 2a). `dungeon_steal_refused` (do_steal): nothing but coins. `can_drop_obj` (handler.c) is false for a dungeon creature, so it GIVEs, DROPs, PUTs nothing while alive (ORDER, FORCE).
- **Audited, already safe:** teleport/summon/shift/word of recall/gate/portal (NO_RECALL and `travel_spell_refuses`); LURE (dungeon mobs are SENTINEL); RIDE (not MOUNTABLE); NOKILL/NEEDS_MASTER extractions (never set); shove/flee stay inside the run (stairs open only after the guardian's death); the timers SHIFT sets; remort, QUIT and haven move or extract only charmies/pets (charm is refused). No mob programs exist; templates have no spec_fun.
- **Absence is never a death.** Only `dungeon_death` (and a floor whose creature could not be made, and RECOVER) sets `mini_dead`/`boss_dead`. The tick asks `dungeon_role_alive` (its floor, then the whole world: a TRANSFERed one is alive) and a vanished one goes to `dungeon_vanished` -> `dungeon_stand_again`: a new look of the theme at the floor's foe level, scaled for the party now, at its post; a guardian on a floor with vaults gets a new key bound to the run if no key of the run is left anywhere. Logged (`log_string`, WIZINFO, detail-log `vanish` row). If it cannot stand, the floor stays shut and staff are told RECOVER once. Staff PURGE of a guardian therefore no longer opens its stair (it used to); SLAY and CLEAR ALL kill as always.
- **DUNGEON RECOVER <run> [OPEN|FINISH]** (trust 65): alone, reports the party's floor and stands a vanished guardian/boss up now. OPEN: the guardian (if standing) taken away without a kill, its keys left on the floor, the stair open, `cleared` set so the floor pays no quest points. FINISH (last floor): the boss taken away, `boss_dead`, `dungeon_complete` -- the one paying mode (completion QP and achievements; no boss drop). Logged (`Dungeon RECOVER OPEN|FINISH by <staff>`), WIZINFO, a `recover` detail row.
- **Key policy** (wiki/dungeon-design.md section 1: "the key drops from the mini-boss"): a guardian's key is won by its death; floor keys unchanged.
- **Tests:** `tests/test_dungeon_mob_protection.py` (source hooks; live: CAST/wand trap and charm, DOMINATE, STEAL, ORDER/FORCE give and drop at the guardian, trash and boss; the Farslay scroll from the hall refused and kept; PURGE of the key-holding guardian and of the boss -> stands again, no stair/complete/QP/achievement, a new key; RECOVER report/OPEN/FINISH and their log lines; a floor key picked up opens its vault). Staff PEACE makes a creature stand still for the refusals (they are aggressive).

## Dungeons: Marks, Warden's shop, reforge, bounties (Dec 2, 2026)
Owner: "expand the dungeons even more. Make this more valuable for players." All of it is `src/dungeon_renown.c/.h`; every other file has one marked line ("renown") or a small block.
- **Dungeon Marks** (`DUNGEON_RENOWN_DATA` in merc.h, `pcdata->renown`): paid in `dungeon_floor_clear` (`dungeon_renown_floor_cleared`, after the QP line) and `dungeon_complete` (`dungeon_renown_run_complete`), never for a test run, only to a member with `on_floor[f]`: base x (100 + `hard` if Hard + `party` if 2+ active members + `dungeon_renown_tier_bonus(tier)`) / 100, `lround`; the first finished run of the day adds `first_day`. All through `daily_cap` (day = `current_time / 86400`, the QP day); bounty caches are paid outside the cap. Defaults: floor 4, run 10, hard +50%, party +25%, tier +25% a tier, first_day 15, daily_cap 300. MARKS (also DUNGEON MARKS), DUNGEON STATUS's last line, a SCORE row once any were earned. Every earn/spend is a `renown` row of the public log/dungeons.tsv by serial (staff skipped) and a watch_log line.
- **Nightmare tiers (v2):** the tier code calls `dungeon_renown_run_tier(run_id, tier)` when it starts a run; `dungeon_renown_tier_bonus(tier)` is the percent it adds (0 for tier <= 0 or never set). Packs/elites: call `dungeon_renown_enable_elites()` at boot and `dungeon_renown_kill(ch, DRENOWN_KILL_ELITE)` per member on a champion's death; until then the elite bounty is never drawn.
- **The Warden's shop** (Hollis Vane, mob 39800; Mirabel shares the room): act_obj.c `do_list` asks `dungeon_renown_shop_list` first (LIST MARKS / WARDEN / HOLLIS / a ware's word, or a bare LIST with no jeweler there), and a bare LIST at Mirabel gets `dungeon_renown_shop_hint` after her tray; `do_buy` asks `dungeon_renown_shop_buy` before `jeweler_shop_buy`, which takes only exact ware words (pouch(es), token(s), scroll(s), cache(s), draught(s)/potion(s), title(s)) -- so gem names still reach Mirabel. Wares (renown.shop): pouch 40 (pouch_gems 3, `dungeon_roll_gem` vault-then-boss rolls at the buyer's level, `dungeon_loot_taken` for the gem achievements), token 150 (obj 39880), scroll 30 (obj 39881), cache 250 (`dungeon_roll_loot(ch, level, DLOOT_VAULT, rare|epic)`, `cache_epic` 10% epic, re-rolled up to 20 times until `dloot_aim_class` is the buyer's; `dungeon_loot_taken` binds an epic), draught 10 (draughts 3, the dungeon healing draught by level), title 100 (five titles, a bit each in `titles`, MARKS TITLE wears an owned one; COMM_NOTITLE/Hero Quest refused). Tokens and scrolls are item type treasure, NODROP, cost 0. Counts 1-10; carry count checked first.
- **Hooks for the goods:** jeweler.c `do_add` calls `dungeon_renown_token_pays` after the socket-limit check (a carried token pays instead of coin; logged as a `jeweler action=add-socket fee=0 token=1` row); dungeon_portal.c's one-a-floor check asks `dungeon_renown_portal_scroll` (a carried scroll is consumed and the portal opens again).
- **REFORGE <item> [n]** (Mirabel present, carried not worn, magic+): lines are the piece's own type -1 stat affects (never socket stones or the legendary power), sorted by apply then amount so numbering survives fread_obj's reversal. The roll: a single-stat row of `affixes.dat` (read by dungeon_renown.c itself; pairs/quality/flags are dungeon_loot.c's) that fits the slot, weighted by the aim class's column, never an apply another kept line has; amount `floor_pct`(50)-100% of dungeon_loot's amount for the quality at the level; trimmed a point at a time while `dloot_score` > `dloot_ceiling_for` x `dloot_top_share` (or the old score if that was already higher); 12 tries, else refused free. Price: `marks` 40 + `step` 20 x times reforged, plus `kills` 2 x `dloot_kill_value(level)` coin; `most` 0 = no limit. The count is a "Reforged at Mirabel's bench: N times." line appended to the provenance history (never the "Quality: " text).
- **Bounties** (BOUNTY, DUNGEON BOUNTY): slots 0-2 daily, 3 weekly (week = (day + 3) / 7, Monday). Drawn on first need (`drn_bounty_fresh`) from an xorshift seeded by FNV of day/week and `pcdata->serial`, then saved (kind/goal/have per slot, the weekly's theme key), so the draw does not move if eligibility changes later in the day. Kinds (`DB_*`, saved by number, append only): floors, kills (trash, guardian, boss, elite), guardians, run, fast (under `fast_minutes`), deathless, salvage (jeweler_salvage_one hook), hard (only if `dungeon_best > 0`), elites (only if enabled), theme (weekly; a `themes` row key with weight > 0 and loaded, via `dungeon_renown_theme_loaded` in dungeon.c's renown block), runs, hard runs. Kill progress: a loop at the end of `dungeon_death` credits each active member inside the run. A met bounty pays at once: marks 30 / weekly 120, gems 1 / 3 (boss-type signature stones), qp 10 / 40 (at 50+ through `dqp_hero_capped` and the dungeons' QP day counter), `ACH_CTR_DUNGEON_BOUNTIES`, a `renown action=bounty` row; its done bit makes it pay once.
- **Saved** as one `DRenown` line (save.c, case 'D'): `marks earned spent day today first_day bounties reforges titles bounty_day bounty_week done` then kind/goal/have x4 and the theme key (`-` none). Read with `fread_string_eol` and `parse_long` token by token: missing numbers are 0, extra words ignored, out-of-range clamped, an unreadable bounty slot forces a redraw. No line = an old file = 0 Marks.
- **Tuning:** four rows appended to tuning.dat and the design doc's block after the version 14 rows (no new version of its own: rows only, so an old tuning.live.dat still lays over): `renown.marks`, `renown.shop`, `renown.reforge`, `renown.bounty`. `dungeon_renown_validate` (called beside `dtune_validate` in dungeon.c's `dungeon_tune_commit` and `dungeon_tune_check`, and in dungeon_autotune.c's check mode) refuses a missing row or field, an unknown or repeated field, a non-finite number, a value outside its range, or a fraction in a whole field. `drn_fields[]` in dungeon_renown.c is the one table of fields, defaults and ranges; `test_dungeon_renown` holds it equal to tuning.dat. DTUNE_MAX_ROWS is 128: the table has 83 rows now.
- **Staff:** DUNGEON MARKS SET <player> <n> (trust 65; WIZINFO + log). HELP 'DUNGEON STAFF' lists it.
- **Help/data:** HELP MARKS ('DUNGEON MARKS' 'WARDEN SHOP'), BOUNTY, REFORGE in dungeon.are; HELP DUNGEON and JEWELER lines; REDEEM's page is keyed `REDEEM 'ACHIEVEMENT MARKS'` now (its marks are achievement points) and points to HELP MARKS. KEYWORDS regenerated. CHANGES `20261202renown`. Oracle guide: four sections (earning Marks, the shop, REFORGE, bounties) + four `OracleUpdateGuideTests.QUESTIONS`.
- **Achievements (4, catalog 460 with five more themes' 5; 257 new since 203):** bounty-first, bounty-50 (counter `dungeon-bounties`), reforge-first (`dungeon-reforges`), marks-1000 (`marks-spent`, the Marks of every purchase and reforge). Counts in test_achievements, test_achievement_expansion, README, wiki/achievements.md, wiki/player-guide.md.
- **Tests:** `tests/test_dungeon_renown.py` -- source (C field table equals tuning.dat, every hook once, help, goods, achievements) and five frozen-clock worlds: Marks by the rules (test run pays none, solo first-of-day, party, Hard, the cap, STATUS/SCORE, log by serial), every ware (token through ADD SOCKET with no coin, the scroll's second portal, the cache under its share and aimed, epic binds, titles, refusal, marks-1000), REFORGE (price, escalation, the new line within the quality's amount and never a kept line's stat, 15 reforges of an epic never past 96%, `most`, worn/junk/poor refusals), bounties (same draw for the same day, paid once, weekly, salvage, the day's turn), saves (old file 0, reboot, malformed line) and tuning refusals (TUNE SET and RELOAD). Bounties are forced in tests by patching `DRenown` (`renown_line`); all-done lines keep random draws out of the Marks arithmetic.

## Dungeons: Nightmare tiers and leaderboards (Dec 2, 2026)
Owner: "make this more valuable for players." Tiers beyond Hard, and boards of the best clears.
- **Where:** `src/dungeon_tiers_rules.c/.h` (pure, no merc.h: the `nightmare` and `nightmare.loot` tuning rows, `dtier_read`/`dtier_validate`, the multipliers, timer, quality weights, `dtier_open_max`), `src/dungeon_tiers.c/.h` (the game: each run's tier and tuning snapshot by run id, START/JOIN refusals, scaling, the quality hook, the clear, failure, STATUS, Oracle, journal, the call to `dungeon_renown_run_tier`), `src/dungeon_top.c/.h` (the boards, `DUNGEON TOP`). Hooks, each one line or a small block marked "nightmare tiers": dungeon.c (includes; journal `tier <id> <n>` line and the crash row's words; `dungeon_tier_scale` after `dscale_enemy` in `dungeon_mob_new` and the floor-gen row; `+ dungeon_tier_levels` on the foe level; `dungeon_tier_mode` for the start/floor-gen/end rows' `mode=`; `dungeon_tier_failed`/`dungeon_tier_end` in `dungeon_collapse`; `dungeon_tier_cleared` in `dungeon_complete`'s member loop; `dungeon_start(..., tier)` with `dungeon_tier_refuses`/`_begin`/`_announce`; JOIN; STATUS tag and lines; START [TEST] NIGHTMARE parsing; `TOP` before the staff dispatch; staff `TIMER`; the Oracle state; `dungeon_theme_key_at` at the end), dungeon_loot.c (`dungeon_tier_quality( dl_ctx_run, w )` in `dl_roll_quality`), dungeon_rules.c (`dtier_validate` at the end of `dtune_validate`, so boot, RELOAD, TUNE SET/SAVE/RESET and `--dungeon-tune-check` all check the rows), oracle.c (the dungeon buffer 512 -> 768), merc.h (`pcdata->dungeon_tier_best`, four achievement events), save.c (`DungeonTier <n>`, written only above 0; an old pfile is tier 0; read clamped 0-25), achievements.c, CMakeLists. **The C rules harness now links `src/dungeon_tiers_rules.c`** (test_dungeon_core, _phase2a, _phase2b compile lines): a new test that compiles dungeon_rules.c alone must add it.
- **Rules:** `DUNGEON START NIGHTMARE <n>` (and staff `START TEST NIGHTMARE <n> [level]`) is a Hard run (five floors, Hard's XP/QP, Hard boss rates) at tier n. Open tiers: none until a Hard clear (the `dungeon-hard` achievement counter, so Hard clears from before count, or any tier on record), then `best + 1`, never past `max`; staff any. **Party rule (chosen): every member must have the tier open**, at START and at JOIN. Tier n: creature HP x `min(cap_hp, 1 + hp*n)`, damage x `min(cap_dmg, 1 + dmg*n)` on top of party x gear x Hard (POOL_MAX still clamps), level `+ min(cap_levels, levels*n)` on top of Hard's +3 (the floor level, so rewards and the band, stay the party's); rare/epic/legendary weights of every quality roll (trash, guardian, vault, boss incl. Hard's hard_* rates) x `min(cap, 1 + q*n)` -- odds only, ceilings untouched; timer `max(limit_min, limit - limit_step*(n-1))` minutes replaces the Hard limit (the existing DEND_LIMIT collapse ends it). **Defaults:** `nightmare max 10 hp 0.15 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 70`, `nightmare.loot rare 0.12 epic 0.15 legendary 0.15 cap 2` (tier 1: x1.15 HP, x1.08 dmg, +1 level, 100 min; tier 10: x2.5, x1.8, +6, 73 min, rare/epic/legendary x2). A run keeps the tier tuning it started with. Validation: max 1-25, hp/dmg 0-1, levels 0-5, cap_hp 1-5, cap_dmg 1-3, cap_levels 0-20, limit/limit_min 10-600 with limit_min <= limit, limit_step 0-60, loot steps 0-1, cap 1-3; finite, whole where whole; a missing row = the defaults (a host table from before), a present row must have every field. tuning.dat version 15 (rebased over main's 14: rows appended, 80 of DTUNE_MAX_ROWS 128; the design doc's block too; test_dungeon_core/_vaults read `15+t1`, test_dungeon_layouts/_themes_more now check version >= 14).
- **Clear / failure:** at `dungeon_complete`, each active member (not test runs): tier > best saves the new best ("Nightmare n beaten: Nightmare n+1 is open"); nightmare-1/-5/-10 fire for tier >= 1/5/10; a boss killed after `limit_at` (before the tick) is "Too late" and opens nothing. A run that collapses unfinished (limit, wipe, empty, close) tells the party "The nightmare ends unbeaten (...)" and logs `tier result=failed reason=`. Detail-log `tier` rows: begin (limit, multipliers x1000), cleared (member serial, secs, best, renown_bonus), failed, late. Public rows: `mode=nightmare tier=N` in start/end (and floor-gen); the journal's mode line stays `hard` (an older binary accepts only hard/normal) with a separate `tier <id> <n>` line; a crash row becomes `mode=nightmare tier=N`. `tools/dungeon_report.py --autotune` leaves `mode=nightmare` runs out of every measure (their deaths and wipes must never ease the base rows).
- **Marks (wired on rebase over v1, 689bf97ec):** `dungeon_tier_begin` calls `dungeon_renown_run_tier(run_id, tier)`, so every floor and the run of a Nightmare run pay `renown.marks tier` (25) percent more a tier (dungeon_renown.c's `drn_scaled`); the clear logs `renown_bonus=` from `dungeon_renown_tier_bonus(tier)` (test_dungeon_tiers asserts 25 at tier 1). The weak stand-in is gone. `dungeon_run_tier(run_id)` stays public.
- **Leaderboards:** boards `nightmare` (deepest tier, then fastest, then first set), `hard` (fastest Hard clears; Nightmare clears post only to nightmare), and one per theme key for Normal clears; each character's best (by name: public in game like WHO), 20 kept, 10 shown, own place appended. `DUNGEON TOP` (leaders), `TOP <board>`, `TOP NORMAL` (all themes); staff `TOP REMOVE <board|all> <name>`, `TOP CLEAR <board|all> CONFIRM` (log_string + WIZINFO). Staff (`is_staff`) and test runs never post. A post that leaves the poster #1 fires top-of-the-board. File `area/dungeon_top.txt` (`# dungeon_top 1`, then `<board> <name> <class> <level> <secs> <tier> <when>`; malformed lines skipped, duplicate names keep the better; written aside via `temp_file_commit`): in toc-state-sync STATE_FILES, toc-deploy's and toc_sync_area.sh's `runtime_txt`, toc-auto-deploy's excludes, validate.yml paths-ignore, classify.py STATE_GLOBS + DEPLOY_EXCLUDES, .gitignore and live_mud's skip list.
- **Staff `DUNGEON TIMER <run> <seconds>`** (trust 65, logged) sets a run's time left: tests run a tier's timer out with `TIMER <run> 0` and one TESTCLOCK TICK.
- **Web:** `/api/dungeons` gains `leaderboards` (names; staff page table `dungeons-top`); public `GET /api/dungeons/top` and the public view "Dungeon records" (`records-view`, not an ADMIN_VIEW) show class, level, time, tier and date, **names only for a staff request** -- the public site has no who-list and names no player.
- **Oracle:** `dungeon=...|tier_best:N|tier_open:M[|tier:N]` (the state is now sent for anyone with a best tier, too); `_oracle_dungeon_lines` says the tier run, best tier and open tiers. wiki/oracle-update-dec-2026.md: "Nightmare tiers: how to unlock...", "Nightmare loot: ...", "Dungeon leaderboards: DUNGEON TOP", the achievements and retune paragraphs.
- **Help:** HELP NIGHTMARE is the psionic power (it now points on); the tiers' page is `'NIGHTMARE TIERS' 'DUNGEON NIGHTMARE' 'DUNGEON TOP' 'DUNGEON LEADERBOARD'` (dungeon.are); HELP DUNGEON and DUNGEON STAFF have the new lines; KEYWORDS regenerated. Also fixed: dungeon_complete's "{6A shaft of pale light" ate its "A" ("{6A" is a colour code); it is "{0C" now.
- **Achievements (4, catalog 464 after the five more themes and renown's four):** nightmare-1 Waking Nightmare 25, nightmare-5 Night Terrors 50, nightmare-10 Dreamer of the Deep 75 (a top rung, like dungeon-250), top-of-the-board 30 (events, appended after fast-hard; counts in test_achievements, test_achievement_expansion -- 455 rows, 252 new -- README, wiki/achievements.md, wiki/player-guide.md). A Nightmare clear is also a Hard clear (hard-first/-10, solo-hard, fast-hard count it).
- **Oracle ranking lesson (rebase, Dec 3):** the achievements catalog is cut into 2400-character parts for the Oracle; four more rows grew its last part until two catalog parts (both full of `theme-*` keys) filled the 6000-character budget and "what dungeon themes are there?" lost the guide's themes section (test_oracle). wiki/achievements.md's dungeon rows now sit under their own `#### The dungeons' rows (2026-12-02)` heading and table header inside `### Catalog` (the key list test still reads them), so they rank as their own sections. Check `OracleUpdateGuideTests` after adding catalog rows.
- **Tests:** `tests/test_dungeon_tiers.py` (+ `tests/test_dungeon_tiers_rules.c`): the arithmetic and validation; hooks/source; every state list; autotune leaves nightmare out; the web boards (staff names, public none, order, malformed skipped); live: no tier without a Hard clear, a Hard clear posts to the hard board and opens tier 1, the party rule at START and JOIN, scaling in the floor-gen/mob rows (x1.610 HP, x1.080 dmg, foe level +4), journal and rows, tier 1 cleared opens 2, the Oracle fields, TIMER 0 fails tier 2 without unlocking, tier 10 from a best of 9 earns all three tier achievements, a crypt board post, TOP views, persistence across a restart, REMOVE/CLEAR; a written file sorts and skips bad lines, an old pfile loads at tier 0 and a hand-edited tier clamps.

## Dungeons: packs, elites, events (Dec 2, 2026)
Champion packs, rare elites, patrols, ambushes, mimic and cursed chests, the treasure runner, shrine blessings, corridor traps, the wandering merchant, lore books and challenge rooms (HELP DUNGEON EVENTS; player numbers in wiki/oracle-update-dec-2026.md's three "Dungeons: ..." event sections).
- **Where:** `src/dungeon_events.c/.h` (everything). Hooks, one marked line each: `dungeon.c` (include; `dungeon_events_floor_made` after the floor-gen row; `dungeon_events_floor_freed` at the top of `dungeon_free_floor`; `dungeon_events_death` after the ordinary drops in `dungeon_death`, before the tag is used up; `dungeon_events_fight_round` when `dungeon_boss_round` meets a non-boss; `dungeon_events_bless` in `dungeon_shrine`'s loop + `blessing=` on the shrine row; `dungeon_events_status`; `dungeon_events_cleared` in staff CLEAR; `dungeon_events_command` before do_dungeon's usage line; `dungeon_events_tune_check` in `dungeon_tune_commit` and `dungeon_tune_check`) and the accessor block at the end ("dungeon events": `dungeon_event_floor/_floor_at/_look/_mob/_tag/_uncount/_member/_members/_affixes/_party`). Elsewhere: update.c `update_round` (`dungeon_events_round`, so TESTCLOCK ROUND drives every timer), act_move.c (`dungeon_events_entered` in move_char after the room-affect trap; `dungeon_events_open` in do_open before a container opens; `dungeon_events_search` in do_search before the door branch -- SEARCH <direction>; SEARCH alone/ROOM/WALLS/HERE stays dungeon.c's secret-room search, asked first), magic2.c (`spell_detect_traps`), act_info.c (`show_char_to_char_0`'s long-description line via `dungeon_event_list_name`), fight.c (multi_hit: `dungeon_event_harmless` beside the goblin), goblin.c (both `treasure_goblin_refuses_*`), abilities_trick.c (`lure_scorned`), dungeon_autotune.c (`--dungeon-tune-check`), merc.h (`CHAR_DATA.dungeon_event`; four achievement events), CMakeLists.
- **Boss affix code shared:** `dungeon_boss_round`'s body is now `dungeon_affixes_act(run, ch, affix[], n, round, strength)` (dungeon.c); the boss calls it at strength 1 with `boss_rounds` (identical behaviour), events at `event.power lesser` (champions) / `elite`: fire burst and drain scale, summoner adds at most strength x max (>=1), frenzy's low-HP doubling only at 1. `dungeon_affix_row` takes the round. Strong/Stoneskin at creation (`dev_affixes_made`), RES_WEAPON only at strength 1. Champions never roll Summoner.
- **State, no pointers:** `DEV_FLOOR dev_floors[slot][floor]` (groups: kind, room index, state, clock, step, made, affixes; ambush/trap/trap_seen bitmasks by layout index) keyed by run id; a creature is found by walking the floor's rooms for `dungeon_event` (DEV_MAKE kind|group<<5|affixes<<10) on a tag of its run and floor. Freed with the floor (dungeon.c extracts the creatures, which are tagged, and the objects, which are templates 39870-39875). A test (`SourceTests`) holds the state structs free of CHAR_DATA/OBJ_DATA.
- **Roles:** every fighting event creature is made by `dungeon_event_mob` -> `dungeon_mob_new` (party/gear/Hard scaling, `mob` row) as DROLE_TRASH and counted in `trash_total`, so events add no experience (the floor's trash share is split wider); timed-out wave/challenge survivors are uncounted (`dungeon_event_uncount`, which re-checks the floor clear). Event finds (a champion's chance of a guardian's piece, the elite's, the mimic's, the runner's) go to a player killer only, never staff (CLEAR, SLAY): test_dungeon_themes_more counts a test run's guardian drops. The runner (mob 39871) and the merchant (mob 39870, a `#SHOPS` keeper, sells only -- so is_safe and is_safe_spell already refuse every attack on him) are DROLE_ADD: no experience, no ordinary drop, not counted, never strike back, IMM summon/charm, sentinel.
- **Rolls:** a floor's events come from the seed on stream `DRNG_EVENTS` 26 (dungeon_rules.h, after the layouts' 22-25; `DEVENT_STREAM` names it), never moving layouts or the ordinary creatures (SIMULATE still equals STAT). Placement: `DFEAT_NONE` rooms only (not entry/stairs/guard; any feature a later layout adds -- secret rooms, caches -- is left alone; the vault level, floor index DUNGEON_BONUS_FLOOR, gets no events); chests, runes and lore prefer dead ends; traps only in two-way rooms; patrols/runner walk only ordinary, shrine and trap rooms through no shut door.
- **Tuning (7 rows; version 16, after Nightmare tiers' 15):** `event.floor` (percent a floor: champion elite patrol runner merchant challenge lore chest), `event.room` (ambush/trap percent a room, ambush_max/trap_max, chest_mimic/chest_cursed shares, trap_damage/trap_floor/trap_spot), `event.size` (least/most pairs), `event.power`, `event.timers` (rounds; blessing in ticks), `event.reward` (champion percent, the rest kills' worth of coin; price), `event.shrine` (blessing weights, fortune_kills). Checked whole by `dev_read`: every field once, no unknown field, finite, in range, whole where needed, pairs ordered, chest shares <= 100, a blessing weighted. `devent_builtin_rows` (the built-in fallback) equals tuning.dat's rows (a test). Read as they stand when a floor is made (like the loot rows), not per run. 91 of DTUNE_MAX_ROWS 128 rows used.
- **Display:** champions blue `\x1b[94m` / `[Champion] ` / ` (champion)`, elites yellow / `[Elite] ` / ` (elite)` -- on the room-list line, the long description or the fight line (`show_char_to_char_0`, two calls); names carry "champion" / "<Name> the <Title>" so combat text reads in every mode.
- **Staff:** `DUNGEON EVENTS` (the floor's groups, ambush/trap rooms, shrines) and `DUNGEON EVENT <kind> [what]` (trust 65; makes one in your room) -- the tests' tools. DUNGEON CLEAR also disarms the floor's ambushes and traps, and (without ALL) leaves the merchant and the runner standing: they are no fight, and a summoner's adds stay the only adds it slays (test_dungeon_phase2a counts them).
- **Renown and protection:** `dungeon_events_boot` (from `dungeon_boot`) calls `dungeon_renown_enable_elites`, so the "slay N champions or elites" bounty may be drawn; each champion's or elite's death passes `DRENOWN_KILL_ELITE` to `dungeon_renown_kill` for every member inside (never a test run), beside dungeon.c's ordinary renown line. Every event creature carries a dungeon tag, so `dungeon_creature_kept` refuses charm, trap the soul and the rest on them -- meant: the merchant and runner are no one's to take, a mimic or champion leaves only by dying. None is DROLE_MINI/BOSS, so the vanished guardian/boss recovery never counts one.
- **Lore:** `area/dungeon/lore.dat` (`#<theme>`/`#any` pages ending at `~`), read at the first book; a new theme without pages gets `#any`.
- **Achievements (468, after Nightmare tiers' 464):** champion-pack, rare-elite, mimic, treasure-runner (every member in the room at the kill; the pack's when its last falls).
- **Tests:** `tests/test_dungeon_events.py` (source/hooks/data; a rolled floor of every event with refused tuning, the three display modes, a patrol that stays on its floor, the detail rows and a collapse leaving nothing; a mortal meeting each event made by staff -- ambush once, fire/pit at the 30% floor, DETECT TRAPS and SEARCH, the runner squealing/bolting/escaping and caught, cursed chest and challenge lost and won, the merchant's LIST/BUY/protection/leaving, lore, speed and fortune shrines, the mimic, champion pack and elite achievements, every event row).

## Dungeons: item sets and theme mastery (Dec 2, 2026)
Owner: "make this more valuable for players." Two systems, each in a file of its own with marked one-line hooks elsewhere.
- **Item sets** (`src/dungeon_sets.c/.h`, data `area/dungeon/sets.dat`): twenty sets, two a theme -- one for warrior/thief/monk, one for mage/cleric/necromancer (crypt: gravewarden 1, ossuary 2; cave: deepdelver 3, mossbinder 4; frost: rimeguard 5, hoarfrost 6; ember: ashforged 7, cinderweave 8; drowned: tidecaller 9, pearlsong 10; fungal: sporewalker 11, bloomweaver 12; forge: oathbound 13, runescribe 14; jungle: serpentfang 15, jadecoil 16; bandit: blackrook 17, redhand 18; void: starless 19, voidsworn 20; a new theme needs two more and a mastery.dat title -- the test holds every theme x class), 5-6 armour/jewel pieces (no weapon or shield), steps at 2, 4 (sets of more than four) and full. A set's **number is its identity for good** (the piece's mark): never reuse or renumber one; a removed set leaves its pieces ordinary epics. sets.dat is read at the first use and at `DUNGEON SETS RELOAD`, refused whole on any fault (the old table kept; at boot, no sets): rows `chance epic/legendary` (percent of epic+ drops in a run of the theme that are set pieces), `budget 2 a 4 b full c` (cumulative percent of the summed ceilings of the pieces worn, 0 < a <= b <= c <= 15), `proc chance` (0-50, a fighting round). Shares of a step sum to 100; stats hitroll damroll hp mana armour saves str dex int wis con; powers detect_invis detect_hidden infravision fly; procs must be spells cast at a foe or oneself.
- **The ceiling rule:** every set piece keeps back the full budget (`dl_set_pct`, dungeon_loot.c `dl_make`: added to the sockets' reserve in the 30% floor loop and the shift) of its own ceiling; a worn step's stats are its step budget x the summed ceilings (wearer's class, `dloot_ceiling_for`) of the counted pieces, turned into whole points by the class weights (dearest stat first, rounded, never past the budget). So any subset gives back at most what its pieces held: a full set + best gems <= the legendary cap (`DUNGEON SETS CHECK [n]`: every class at 20/40/55, epic and legendary, each prefix of the set; tests read "0 over the cap"; shipped worst ~99%). SOCKET's backstop (`dloot_socket_fits`) adds `dungeon_set_reserve_pct`, and REFORGE's limit (`drn_reroll`, dungeon_renown.c) takes it off the top share. `dungeon_gear_score` (dungeon_compare.c) adds `dungeon_set_worn_score` for gear scaling. Powers and procs are unscored, as a legendary's power is.
- **Pieces:** `dungeon_roll_loot` asks `dungeon_set_roll` (receiver non-NPC, epic+, in a run, the run's theme has a set for the aim class; a slot the receiver does not carry yet weighs 3, one carried 1) and `dungeon_set_mark` renames it (sets.dat's piece name, `*` = plural), keys it `<words> <setkey> set <quality>`, adds "One of <set>." to the history and an object affect of `gsn_dungeon_set` (skill row "set bonus", const.c after socket; level = set number, APPLY_NONE, 0, no bits) -- saved as any AffD; a detail-log `set` row. Binding is the epic rule (on pickup). Display: `dungeon_item_list_name` and `dq_name` give a set piece green `\x1b[92m` / `[Set]` / `(set)` in place of its quality's; the card (`dungeon_set_card`, from `dloot_card` and `dungeon_compare_show`) shows set, pieces worn x/y and missing slots, each step's bonuses (active ones in `{11`, `[active]` with colour off, "active"/"not yet" for a screen reader; inactive steps estimated "(about)").
- **Bonuses:** character affects of `gsn_dungeon_set` (level = set x 10 + step), made by `dungeon_set_refresh` at equip_char/unequip_char (handler.c), dungeon_login, and `dungeon_sets_tick` (dungeon_update: a death strips every affect, the next tick puts them back). Refresh compares wanted vs present and rebuilds only on a difference; it is re-entrant-safe (an affect can drop a weapon). A slot counts once (the higher-level copy). **Never saved:** fwrite_char skips them, and `dungeon_set_saved_pools` takes their hp/mana off the saved HMV (reset_char's full rebuild would otherwise bake them into perm_hit); an older binary never reads one. A full set's spell: `dungeon_set_round` (fight.c violence_update after dungeon_boss_round) through `obj_cast_spell`, one a round. Full-set step on: achievement `set-complete` and a public `set` row.
- **Theme mastery** (`src/dungeon_mastery.c/.h`, data `area/dungeon/mastery.dat`, refused whole like sets.dat; a built-in copy if missing): `dungeon_complete` gives each member `points normal|hard` x `dungeon_mastery_tier_factor(run_id)` = 1 + `dungeon_run_tier(run_id)` (dungeon_tiers.c, 0 off Nightmare) x mastery.dat's `tier` row (0.25; a Nightmare run is Hard, so tier 4 = 4 points), rounded -- never for START TEST runs (DUNGEON MASTERY <p> CHECK <dmg> <run> prints the factor). Levels from the `levels` row (10: 1 3 5 8 11 15 19 24 29 35); each level `damage` % (0.5) more damage (fight.c `damage()`, beside hero_damage_bonus, `dungeon_mastery_damage`: player vs a dungeon creature of the theme) and `loot` % (2) more ordinary drops (`dungeon_roll_loot`'s trash chance x `dungeon_mastery_loot_factor`), inside that theme's runs only. Top level: `mastery-max` achievement and MASTERY TITLE <theme> (mastery.dat titles). pcdata `dmastery_key/points[DMASTERY_MAX 16]`, saved `DMastery <theme> <points>` (case 'D'); old files load as none, a bad key is dropped. Public `mastery` rows.
- **dungeon.c accessors** (end block): `dungeon_run_theme_key`, `dungeon_mob_theme_key`, `dungeon_theme_count/key_at`. Staff: `DUNGEON SETS [LIST]|RELOAD|CHECK [n]|WORN <p>|MAKE <set> <slot> <level> [epic|legendary] [class]`, `DUNGEON MASTERY <p> [<theme> <points>]|<p> CHECK <dmg> [run]|RELOAD`. Player: `MASTERY` (last in the command table).
- **Help/achievements:** HELP SETS, HELP MASTERY (dungeon.are; the bare MASTERY keyword moved off skills.are's WEAPON MASTERY page), two lines in HELP DUNGEON, staff lines; KEYWORDS regenerated. Catalog 462 with the five more themes and renown rows (`set-complete` 30, `mastery-max` 50): tests/test_achievements.py, test_achievement_expansion.py, wiki/achievements.md, player-guide.md, README hold the count. Oracle guide: two sections.
- **Tests:** `tests/test_dungeon_sets_mastery.py` (data and hooks; a guardian's legendaries in a crypt run as set pieces aimed at warrior/mage with detail rows; steps 0/1/1/2/2/3 on wear and down on remove, a copy counting once, the three display modes, card and COMPARE, saved pieces without saved bonuses, HMV without the set's hp, restart; SETS CHECK 3 per class at 20/40/55; bad sets.dat/mastery.dat refused at RELOAD and at boot; mastery from a real clear, Hard x2, level 10, title, damage x1.05 only against the run's theme, finds x1.20, saved, old and hand-broken files).

## Shipping the dungeon expansion: what went live, and how (Dec 3, 2026)
- **Live since 06:51 UTC Dec 3** (deploy of 45a603e51; boot shows tuning 16, 10 themes, no BUG lines): creature protection + RECOVER, the LOOK MAP legend fix, Marks/Warden's shop/REFORGE/bounties, Nightmare tiers and leaderboards, packs/elites/events. Item sets and theme mastery followed as a89a8bb6d.
- **A push cancels the running Validate run.** Five pushes in a row between 03:42 and 04:53 UTC each cancelled the last, so nothing deployed for three hours. When several pieces are ready, stack them (rebase each onto the previous one's commit; worktrees share one object store, so `git rebase <sha>` works without pushing) and push the stack once, or wait for the running run to finish (and deploy) before the next push.
- **Stacking conflicts to expect:** tuning.dat's version line (bump once per piece), the achievement catalog count (tests, README, wiki/achievements.md, wiki/player-guide.md), HELP DUNGEON's See also, the Oracle guide, AGENTS.md, CHANGES, merc.h/save.c/interp.c hooks, and the end of dungeon.c (git once spliced a block inside the last function). `scratchpad`-style union resolution is right for docs, not for counts.
- **Oracle ranking is fragile around wiki/achievements.md:** catalog rows added in one long table crowd out the guide's sections (the themes question failed three times). Put each batch of dungeon rows under its own `####` heading inside `### Catalog`; `test_oracle` catches it.
- **test_deploy_rollback_identity broke with the hold hardening (76bcadd93):** its auto-deploy fixture stubs a running game with no dungeon journal, which now defers. The fixture sets `TOC_DUNGEON_RUNS` to an empty file and `TOC_DEPLOY_PENDING` to a temp path. The test needs flock, so a Mac skips it: anything touching toc-auto-deploy needs a Linux run (CI) before it is trusted.
- **Flakes seen this stretch:** test_corpse_registry_pace (the change reaching disk within the pass; known), test_dungeon_mudlet_map `test_a_floor_revealed_as_it_is_walked` (40021 != 40020, once, passed on rerun; not yet investigated), test_dungeon_phase3b's town portal (a fresh level-12 file has 20 hp and was transferred into an uncleared room; fixed by clearing first).

## test_dungeon_mudlet_map's walk flake: a floor's unique (Dec 3, 2026)
- **Cause:** `test_a_floor_revealed_as_it_is_walked` (CI 47038494405, `40021 != 40020`) walks a fresh level-12 mortal three steps after a plain DUNGEON CLEAR. CLEAR (not ALL) deliberately leaves a floor's named unique standing, and the unique (template 39818, `ABF`) is aggressive. `aggr_update` ran on the wall clock's pulses even with the test clock frozen (once a second, 50%; a frozen clock holds it since Dec 3, 2026), so a mortal whose walk entered the unique's room was jumped about half the time before its next step: "No way! You are still fighting!". Seed 81 (crypt, Ossuary of the Drowned Kings): the Weeping Bride in room 40002, on the walk's second step; with a pause before each step it fails every time.
- **Not a game bug:** uniques are meant to be aggressive mini-boss strength, and staff CLEAR keeping them is documented ("CLEAR (not ALL) leaves it standing").
- **Fix (test only):** after CLEAR the test reads STAT's `Unique: ... in room N`, and if there is one, staff go there and `slay unique` (STAT then says "slain or gone"). The guardian stays alive for the stair checks. A sweep of seeds 1-279 through the same walk found no other refusal (no movement or modifier stops on floor 1; the trapped corridors -- room affects, 2d4 a crossing at level 12 -- took the 20-hp mortal down to 5, so it now has 200 hp).
- **Other live tests that CLEAR and then walk a low-level mortal** (phase2a, phase3b, events, layouts, core, log, mob_protection) can meet the same unique ~10% of floors; if one flakes with "still fighting", slay the unique the same way rather than pin a seed.

## Quest streak bonus is +50% at most (Dec 3, 2026)
- The owner confirmed the AQUEST INFO screen's "+10% per quest in a row (max +50%)" is the rule. `quest_streak_bonus` (quest.c) is now `UMIN(queststreak, 5) * 10` and `QUEST_STREAK_BONUS_MAX` is 50; the 300% curve is gone. HELP AQUEST, the player guide, the Oracle's progression reference and CHANGES (20261203queststreak) say +50%. `tests/test_quest_streak_cap.py` pins it.

## Before pushing: CI's Linux checks in Docker (Dec 3, 2026)
- **Run `scripts/prepush-linux.sh` before pushing anything that touches C (`src/`, Makefile, CMakeLists.txt), `deploy/`, `scripts/` or `.github/`.** A Mac misses two kinds of CI failure: gcc-only warnings (clang has no `-Warith-conversion` or `-Wformat-truncation=2`; a probe snprintf into `char[4]` was clean under the Mac's cc and failed `test_strict_warnings` here) and modules that skip without flock/unshare or run against macOS's openrsync (`test_deploy_rollback_identity` broke on Dec 2 and only CI saw it).
- **What it runs**, in an Ubuntu 24.04 container matching CI's runner (gcc 13.3, util-linux, GNU rsync, lua5.4, Python 3.12, an unprivileged user with sudo): `validate.sh build` with `CC="ccache gcc" TOC_STRICT_CONVERSION=1`, the strict CMake build + `--check-area`, then `test_strict_warnings` and every module that names flock, rsync or unshare as a program (15 today), plus any modules given as arguments (`--only m1 m2` runs just those after the builds).
- **Time** (8-core M-series, Docker Desktop): ~8 min, nearly all of it `test_audit_leads` (~7 min) and `test_audit_saves` (~5.5 min) in parallel with the rest; builds alone ~5 s with a warm cache, so `--only` with a few short modules takes seconds. The first run builds the image `toc-prepush:<hash>` (~1.5 min); ccache lives in the volume `toc-prepush-ccache`.
- **Reading it:** exit 0 all green, 1 a failure or an unexpected skip (CI's gate fails on a skip `tests/ci_allowed_skips.json` does not allow), 2 Docker or setup trouble. Each failing module prints its first test and the exception line. `n/a` lines are tests needing pwsh, caddy or clang's libFuzzer, which the image leaves out; they do not fail the run. Logs, `results.json` and failure artifacts are in `$TMPDIR/toc-prepush` (or `PREPUSH_OUT`).
- **The checkout is never touched:** tracked plus untracked-unignored files are streamed in with tar (so uncommitted edits are tested); nothing is mounted. Docker Desktop must be running (`open -a Docker`). It runs natively on arm64; `PREPUSH_PLATFORM=linux/amd64` matches CI's x86 exactly, much slower under emulation. Not covered: the sanitizer build and sanitize-tests.
- **Current main (1a667b4f9) here:** both builds clean; two full runs, 15 modules each. Run 1 all passed (4 pwsh tests in test_audit_tooling n/a). Run 2 failed `test_dungeon_core.HeroAndTuningTests.test_hero_pay_and_tuning` ("You earn 30 quest points (floor 1 cleared)" not found; the hero got 25). The cause is a test flake, not the container: the daily bounty is drawn from the day and the character's serial (`drn_draw_daily`), and on that draw it was "Slay 30 dungeon creatures". `dungeon clear all` completed it, its 10 QP counted first, and the hero's 990 became 1000 before the floor's 50 paid, so the whole 50 went at half rate (25). Not fixed yet.

## The Frozen Test Clock Holds Everything; Level-Based Default Pools (Dec 3, 2026)
- **Why:** about half of CI's first attempts failed on wall-clock timing. A frozen clock held only rounds, ticks and area resets; `aggr_update` (once a second, 50% a mobile) jumped test mortals (mudlet_map, phase3b), and mobiles, hunting, disasters and death traps also ran on the wall clock.
- **Freeze now holds every game-driven update** (`run_pulse` in src/update.c; `update_handler` is `run_pulse(TRUE)`): rooms (teleport rooms), mobiles (`mobile_update`: spec_funs, scavenging, wandering, timers; the black market, goblin, cartographer and Hermie updates), aggression (`aggr_update` + `hate_update`), disasters, hunting, death traps and the event boss -- as well as rounds, ticks and area resets. The wall clock's pulses neither run them nor count towards them. Still on the wall clock: the once-a-second bookkeeping (memguard, jail, encounter census, tutorial, season restart), WALKTO, lag (`fight_lag_update`), Hyrule crumbling, the Oracle's daze and the corpse registry. Without `TOC_TEST_CLOCK` `testclock_frozen()` is false and the pulse is the main loop's, in the same order, unchanged.
- **Advancing runs them, in a fixed order.** `TESTCLOCK PULSE n` runs n whole pulses (everything). Frozen, `ROUND n` runs, per round, `PULSE_VIOLENCE` (12) pulses of the world's counters (`update_world_pulse` = `run_pulse(FALSE)`: everything above except rounds, ticks, area resets and the bookkeeping) and then the round; `TICK n` runs a tick's worth (240, or `TOC_TICK_PULSES`) of them and then the tick. So a test that advances still meets aggression and wandering; a frozen test that advances nothing sees nothing. Thawed (`clock=True`), ROUND and TICK are the bare round/tick as before (the wall clock moves the world). New `TESTCLOCK AGGR [n]` (1-1000) runs n aggression passes and nothing else; harness `advance(staff, aggr=n)` (run first, before pulses/rounds/ticks). The dungeon herald's beats and the wander guard in `mobile_update` still check `testclock_frozen()` (harmless guards).
- **Tests that relied on the old freeze:** SoulExchangeTests (test_ability_review_dec2) waited on the wall clock for 34 trolls to attack; it now loops `advance(st, aggr=2)`. If a frozen test waits in real time for a mobile to act (attack, hunt, scavenge, a spec_fun cast, a teleport room), advance the clock instead -- `aggr=` for aggression, `pulses=` for the rest. Pinned by `test_test_clock` (`SourceTests` reads `run_pulse`; `test_a_frozen_clock_holds_aggression_until_advanced`: a troll idle 4 s frozen, then attacking under AGGR, ROUND and PULSE).
- **Level-based default pools** (tests/live_mud.py): `patch_player_file(..., Levl=L)` without `HMV`/`HMVP` also writes `default_pools(L)` = hit points `20 + 10*(L-1)`, mana `100 + 5*(L-1)`, movement `100 + 6*(L-1)` (a fresh character's 20/100/100 plus about what `advance_level` gives a level), current = maximum, into both HMV and HMVP; each pool only ever rises (`level_pools`). Level 12: 130/155/166; level 50: 510/345/394; level 70: 710/445/514. A test that passes HMV or HMVP keeps exactly its values. Before, a fresh level-12 file kept a level-1 character's 20 hit points, and one trap or blow left it stunned or dead (phase3b's portal, the guardian fights, mudlet_map's walk).
- **Other flakes fixed in the same pass:** test_dungeon_core's hero pay (25 not 30 QP): the daily Marks bounty, drawn from the day and the serial, was sometimes "slay 30", which CLEAR ALL completed and whose 10 QP crossed the hero's 1000 QP threshold first; `live_mud.dungeon_bounties_paid()` (a DRenown value with every bounty paid today and this week) is now given to that hero, and phase2b's `bounties_done` uses it. A dungeon test that counts QP, Marks or gems exactly gives its characters this, unless bounties are its subject. SmokePetPolicyTests' charm: charm person is a coin flip (`number_percent() < 50`), 8 tries all failed once in CI; 30 now (frozen clock, the rat stays). test_bestiary's holiday kill read BESTIARY HALLOWS with a fixed 3 s drain and got '' (the beggar was dead and counted; the reply was late), now `sync`; and in one of five repeat runs a character of `test_seen_kills_groups_achievements_and_remort` did not close on QUIT after the wall-clock kills (not reproduced in 11 more runs; QUIT refuses while fighting), so `quit_out` flees and retries a refused QUIT and fails with the transcript otherwise. test_exploration_maps waited a fixed 2 s for the cartographer's once-per-mobile-pulse (4 s) note; it now waits up to 5 pulses. Source tests that read `update_handler`'s body (test_playlog_deep, test_memory_guard, test_test_clock) read `run_pulse`.
- **Mac-only failures in a local full run, not CI's:** test_audit_saves, test_oracle_spool_live (no `/dev/full`), test_dstring (ASan leak detection), test_memory_ranges and test_tcpkeep (clang -Werror harness builds), test_audit_tooling and test_web_proxy (deploy scripts). `scripts/prepush-linux.sh` runs them as CI does.

## Dungeon rewards saved whole; Warden's shop charges after the goods (Dec 3, 2026)
- **Completion is saved once, after every reward.** `dungeon_tier_cleared` used to `save_char_obj` alone, before `dungeon_complete` paid mastery, the run's Marks and hero QP: a SIGKILL straight after the boss kept `DungeonTier` and lost the rest (confirmed live: pfile tier 2, mastery 0, Marks 0; in game 3 and 35). Now `dungeon_complete` saves nothing; `dungeon_save_finished(run)` (dungeon.c, after dungeon_complete) saves each active, online member, called at the end of `dungeon_death` for the boss (after the kill's bounty credit, which can pay Marks/gems/QP in the same blow) and after `dungeon_complete` in RECOVER FINISH. Those are the only two completion paths (staff SLAY/CLEAR ALL reach dungeon_death). `run->complete` pays once and a crashed run never reopens, so nothing is paid twice.
- **BUY at Hollis Vane** makes the goods first and charges only for what was handed over: nothing made = no Marks, no `renown action=buy` row, the old `bug()` line kept; a short delivery (a pouch with fewer gems, fewer draughts) charges `total * made / items` (rounded down) and the row says `made=N of=M`.
- **Tests:** `tests/test_dungeon_reward_durability.py` (source order; live: a Nightmare 2 boss kill whose kill also completes a "slay 1" bounty, SIGKILL, reboot: tier, mastery and Marks all on disk and in game; the same for RECOVER FINISH at Nightmare 3; a world with template 39880 removed: BUY 2 TOKEN takes nothing). A mutation with the save at the end of `dungeon_complete` fails it (the bounty's 30 Marks lost).

## The deploy hold reads Nightmare runs (Dec 3, 2026)
- `dungeon_journal_save` writes `tier <id> <n>` (dungeon_tier_journal, dungeon_tiers.c) straight after a Nightmare run's `mode` line. toc-auto-deploy's `open_dungeon_runs` called it an unknown line, so an open Nightmare run put the deploy in the 24-hour unknown-journal hold instead of the ordinary 3-hour wait for a known run. The parser now accepts a tier line only straight after its own run's mode line, once, with a tier of 1 to 25 (`DTIER_MAX_CAP`); orphaned, early, duplicated, mismatched, out-of-range or non-numeric tier lines stay malformed. Any new journal line needs the parser (and its format comment) changed in the same commit: `test_auto_deploy.DungeonHoldLiveTests.test_the_journal_of_a_live_nightmare_run_is_read` feeds a real Nightmare run's journal to the script's own function.

## Dungeon area blows and instant kills (Dec 3, 2026)
- A dungeon creature's blow on the whole room (a boss's Fire Enchanted, a unique's burst) asks `dungeon_area_spares` (dungeon.c), not `is_safe_spell`: that one's mobile-to-player rule spares anyone more than five levels away who is not fighting it, and START allows a five-level party while Hard adds three levels, so a passive low healer was never burned. Every active member of the creature's run is fair; staff, the dungeon's own, pets/charmed mobs (an area blow never hits another mobile), a charmed/pet attacker, safe rooms, Frozen Tomb/Divine Refuge and anyone not of the run stay spared. Use it for any new dungeon area effect.
- `damage()` calls `dungeon_boss_struck` after every blow that lands on a dungeon creature, so `run->boss_hp_seen` is the boss's hit points after the last blow, not its last round. `dungeon_boss_cheats_death` takes its tenth from the greater of that and current HP (Farslay sets HP to 1 first). Before, every blow since the boss's last round came back with an instant kill.
- Tests: `tests/test_dungeon_area_blows.py` (mixed-level Hard party with a passive healer -- turn AUTOASSIST off, new characters have it on -- against fire and a burst; death ray from a wand after missiles between rounds).

## Dungeon corpse spill (Dec 3, 2026)
- A creature's corpse that rots on a dungeon floor drops its contents there (`update.c`, obj_update), marked `obj->dungeon_spill` (memory only). `dungeon_free_floor` extracts marked objects with the floor instead of carrying them to the hall; `obj_from_room` clears the mark, so a picked-up item is a player's again. Elsewhere a rotting NPC corpse still destroys its contents. Test: `tests/test_dungeon_corpse_spill.py`.

## Dungeon floors told plainly; up/down only for the stair; map for every client (Dec 3, 2026)
- `dungeon_guardian_mob()` (dungeon.c): a floor's guardian (DROLE_MINI, not a named unique) shows `(Guardian) ` in front in the room (act_info.c show_char_to_char_0).
- Guardian death tells each member on that floor where the stair is (`dungeon_stair_way`: BFS over the floor's compass exits, skipping EX_SECRET); DUNGEON repeats it or says the guardian still holds it. `dungeon_floor_arrive` always says "Floor N of M" and the way on.
- Owner rule: inside a random dungeon only N/S/E/W, plus DOWN for the stair to the next floor. The vault level's crawlway is a compass exit (`fl->passage_dir`, picked by `dungeon_passage_dir` on a side with no room beyond it on either plan; the vault entry leads back the opposite way). No UP in the boss room; DUNGEON LEAVE goes home. Test: `tests/test_dungeon_floor_way.py`.
- Mudlet map audit (layouts are clean: no overlaps, every exit a reciprocal grid neighbour). Fixes: Room.Info sends the floor's own area ("Dungeon R-F") and its `map` square to every GMCP client, not only "Dungeon 1" ones (room vnums are reused across runs, so other mappers stacked runs); a compass exit to its own room (an untaken crawlway) is never sent; a room seen but not entered carries its exits back to entered rooms.

## Web theme: terminal look and the logo (Dec 3, 2026)
- Owner asked for the telnet/ASCII look of the logo. `webadmin/static/theme-dragon.css` (name kept; tests and both pages link it) is now a terminal skin: monospace everywhere, ember red + silver on black, `>---<` ASCII rules (SVG data URIs), dashed panels with corner ticks, `>` prompts on headings and the active nav item, a blinking `_` after the page title, square status pixels. Bump its `?v=` in `index.html` and `client.html` when it changes.
- Logo: `toc-logo.webp` (1600 wide, black keyed to alpha so it sits on any background -- don't use mix-blend-mode, the shell's stacking context isolates it) and `toc-logo-720.webp` for the sidebar and client bar; favicons `toc-icon-{32,64,180}.png` are the dragon's head. The Overview opens with the logo and a `> telnet timesofchaos.com 9000_` line. `dragon-hero.jpg` is no longer used.

## Dungeon pacing: arrival grace, lunges, named guardians, the map, XP rebalance, backstab pause (Dec 3, 2026)

Owner playtest feedback, all in one change (`tests/test_dungeon_arrival.py`):

- **Arrival grace.** `char_to_room` calls `dungeon_arrival_mark`, which sets `ch->dungeon_arrive = DUNGEON_ARRIVE_GRACE` (5 aggression passes, about 4 s) on every PC arrival in a dungeon room (0 elsewhere). `aggr_update` ticks it once a pass per player (`dungeon_arrival_tick`), and a dungeon creature (`dungeon_tag != 0`) skips a victim with grace left (`dungeon_arrival_grace`, also in `act_move.c`'s running ambush). The field is not saved. Event ambushes are not held back.
- **Lunges.** `dungeon_held_back` is the first check in `dungeon_move_refused`. A player (not staff, not fighting, not a ghost, no escape grace) leaving by a real, non-secret exit while an idle aggressive dungeon creature that can see them stands in the room is caught on a roll: `DUNGEON_HELD_PCT` 50, minus `DUNGEON_SLIP_LUCK` 12 per `clover_luck` point. The creature lunges ("lunges into your path"), `multi_hit`s, and the move is refused. This stops running past trash to farm guardians.
- **Named guardians.** `dungeon_guardian_name` draws from `dguardian_names` (151) and `dguardian_titles` (56) by the run seed, stepping 37 and 11 per floor so a run never repeats one. The text reads: "(Guardian) Vorgath the Grim, a giant, stands guard here, larger and grimmer than the rest." Keywords keep `guardian foe` plus the name words.
- **Tattered map by halfway.** The seed still picks a floor-1 carrier (`dungeon_map_item_place`), and `fl->map_at` (35-55% of floor 1's placed trash, on the DRNG_MAP stream) guarantees it. At that trash kill, `dungeon_map_item_claim` moves the map from whoever still carries it onto the victim, so it is found before the three-in-four that clears the floor.
- **XP rebalance.** `xp.weight` is now trash 1 / mini 3 / boss 8 (was 0.2/6/10), and `xp.run.hero` 9500/11400 (was 7250/8700); `xp.run.levels` is unchanged at 4.6/4.9. Ordinary kills pay about 0.042 of a level, around 100 XP and more at your own level (they paid ~30). Guardians pay ~0.125 and the boss ~0.33. `tools/dungeon_report.py` `HERO_XP` and the hero `AUTOTUNE_LIMITS` were moved to match, and so were `wiki/dungeon-design.md` and `wiki/oracle-update-dec-2026.md`. A live `tuning.live.dat` override of these keys would still win.
- **Kill floor.** `DUNGEON_XP_KILL_FLOOR` 100: every dungeon kill with a gap weight above 0 is offered at least 100 XP (in levels: 100/cost) before `dxp_after_cap`, so the run cap still binds. A live run (level 51 solo, foes 47-51) paid 12-35 a kill under the old weights.
- **Creature damage (bug, since launch).** `dungeon_mob_new` set `damroll = 0` and put the blow's bonus in `damage[DICE_BONUS]`, which `one_hit` never reads (it adds `GET_DAMROLL`; `create_mobile` is what copies DICE_BONUS into damroll). Every creature struck for its dice alone, e.g. 6d6 = 21 against the logged dmg=151 at level 51. Now `mob->damroll = mob->damage[DICE_BONUS]`. The `mob` rows' `dmg=` was always the intended blow, so the logs never showed it. Expect more deaths; autotune's `role.dmg` eases if deaths a run pass 0.3.
- **Lore book hints.** `dev_make_lore` (dungeon_events.c) appends "Scrawled in the margin, in a hurried hand:" plus `dev_lore_hint`'s line: a BFS from the book's room to `fi->stairs` (compass ways, no secret ones). It names the keeper standing there (guardian, or on the last floor the boss) and the first direction. The text is fixed when the floor is made.
- **Backstab pause.** A backstab (or its fatality) that kills, with no fight left, caps the wait at `BACKSTAB_KILL_WAIT` (1 s) via `backstab_kill_wait`. A miss, or a blow that leaves the victim standing, keeps the skill's 6 s.

## Luck is the sixth stat, LCK (Dec 3, 2026)
- **The stat** (owner: "make luck a stat just like every other"): `MAX_STATS` 6, `STAT_LCK` 5, `APPLY_LCK` 26. Every `pc_race_table` row has a sixth column (base 10, max 18; hobbits max 20). `src/luck.c` holds everything luck: `luck_bonus()` (LCK - `LUCK_NEUTRAL` 10, held to -7..+12; 0 for NPCs except a charmed pet/servant, which reads its master's), `clover_luck()` (the old 0..`LUCK_MAX` points: one per 3 above neutral, at most 4 -- the pre-stat rolls that protect or find multiply their `CLOVER_*_STEP` by this), `luck_clover_points()` (the *jackpots* -- casino and quest-gamble second chances via `luck_second_chance`/`luck_roll`, the pot of gold, the AQUEST GAMBLE odds shown -- read only the timed affect, +3 a point, at most `LUCK_CLOVER_POINTS` 3: owner chose "clover only" after review showed trained luck made roulette's even bet 51% at LCK 13 and a pot of gold land on a fifth of kills; never point a jackpot at the stat), the timed 'luck' affect (`luck_grant`, now `APPLY_LCK`, +3 a clover, at most `LUCK_TIMED_MAX` 9; FATE LUCK's amount is LCK).
- **Creation and old files:** new characters roll LCK `LUCK_ROLL_MIN`..`LUCK_ROLL_MAX` (3..10) in comm.c; load_char_obj presets `LUCK_NEUTRAL` so a file from before has 10. `Attr`/`AMod` (players and pets) are read by `fread_stat_line` (save.c), which reads up to MAX_STATS numbers *on that line* -- never use fread_number in a MAX_STATS loop for these, a five-number line would eat the next key. An old 'luck' AffD with location 0 becomes APPLY_LCK at +3 a point (`luck_affect_upgrade`). Remort keeps luck (act_info.c resets every other stat to 13).
- **Rollback:** an older binary reads the sixth Attr/AMod number as an unknown key (log noise, skipped), saves five, and APPLY_LCK hits affect_modify's default (bug log). Rolling forward again resets trained luck to 10. Accepted (Dec 3, 2026); don't roll back past this commit without telling the owner.
- **Tests and luck:** a new test character's luck is random. Anything that counts on what a clover or FATE LUCK adds calls `live_mud.pin_luck(mud, name, luck=10)` after making the character (test_holidays, test_creator_luck, test_luck_review, test_luck_everywhere). `TOC_LUCK_ROLLS=always` lands luck_roll/luck_rescue/luck_kill_find while luck > neutral; `=never` lands none. `luck_skill_rescue` ignores it.
- **Luck on everything else** (owner: "almost all things chance ... drops, resisting bad things", messages "just ... when it's a luck that matters", green like the clover's): `luck_chance` (+2% of a chance a point above neutral, -1% below; a sure chance stays sure, luck never makes one) on dungeon trash and gem drops; `dl_lucky_tier` (1% a point, up a tier, never into legendary); `luck_kill_find` (0.5% a point per NPC kill, a kill's worth of coin, before make_corpse); `luck_rescue` (1% a point, never below neutral) in `trapped()`, dungeon `dev_trap` (row `how=luck`), `saves_spell_luck` for blindness/curse/plague/poison/sleep/weaken, `destroy()` and the shield buckle; `luck_skill_rescue` (0.5% a point, silent) inside `skill_roll_missed`/`skill_roll_landed`, so every skill and spell that rolls through them. Recall misfires and disaster dodges keep their clover steps and now say so when luck was the difference. Fight hits/misses are untouched. `luck_tell` says "{0ALuck is with you: ...{00" at most once every `LUCK_TELL_SECONDS` (30, `pcdata->luck_told_at`, memory only); traps tell every time (a bare "Oops." would mislead).
- **New luck hooks:** take an existing helper, don't roll luck by hand. A good chance: `luck_chance_roll(ch, chance, full, &by_luck)` (same RNG draws as `number_range(1, full) <= chance`). Something bad to a player: `luck_rescue(victim, "what passed them by.")`. Keep the steps in merc.h; `test_luck_everywhere.test_luck_is_reasonable` caps them.
- **Tests:** `tests/test_luck_stat.py` (six columns, creation roll, a five-number file with an old luck affect loads at 10(16), held Valhalla clover +1, SET CHAR LCK, saved six), `tests/test_luck_everywhere.py` (hooks by source, the caps, a lucky kill's purse told once in 30 s, nothing at neutral).

## Code review fixes, four waves (Dec 4, 2026)

A review of main at 3915fc345 found these; each has a regression test.

**Wave 1 (dungeon and LCK, `tests/test_review_dec4_wave1.py`, `tests/test_luck_untrained.py`)**
- Luck never rescues an untrained skill. Every `skill_roll_*` caller whose skill can be 0% checks it first with `skill_untrained(ch, learned)` (handler.c): doorbash, pick lock, sneak, stealth, hide, rescue, steal, and sleight of hand in get/put. The helper keeps the owner's 2026-11-10 rule that staff never miss a skill's roll, trained or not (`skill_roll_sure`); a bare `learned <= 0` check broke that, and `test_direction_abbrev_and_staff_rolls` caught it. `TOC_LUCK_RESCUE=always` (luck.c) makes `luck_skill_rescue` land every failed roll above neutral luck, for tests only.
- `MAX_COOLDOWNS` is 32. A `_Static_assert` in abilities_round.c fails the build if the cooldown table outgrows it.
- `affect_is_unsaved()` (handler.c) is the single rule for affects that are never written: round effects and a worn set's bonus. `affect_bits_for_save` and the AffD writer both use it, so a set's bits no longer leak into AfBy.
- `dungeon_free_floor` destroys only run fixtures (`dungeon_is_fixture`: 39800-39804, 39870-39875) and untouched loot. Untouched loot is anything with `obj->dungeon_spill`: set by `dl_place` for floor/NPC loot and by merchant stock, cleared when a player takes it (`obj_to_char` for a PC, `obj_from_obj`). A player's gear, gems and draughts left on a floor go to the hall.
- Every place that scales a dungeon creature's blow also sets `damroll` (dev_scale, dev_affixes_made, cursed modifier).
- Ascendance and set round strikes need an awake fighter outside a ROOM_SAFE room. They run after the dummy's round limit and the safe-room stop in `violence_update`.
- Nightmare tiers: the XP gap subtracts `dungeon_tier_levels`; a re-stood guardian and bonus-floor foes add them.
- `dungeon_set_saved_pools` takes the carry pointers too.
- Bounties: an elite kill counts once (no DB_KILLS), and a named unique standing as a mini is credited as trash.
- Smaller fixes:
  - the jeweler refuses before the fee when sockets are off;
  - REMORT revokes the full kit before LEGACY reads skills;
  - GMCP off clears `gmcp_dungeon`.

**Wave 2 (webadmin and client, `tests/test_webadmin_ui_review.py`, `tests/test_prepush_linux.py`)**
- theme panel rule;
- the operations page resets to page 1;
- `loadChanges` uses auth;
- Cancel buttons are `type="button"` with real handlers;
- session durations use `formatSessionDuration`;
- the Nightmare tier shows as "nightmare N";
- mudlet keeps old exits/doors;
- toc-restore enables the autotune timer;
- prepush argument loop.

**Wave 3 (engine, `tests/test_review_dec4_core.py`)**
- Output:
  - `show_string` writes out and restarts its buffer when a page outgrows it.
  - The battle prompt grows `outbuf` only to 32000. Past that it writes directly.
  - `act_new` keeps a trailing `$`.
- `fread_string_dup` (db.c): a string longer than alloc_mem's largest block is `fread_malformed`, so the load traps refuse the file instead of the game exiting.
- `snapshot_read_stash` now arms `fread_aside_trap`, like `read_objects_aside`.
- New rule for anything that strikes a room: save `room = ch->in_room` first. After each `damage()`, stop on `gone_after_blow(ch, room)`, and before following a saved `vch_next`, check `still_in_room(vch_next, room)` (fight.c, pointer compare only). Applied to:
  - magic.c: call lightning, earthquake, holy word, dispel/gas breath, blizzard;
  - magic2.c: mindblast, meteor swarm;
  - fight.c: crane dance, shoot.
- do_cast / obj_cast_spell return on `gone_after_blow(ch, cast_room)`, and find the victim in the room before reading `victim->master`.
- ZAP refuses `obj == wand`. ZAP and BRANDISH stop when the caster is gone or the device is no longer held (`get_eq_char(ch, WEAR_HOLD) != wand`) before `hyrule_after_zap`, a charge or extract.
- Login and guard:
  - CON_GET_NAME and CON_GET_OLD_PASSWORD both check `login_lock_remaining`, so a lockout that starts while a connection waits at either prompt applies there.
  - A player's (unwatched) address may hold `GUARD_TRUSTED_PENDING` (16, `TOC_GUARD_TRUSTED_PENDING`) connections at the prompts.
  - An MSSP poll is strike-free only if nothing was typed, and only `GUARD_MSSP_FREE` (12, `TOC_GUARD_MSSP_FREE`) times per strike window.
- Persistence and memory:
  - corpse_record_path accepts only alphanumeric ids and alphabetic owners;
  - fread_obj's `make_new` reads pIndexData before extract and moves the nest slot;
  - Values guards a NULL pIndexData;
  - fread_pet's no-match fallback sits after the switch;
  - `affect_to_char`/`affect_to_obj` copy `level` and free a refused affect;
  - resurrect nulls extracted coins;
  - free_char frees hates, a draft note (`note_discard`, now public) and gen_data;
  - select EINTR continues;
  - the archive dir is synced before player/.
  - `durable_dir_sync(path)` syncs the directory that *contains* path. To sync a directory itself, pass `DIR "."`. Passing the bare directory synced its parent.

**Wave 4 (gameplay, same test file)**
- Protected NPCs and bottles:
  - `is_protected_npc` includes `is_unfindable_mob` (dealer, goblin, cartographer) and the dungeon herald. CONSIDER still rates the goblin.
  - A soul bottle holding any of those four, or a Hyrule native, releases nothing.
- Farslay, steal and spells:
  - Farslay is refused for NPC or charmed readers.
  - STEAL refuses charmed or pet thieves and pet or charmie victims; an NPC thief's roll now counts.
  - Call lightning asks `is_safe_spell`.
  - Teleport leaves protected NPCs and dungeon creatures where they are.
- Movement and guards:
  - ENTER refuses while fighting, below standing, held (`is_held`), or in a bladestorm.
  - ENTER and PRAY call `release_mount`.
  - `do_bounce` never lands in a dungeon creature's, pet's, charmie's or protected NPC's inventory, or with any mob standing in a run room. It scatters with `random_scatter_room(NULL)`; run rooms are never in that list.
  - Castle guards must be awake, not fighting or charmed, and able to see their target.
  - ORACLE BAN/ALLOW obeys `victim_outranks` (now public).

## Area warnings on the website (Dec 4, 2026)
- The web admin's area-health page and its warning counts leave out `disconnected-area-rooms`, `restricted-isolated-rooms` and `exit-placeholder` (owner request). The set is `WEB_HIDDEN_AREA_ISSUES` in `webadmin/server.py`, applied by `web_area_health()` in `/api/area_health` only. The cached report, `scripts/area_lint.py` and `validate.sh` still list them. Test: `test_webadmin_api.test_area_health_page_hides_disconnected_and_exitless_rooms`.

## Champion packs eased on floor 1, and "(rare)" in colour (Dec 4, 2026, tuning version 16)
- **Why:** a level 51 thief, fully geared (gear factor 1.0, so floor mobs at ×1.4 HP and ×1.25 damage), met a floor-1 champion pack of three vampiric guardian demons (~7,200 HP each, all hitting at once). They went from 93% to 24% HP in about ten rounds and the owner called it too hard for floor 1 of a normal run.
- **What:**
  - `event.size champion_first 2 3` is a run's first floor's pack size (`fi->floor == 0` in `dev_make_pack`). Deeper floors keep `champion 3 5`.
  - `event.power champion_dmg 0.85` scales every champion's blow through `dev_scale`; it used to be a fixed 1.0.
  - Rough damage a pack deals before it dies, as a multiple of one trash mob: about hp × dmg × n(n+1)/2. Floor 1 went from an average of ~15.5 (n 3–5) to ~5.7 (n 2–3); deeper floors from ~15.5 to ~13.2.
  - With colour on, `dungeon_event_list_name` puts `(rare) ` ahead of a champion's or rare elite's line, inside its colour. Colour off still shows `[Champion]`/`[Elite]`, and screen readers still get `(champion)`/`(elite)`.
- Tests: `test_dungeon_events` (`test_floor_one_packs_are_smaller_and_lighter`, the floor-1 pack size, and the coloured lines). The version 16 block in `wiki/dungeon-design.md` mirrors `tuning.dat` (`test_dungeon_core`).

## Every game change gets a CHANGES entry (Dec 4, 2026)

- `area/changes.dat` feeds both CHANGES in the game and the website's changes page. Luck as the sixth stat and the Dec 3 dungeon work shipped without entries, so the website never showed them (entries added Dec 4).
- `scripts/check_changes_entry.sh`, run by `validate.sh quick` (CI's quick job, over the push's range via `TOC_WHITESPACE_BASE`), fails a push that changes `src/*.c|h`, `area/*.are` or `area/dungeon/` without touching `area/changes.dat`. For fixes, tests or refactors players won't notice, put `[no changes entry]` in a commit message. Run `TOC_WHITESPACE_BASE=origin/main bash scripts/validate.sh quick` before pushing to catch it locally.
- Write entries for players: newest first, a first sentence under 59 characters (it's the headline), ending on its HELP topic. `tests/test_changes.py` checks the format.
- The website's area health page (`web_area_health` in `webadmin/server.py`) now also hides every room and item finding: exits, one-way exits, area-has-no-rooms, object-has-no-source, and duplicate room/object vnums. Mobile and area-level findings stay. `area_lint` still reports everything.
- Post-fix audit (same day): `do_crane_dance`/`do_mindblast` skip `WAIT_STATE` on a released mobile caster, `do_kick` uses `skill_untrained`, and `do_zap` rechecks `gone_after_blow` and the held rod after `hyrule_after_zap`.

## Post-fix audit 2 (Dec 4, 2026): boss HP, spilled containers, exit ambush
- **Boss HP:** `dungeon_boss_cheats_death` takes the instant kill's tenth off the boss's live `hit`, never a remembered value, so fire/frost shield reflection (which bypasses `damage()`), traps, sounds and heals all count and the conversion never raises HP. `boss_hp_seen` is gone. Only Farslay (`spell_vengence`, `do_farslay`) sets `hit = 1` before `raw_kill`; it first calls `dungeon_boss_before_instant_kill`, which notes `run->boss_hp_before`. That note is honoured only while the boss stands at 1 HP, used once, and cleared by `dungeon_boss_struck` (each `damage()` blow) and `dungeon_boss_round`. The no-one-shot rule and staff kills are unchanged. Any new instant kill that alters HP before `raw_kill` must call the hook first.
- **Spilled containers:** `raw_kill_internal` calls `dungeon_corpse_untouched(corpse)` after filling a creature's corpse on a dungeon floor, marking every content `dungeon_spill` at any depth. The rot spill in `update.c` keeps each item's mark instead of forcing it true. `dungeon_free_floor` runs `dungeon_free_rescue` before destroying a spilled object, an NPC corpse or a run fixture: unmarked, non-fixture, non-money contents go to `dest` at any depth, with run keys stripped. Untouched loot and keys still go with the floor.
- **Exit ambush:** `dungeon_held_back` (the lunge) asks `dungeon_way_passable` first. A closed door (unless PASS DOOR, and never a vault lock), a wizlock, a secret or unseen way, a stair whose guardian lives, or a fallen-in crawlway draws no lunge. Staff, ghosts, escape grace and an ongoing fight still skip it. Other `move_char` refusals (exhaustion, sector, size) are not mirrored.
- Tests: `tests/test_review_dec4_postfix2.py` (source checks plus three live tests on a frozen clock). Source assertions were updated in `test_dungeon_area_blows`, `test_dungeon_arrival`, `test_dungeon_corpse_spill` and `test_review_dec4_wave1`.

## Post-fix audit 2 (Dec 4, 2026): tuning writes and old event rows
- **Auto-balancer race.** `tools/dungeon_report.py --autotune` used to write `tuning.live.dat` even if staff turned DUNGEON AUTOTUNE OFF, or ran TUNE SAVE/RESET, while it was measuring and checking. Now every writer takes an exclusive `flock` on the `area/dungeon` directory itself, so there is no new runtime file for the deploy or state lists. The game takes it in `dungeon_tune_lock`/`dungeon_tune_unlock` (`dungeon_autotune.c`): `dungeon_overrides_write` (TUNE SAVE/RESET) and AUTOTUNE ON/OFF. The tool takes it only around `autotune_commit`. There it re-reads the switch (only the leading on/off counts, since `announced` rewrites are not a conflict) and compares `tuning.live.dat` byte for byte with what it measured. If either changed, it writes nothing, logs `result=conflict`, and exits 5. The game waits at most 0.5 s for the lock, then refuses with "try again". `TOC_AUTOTUNE_HOLD=<file>` pauses the tool past its check, for tests only.
- **Old event rows.** `dtune_layer` now lays an `event.*` override field by field (`dtune_merge_fields`). Any field missing from an older full-row save, such as `champion_first` or `champion_dmg`, takes the default and the staff values stay. A row that isn't plain named fields (a name twice, a bare value) is laid whole, so `dev_read` still refuses it. So does a field the default lacks. The tool's `tuning_layer` mirrors this. The web admin shows raw rows and does no layering.
- Tests: `test_dungeon_autotune` (`CommitRaceTests`, `OldEventRowTests`, `RaceAndOldRowGameTests`: staff OFF and TUNE SAVE during a paused run, the game refusing while the lock is held, and old rows across boot, RELOAD, tune-check, TUNE SET and an auto-tune run).


## Post-fix audit 2 (Dec 4, 2026): deploy START barrier, marker ownership, empty journal, restore timer

- **START barrier (`src/dungeon_hold.c`, `toc-auto-deploy`):** a START could pass the marker check, the deployer then write `area/deploy_pending.txt` and count the journal (0), and only then the START journal its run. Now both take `flock(2)` on `area/deploy_pending.lock`. The game: `dungeon_hold_refuses()` takes it `LOCK_EX|LOCK_NB` before the marker check and keeps it; `do_dungeon` calls `dungeon_hold_release()` right after `dungeon_start`/`dungeon_join` (both journal synchronously). Busy means a deployer between marker and count, so the player gets the same "dungeons close briefly" refusal; the game never waits. A lock file it cannot open/lock is logged once per boot and the marker alone decides (fail-open, the old behaviour). The deployer: marker first (`deploy_pending`), then `pending_lock` (fd 8, `flock -w $TOC_DEPLOY_PENDING_LOCK_WAIT`, default 30 s), count, `pending_unlock`. A lock it cannot get defers like any unknown (key `barrier`, WIZINFO once). `[deploy now]` and a stopped game skip all of it, as before. The lock file is host-only: `.gitignore`, `toc-deploy` sync_code and `toc_sync_area.sh` exclude it, `live_mud.py` never copies it.
- **Marker ownership:** the EXIT trap now removes the marker *before* closing the deploy lock (fd 9) and fd 8, then hands over host requests. Under the deploy lock every marker is this run's or a leftover it should clear, so no token is needed.
- **Empty journal:** a zero-byte `area/dungeon_runs.txt` is `malformed (it is empty: ...)` while the game runs (the game always writes `next <id>` first). It defers with a WIZINFO; a stopped game still deploys.
- **Restore timer:** `toc-restore` takes `TOC_RESTORE_SYSROOT` (default empty, so the host is unchanged) to put `/etc`, `/usr/local/sbin`, `/var/...` under a scratch dir and exports `TOC_UNIT_DIR`/`TOC_UNITS_INTRODUCED`/`TOC_JOURNALD_DROPIN` for `toc-install-units`. `test_dungeon_autotune.RestoreRebootTests` runs a fresh restore with a stand-in systemd (switch restored ON), then a reboot and the next deploy's `toc-install-units` with a changed timer. The timer stays enabled and active, and the service acts. With the switch OFF the timer stays enabled and the service writes nothing. Without the restore's enable line the test fails (timer not enabled).
- **Tests:** `test_auto_deploy.DungeonHoldTests` gets barrier, barrier-timeout, `[deploy now]`-ignores-barrier, overlapping-invocation, and empty-journal tests. `test_an_empty_journal_is_no_runs` is replaced. `DungeonHoldLiveTests.test_a_start_mid_count_waits_and_lets_go` covers the game side. The harness's macOS `flock` stand-in (`FLOCK_STANDIN`) now really locks (Python `fcntl.flock` on the fd it is passed), so these run on macOS too.

## Website area maps: Hyrule drawn from its plan (Dec 4, 2026)

- The owner found Hyrule's website map "almost worthless, everything is scattered all over". Its overworld, nine dungeons and caves share `hyrule.are`, and the old layout walked exits from one room, so they piled up and got pushed apart.
- Layout now lives in `webadmin/area_layout.py`, with no fastapi, so it can be tested anywhere.
  - Hyrule takes `data/hyrule_first_quest.json`: the 16 x 8 overworld screens and each dungeon's grid, two map squares per plan square. Each dungeon is its own labelled block under the overworld. Rooms the plan leaves out (caves, shops, stairways) are walked out from the room they connect to.
  - Other areas are walked from their first room as before. A collision now takes the nearest free square instead of the old spiral.
- The map endpoint adds `labels` and a per-exit `far` flag. `far_exit` is true for exits between blocks and, on a planned map, for warps longer than two plan squares. The page skips far exits and draws the labels. `tests/test_web_area_layout.py`.

## Post-fix audit 2 (Dec 4, 2026): four flaky tests
- These were test-fixture fixes only; no gameplay changed.
- `test_resurrection` (the missionary test): David wanders Dresden and could walk off between LOOK and PRACTICE. The test now uses `LiveMud(clock="freeze")`, so no mobile moves, and the retry loop is gone. The level-40 refusal is still asserted.
- `test_noted_leftovers` (the Drain test): the drain starts a fight, and a combat round's melee could land between CAST, PEACE and STAT. The test now uses `clock="freeze"`, so the guard's loss is the spell alone.
- `test_new_abilities_stage3a` (the Vanish bout): in CI run 47223157480 the troll hadn't attacked when the 40-second wall-clock wait after VISIBLE ran out. Which of alive, present or engaged applied wasn't in the annotation. The test now runs with `clock=True` (not frozen; the graces stay wall-clock) and drives up to 40 `advance(st, aggr=1)` passes. A failure prints the troll's STAT and the thief's AFFECTS.
- `test_afk_escape` (the cost test): CI run 47259541470 was four XP up after the no-recall attack. `check_improve` pays `2 * rating` XP, and a probe reproduced +4 per sword or shield-block improvement. A level 2 worker's kill pays a level 20 player 0 XP. The test now sets `set skill zafkpc all 100`, since nothing improves at 100%, and the no-recall step uses `rounds=0`.
- Rule: a test that compares experience across combat must pin skills at 100% (or 0), or the improvements will move the number.

## Regular dungeon runs eased (Dec 4, 2026, tuning still version 16)

- Why: six solo normal runs, and none finished. The best cleared 3 of 4 floors in the 90-minute limit. A Frenzied floor 1 (every creature hasted) beat a geared level 51 thief at the first door, and his flee failed three times from a one-exit room.
- Changes:
  - `tuning.dat` values: `trash per_room 0.7` (was 0.9), `role.hp trash 0.55` (was 0.8), `role.dmg trash 0.85` (was 1.0), `gearscale hp 0.15 dmg 0.10` (was 0.40 and 0.25).
  - The built-in defaults in `dungeon_rules.c` and the wiki block match the new values.
  - `dmod_roll` gives a normal run's floor 0 no modifier. Hard keeps its odds, and staff's `DUNGEON MODIFIER` still forces one.
  - `do_flee` uses `smoke_flee_door` in any `dungeon_room`, so every try is a real exit.
- Effect on a geared player's trash, roughly: kill time down 45%, damage taken per fight down 55%, about 22% fewer fights. Hard trash eases the same way, since `hard hp 1.4` multiplies `role.hp`.
- Tests:
  - `tests/test_dungeon_regular_balance.py`.
  - A rules-harness check that floor 0 of a normal run is plain.
  - `test_dungeon_scaling`, `test_dungeon_autotune` and `test_dungeon_layouts` now expect the new numbers.

## Performance pass (Dec 4, 2026): C hot paths

- **Luck test switches (`src/luck.c`):** `luck_forced()` (TOC_LUCK_ROLLS) and `luck_skill_rescue()` (TOC_LUCK_RESCUE) read their environment variable once, on the first call, into a static, as `test_tick_pulses` in `update.c` does. Tests set both before boot and nothing in `src/` calls `setenv`/`putenv`, so a running game sees the same values. A test that wants a different value must start a new game.
- **`skill_lookup()` memo (`src/magic.c`):** the old linear scan is `skill_lookup_scan()`, and `skill_lookup()` keeps its answers in a 4096-slot open-addressing table keyed by the name after `LOWER()` on each letter. The scan's answer depends only on that folded name (`str_prefix` and the first-letter check both compare `LOWER`'d letters), and `skill_table` is `const`. So prefix semantics are unchanged: an earlier skill whose name starts with the query still wins, and any name the memo has not seen runs the scan. It is bounded because CAST passes player-typed names. Names of 40+ characters always scan, misses stop being stored at 1536 entries, and nothing is stored past 3072. Measured outside the game (341 names): 117 ns a scan, 11 ns a memo hit. Checked equal to the scan on every prefix of every skill name in three letter-cases (11,463 queries). Callers need no `static int sn` caches for speed any more, but the existing ones (`dungeon_unique.c`) are harmless.
- **Web admin queue (`src/comm.c`):** `game_loop_unix` calls `process_web_admin_queue()` once a second (every `PULSE_PER_SECOND` passes, starting on the first pass) instead of every 250 ms pulse. Every writer (tests, `toc-deploy`, `toc_common.sh`, the web admin) already waits seconds, so the most an action waits goes from 0.25 s to 1 s.
- **`memguard_sweep()` skip: not done.** A "nothing released since the last clean sweep and the quarantine is empty" skip would not be equivalent. The sweep also catches things that involve no release into quarantine: a stand-in's address kept after `mem_standin_end` (a block that was never ours reads as freed), a field written raw without `SET_*_REF` (logged and counted as "unverified"), a stale pointer copied into a swept field from somewhere unswept, and the `MEMCHECK SELFTEST REUSE` case (`memtrack_forget` + `memtrack_alive`, no release; `test_memory_serials` expects the next sweep to catch it). The sweep also retires the self-test mobile, reports leaked stand-ins, and refreshes MEMCHECK's live counts. `src/recycle.c` is unchanged.

## Performance pass (Dec 4, 2026): web admin

Answers are unchanged (same JSON and HTML); only where the work runs and how often it is redone.

- **Off the event loop:** `/api/logins` (body now `login_history()`), `/api/players` (`player_names()`) and `/api/player/{name}` (`parse_player_file`) run through `asyncio.to_thread`. They read logins.tsv and every save file on the loop and held up the `/client` WebSocket. `/api/dungeons` and `/api/dungeons/report` already used `to_thread`.
- **Stamp caches, `(st_mtime_ns, st_size)`, helper `file_stamp()`:**
  - `parse_login_journal` keeps its last parse (`_LOGIN_JOURNAL_CACHE`). Every caller gets a new list, but the row dicts are shared: read them, never change them. `players_online` (the status snapshot) uses the same cache.
  - `player_playtime_totals` caches per save file (`_PLAYTIME_CACHE`, path to stamp and record, `_read_playtime_record`). Files gone since are dropped. Each caller gets copies.
  - `dungeon_overview` (`_DUNGEON_OVERVIEW_CACHE`) keys on its six files (switch, tuning.dat, tuning.live.dat, dungeon_runs.txt, dungeon_top.txt, log/dungeons.tsv), the limit and the UTC day, because the "today" counts depend on the day.
  - `dungeon_report` (`_DUNGEON_REPORT_CACHE`) keys on tools/dungeon_report.py, log/dungeons.tsv and every log/dungeons/*.tsv. Each run file costs one stat, not a read. An `available: false` answer is not kept.
  - The caches are single tuples or dicts replaced whole, never changed in place. Worker threads read them unlocked, and a lock orders the writers. A stamp is taken before the read, so a write during the read leaves the cache a stamp behind and the next call reads again. An unreadable file is never cached.
- **GZip:** `GZipMiddleware(minimum_size=GZIP_MINIMUM_SIZE=1000, compresslevel=GZIP_LEVEL=5)`. The Caddyfile has no `encode`, so nothing compressed before. /api/objects goes from 2.9 MB to 0.39 MB and /api/rooms from 3.7 MB to 0.64 MB.
  - Compression runs on the event loop, about 50-70 ms for a 3 MB answer at level 5. Level 9 is only about 6% smaller and takes up to twice as long. Level 1 is a little faster but about 25% larger.
  - It must be added *before* the `@app.middleware("http")` security-headers layer so it sits inside it. That BaseHTTPMiddleware re-streams every body, and outside it GZip compressed even 20-byte answers.
  - WebSockets (`/ws`, `/ws/logs`, `/ws/events`) are not "http" scopes and pass through. The site has no SSE or streamed answers, and Starlette skips `text/event-stream` anyway.
- **Tests** in `tests/test_webadmin_api.py`:
  - `test_login_journal_and_playtime_reads_are_cached_by_stamp`
  - `test_login_and_player_routes_read_disk_in_a_thread`
  - `test_dungeon_pages_are_cached_by_their_files_stamps`
  - `test_large_answers_are_gzipped_and_websockets_are_untouched`

  They use `os.utime(ns=...)` so a same-size rewrite always gets a new stamp, however coarse the clock is.

## CI reliability, phase 1 (Dec 4, 2026)

- **Pinned Python packages.** `ci-constraints.txt` pins every package, direct and
  transitive, that `webadmin/requirements.txt` and `scripts/requirements.txt` resolve to
  on Python 3.12 / Linux. CI (quick, tests, tests-serial), `scripts/prepush-linux.sh`,
  `docker/Dockerfile`, `deploy/toc-restore` and `scripts/toc_native.sh` install with
  `-c ci-constraints.txt` (the last two fall back to the ranges, with a warning, on a
  Python the pins do not fit). The requirements files stay ranges for people and
  Dependabot. **Refresh with one command** (needs Docker), then commit the file:
  `scripts/ci/refresh-constraints.sh`. A Dependabot bump past a pin fails CI's install
  until the refresh is run in its PR -- that is the point. Why: Validate 47388068088,
  opentelemetry-api 1.46 broke every FastAPI request with no change of ours.
- **Dashboard request smoke.** The quick job runs `scripts/ci/web_smoke.py`: real
  requests through FastAPI and every middleware, seconds after install, so a broken
  dependency set fails there and not in every web test of every shard.
- **Doc contracts.** `scripts/ci/classify.py`'s `doc_contract_modules` no longer does a
  substring search. A test module is a contract for a document only when its code reads
  the repository's copy: a string that is the whole repo-relative path
  (`read("wiki/x.md")`), or a join from `ROOT`/`REPO`/`REPO_ROOT` (or a name assigned one).
  Comments, docstrings, dict keys (fixture repos) and joins from a temp dir do not count.
  Name throwaway fixture files however you like now, AGENTS.md included.
- **In-job retry.** `scripts/ci/run_tests.py --retries N` (CI passes 1 for normal, serial
  and sanitizer shards; 0 locally, or `TOC_TEST_RETRIES`). A failed or errored module runs
  again at once in the same job. A pass on retry counts, but the record keeps `retried`,
  `attempts` and `first_failure`, the failed attempt's log stays as
  `logs/<module>.attemptN.log`, and the step summary and the deploy gate's summary list it
  under "Flaky modules (passed on retry)". Never retried: a timeout, a cancel, or any
  module whose record, log or artifacts show a sanitizer report (the gate also refuses a
  retried record whose first failure names one).
- **Job-level re-runs only for setup faults.** `scripts/ci/rerun_flakes.py` re-runs a failed
  shard once (was twice), and only when every failed shard failed in a setup step
  (checkout, install, a download). A failed, hung or cancelled test step is never re-run:
  its modules already had their retry.
- **Local pre-push hook.** `git config core.hooksPath .githooks` once per clone. Before a
  push it runs, in a few seconds, `git diff --check` and `scripts/check_changes_entry.sh`
  over what the remote lacks, and `tests.test_ci_classify` when `tests/` or `scripts/ci/`
  changed. Skip once with `git push --no-verify` or `TOC_SKIP_PRE_PUSH=1`.
- **test_balance_cache's hang.** Its wait for the parse is bounded (10 s), and a request
  that ends before the parse starts fails the test at once with its own error instead of
  sitting until the 1,200 s module timeout (CI run 47383976688).

## CI speed, phase 2 (Dec 4, 2026)

- **Fast input for tests: opt-in (`LiveMud(fast_input=True)`).** The game loop sleeps out
  each 250 ms pulse, so a test's command waits up to a pulse to run. A world started with
  `fast_input=True` (it sets `TOC_TEST_FAST_INPUT=1`) waits in `src/comm.c`'s `loop_stall`
  on `select` instead, and runs a complete line the moment it arrives
  (`loop_run_commands(TRUE)`: a lagged player still waits the lag out). Between pulses it
  never calls `update_handler`: rounds, ticks, lag and every world update keep the wall
  clock's pace -- only the reply comes sooner. **Off by default, on purpose.** A real game
  never runs two of one connection's commands without a pulse between them; with fast
  input on for every test world, 9 of 167 modules failed on exactly that (a deferred
  corpse write landing two to a pass, a dungeon begun and cleared inside one second, a
  close the guard counted before the test read the log). On only in the seven long-pole
  modules that pass with it: `test_ability_review_dec2`, `test_tutorial`,
  `test_password_scenarios`, `test_player_file_refusal`, `test_holiday_lifecycle`,
  `test_hyrule_guardian_keys`, `test_review_nov22`. Opt a module in only if it is long and
  passes with it, and never in a test that needs a pulse between one client's commands
  (use `advance(staff, pulses=1)` there instead). The caller's environment never turns it
  on (`live_mud.py` drops the variable), and `tests/test_test_clock.py`'s
  `FastInputNeverInProductionTests` fails if anything outside `src/comm.c` and `tests/`
  names it, if it is on by default, or if `loop_stall` ever calls `update_handler`.
- **What fast input turned up, fixed for every mode.** `dungeon_complete` records a clear's
  time as at least one second: `dungeon_best` 0 means "never cleared", so a clear inside
  one wall-clock second left Hard mode shut. `test_connection_guard` reads the log before
  its last client hangs up (that hang-up is a strike of its own), and
  `test_review_dec4_core`'s MSSP test lets the probe after the pause be refused: both had
  only passed because the server was slow to notice a close. `run_tests.py`'s
  `kill_group` takes EPERM from an empty process group (macOS) as "nothing left", as it
  already took ESRCH. Write tests that assert on what happened before a close you are not
  testing, and never count on the server being slow.
- **Waits are game time, not sleep.** `test_hyrule_guardian_keys` (Ganon's phase) and
  `test_review_nov22` (iron skin wearing off) used `time.sleep(6)` and 240 s wall-clock
  polls. They now boot `LiveMud(clock=True)` (the wall clock still runs the world) and
  wait with `advance(staff, pulses=24)` / `advance(staff, ticks=1)` -- exact game time,
  run at once. Use that pattern, not sleep, for anything that waits for a pulse or a tick.
- **CMake is its own job.** The strict C17 CMake build and world load moved out of `build`
  into `build-cmake`, which runs beside it; `deploy-gate` needs it, and `gate.py` counts
  it under "build".
- **Unmeasured modules are guessed high.** A module with no entry in
  `tests/ci_durations.json` used to plan at the median of the measured ones (52 s).
  `run_tests.py`'s `estimate` now guesses a module whose source boots a server
  (`LiveMud(`, `find_binary`, `TOC_SERVER_BINARY`) at the 90th percentile of all measured
  modules, and any other at the 25th, so a new live module no longer piles onto a shard
  and makes it the long pole (Validate 47383634040: 90 unmeasured modules took 14,176 s).
- **Durations refresh.** After a full CI run on main, with an authenticated `gh`:
  `gh run download RUN_ID -p 'ci-durations*' -D /tmp/durations && python3 scripts/ci/refresh_durations.py /tmp/durations`,
  then commit `tests/ci_durations.json`. The artifact download needs a token; the
  public API does not serve it.
- **Considered and skipped.** Symlinking the read-only `.are` files in LiveMud saves about
  20 ms a boot (copying takes 50 ms, links 29 ms), about 20 s a run, and a test that writes
  an area file would write through into the repository: not worth it. Skipping `pip` on
  shards with no web tests: every shard plan has web modules, so no shard would skip.
  A shared server per module: a boot is 0.3-0.4 s, so it would save seconds and cost
  isolation between tests.

## Pushing without breaking main (Dec 4, 2026)

Three of Dec 4's red Validate runs were checks nobody ran before pushing: a source check
on `src/fight.c` (`test_new_abilities_stage3b`), a source check on `src/comm.c`
(`test_review_dec4_core`), and a Linux-only deploy test (`test_deploy_rollback_identity`,
which skips on a Mac). The pre-push hook now runs them.

- **Turn the hook on in every clone you push from:** `git config core.hooksPath .githooks`.
  The push loop rebases first, so the hook checks your commits on top of everyone
  else's: the integration check comes free.
- **What it runs**, besides whitespace, the changes entry and `test_ci_classify`:
  `scripts/ci/affected.py BASE HEAD` lists the test modules that read what you changed --
  any module whose source names a changed file as a whole quoted string (`"fight.c"`,
  `'toc-auto-deploy'`; `act_comm.c` is not `comm.c`, and a comment is no read), the
  modules `classify.py` picks for docs and the dashboard, and changed test modules. They
  run with `TOC_SKIP_LIVE=1`: every live test skips (`skip_reason()` and `LiveMud` both
  honour it), so only source checks and other server-free tests run -- under a minute for
  a `fight.c` change (93 modules). Of those, the Linux-only ones (`flock`, `rsync`,
  `unshare`) run in `scripts/prepush-linux.sh --only ...`, also with `TOC_SKIP_LIVE=1`
  (the script passes it into the container), when Docker is running; without Docker the
  hook warns and goes on.
- **Skips:** `TOC_PRE_PUSH_QUICK=1` skips the module runs; `TOC_SKIP_PRE_PUSH=1` or
  `git push --no-verify` skips the hook. CI never sets `TOC_SKIP_LIVE`, and its gate fails
  any skip `tests/ci_allowed_skips.json` does not name, so a leaked switch cannot turn CI
  green (`tests/test_ci_affected.py` holds both).
- **A Mac-only red, gone:** `test_audit_saves`'s rsave/resetpwd test needs `/dev/full`
  (the reply it checks comes after a failed write, not a failed open) and now skips
  without it, as `test_audit_leads` already did. A local run that is red only on a Mac
  teaches people to ignore red; mark such a test `skipUnless` with the reason, and let
  Linux CI run it.
- **Considered and not done:** cancelling an in-progress Validate when a newer push
  lands. GitHub already keeps only the newest pending run, so every run finishes and the
  newest runs next; cancelling would let pushes closer together than a run's length
  (about 27 minutes) cancel each other forever, and nothing would pass the gate or
  deploy. Shorter runs (CI phase 2) are the fix for the wait.

## Combined Gemini/Codex review fixes (Dec 4, 2026)

- **`test_new_abilities_stage3a` escape test flake: a fatality.** In Validate 47431680571
  the thief's bout read `Fighting: (none)` right after `kill troll`. Repeated local runs
  (24, with diagnostics) caught it: the aggressive fixture troll engages the thief,
  `aggrostab` (about 47% at these levels) makes the thief backstab, and with fatality at
  100 each backstab is a 5-7% instant kill of the 55,000-hp troll. `stat mob troll` then
  falls through to the world and reads a magma troll in the Ashen Wastes. The bout now
  sets the heroes' fatality to 1 (a 0% chance), and `fighting()` checks the vnum it read,
  failing with the staff's room and the KILL reply instead of a wrong troll's "(none)".
  STAT, `get_char_world` and friends look in the room first, then the whole world:
  a test that reads a mob by keyword should check it read the right one.
- **`loop_stall` (fast input only):** a lagged player's held line (`incomm`) with more
  input behind it woke the select at once, every time, until the pulse -- 2.9 s of CPU in
  3 s, measured. Held descriptors are no longer watched for input. Output with no command
  behind it (a new connection's greeting) is written when the socket takes it: time to the
  greeting fell from a 112 ms median to 0.3 ms. A SHUTDOWN typed between pulses ends the
  wait. `tests/test_test_clock.py` `FastInputLiveTests` holds the spin.
- **`loop_run_commands`:** after `nanny` or a command, `desc_is_live( d )` before touching
  `d`: a wrong password's last try or QUIT has released it.
- **`run_tests.py`:** each attempt starts with no `<module>.json`; a retry that crashed
  used to report the first attempt's record. CI also uploads the first attempt's log and
  artifacts of a module that passed on retry (`retried-*`, on a green job); before, the
  evidence of a flake was only the assertion line.
- **Dungeon auto-balancer:** runs are matched on the effective tuning's hash, from the
  game's own `--dungeon-tune-check`, as well as the version; a value-only edit of
  tuning.dat (d9a21d0f6 kept version 16) used to pool runs from before and after it.

## Dungeons: healing rooms, Hermie's rescue, longer runs (Dec 5, 2026)

Full write-up: wiki/dungeon-design.md section 14. In short:
- **One healing room a floor**, `DFEAT_HEALING`, drawn by `dheal_pick` (dungeon_rules.c, own stream `DRNG_HEAL`) from the plain rooms among the nearest 15% by steps from the entry. A new feature value rather than a flag, so every placer that takes plain or listed rooms leaves it empty. A new placer must skip it too: check `dungeon_floor_open_rooms`, the `eligible` list in `dungeon_make_floor`, and `dev_walkable`/`dev_plain_room` in dungeon_events.c. Both regen flags; spring 39806, basket 39807, bread 39808 (dungeon.are); map `H`; DUNGEON STAT prints `Healing room <vnum>.`.
- **`rest_room_ok` refuses every dungeon room** before the regen-flag test, so a healing room banks no rested XP.
- **Hermie's rescue** runs each combat round (`dungeon_hermie_round`, update_round) in standard runs only (not hard, `dungeon_run_tier()==0`). Triggers: under 25% HP, `HERMIE_FLEES` (3) flights on the floor (`dungeon_note_flee` from do_flee), a death in the run, or a floor open over 30 minutes. Once per member per floor; never while asleep. Haste and sanctuary capped at 10 ticks. Logged as a `hermie` row. Live tests: `TOC_NO_DUNGEON_HERMIE` is set by live_mud.py; pass `extra_env={"TOC_NO_DUNGEON_HERMIE": None}` to enable her.
- **Tuning version 17**: limit_normal 120, limit_hard 140, nightmare limit 130 / limit_min 90, role.hp mini 2.0; the C defaults match. Tests: tests/test_dungeon_healing_hermie.py, plus `test_healing_room` in tests/test_dungeon_rules.c (1000 seeds x 4 floors).

## Dungeon ambushes kept off the start (Dec 5, 2026)
- `event.room ambush_near 3`: no ambush is rolled within 3 steps of a floor's entry (`dev_steps` in `src/dungeon_events.c`, breadth first by compass ways). `event.size ambush_solo 1 2`: a run with one member inside meets 1-2 ambushers, not 2-4 (the `kind=ambush` row's `party=`).
- Still tuning version 17 (fields added to existing rows, as champion_first was). `devent_builtin_rows` must match tuning.dat (test_dungeon_events checks it). DUNGEON EVENTS prints `ambush room <vnum>, <n> steps in`.
- Tests: tests/test_dungeon_events.py (placement live test checks the steps; the solo encounter expects 1-2).
- Same day: `src/changes.c` CHANGES_MAX was 400 and load_changes stopped there silently, so the 401st entry in area/changes.dat went unread. Now 2000, with a bug line if reached; test_changes checks the file stays under half the cap.


## Normal dungeon deaths and the warding shrine (Dec 6, 2026)
- Cause: Normal deaths were all to 2-3 creatures at once. Trash blows were the world's median up to level 20 but about 2x it at 49-55 (the loader raises mob damroll to >= 3/4 level; compare with that, not raw .are dice).
- Normal only (not hard, tier 0): trash blow capped at `dummy_typical_blow(level)` (dummy.c, median within a level) x `DUNGEON_TRASH_WORLD_BLOW` x dmg_mult in `dungeon_mob_new`.
- Warding shrine obj 39809 (`OBJ_VNUM_DUNGEON_WARD`, fixture) in each Normal floor's entry: DUNGEON SHRINE = haste+sanc 60 ticks (was 30), once per member per floor (`ward[]`); `dungeon_ward_notice` tells arrivals (dungeon_move + move_char).
- Solo Normal: no ambushes (`dev_solo_normal`); event groups via `dev_size` with `event.size solo 1 2` (1 before floor 4, max 2 from floor 4); `dungeon_waits_turn` in `multi_hit` makes extra dungeon creatures hold blows on floors 1-3.
- Staff test runs (`run->test`) are exempt from the solo rules so every event still shows at full size.
- Don't add fields to main tuning rows casually: they are required, and an old `tuning.live.dat` would then fail to load. `event.*` rows layer per field and are safe.
- Tests: tests/test_dungeon_ward.py. Design notes: wiki/dungeon-design.md section 15.

## Caddyfile follows the repo (Dec 6, 2026)
- `deploy/windows-vm/Caddyfile` now reaches the host on its own: `toc-caddy-sync` (validate, keep `Caddyfile.previous`, install, `systemctl reload caddy`, put the old one back if the reload fails) runs from `toc-deploy` after a healthy deploy and from `toc-auto-deploy` on every run (build tree at the live commit, under the deploy lock). It does nothing if the file is unchanged or Caddy isn't set up/active (toc-web-proxy not run, or rolled back). It never touches Caddy's certificate storage.
- Merged with this: `key_type p384` (PR #91) for Chrome's March 2027 change. Existing P-256 leaf certificates switch at Caddy's normal renewal (about 30 days before expiry); don't delete storage or revoke to force it.
- Tests: tests/test_caddy_sync.py.

## Normal dungeon finishable alone (Dec 6, 2026)
- No boss had ever been killed. Test-world fights (synthetic level 10/14 monk, a player's toughness, one at a time): trash fine; guardian left a full-hp monk at 1 hp unwarded; the boss (6x hp, 1.5x curve blow, 1/2/3 affixes) killed him warded or not.
- Normal only (`!run->hard && tier 0`, `dungeon_mob_new`): boss hp x `DUNGEON_NORMAL_BOSS_HP` 0.4 (2.4x a creature, guardian 2x); guardian and boss blow capped at `dummy_typical_blow` x `DUNGEON_NORMAL_BIG_BLOW` 1.15 x dmg_mult (x strong affix); boss affixes 0 below level 20, max 1 from 20 (`DUNGEON_NORMAL_AFFIX_LEVEL`, after `dboss_affix_roll`; staff test runs keep the count); ward 60 ticks.
- Result: warded level-14 monk beat the boss 5/5 with 47-86 of 150 hp left. Level 51 Normal boss 25,650 -> 10,260 hp, blow 190 -> 67. Hard unchanged.
- Constants, not tuning rows (`role.*` rows are shared with Hard; new main-row fields break old `tuning.live.dat`). Tests: tests/test_dungeon_ward.py (BossSourceTests, BossLiveTests). Design: wiki/dungeon-design.md 15a.

## Auto-deploy waits out the state sync's lock (Dec 6, 2026)
- `toc-state-sync` holds `/run/toc-deploy.lock` shared (`flock -s 8`) for a few seconds of most minutes while players are on; `toc-auto-deploy` took it with `flock -n` and skipped the tick ("a deploy is already running") whenever it landed there: 10 ticks in 3 days, and the two right after the Dec 6 deploy held back the Caddyfile sync. Now `flock -w ${TOC_AUTO_DEPLOY_LOCK_WAIT:-30}`. Test: test_auto_deploy `test_a_state_syncs_moment_on_the_lock_is_waited_out` (Linux only: needs flock).

## Website Accounts & Player Portal (Dec 6, 2026)

- Built from Antigravity's three-stage design, rewritten with fixes. Full
  reference: `wiki/website-accounts.md`.
- **Accounts DB** is SQLite at `/var/lib/toc/accounts.db` (toc-web's
  StateDirectory); `webadmin/.state/` locally (gitignored). Backed up to
  `/var/backups/toc/accounts-*.db` every 6 h. Never put it where
  toc-state-sync copies files.
- **Stale links**: a character link stores a fingerprint of the save
  file's `Pass` hash. A password change in game or a website reset by email
  makes it stale, which blocks Armory, Play and website admin. Keep that
  rule in any new feature that acts as a character.
- **Website admin** = `is_admin` flag AND a current link to a level 60+
  character, for as long as that sign-in lasts (the 12 h limit on
  `admin_active` was dropped by the owner, Dec 7, 2026). Don't widen it
  further.
- **WEBLOGIN** (`src/comm.c`): only after a loopback PROXY header, only
  with this boot's `area/.weblogin.secret`. A `d->web_ticket` descriptor
  must never return to the name prompt and take another name.
- Email links use `TOC_PUBLIC_URL`, never the Host header.
- Tests use synthetic names (Zyquorin, Vexmarra, Ostrelune, Quillabeth,
  Brindlewick, Tessaravin) and hashes made in the test.

## Website staff follows the linked character (Dec 6, 2026)

- The dashboard no longer has an admin token box. A website account's staff rank is the game rank (`get_trust`: creator 72, immortal trust capped at 71, else level) of its highest current linked character, while its email is confirmed, it is not blocked and the sign-in is under 12 hours old. `webadmin/accounts.py` (`staff_rank_from_save`, `_serialize_user`); there is no admin flag to set.
- `STAFF_PERMISSIONS` in `webadmin/server.py` maps each page/action to a rank; `require_rank(n)` gates routes; `/api/auth/me` returns `staff_rank` and `permissions`. Keep the ranks equal to the matching `src/interp.c` command levels -- `tests/test_web_staff_ranks.py` enforces it. The page hides views by `VIEW_PERMISSION` / `data-perm` (`webadmin/static/app.js`).
- Web commands run as a stand-in at the sender's rank: queue line `command_as|<id>|<label>|<rank>|<cmd>` (rank 60..72), `comm.c` `run_web_command`. `web_actor` makes `is_staff` true and, at 72, `is_creator`; `web_command_refuses` blocks switch/snoop/return/quit/delete/password/remort. Output is captured from `write_to_buffer` into a static 60 KB buffer (not `alloc_mem`: its largest block is under 32 KB) and written to `area/webcmd/<id>.txt`, which deploy and state sync exclude. Live test: `tests/test_web_command_live.py`.
- `WEB_ADMIN_TOKEN` (header) and the loopback unlock still act at creator rank, for scripts and local work.

## WHERE CORPSE and the dungeon death message (Dec 6, 2026)

- `where corpse` (any word starting `corps`) lists the player's own `ITEM_CORPSE_PC` objects anywhere in the world (owner field, or the name `<Name> corpse` for a WANTED death), naming the dungeon and floor via `dungeon_room_where()` (`act_info.c` `where_corpses`, `dungeon.c`).
- A player's death inside a run now tells them their corpse stays there, DUNGEON RETURN takes them back, and where the corpse goes when the party moves on (their floor's start) or the run ends (the Warden's Hall) (`dungeon_death`). Help DEATH and WHERE say the same. `tests/test_dungeon_core.py` checks it.
- `tests/test_changes.py` now matches an entry's last 90 characters (`TAIL`), not 50: two entries ending in the same 50 made one count as the other.

## timesofchaos.com login notice (Dec 6, 2026)

- `web_notice_login` (`src/changes.c`, called in `comm.c` right after `update_alert_login`) shows a small box pointing at the website's accounts, Armory, Play button, board and Help & Bugs. Every character, new ones included, sees it at its first `WEB_NOTICE_TIMES` (3) logins, then never; the count is `pcdata->web_notice`, saved as `WebNotice` (`save.c`). Nothing to clear, no command.
- HELP WEBSITE (`area/commands.are`) has the details; HELP ACCOUNT points to it and still opens "There are no accounts here in the game" (`tests/test_help_keywords.py` expects that phrase). After adding a help page run `tools/help_audit.py --write-keywords`.
- Live test: `tests/test_web_notice.py`.

## Mudlet dungeon autopilot (Dec 6, 2026)
- `tools/mudlet-autopilot/` is a Mudlet package (`ToCAutopilot.xml`, built by `build.py`) that plays the logged-in character through the random dungeons on its own, so the owner can watch a real run. Start it with `ap start`; `ap` lists the commands. Owner's test mortal: Astarte.
- `autopilot.lua` is the brain. It is pure Lua 5.1 with no Mudlet calls, fed GMCP (`Room.Info`, `Room.Chars`, `Char.Vitals`, `Char.Target`, `Dungeon.*`) and text cues. `mudlet_glue.lua` wires it to Mudlet; `harness.lua` drives it over pipes.
- It leans on game behaviour; if any of this changes, update `autopilot.lua` and its spec:
  - Every dungeon enemy answers to FOE.
  - DUNGEON's status lines (cooldown minutes, "The boss is slain", "You are out of it").
  - After a death, `Dungeon.End` comes before the KILLED line, and the character lies resting in 4216, so DUNGEON RETURN needs `stand` first.
  - The "Found for you:" / "Upgrade:" lines.
  - DUNGEON's "(n/n cleared)": the stair is open, go straight down.
  - AUTOLIST's `autoloot OFF` / `autogold OFF` lines (AUTOLOOT and AUTOGOLD toggle, so it never sends them blind).
  - The backstab refusals in `fight.c`: a thief opens with `backstab foe` (class from `Char.Status`), and falls back to `kill foe` on these.
  - Normal floors have a warding shrine at the entry and Hard/Nightmare don't (`dungeon.c`). The bot sends DUNGEON SHRINE on arrival, before Dungeon.Map says which room is the entry.
  - Casting reads SPELLS (`do_spells` in `skills.c`: `Level %2d:` rows of `%-18s  %3d mana  `, `n/a` when not reached), the `Char.Affects` names, and CAST's refusals in `magic.c` ("You don't have enough mana.", "You don't know any spells of that name", "You lost your concentration."). Its spell lists name spells as `const.c` does; it avoids room-wide spells, which would hit the dungeon's friendly NPCs.
- `tests/test_mudlet_autopilot.py` runs `tests/autopilot_spec.lua` and `build.py --check` every time. With `TOC_AUTOPILOT_LIVE=1` it plays a synthetic mortal in a disposable world: floor 1 and down by default, `TOC_AUTOPILOT_FLOORS=99` for a whole run. It's slow, so it's off in CI.


## Dungeons: more experience in Hard and Nightmare (Dec 6, 2026)

- Owner: "increase the default xp in the hard and nightmare dungeons on a reasonable amount". `area/dungeon/tuning.dat` (still version 17): `xp.run.levels hard` 4.9 -> 5.75 (1.25x Normal), `xp.run.hero hard` 11400 -> 13300 (1.4x), new rows `xp.cap.hard 6.25` (Hard's own levels-a-run cap; Normal keeps `xp.cap.levels 5`) and `xp.nightmare per 0.03 cap 1.3`. The built-in defaults in `src/dungeon_rules.c` match (tests/test_dungeon_rules.c memcmp), and so does the tuning block in `wiki/dungeon-design.md` (tests/test_dungeon_core.py).
- `src/dungeon.c`: `dungeon_xp_factor(run)` (1 + per x tier, capped; 1 with no tier) multiplies a kill's offered experience before the 100-XP floor; `dungeon_xp_cap(run)` (Hard or Normal cap x that factor) replaces `tune.cap_levels` in the cap/taper, the rested check, DUNGEON STATUS and the Oracle line. The kill's gap still subtracts Hard's and the tier's creature levels. Quest points stay tier-free (tests/test_dungeon_tiers.py).
- `tools/dungeon_report.py`: autotune limits for hard are 4.4-6.2 levels and 9100-15400 hero XP; `levels_band(mode)` gives Hard 4.4-6.25 and Nightmare up to 1.3x that.

## Website character wizard, prompt builder & game password reset (Dec 6, 2026)

- **Single source of truth for creation tables**: `merc --dump-creation-data` (`src/web_char.c`, `make creation-data`) prints compiled `pc_race_table`, `race_table`, `class_table`, `class_race_refusal`, `skill_table`, `group_table`, alignments, `prompt_codes` (`src/act_info.c`), `col_table` (`src/color.c`), and default options as JSON into `webadmin/static/data/creation.json`. Hand-written flavour lives separately in `webadmin/static/data/creation_flavour.json`. `tests/test_creation_data.py` fails if the committed JSON disagrees with the binary or `act_info.c`.
- **Shared creation path**: `char_create_name_is_npc`, `char_create_apply_race`, `char_create_apply_sex`, `char_create_apply_class_skills`, `char_create_finalize_level1`, and `char_create_send_welcome` (`src/web_char.c`) are called by both `nanny()` (`src/comm.c`) and `web_create`, producing byte-identical player files apart from timestamps, identity/serial, password salt, and rolled luck. `web_create` sets `pcdata->web_welcome` (`WebWelcome 1` in `save.c`) so the character sees `NEWBIE INFO` and `[Mudlet]` on first login and clears the flag immediately.
- **Queue actions & payload encoding**: four narrow queue actions in `process_web_admin_action` (`src/comm.c` -> `src/web_char.c`): `web_create`, `web_options`, `web_prompt`, and `web_password`. Each line is `<action>|<32-hex id>|<lowercase hex payload>` where the decoded payload is ASCII `key=value\n` lines including `expires=<epoch>` (refused by `web_payload_expired` once expired, and `|` / control chars / non-ASCII never enter `area/webadmin.queue`). `web_options` validates atomically before mutating online characters; `web_prompt` shares `prompt_store` (`src/act_info.c`). Results return as JSON (`{"ok":true}` or `{"ok":false,"error":"..."}`) in `area/webcmd/<id>.txt`, already excluded from `toc-deploy` and state sync.
- **No plaintext passwords on disk**: `webadmin/char_api.py` hashes in-game passwords with SHA-512 crypt (`mudpass.make_sha512_hash`) before queueing. `web_pwdhash_valid` in C strictly requires `$6$` format (rejecting plaintext, DES, legacy `.8` salts, and tildes). Secrets are wiped from stack buffers and never logged.
- **Stale-link & ownership rules**: `GET /api/create/data` is public read-only (returning quota/verified fields when signed in); all other routes in `webadmin/char_api.py` sit behind `require_user` (session + same-origin) with per-account and per-IP rate limits. `POST /api/create` validates name format locally first, requires a verified email, and counts only successful creates against a SQLite-backed daily cap (`character_creations` table, `TOC_WEB_CREATE_DAILY_LIMIT`, default 3), auto-linking on success. `POST /api/account/characters/prompt` (capped at 25, skipping stale links uniformly for `"all"` and explicit lists), `POST /api/account/characters/{name}/options`, and `POST /api/account/characters/{name}/password` refuse unlinked (403) and stale links (409 `STALE_LINK`). Password reset requires re-entering the website password (401 on mismatch, with per-account, per-account+IP, and per-character limits), refuses online characters in game, updates the link fingerprint for that account only (`AccountStore.update_character_fingerprint`, tolerating concurrent unlink), and emails a notice via `mailer.send_character_password_changed_email` only when the account email is verified.
- **Frontend**: `webadmin/static/wizard.js` (`#create-view`), `webadmin/static/prompt-builder.js` (`#prompt-view` + embedded wizard step), and `#reset-char-pwd-dialog` in `portal.js`/`index.html`, styled for both dark and light themes in `theme-dragon.css`.
- **Tests**: `tests/test_creation_data.py`, `tests/test_web_char_api.py`, `tests/test_web_char_live.py`, and `tests/test_webadmin_ui_review.py`.

## Dungeon balance pass (Dec 6-7, 2026)
- Draughts: `dl_roll_consumable` (dungeon_loot.c) drops a consumable 45 times in 100 (`loot.trash.extra consumable`), mostly healing and mana draughts. A draught's `value[4]` (DRAUGHT_HEAL/DRAUGHT_MANA, dungeon.h) makes `do_quaff` call `dungeon_draught_quaffed`, which gives back `loot.draught restore` (30) percent of max hp or mana on top of the spell. The merchant's and the Warden's healing draughts carry DRAUGHT_HEAL too.
- Sleep: `room_regen_factor` (update.c) doubles regeneration asleep in any dungeon room and makes it six times in a floor's Healing Room (which has both regen flags); elsewhere a regen room is still twice.
- Creature hit points: `dscale_level_taper` (dungeon_rules.c) tapers them from level 30 (unchanged) to 50+ (trash 0.55, guardians and bosses 0.70); Hard alone uses `DSCALE_HARD_SOLO_HP` (1.1) for hard.hp. Evidence: a level 53 thief of median gear took 60-85 s per ordinary fight and up to 7 minutes per guardian (log/play.tsv, runs 13-16).
- DUNGEON ENTER is DUNGEON START.

## TLS player port live (Dec 7, 2026)
- `timesofchaos.com:9443` (Mudlet Secure) is live: nginx stream (`/etc/nginx/toc-stream.d/toc-tls.conf`, from `deploy/windows-vm/toc-tls.conf`) terminates TLS 1.2/1.3 and sends PROXY v1 from 127.0.0.2 to the game's loopback backend `127.0.0.1:9002`. Port 9000 is unchanged.
- Host config: `/etc/toc/game.env` (root 0600, read by `toc-game.service` via `EnvironmentFile=-`) holds `TOC_TLS_BACKEND_PORT=9002` and `TOC_MSSP_TLS_PORT=9443` (MSSP sends `TLS 9443`). Changing it needs a game restart.
- Certificates are Caddy's, copied by `toc-tls-cert-sync` (daily timer, fingerprint change only, rollback on failure); `toc-tls-check` (daily) reports health. Ubuntu's default nginx site is disabled (Caddy owns 80/443); `toc-tls-setup --rollback` undoes the nginx side.
- Installing nginx on a host where Caddy holds port 80: block service start during `apt-get install` (temporary `/usr/sbin/policy-rc.d` that exits 101), or the package's postinst fails to start nginx and dpkg errors.
- Firewall: iptables INPUT ACCEPT for TCP 9443 sits before the final REJECT (saved with `netfilter-persistent`), and the OCI security list allows TCP 9443.

## Dungeon.Status and the Mudlet floor strip (Dec 7, 2026; package 1.5.25)
- From the play logs: a new player typed `dungeon` after nearly every kill (about 130 times in an hour) to read "(a/b cleared)"; another hunted for their corpse twice.
- `dungeon_gmcp_status` (`src/dungeon.c`), called each prompt from `comm.c` and on Core.Supports, sends GMCP `Dungeon.Status` only to clients with `Dungeon 1`, only when it changes (`d->gmcp_last_dungeon`, reset in `gmcp_reset_snapshots`). Format: `wiki/game-client-guide.md`.
- Package: `tocMudlet.onDungeonStatus` puts the progress on the strip over the map (`showFloor`) in a dungeon room. A `^You have been KILLED!` temp trigger (killed in `teardown`) records the corpse room; `markCorpse` highlights it when that run's floor is drawn again; `walk corpse` walks there; arriving clears it. Spec: `tests/mudlet_dungeon_spec.lua`; live check in `tests/test_dungeon_mudlet_map.py`.
- Not done: "Found for you: X." prints when a floor is made, while the piece is still on a foe or in a chest, so players type `wear` at once and get "You do not have that item." Rewording it needs the pattern in `tools/mudlet-autopilot/autopilot.lua` updated too.

## Dungeon loot hidden affixes (Dec 7, 2026; package 1.5.26)
- Rare, epic and legendary pieces rolled in `dl_make` (`src/dungeon_loot.c`) carry one hidden affix (`dl_add_hidden`) chosen from a per-class weighted pool for the aimed class (`dloot_aim_class`) and scaled via `dl_standard` / `dl_scaled` by `DLOOT_HIDDEN_PCT_RARE` (0.45), `DLOOT_HIDDEN_PCT_EPIC` (0.70), and `DLOOT_HIDDEN_PCT_LEGENDARY` (1.00) (`src/dungeon_loot.h`). Existing items are untouched.
- Encoding reuses `gsn_socket` (`AffD 'socket'` in `save.c`) with `level = DLOOT_HIDDEN_LEVEL_BASE + apply` (300 + `APPLY_*`), `location = APPLY_NONE`, `modifier = signed_amount`, `duration = -1`, `bitvector = 0`. While hidden it contributes 0 to `affect_modify`, `COMPARE`, `dloot_score`, `dloot_socket_fits`, `dloot_sockets` (`dl_is_head` checks `0..99`), and `REFORGE` (`drn_lines` checks `type == -1`).
- `dloot_reveal_hidden` converts the affect in place to `type = -1`, `level = obj->level`, `location = real_apply`, calls `affect_modify(obj->carried_by, paf, true)` if worn, and prints `"Identifying it awakens a hidden power: %+d %s."`. Called by `spell_identify` (`src/magic.c`, which also covers dungeon identify scrolls via `do_recite`, and `do_cast` allows `spell_identify` on worn items too) and Mirabel Ashgrove's `do_identify` (`src/jeweler.c`, `cmd_table` end in `src/interp.c`, fee `dloot_identify_fee` = `DLOOT_IDENTIFY_FEE_KILLS` (3) * `dloot_kill_value(obj->level)`).
- `do_lore` (`src/magic2.c`) never reveals it and prints `"You sense something more lies hidden in it."`. `dloot_card` prints `"A hidden power waits to be identified."` while hidden. `dungeon_compare_show` and `dungeon_upgrade_line` (`src/dungeon_compare.c`) append `(+1 hidden)` while rating without the hidden affix. `dungeon_item_gmcp` (`src/dungeon_gmcp.c`) emits `"hidden":true/false`; Mudlet package 1.5.26 (`tocMudlet.itemNote`) shows `hidden`. Tests: `tests/test_dungeon_hidden_affix.py`.

## Website Logins page: stale "still connected" rows (Dec 8, 2026)
- `pair_login_sessions()` (`webadmin/server.py`) previously overwrote `open_by_name[name]` whenever a second start row (`connect`/`new`/`reconnect`) arrived for the same character, leaving the earlier session with `ended: None` so the Logins page rendered it permanently as `"still connected"` alongside a later `quit` (e.g., dropping during `CON_READ_MOTD` after `record_login` ran in `src/comm.c`, then reconnecting over TLS; or `new` followed by `connect`).
- `pair_login_sessions(rows, live_count=None)` now closes any superseded open session for the same character as `"reconnected"` (on `reconnect`) or `"no logout"` (on `connect`/`new`), keeping `duration: None`. When any session still remains open at EOF, `login_history()` queries `probe_game()` and closes excess older open sessions beyond the game's MSSP `CON_PLAYING` count as `"no logout"`, matching `players_online()`. Tests in `tests/test_webadmin_api.py`.

## Staff SET SKILL buckets (Dec 8, 2026)
- `do_sset` (`src/act_wiz.c`) and `abilities_sset_mask` (`src/abilities.c`) now support `set skill <name> regular|class|psionics|psi|all [0-100]` (percent defaults to 100) plus `set skill <name> reset` (clears all learned skills to 0), keeping existing skills outside the chosen bucket.
- `sset_playable_skill` requires `1 <= skill_level[cls] < LEVEL_IMMORTAL` and `rating[cls] > 0` for some class and skips dead `gsn_phase`, fixing the old `<= LEVEL_HERO` check that leaked internal `-1` engine skills (`petrify`, `socket`, `set bonus`) and missed level 52–59 hero abilities. `regular` gives mortal (levels 1–50) class/guild/race/weapon skills without psionics, hero-only abilities (Freddy / `>= LEVEL_HERO`), or remort capstones; `class` adds the class's hero-tier abilities; `psionics`/`psi` sets all `is_psionic_sn` powers. Tests: `tests/test_set_skill_modes.py`.

## Salvage bulk quality shorthands (Dec 8, 2026)
- `do_salvage` (`src/jeweler.c`) previously only checked `arg1 == "all"`, so `salvage junk`, `salvage common`, `salvage magic`, `salvage rare`, `salvage junk all`, and `salvage all.junk` fell through to `get_obj_carry` and matched a single piece (or failed) because `dl_keywords` includes the quality word on every dungeon piece.
- Extracted `jeweler_salvage_bulk(ch, jeweler, quality, or_lower)`: exact quality words (`junk`/`common`/`magic`/`rare`) and `all.<quality>` salvage every carried unworn piece of that exact quality; `all <quality>` and `<quality> all` salvage that quality and lower. Worn pieces are never touched (and `salvage <quality>` still tells you to take a worn piece off when you carry none unworn), single-piece matches keep item-specific wording, and epics/legendaries still require `CONFIRM` one at a time. Tests in `tests/test_dungeon_phase2b.py`.

## Identify card and upgrade foresight (Dec 8, 2026)
- `spell_identify` (`src/magic.c`) wakes a hidden affix, then calls `identify_card` (`src/dungeon_compare.c`): a tooltip in COMPARE's style (rules, quality-coloured name, type/slot, item level, damage/armour, bonuses summed a stat a line, use/requirements/weight, COMPARE's verdict for gear via `dq_verdict(ch,obj,true)`). Reader mode prints plain sentences, no rules.
- `cast identify` accepts worn and floor objects (`do_cast` TAR_OBJ_INV branch, `cast_word_is_target`).
- `identify_upgrade` tags `(Upgrade)` in `format_obj_to_char` (`src/act_info.c`) for PCs who know identify, gear only (`ic_gear`), score above `DQ_EVEN`.
- Tests: `tests/test_identify_card.py`; `tests/test_dungeon_hidden_affix.py` waits on "Item level".

## MOTD drops and WALKTO HERMIE (Dec 8, 2026)
- `DESCRIPTOR_DATA.login_logged` (`src/merc.h`) is set where `record_login` writes "connect"/"new" in `src/comm.c` and cleared on entering CON_PLAYING; `close_socket`'s not-playing branch writes a `linkdead` logout (duration 0) when it is set, so `log/logins.tsv` no longer keeps open rows for links dropped at the MOTD or mid-creation.
- `walkto hermie` (`walkto_hermie`, `src/walkto.c`) finds MOB_VNUM_SPELLUP wherever she stands. The WALKTO help header lives in `tools/build_directions.py` and `area/routelist.are`; edit both.
- Test: `tests/test_motd_drop_and_walkto_hermie.py`.

## Documentation sync & multi-agent handoff (Dec 9, 2026)
- Brought maintained guides in line with every Dec 6–8 change shipped on `main` (from both Antigravity and Claude):
  - **Website & Portal:** removed the stale 12-hour staff timeout note from `wiki/website-accounts.md` (`3e7140abf`); replaced the removed browser token-box instructions in `wiki/web-admin-guide.md` and `wiki/hosting-guide.md` with linked-character staff auth (`STAFF_PERMISSIONS`) and added Player Portal, Logins pairing (`bc16bed17`), and Dungeons summaries; linked `wiki/website-accounts.md` from `wiki/Home.md` and `wiki/operator-guide.md`.
  - **Mudlet & TLS:** documented package `1.5.26` (`hidden` tag in Items pane) in `mudlet/README.md`, plus `1.5.25` and `1.5.26` in `mudlet/listing-submission.md`; documented the live `timesofchaos.com:9443` nginx-stream TLS port, `/etc/toc/game.env`, `toc-tls-cert-sync`/`toc-tls-check`, `/var/lib/toc/accounts.db` backups, and `toc-auto-deploy`'s `flock` wait in `wiki/disaster-recovery.md`, `wiki/hosting-guide.md`, and `wiki/operator-guide.md`.
  - **Gameplay, Dungeons, Identify & Staff:** updated `wiki/dungeon-design.md`, `wiki/gear-comparison.md`, `wiki/player-guide.md`, `wiki/player-command-reference.md`, and the in-game Oracle reference `wiki/oracle-update-dec-2026.md` with hidden affixes, Mirabel's `IDENTIFY` and bulk `SALVAGE <quality>` / `ALL.<quality>` / `<quality> ALL` (`c25060e4c`), `cast identify` tooltip cards and `(Upgrade)` foresight (`98ce2deb0`, `fda08d8b7`), Hard solo HP / Hard+Nightmare XP tuning (`714e71d3c`, `b37b1a45c`), `WHERE CORPSE`, `WALKTO HERMIE` (`2b5227a4b`), TLS `9443`, and the website portal. Added `SET SKILL` buckets (`regular`, `class`, `psionics`/`psi`, `all`, `reset`; `6a4ecf1bf`) to `wiki/operator-guide.md`.
- **Keeping Claude and Antigravity aligned:** before starting work, `git pull --rebase origin main` and read the tail of `AGENTS.md` plus `git log --grep='State sync' --invert-grep -n 10 --oneline`. After every functional change, append a dated `##` entry at the bottom of `AGENTS.md` (commits, symbols/files, invariants, test modules) and update the matching maintained guide(s) (`wiki/oracle-update-dec-2026.md` for player-facing features so the in-game Oracle knows too). Note: `REVIEW.md` at repo root is an archived branch review from the Dec 6 character wizard merge (`146d6f88c`), not an active spec.

## Mudlet map compaction & floor navigation (Dec 9, 2026; package 1.5.27)
- `scripts/build_mudlet_package.py`: added `_compact_levels` (pulls rigidly-attached sub-blocks across stretched straight planar exits without breaking straightness or creating overlaps) and updated `_pack` to tuck disconnected secondary/isolated components neatly below each area's main map. Dresden Oak Tree Square (`2401` -> `2402`) closed from 17 squares to 4 (east/south from 4–5 to 1), Mud School `z=0` shrank from `37x26` to `15x29`, world stretched exits (`>= 4`) dropped from 449 to 343, and world straightness rose to 95.5% (Dresden 94.0%). Bumped `ATLAS_LAYOUT` to `"3"`.
- `mudlet/package/TimesOfChaos.xml` (`1.5.27`, bumped in `config.lua`, `TimesOfChaos.xml`, and `TOC_MUDLET_PACKAGE_VERSION` in `src/gmcp.c`): split the mapper's floor strip to add clickable `▼` (`floorDown`), `▲` (`floorUp`), and `●` (`floorHere`) buttons plus `tocgui floor [up|down|here|list|<z>]` (`areaFloors`, `pickRoomOnFloor`, `stepFloor`, `viewFloorZ`, `viewFloorHere`, `floorCommand`). Peeking centers on a room on the target floor in the same area (preferring direct `up`/`down` exits, else nearest `(x, y)`) without modifying `lastRoom`; moving snaps back automatically; dungeon floors hide the floor buttons so `Dungeon.Status` keeps full width.
- Tests: `tests/test_mudlet_map_layout.py` (`test_dresden_hub_and_mud_school_are_compact`), `tests/test_mudlet_assets.py`, `tests/mudlet_fog_spec.lua`.

## Player QoL from play logs: all <item>, SACRIFICE ALL, WHERE CORPSE area, AREAS filter (Dec 9, 2026)
- **`all <keyword>` syntax (`src/act_obj.c`):** `do_drop` (`drop all <item>`), `do_put` (`put all <item> [in] <container>`), `do_get` (`get all <item> [from] <container>`, plus `get all <item>` on the floor when `<item>` is not a container), and `do_stash` (`stash put/get all <item>`) now rewrite `all <keyword>` to `all.<keyword>` so `drop all sword` never silently dumps the entire inventory.
- **Bulk `SACRIFICE` (`src/act_obj.c`):** `do_sacrifice` now supports `sacrifice all`, `sacrifice all.<keyword>`, and `sacrifice all <keyword>` (up to 20 loose `ITEM_TAKE` floor items per command, always skipping `ITEM_CORPSE_PC`, non-empty containers/corpses, and other players' personal dungeon drops; `sacrifice <container> all` unchanged).
- **Friendlier hints (`src/act_obj.c`, `src/act_move.c`, `src/skills.c`, `src/misc.c`):** `do_drop` tells you to `REMOVE` worn gear and explains `ITEM_NODROP` items are bound or cursed (`REMOVE CURSE`); `do_open` points `ITEM_SCROLL` to `RECITE`/`READ` and `ITEM_MAP` to `READ`; `find_keeper`, `do_heal`, and `do_gain` explain what NPC is missing while keeping `"You can't do that here"` verbatim.
- **`WHERE CORPSE` & `AREAS` (`src/act_info.c`, `src/db.c`):** `where_corpses` now prints the area name and `WALKTO <name>` route for non-dungeon corpses (`Your corpse lies in <room>.  (Area: ...; WALKTO ...)`), keeping the prefix expected by `tests/test_dungeon_core.py`. `do_areas` now accepts `<level>`, `<min> <max>`, `<min> to <max>`, or `<min>-<max>` via `walkto_area_level_range`.
- **Color default verified:** new characters already start with `ch->pcdata->color = true` (`src/save.c:3200,3451`), `dnew->color = true` (`src/comm.c:2403`), and `color: true` in `creation.json`.
- **Tests:** `tests/test_player_qol_commands.py`.

## Untrained psionics login reminder (Dec 9, 2026)
- `psionic_notice_login` (`src/changes.c`, called in `src/comm.c` right after `web_notice_login`): reminds non-staff mortals with `pcdata->psionic > 0` up to `PSI_NOTICE_TIMES` (3) logins when all their psionic powers are still untrained (`learned <= 1`) and at least one power is trainable at their current level (`learned == 1` and `level >= skill_level[class]`). Uses `tbox_*` to note the rarity and point them to `WALKTO SALIR` + `PRACTICE`.
- Count is persisted as `PsiNotice` (`pcdata->psi_notice` in `src/merc.h` / `src/save.c`, case `'P'`), reset to 0 on a fresh awakening (`added > 0` in `grant_psionics`, `src/stubs.c`) and on `do_remort` (`src/act_info.c`). Stops immediately once any psionic power is trained past 1%.
- Test: `tests/test_psionic_notice.py`.

## Silent staff color defaults (Dec 9, 2026)
- Added `set char <name> color on|off|defaults` in `do_mset` (`src/act_wiz.c`) and `color_defaults=1` in `web_apply_options` (`src/web_char.c`) so staff can enable ANSI color and reset every `col_table` slot to defaults (`color_update_defaults(ch, true)`) silently without `FORCE`. Test: `tests/test_player_qol_commands.py`.

## Hermie daily visits, feature-discovery HINTS, and player QoL polish (Dec 9, 2026)
- **Hermie daily visits (`src/act_wiz.c`):** `hermie_sched_init` / `hermie_sched_update` plan 3 random 1-hour visits per UTC day at Center Oak Tree Square (`2401`) weighted to real player hours (`00-03`, `12-18`, `20-22` UTC), broadcasting a world arrival echo (`hermie_world_echo`) and flying away with a departure echo after `HERMIE_VISIT_SECONDS` (3600s; tests override via `TOC_HERMIE_SCHED_DELAY` and `TOC_HERMIE_VISIT_SECONDS`). Existing restart-reward logic (`hermie_boot_until`) is preserved intact.
- **Feature-discovery hints (`src/changes.c`, `src/save.c`, `src/merc.h`, `src/interp.c`):** `FEAT_*` bitmasks (`FeatUsed`, `FeatHint`, `HintsOff` in player files) track unused high-value features (`WIMPY`, `COMPARE`, `WALKTO`, `AQUEST`, `DEPOSIT`, `GAINLIST`, `STASH`, `PRAY`, `AREAS`, `DUNGEON`, `SALVAGE`, `IDENTIFY`) and show one-time contextual `(Tip: ...)` nudges with a 10-minute cooldown (`TOC_HINT_COOLDOWN` for tests). `HINTS [on|off]` displays untried features for the player's level or silences tips.
- **Psionics login signature:** `psionic_login(CHAR_DATA *ch)` stays `void` (required by source assertions in `tests/test_remort_gifts.py` and `tests/test_psionics.py`) and records `ch->pcdata->psi_login_acted` so `psionic_notice_login()` skips logins that just granted/restored powers.
- **QoL & Oracle polish:** `WALKTO CORPSE` (`src/walkto.c`), clearer `NO_RECALL` / dungeon / curse recall messages (`src/act_move.c`), `HELP` standalone single-word prefix pass before phrase-word matching (`help dun`/`help area`, `src/act_info.c`), `GAIN` stat-trainer hint and `GAIN CONVERT [count|all|<N> practices]` (`src/skills.c`), `PRACTICE` secondary word-prefix fallback (`practice arm` -> `psionic armor`, `src/act_info.c`), healer hint on `BUY` (`src/act_obj.c`), `WAKE` hint on sleeping refusals (`src/interp.c`), Monk guild mob keywords (`area/dresden.are`), and Oracle prompt/corpse context using `WALKTO CORPSE` instead of raw speedwalk strings or `"your context"` (`webadmin/oracle.py`, `webadmin/server.py`, `src/oracle.c`). Test: `tests/test_hermie_schedule_and_hints.py`.

## Mudlet 1.5.28 clean Dresden, Mud School, and Hyrule 16x8 maps (Dec 9, 2026)
- **Atlas layout 4 (`scripts/build_mudlet_package.py`):** Split Dresden's 8 enclosed complexes (`Temple of Devota`, `University of Magic`, `Citadel of War`, `Thieves' Guild`, `Temple of Breas`, `Morgue`, `Palm of the Creator`, `River of Wonders`), Mud School's upstairs colosseum (`Mud School: Upper Arena`), and Hyrule's 6 puzzle stage rooms (`Hyrule: Lost Woods & Hills`) into appended Mudlet sub-areas (keeping every existing `.are` area ID intact). Framed Dresden's north-wall trail (`3902..3906`) north of North Gate so City of Dresden is 100% straight with Oak Tree Square as a 1-step 3x3 hub. Added `_layout_hyrule_overworld()` placing all 128 Hyrule overworld screens (`30200..30327`) at their canonical 16x8 coordinates from `data/hyrule_first_quest.json` with caves/grottos directly underneath on floor `-1`.
- **Visual polish (`mudlet/package/TimesOfChaos.xml`, `1.5.28`, `ATLAS_LAYOUT = "4"`, `src/gmcp.c`):** Unified `setupEnvironmentColours()` across both atlas (`1..12`) and GMCP (`201..212`) environment IDs (also re-applied in `onMapReplaced()`), added `configureMapper()` calling `disableMapInfo("Short")`/`disableMapInfo("Full")` to remove Mudlet's oversized top banner, and stripped leading double-space author credits in `showFloor()`. Tests: `tests/test_mudlet_map_layout.py`, `tests/test_mudlet_assets.py`, `tests/test_hyrule_mudlet_maps.py`.
- **Automatic safe atlas upgrade (`1.5.29`, Dec 9, 2026):** `tocMudlet.noteAtlasLayout()` now runs 5s after the first `Room.Info` and, when `tocAtlasLayout ~= ATLAS_LAYOUT` (and neither `atlasManual` nor `reader` is set), calls `backupMap()` first and then `loadAtlas()` automatically — refusing to overwrite if backup fails, and supporting `tocgui atlas manual|auto`. Verified in `tests/mudlet_fog_spec.lua`.

## Mudlet 1.5.30 world-wide atlas cleanup (layout 5, Dec 10, 2026)
- **Vertical collision fix (`scripts/build_mudlet_package.py`, `_place_by_insertion`):** When an `up`/`down` target square `(x, y, z + dz)` is already occupied on the target floor, place the room on the nearest free `(x + dx, y + dy, z + dz)` square on that exact floor instead of incrementing `z` further. Eliminated multi-floor vertical bends across 13 areas (Sewer, City Of LUD, Valhalla, Tombs of Tarin, Elemental Canyon, Dresden: Citadel of War, Abyss, Arachnos, Limbo, etc.) with zero regressions.
- **Layout 5 sub-area splits (`scripts/build_mudlet_package.py`):** Appended 28 clean sub-areas (IDs `103..130`, keeping all existing area IDs `1..102` intact) across 10 areas: `Dresden: Breas Garden Maze`; `Strange Campus` (Mob Chutes + 9 enclosed halls); `Kerofk` (Mob Chutes, Blue Temple, Mansion, Town Hall); `Land of Oz: Haunted Forest`; `Ruins of Midgaard` (Outer Forest, Midgaard Park, South Concourse, Temple of Mota, Midgaard River); `Moria: Deep Caves`; `New Thalos` (Sultan's Palace, Ishtar River & Sea, Underground); `The Prison: Exercise Yard`; `Sea of Serenity: Jet Stream`; and `Werith's Wayhouse: Interior`. World straightness rose to 95.85% including self-loops (96.25% excluding self-loops), planar bends dropped 547 -> 484, vertical bends dropped 180 -> 121, stretched exits (`>= 3`) dropped 305 -> 205, and long chasms (`>= 5`) dropped 119 -> 39.
- **Package & tests:** Bumped to `1.5.30` / `ATLAS_LAYOUT = "5"` (`mudlet/package/config.lua`, `mudlet/package/TimesOfChaos.xml`, `src/gmcp.c`), rebuilt `mudlet/toc-world-map.xml` and `mudlet/TimesOfChaos.mpackage`, and added `test_layout5_world_areas_are_clean_and_unbent` in `tests/test_mudlet_map_layout.py`.

## Mudlet 1.5.31 loop-straightening & layout 6 (Dec 10, 2026)
- **Block-shift bend straightening (`scripts/build_mudlet_package.py`, `_straighten_bends`):** Runs between `_settle` and `_compact_levels`. Shifts rigidly-coupled room blocks on each `z`-level to align bent cardinal and diagonal planar exits without breaking already-straight exits or overlapping rooms, committing multi-step sequences only when planar bends strictly decrease (or total stretch decreases with unchanged bends). Snaps Plains of the North (`10 -> 0`), Ruins of Midgaard (`4 -> 0`), Moria: Deep Caves (`2 -> 0`), The Land of Oz (`2 -> 0`), Ofcol (`2 -> 0`), Old Marsh (`2 -> 0`), Dark Forest (`1 -> 0`), and Dylan's Area (`2 -> 0`) to zero planar bends, and improves Sewer, Mid-World, Strange Campus, HighLands, and Mushroom Grove.
- **Layout 6 sub-area splits (`scripts/build_mudlet_package.py`):** Appended 11 sub-areas (IDs `131..141`, preserving IDs `1..130`): `Dresden: University Library Stacks`, `Dresden: Citadel Lost Passages`, `Holy Grove: Mansion`, `Dylan's Area: Mansion`, `Rome: The Aqueduct`, `Dwarven Catacombs: Secret Bypass`, `Battleground: Path of Questions`, `Battleground: Arena`, `Old Thalos: City Hall`, `Old Thalos: The Void`, and `Thalos: City Hall`. World straightness reached 96.24% including self-loops (96.65% excluding self-loops), planar bends dropped `484 -> 418`, stretched exits (`>= 3`) dropped `205 -> 189`, and long chasms (`>= 5`) dropped `39 -> 28`.
- **Package & tests:** Bumped to `1.5.31` / `ATLAS_LAYOUT = "6"` (`mudlet/package/config.lua`, `mudlet/package/TimesOfChaos.xml`, `src/gmcp.c`), rebuilt `mudlet/toc-world-map.xml` and `mudlet/TimesOfChaos.mpackage`, and added `test_layout6_straightened_loops_and_subareas` in `tests/test_mudlet_map_layout.py`.
- **Hyrule `up` floor fix (`1.5.32`, `ATLAS_LAYOUT = "7"`, Dec 10, 2026):** `_layout_hyrule_overworld()` now checks whether a non-overworld room connects via `up` (`z = +1`) or `down` (`z = -1`), placing `30694` (`Simmering Herb Cellar`, reached via `up` from `30220`) on `z = +1` so all 200 rooms of `Killum Hyrule` + `Hyrule: Lost Woods & Hills` are 100.0% straight (`test_dresden_hub_and_mud_school_are_compact`).
- **Mudlet 1.5.33 UI & lifecycle fixes (Dec 10, 2026):** Fixed `teardownUI()` to hide/delete `tabBar`, `exitBar`, nested `tabs`, and `exitButtons`; tracked `tocMudlet.activePane` so the unread `Tells •` indicator triggers from any non-Tells tab and clears the `&bull;` dot on open; built `locationBg` + narrowed `location` (`100%-664px`) before `exitBar` and stripped double-space author credits (`cleanAreaName`); reset `onQuest()` click callback when `not quest.active`; expanded `refresh()` to redraw Quest, Target, Online, Items, Chars, and Dungeon.Status; normalized path slashes in `onDownloadDone`/`onDownloadError` for Windows and guarded `noteAtlasLayout()` against overlapping downloads; refreshed `centerview` + `showFloor()` inside `onMapReplaced()`; killed `lag.timer`, `cooldownTimer`, `walk.timer`, and `atlasLayoutTimer` in `teardown()`; forwarded `walk corpse` outside dungeons to `walkto corpse`; and added `gmcp_send_online` (plus full snapshot) in `gmcp_on_enabled` / `Core.Supports.Add` (`src/gmcp.c`). Covered in `tests/mudlet_ui_spec.lua`.
- **Mudlet 1.5.34 Mudlet 5.1.2 HBox fix & layout 8 (Dec 10, 2026):** From a Mudlet 5.1.2 screenshot, negative-coordinate `Geyser.HBox` containers (`tabBar` at `(-350, -76)` and `exitBar` at `(-660, -34)`) rendered off-screen/invisible; replaced both with direct positioned `Geyser.Label` widgets (matching `floorDown`/`floorUp`/`floorHere`). Split disconnected 1-room `Mud School: Newbie Train Stops` (`3242, 3774..3782, 3791..3793`) out of `Hatchet Mud School` and `Dresden: Holding Rooms` (`2536, 4911`) out of `City of Dresden` (`ATLAS_LAYOUT = "8"`, appended IDs `142..143`) so both starter areas are 100% connected, and updated `_pack()` to place tiny disconnected satellites (`<= 4` rooms in areas with main `>= 10` rooms — pet storage, builder closets, stripped secret rooms) on `z = min_real_z - 2` so `floor 0` stays free of floating boxes world-wide. Verified in `tests/test_mudlet_map_layout.py` and `tests/mudlet_ui_spec.lua`.
- **Mudlet 1.5.35 Void/Limbo/Jail cleanup & locked-door walk fix (layout 9, Dec 10, 2026):** Re-homed Dresden rooms stored in `area/limbo.are` back into Dresden (`4` Bank, `2562` Pet Shop, `2564..2584` South Wall Roads into `City of Dresden`; `8` Oracle's Sanctum into `Dresden: Temple of Devota`; `2563` Pet Storage into `Dresden: Holding Rooms`; `2550..2560` into `Dresden: Mayor's Office`). Split `The Void` (`1`) and `The Jail` (`3, 5, 6, 7`, each on its own floor) into dedicated areas (`IDs 144..146`), kept `Diku Limbo` (`2` and `9`) on separate floors, and updated `_pack()` so each disconnected satellite sits on its own floor instead of sharing a crowded shelf. Also set `w.retried = true` in `walkSend()` when `tocMudlet.move()` returns `"locked"` so the 4s watchdog doesn't retry a known-locked door twice. Verified in `tests/test_mudlet_map_layout.py` and `tests/mudlet_ui_spec.lua`.
- **Mudlet 1.5.36 NES First Quest Hyrule & world-wide special room coloring (layout 10, Dec 10, 2026):** Added custom environment IDs `21..70` shared across `scripts/build_mudlet_package.py` (`mudlet/toc-world-map.xml`) and `mudlet/package/TimesOfChaos.xml` (`setupEnvironmentColours`, `resolveRoomEnv`, `hyruleDungeonEnv`, `applyStaticMarks`):
  - **Hyrule Overworld (`40..49`):** Authentic NES First Quest biome colors across all 128 overworld screens (`40` Water/Lake/River/Falls/Ponds, `41` Lake Hylia Shores & Eastern Coast, `42` Meadow, `43` Forest, `44` Lost Woods, `45` Sand/Dunes, `46` Graveyard grey, `47` Foothills, `48` Death Mountain rust-brown, `49` Cave interior), preserved on `Room.Info` arrival, with numbered dungeon entrance marks (`1`–`9`) stamped via `STATIC_ROOM_MARKS`.
  - **Hyrule Dungeons (`50..66`):** Authentic NES First Quest brick palettes for Levels 1–9 (`50` L1 Teal, `51` L2 Blue, `52` L3 Sea Green, `53` L4 Golden Yellow, `54` L5 Deep Green, `55` L6 Warm Amber-Gold, `56` L7 Jade Green, `57` L8 Pale Ash White, `58` L9 Stone White) plus special room looks (`59` Ganon's pitch-black chamber `30607`, `60` dark chambers, `61` Triforce sanctums gold, `62` Princess Zelda's warm rose-gold chamber `30615`, `63` boss crimson, `64` dungeon water/moats blue, `65` Old Man twin-fire hearths, `66` NES blue-brick cellars) and dungeon marks (`E`/`B`/`G`/`T`/`Z`) applied in both `onMapRoom()` and `ensureRoom()`.
  - **Random Dungeons (`35..39`):** Distinct colors for `entry` (`35`), `stairs` (`36`), `vault` (`37`), `shrine` (`38`), and `boss` (`39`), preserved across `Room.Info`.
  - **World-wide services, flags & thematic zones (`21..34`, `67..70`):** Recall Hubs (`21`, `*`), Shops/Pet Shops (`22`, `$`/`&`), Banks (`23`, `B`), Healers (`24`, `+`), Trainers/Guildmasters (`25`, `T`/`P`), Quest Masters (`26`, `?`), Regen (`27`), Safe (`28`), Arena (`29`), No-Recall (`30`), Jail (`31`, `#`), Silent (`32`), Dark Interiors (`33`, plus `{ ROOM_DARK, "dark" }` in `src/gmcp.c`), live discovered Death Traps (`34`, `X`), and thematic biomes (`67` Volcanic/Hell, `68` Ice/Frost, `69` Astral, `70` Underdark). Verified in `tests/test_mudlet_map_layout.py`, `tests/mudlet_fog_spec.lua`, and `tests/mudlet_dungeon_spec.lua`.
- **Marauder's Map (`src/marauder.c`, `src/marauder.h`, `area/quest1.are` `#20307`, Dec 10, 2026):** Immortal-only prize item (`OBJ_VNUM_MARAUDER_MAP = 20307`, `ITEM_MAP` with `value[0] = MAP_ITEM_MARAUDER = 93` so `save.c` persists it, `ITEM_MAGIC | ITEM_NOPURGE | ITEM_NOLOCATE`, `ITEM_TAKE | ITEM_HOLD`; never sold in mortal or quest shops). Hooked into `do_look` (`src/act_move.c`), `do_read` (`src/act_info.c`), and `do_say` (`src/act_comm.c`). Runs a planar BFS around `ch->in_room` (skipping `EX_SECRET`, `ROOM_DT`, and rooms failing `can_see_room`) to render a colored local ASCII map plus a Footsteps & Sightings list (and plain-text readout in `SCREENREADER` mode) flagging players, active quest targets, Hermie/rare NPCs, bosses/hostiles, questmasters, healers, trainers, and shopkeepers. Default view is `9x9` (radius 4) following normal `can_see()`. Holding the map (`WEAR_HOLD`) and saying `"I solemnly swear that I am up to no good"` sets session-only `ch->pcdata->marauder_awake = true` (never saved to player files), expanding the view to `11x11` (radius 5) and revealing `AFF_HIDE` / `AFF2_STEALTH` / `AFF2_SHADOWMELD` / `AFF_SNEAK` mortals/NPCs (never `wizinvis` immortals); saying `"Mischief managed"` while holding it returns it to `9x9`. Help: `HELP MARAUDER` (`area/commands.are`). Tests: `tests/test_marauder_map.py`.
- **Wandering Cartographer vendor & in-game ASCII area maps (`src/maps.c`, `area/seasonal.are`, `src/act_obj.c`, `src/act_move.c`, `src/handler.c`, `src/fight.c`, Dec 10, 2026):**
  - Converted Odric Penwhistle (`#29942`, `area/seasonal.are` `#SHOPS` `29942 0 0 0 0 0 100 0 0 23`) from a killable mob into an always-available Black-Market-style traveling map vendor: spawns immediately on boot (unless `TOC_NO_CARTOGRAPHER=1`), carries 5 random non-starter/non-Hyrule area maps (`cartographer_restock()`, priced by area monster level via `black_market_kill_value`), stays unfindable from afar (`is_unfindable_mob`, `cartographer_holds` in `can_see_obj`), uses browse/sale windows and death escape (`cartographer_cheats_death`), rotates stock & relocates on timer or after sales instead of leaving for hours, refuses duplicate/known maps, awards `Off the Map` (`ACHIEVEMENT_EVENT_CARTOGRAPHER`) on purchase, and supports `CARTOGRAPHER [status|spawn|here|restock|dismiss]`.
  - Added live colored 11x11 ASCII area map rendering (`map_area_draw`, `map_item_look`) on `LOOK <map>` for area map scrolls (centered on `[@]` you when inside the area or `[E]` entrance when outside, flagging doors, stairs, shops, trainers, healers, and questmasters, with full `SCREENREADER` support), plus `MAPS VIEW [area]` / `MAPS SHOW` / `MAPS HERE` for learned/starter areas and `MAPS MISSING` for uncollected maps. Updated `HELP MAPS`, `HELP CARTOGRAPHER`, `HELP 'WANDERING CARTOGRAPHER'`, and `tests/test_exploration_maps.py`.


## Trial of Enchantments, Hermione's Beaded Handbag, Prize Wands, and SETRESTED (2026-12-10)
- **Trial of Enchantments (`src/hp_trial.c`, `src/hp_trial.h`, room `#71` in `area/limbo.are`):**
  - Staff summon an online mortal with `TRIAL <player>` (or `TRIAL <player> CANCEL` / `TRIAL STATUS`). A silver-feathered hippogriff sweeps them into the Chamber of Enchantments (`ROOM_VNUM_HP_TRIAL = 71`, `CDKN`, isolated as `"Chamber of Enchantments"` in `scripts/build_mudlet_package.py`).
  - Confinement mirrors `jail.c` (`hp_trial_hold_room` in `char_to_room`, `hp_trial_refuses` in movement/recall/portal), except players may leave anytime with `TRIAL FORFEIT` / `TRIAL ESCAPE` / `TRIAL LEAVE` / `TRIAL GIVEUP`, and `do_quit` calls `hp_trial_on_quit` before saving so nobody is ever stranded in `#71`.
  - Three randomized Harry Potter puzzle stages: Enchanted Portrait Riddle (`stage1_riddles`), Snape's 5-Vial Logic Puzzle (`stage2_potions`), and Enchanted Spell Lock (`stage3_spells`). After 2 misses or on `TRIAL HINT`/`TRIAL OWL`, a snowy owl delivers a temporary wax-sealed parchment envelope (`#20309`, never saved in `fwrite_obj`, stripped on stage advance/exit) readable via `READ`/`LOOK`/`OPEN ENVELOPE`.
  - Weighted prize roll (`hp_trial_pick_prize_vnum`) checks inventory, worn gear, nested containers, and `pcdata->stash`. Base weights sum to 100 (`#3094` snack 26, `#3093` water 24, `#20310` holly wand 15, `#20311` willow wand 13, `#20307` Marauder's Map 8, `#20312` vinewood wand 6, `#20308` Hermione's beaded handbag 4, `#20313` Elder Wand 4). When 1..7 prizes are already owned, owned prizes drop to weight `1` and unowned prizes get `3x` base weight.
- **Hermione's Beaded Handbag (`#20308` in `area/quest1.are`, `CONT_BOTTOMLESS = 32`, `EXTENSION_BAG_MAX_ITEMS = 10000`):**
  - Weightless and count-exempt for contents in `get_obj_weight`, `get_obj_number`, `obj_to_obj`, and `obj_from_obj` (`src/handler.c`). Bypasses weight limits in `do_put` (`src/act_obj.c`), refuses nesting another extension bag inside it, and is protected from acid/fire breath destruction (`src/magic.c`).
  - Engine safety fixes for high-capacity containers: `show_list_to_char` (`src/act_info.c`) uses `calloc`/`free` instead of `alloc_mem` (removing the 4,088-item `alloc_mem` abort), and `fwrite_obj` (`src/save.c`) traverses `next_content` iteratively instead of recursing down the C stack.
- **Unlimited Cooldown Prize Wands (`#20310..#20313` in `area/quest1.are`, `hp_wand_zap` in `src/hp_trial.c`):**
  - Usable by any class with no `wands` skill failure; cooldown ready-time stored in `value[4]` (saved): Holly (`#20310`, Identify, 15m), Willow (`#20311`, Fly + Detect Invis + Pass Door, 30m), Vinewood (`#20312`, Sanctuary, 60m), Elder Wand (`#20313`, Heal + Sanctuary + Haste, 120m).
  - **Undocumented Elder Wand secret (`hp_elder_wand_say` / `hp_elder_curse`):** Saying `"avada kedavra"` while carrying `#20313` lights `ITEM_GLOW` (green glow); the next `ZAP` fires an instant kill (`instant_kill_finish` in `src/fight.c`) with a 7-day cooldown in `value[1]`. Targeting a player, immortal, Hyrule boss, divinely warded mob, or world event boss rebounds and kills the caster (`raw_kill(ch, ch)`). No hints in help or changelog.
- **`SETRESTED` (`src/rested.c`, trust `L5`):** `SETRESTED <player> [hours|<N>h|<N>m|<N>%|full|clear]` inspects or sets a mortal's rested XP pool (clamped to `REST_CAP_PERCENT = 150%` / 30h), saves the player, and logs to `wizinfo`.
- **Tests:** `tests/test_hp_trial.py` covers Hermione's Beaded Handbag (weightless/countless carry, anti-nesting, save/reload), the full 3-stage Trial of Enchantments (hippogriff summon, confinement, snowy owl hint envelope, forfeit, completion + prize award), duplicate-aware prize weighting, cooldown prize wands, the Elder Wand secret kill + rebound, and `SETRESTED`.

## Map items (Dec 11, 2026)
- `marauder_map_held_named` (`src/marauder.c`): a Marauder's Map held in hand wins LOOK/READ MAP before `hyrule_look_tool` and area maps (a carried Hyrule dungeon map used to be drawn instead). MISCHIEF MANAGED always answers.
- `hyrule_show_map` (`src/hyrule.c`) draws in the Marauder's style (frame, `[x]` cells, colours, legend; plain lines for screen readers). B, T, the `!` guardian gate and the boss-need note appear only when `carries_compass` finds the same dungeon's compass (worn, carried, or one container down).
- Atlas layout 11 (`scripts/build_mudlet_package.py`, `_closer_to_the_map`): after the usual insertion/settle/compact, each connected part also tries a compact one-square-per-step layout (`_place_compact` + `_settle_unit` + `_settle`, from the 3 best-linked rooms and Oak Tree Square). It is kept when it puts more rooms where the Marauder's Map walk (`_map_agreement`) puts them, paying `_BEND_PRICE` (4) agreeing rooms per extra bend, and never bends a part that had no bends. `test_the_atlas_draws_rooms_where_the_marauders_map_does` pins world >= 0.89 and City of Dresden >= 0.80.
- Atlas layout 12: `_rehome_bridges` moves each chain of bridge rooms (`BRIDGE_AREAS`: Continental Drift connectors, Newbie Train platforms) into the area it leads into -- the reached area fewest bridges lead to, so a destination wins over a hub like the Plains. Area ids stay; rooms with no exit stay put.

## Marauder's Map: boss and mini boss by role (Dec 11, 2026)
- `marauder_classify` (`src/marauder.c`) marks bosses by role, never by health in a dungeon. Boss (red `!`): Ganon (`HYRULE_GANON_VNUM`), a random dungeon's final boss (`dungeon_boss_mob`, new in `dungeon.c`), the holiday event bosses. Mini Boss (`MKIND_MINIBOSS`, orange `!` from `dungeon_quality_colour(ch, DQUALITY_LEGENDARY)`, brown on a 16-colour client): Hyrule guardians (`is_hyrule_guardian`) and a run's floor guardians, uniques, champions and rare elites (`marauder_dungeon_miniboss`). The 4,000-hit-point "Boss" guess applies only outside Hyrule (`hyrule_native`) and the runs (`dungeon_creature`); it used to call high-band Hyrule enemies and every run creature over 1,000 hp bosses. Tests: `tests/test_marauder_map.py` (`MarauderBossKind*`).

## Alaric's Dec 11 play review fixes (Dec 11, 2026)
- **Staff skill grants** (`legacy.c` `skill_granted`, `pcdata->granted`, saved `Grant '<skill>'`): a single `set skill <char> <skill> <pct>` grants the skill, so it works whatever the class, guild or race. `class_skill_level` opens a granted skill at the lowest level any class has it (or the holder's level if lower), so CAST, SPELLS, `get_skill` and the (Upgrade) tag all follow. 0 or `set skill <char> reset` takes it back; remort and a guild switch call `skill_grants_forget`. The kit repair and `ability_held_by_right` treat a grant as held by right. Bulk modes (`all`, `class`, ...) do not grant. Test: `tests/test_skill_grants.py`.
- **Marauder's Map quest items** (`marauder.c` `marauder_quest_item`, `MKIND_QUEST_ITEM`): the item a recovery quest wants is marked (floor, containers, NPC inventories, 8 deep); a quest token must be the viewer's own.
- **Quest points**: base is `QUEST_POINTS_MIN`..`QUEST_POINTS_MAX` (20..30, was 10..40, same mean) and the questmaster sends "Quest points: N for the quest[, xM rush|emergency][, +S% streak] = T." `TOC_QUEST_KIND=item|kill` (tests only) forces the quest kind. Tests: `tests/test_quest_points.py`, the map's quest-item test.
- **Marauder's Map vow** (`marauder.c` `marauder_carrying_map`): the vow and "Mischief managed" work whenever the map is carried -- held, in inventory, or in a bag up to 4 deep -- not only held (owner, Dec 11, 2026).

## Hard and Nightmare loot (Dec 11, 2026)
- Owner: "when you get into hard and nightmare dungeons the gear scales more and is far more likely to drop". `area/dungeon/tuning.dat` row `loot.hard` (validated in `dungeon_rules.c` `dtune_loot_fields`; mirrored in `wiki/dungeon-design.md`'s version-17 block), read by `dungeon_loot.c` `dl_hard_*` only in a Hard run or a Nightmare tier (`dl_hard_tier`: -1 Normal, 0 Hard, n tier).
- `drop` multiplies `loot.trash chance` (x1.8, +`tier_drop` a tier); `rare`/`epic`/`legendary` multiply those weights for trash, guardians and vaults (a boss keeps `tier.boss hard_*`; a tier's `nightmare.loot` still multiplies on top); `top` raises a piece's band floor, its affix amounts and its affix count (magic 2, rare 4, epic/legendary a 5th on that chance), +`tier_top` a tier, capped 0.9; `extra` is the % chance of a second piece from a guardian, vault or boss in `dungeon_drop`, +`tier_extra` a tier.
- Normal draws no new random numbers, so seeded Normal tests are unchanged. Within a quality the power band is narrow by design (the ceiling), so `top` moves a piece only a few points of its ceiling; the scaling comes mostly from quality.
- The nightly auto-balancer already counts Normal runs only; `tools/dungeon_report.py`'s trash-quality flag now does too.
- Staff `DUNGEON LOOT ODDS <normal|hard|nightmare <tier>> [n]` rolls n kills' drops and a rare piece's power as that mode (loot.hard only). Test: `tests/test_dungeon_hard_loot.py`.
- **Dungeon chest coin** (`dungeon.c` `dungeon_coin_object`): vault, cache, hoard and `dungeon_events.c` `dev_coin` coin is made in the largest coin that keeps it within 1% (platinum, gold, silver). It was silver capped at 100000 (10M copper); a level 50+ kill alone is worth more (`bm_kill_value` 270402 x level), so every level 50+ chest paid the same capped pile.

## Dungeon quest points by guardian; Marauder's Map danger colours (Dec 11, 2026, later)

- **Hero QP (50+)** is paid as each floor guardian dies (`dungeon_pay_guardian`, dungeon.c), to members who set foot on that floor, and the boss pays as the last floor's guardian. Floor clears (3/4 of creatures) still pay below 50 only. `dqp_hero_step` (dungeon_rules.c) = `qp.hero quest × unit × (floor+2)` × mode: `normal` 0.6, `hard qp` 1, a Nightmare tier `nightmare + tier×n`. Defaults give Hard 27/36/45/54/63 = 225 (an hour's run, level with AQUEST's ~200–230/h), Normal ~97 for four floors, Nightmare 293 at tier 1 and 394 at tier 10. The daily cap is unchanged. `qp.hero floor/boss` no longer exist.
- **Marauder's Map:** a hostile ! is yellow (`{0D`), a mini boss orange, a boss red. It always shows the invisible, hidden, stealthed and sneaking (tags in Footsteps & Sightings), awake or not, but never wizinvis staff, unseen immortals, or ghosts to those who can't see them. The vow now only widens it to 11x11.
- **Autopilot:** a "You raise a level!" re-reads SPELLS only while AP is running and no read is under way. A staff ADVANCE watched under SNOOP had sent SPELLS once a level.

## Autopilot damage-based spell selection and prerequisite fallback (2026-12-14)
- `tools/mudlet-autopilot/autopilot.lua` (rebuilt into `ToCAutopilot.xml` via `build.py`):
  - `AP:attack_spell()` now ranks single-target offensive spells by their real expected damage at the character's level and class (from `Char.Status` `level`/`class`, mirroring `src/magic.c` and `src/combat_rules.c`) rather than the highest learned level. Removed `blizzard` from `ATTACK_SPELLS` because it hits the whole room.
  - Ties within 0.5 damage prefer prerequisite-free spells (e.g., `vortex` over `geyser`), then lower mana cost.
  - Refusals for missing prerequisites — carried water (`water burst`, `geyser`), daylight (`sunray`), hammer (`spiritual hammer`), outdoors/weather, or unpracticed spells — temporarily block that spell (`self.spell_blocked`) and clear `self.next_at` during combat so Autopilot immediately falls back to the next-best damaging spell.
  - Verified by `tests/autopilot_spec.lua` and `tests/test_mudlet_autopilot.py`.

## Dungeon-only healing and mana draughts (2026-12-14)
- `do_quaff` (`src/act_obj.c`) now refuses `OBJ_VNUM_DUNGEON_POTION` items marked `DRAUGHT_HEAL` or `DRAUGHT_MANA` outside a dungeon (`!dungeon_room(ch->in_room)`), leaving the draught unconsumed in inventory. Verified in `tests/test_dungeon_draughts_regen.py`.

## Staff carry-limit overrides (2026-12-14)
- `SET CHAR <player> items <0..10000>` (`carryitems`/`maxitems`) and `SET CHAR <player> encumbrance <0..1000000>` (`carryweight`/`maxweight`) in `do_mset` (`src/act_wiz.c`) persist `pcdata->carry_n_override` (`CarryN`) and `pcdata->carry_w_override` (`CarryW`) in `src/save.c`, overriding `can_carry_n`/`can_carry_w` in `src/handler.c` (`0` resets to the default formula). Verified in `tests/test_hp_trial.py`.

## Pre-Hero dungeon quest points (2026-12-14)
- Raised `qp.below50 per_level` from `105` to `185` (`area/dungeon/tuning.dat`, `src/dungeon_rules.c`, `wiki/dungeon-design.md`, `tests/test_dungeon_rules.c`, `tests/test_oracle.py`), and `dungeon_complete` (`src/dungeon.c`) now pays out any unpaid boss-floor `dqp_below50` (and zeroes `m->floor_levels[f]` to prevent double-pay) when the boss falls before 75% trash clear. Leveling from ~10–12 to 50 in dungeons now reliably reaches the 7,000 QP (5,000 remort) Hero threshold.

## fread_char URANGE macro fix & unreadable-pfile auto-bug-report (2026-12-15)
- `src/save.c` (`fread_char`, `case 'C'`): `CarryN`, `CarryW`, and `CombatVerb` passed `fread_number(fp)` directly to `URANGE(a, b, c)`, which evaluates `b` multiple times and consumed the next keyword as a number (`Fread_number: bad format`). All three now read into a local `int val = fread_number(fp)` before calling `URANGE`. `tests/test_hp_trial.py` now keeps `items`/`encumbrance` overrides active across save+relog to verify round-trip loading.
- `src/save.c` (`load_char_obj`) & `src/comm.c`: when a character file is unreadable, `load_char_obj` now also calls `append_file(ch, BUG_FILE, buf)` to automatically file an in-game immortal bug report, and the login refusal message tells the player to email `admin@timesofchaos.com` or visit `https://timesofchaos.com` (Help & Bugs). Verified in `tests/test_player_file_refusal.py`.

## New characters start with no pending notes (2026-12-15)
- `src/web_char.c` (`char_create_finalize_level1`): loops `note_list` calling `note_mark_read(ch, pnote)` so both in-game and web-created new characters start caught up on existing notes without a backlog, while notes posted afterward (even in the same second) still arrive as unread. Verified in `tests/test_note_board_order.py`.

## Uncapped dungeon per-run level gain (2026-12-15)
- `src/dungeon_rules.c` (`dxp_after_cap`), `src/dungeon.c` (`dungeon_award_kill`), `area/dungeon/tuning.dat`, `wiki/dungeon-design.md`: `xp.cap.levels` and `xp.cap.hard` now accept `0` (uncapped) and ship at `0` (was `5` and `6.25`). When `cap <= 0`, `dxp_after_cap` skips the per-run cap and taper (keeping `kill_max`), and `dungeon_award_kill` always applies rested XP instead of cutting it off near a taper.

## SET SKILL reset and SET CHAR class group_known sync (2026-12-15)
- `src/act_wiz.c` (`sync_class_groups`, `do_sset`, `do_mset`): `SET SKILL <name> reset` now clears all `group_known[]` entries and re-enables only `"rom basics"` plus the character's current class's `base_group`/`default_group`; `SET CHAR <name> class <class>` now swaps out the old class's `base_group`/`default_group` for the new class's. Verified in `tests/test_set_skill_modes.py`.

## Mudlet autopilot climb mode, immediate finish detection, and fallback needs (2026-12-15)
- `tools/mudlet-autopilot/autopilot.lua` & rebuilt `tools/mudlet-autopilot/ToCAutopilot.xml`:
  - Immediately sets `boss_slain` / `run_won` on `"A shaft of pale light falls from far above: the way home is open"` (and `"The boss is slain and the light home is open: DUNGEON LEAVE"`) instead of waiting for a `dungeon` poll.
  - Added progressive climb mode (`ap start climb` / `ap climb on|off`): climbs `normal -> hard -> nightmare 1..10`, steps back to `best_beaten` on `>= 2` deaths in a run, unbeaten collapse/timeout, or locked-tier refusal, and retries the next tier after 2 levels gained or 2 wins at `best_beaten`. Logs run duration, total elapsed time, and level 50 / Hero (51) milestones.
  - Added fallback carried food/drink (`bread`, `waterskin`, etc.) and regular healing/mana potions when endless snack/jug/draughts are absent, plus configurable `ap salvage junk|common|magic|rare|epic|off`.
  - Verified with `lua tests/autopilot_spec.lua` (41/41 passing).

## Pre-Hero dungeon QP leaks & consumable drop tuning (2026-12-15)
- `src/dungeon.c` (`dungeon_award_kill`, `dungeon_floor_clear`, `dungeon_pay_guardian_below50`, `dungeon_on_death`): `m->floor_levels[f]` now includes `rested / cost` so rested dungeon levels earn full pre-Hero QP, and slaying a non-boss floor's guardian before 75% trash clear pays any unpaid `floor_levels[f]` QP and zeroes it so a later 75% clear only pays for additional kills (no double-pay).
- `area/dungeon/tuning.dat`, `wiki/dungeon-design.md`, `src/dungeon_loot.c` (`dl_roll_consumable`), `tests/test_dungeon_draughts_regen.py`: trimmed `loot.trash.extra consumable` from `45` → `28` and reweighted rolls to 4% plain sight, 4% second wind, 50% healing draught, 42% mana draught.

## Tripled player item and encumbrance limits (2026-12-15)
- `src/handler.c` (`can_carry_n`, `carry_weight_base`, `can_carry_w`): tripled item carry count and encumbrance limits for all players across the board (3x multiplier on mortal/lycanth formulas, `3000` items / `3000000` weight for 5+ remorts and immortals; NPC limits unchanged; `carry_n_override`/`carry_w_override` still take precedence when set).
