# Mudlet default-game listing handoff

This is the maintainer handoff for requesting a Times of Chaos entry on
Mudlet's opening connection screen after the GMCP build is deployed publicly.

## Game metadata

- **Name:** Times of Chaos
- **Host:** `timesofchaos.com` (the older `toc.jeremybean.com` reaches the
  same game)
- **Port:** `9000`
- **Website:** <https://timesofchaos.com> (browser client at `/client`)
- **Transport:** Telnet
- **Codebase:** Merc 2.1 / ROM 2.4, heavily customized
- **Repository:** <https://github.com/jeremydbean/toc2026>
- **Package:** <https://raw.githubusercontent.com/jeremydbean/toc2026/main/mudlet/TimesOfChaos.mpackage>
- **World map:** <https://raw.githubusercontent.com/jeremydbean/toc2026/main/mudlet/toc-world-map.xml>

Suggested short description:

> Times of Chaos is a long-running fantasy hack-and-slash MUD: nearly 7,800
> rooms across about ninety-five areas, levels to 59 with remorts, six classes and
> their guilds, quests and dailies, achievements, seasonal holiday fairs,
> player castles, a Zelda-inspired dungeon chain, and a guided Mud School
> for new players.

## Mudlet review: 2026-12-07

Mudlet's reviewers tested the package and asked for two things:

- **Fixed in 1.5.23:** `onVitals` called `styleGauge` before its
  `local function` was declared, so every Char.Vitals threw "attempt to
  call global 'styleGauge'". It is now declared near the top of
  `tocMudlet.core`; `tests/mudlet_ui_spec.lua` covers it.
- **Banner:** `mudlet/toc-banner-480x120.png` (480x120 PNG), built from the
  icon by `tools/build_mudlet_banner.py`.
- **TLS port:** live on 2026-12-07 at `timesofchaos.com:9443` (tick
  Secure); MSSP advertises `TLS 9443`.
- **Fixed in 1.5.24** (reported with the listing PR, Mudlet/Mudlet#13297):
  the `tocMudlet.core` script listed `sysLoadEvent` and `sysInstall`
  handlers, so Mudlet called a missing global of that name on every
  profile load. The list is gone; the script calls `tocMudlet.install()`
  itself.
- **1.5.25 (2026-12-07):** `Dungeon.Status` GMCP shows floor progress on the
  strip over the map; a death inside a dungeon marks the corpse room red when
  the floor returns, with `walk corpse` to walk back to it.
- **1.5.26 (2026-12-07):** Items pane appends `hidden` on rare, epic and
  legendary dungeon pieces whose hidden affix has not been identified yet.
- **1.5.27 (2026-12-09):** Compacted world atlas (layout 3: closes wide
  half-plane gaps in Dresden, Midgaard, and Mud School) plus clickable floor
  buttons (`▼`, `▲`, `●`) and `tocgui floor` to peek at floors above/below
  while keeping only one floor drawn at a time.
- **1.5.28 (2026-12-09):** Clean sub-area splits for Dresden's 8 enclosed
  complexes (100% straight city grid around Oak Tree Square), Mud School's
  upstairs arena, and Hyrule's exact 16x8 Zelda overworld with caves on
  floor -1; unified muted map palette and hidden oversized map info banner.
- **1.5.29 (2026-12-09):** Existing Mudlet profiles holding an older atlas
  layout now automatically back up their current map and load the new atlas on
  login (`tocgui atlas manual` opts out).
- **1.5.30 (2026-12-10):** Atlas layout 5 keeps vertical `up`/`down` placement
  on the exact adjacent floor (removing 59 broken floor jumps across the world)
  and splits enclosed wings, palaces, yards, mazes, and mob chutes into clean
  sub-areas across New Thalos, Strange Campus, Kerofk, Ruins of Midgaard, The
  Prison, Moria, Sea of Serenity, The Land of Oz, Werith's Wayhouse, and
  Dresden's Temple of Breas (world straightness 95.85%, long chasms cut by 67%).
- **1.5.31 (2026-12-10):** Atlas layout 6 adds a transactional block-shift
  straightening pass (`_straighten_bends`) that eliminates 66 more planar bends
  across 19 areas (Plains of the North, Ruins of Midgaard, Moria Deep Caves,
  Ofcol, Old Marsh, Dark Forest, Sewer, Mid-World, etc.) and splits 11 more
  mansions, city halls, and mazes (Holy Grove, Dylan's Area, Rome, Dwarven
  Catacombs, Thalos, Old Thalos, Battleground, University of Magic, Citadel of
  War), reaching 96.24% straight (96.65% excl. self-loops) and cutting long
  chasms to 28 world-wide.
- **1.5.32–1.5.33 (2026-12-10):** Layout 7 places Hyrule Overworld's upward
  Simmering Herb Cellar on floor `+1` (all 200 rooms 0 bends). Package 1.5.33
  fixes `teardownUI` cleanup of tabs/exit buttons, unread `Tells •` clearing
  and cross-tab detection, bottom location/exitBar overlap, full `refresh()`
  of all sidebar panes, timer cleanup in `teardown()`, Windows path matching
  for atlas downloads, immediate `showFloor()` refresh after `onMapReplaced()`,
  overworld `walk corpse` forwarding to `walkto corpse`, and initial
  `Char.Online` GMCP delivery.
- **1.5.34 (2026-12-10):** Fixes missing bottom sidebar tabs and clickable exit
  buttons in Mudlet 5.1.2 by replacing negative-coordinate `Geyser.HBox`
  containers with direct positioned `Geyser.Label` widgets, and ships layout 8
  moving disconnected Newbie Train stops out of `Hatchet Mud School` and 2
  holding rooms out of `City of Dresden` so both starter maps are 100% connected.
- **1.5.35 (2026-12-10):** Layout 9 gives `The Void` and `The Jail` their own
  solitary areas/floors (and isolates `Limbo` on floor `0`), moves Dresden's
  Bank, Exotic Pet Shop, South Wall Roads, Mayor's Office, and Oracle's Sanctum
  out of `limbo.are` back into Dresden, places each disconnected satellite on
  its own floor, and stops click-to-walk from retrying a known-locked door twice.
- **1.5.36 (2026-12-10):** Layout 10 adds authentic NES Legend of Zelda First
  Quest room colors across Hyrule's Overworld (water, shores/coast, graveyard,
  Death Mountain, foothills, sand, forest, Lost Woods, meadow, caves) with
  numbered dungeon entrance marks (`1`–`9`), NES First Quest dungeon brick
  palettes for Levels 1–9 plus special dungeon room looks (pitch-black Ganon's
  chamber, dark rooms, Triforce gold, Princess Zelda rose-gold, boss crimson,
  water moats, Old Man hearths, blue-brick cellars), Random Dungeon room-kind
  colors (`entry`/`stairs`/`vault`/`shrine`/`boss`), and world-wide special room
  coloring for recall hubs, town services, safety/danger flags, and iconic zones.

## Status: 2026-11-07

Everything Mudlet's [Listing Your MUD](https://wiki.mudlet.org/w/Listing_Your_MUD)
page asks for is in place; two steps are the owner's.

| Mudlet asks for | Times of Chaos |
| --- | --- |
| A strong new-player experience | Mud School, NEWBIE INFO at creation, the TUTORIAL's hints (on for every new character since 2026-11-13) |
| Built-in map | the package's mapper and the world atlas (7,515 rooms in 91 map areas, recounted 2026-11-30) |
| Speedwalking | click a room on the map; WALKTO in the game |
| Vitals along the top | HP, mana, moves and experience gauges |
| Tabbed chat | Chat, Tells, Here and Items tabs, fed by Comm.Channel |
| Interface can be turned off, said at creation | TOCGUI OFF / ON, named to every new character |
| Secure (TLS) port | `timesofchaos.com:9443`, live 2026-12-07; MSSP sends `TLS 9443` (`.github/SECURITY.md`) |

What the game speaks to Mudlet beyond that (2026-11-07):

- **1.5.37 (2026-12-11):** Layout 11 draws the world map more like the
  in-game Marauder's Map: streets that the old layout stretched across
  several squares close up to one square per step where that matches what
  the Marauder's Map shows, accepting a few bent exits (City of Dresden now
  matches it 82% of the time, up from 72%).
- **1.5.38 (2026-12-11):** Layout 12 draws Continental Drift's connector
  rooms and the Newbie Train's platforms in the area each one leads into,
  instead of as dozens of one-room islands.
- **Client.Media** -- six short sounds (level, quest, achievement, tell,
  death, Hyrule secret), generated by `tools/build_sounds.py` into
  `mudlet/media/`; SOUND OFF silences them.
- **External.Discord.Status** -- character, level, class and area.
- **Char.Login** -- a profile's saved name and password are typed for the
  player through the ordinary prompts.
- **TTYPE/MTTS and Core.Hello** -- the client and its colour support are
  known; a client without 256 colours gets the nearest of the sixteen.

Still the owner's:

- [ ] A clean Mudlet profile against timesofchaos.com:9000: the package
      installs, the map follows, gauges move, chat fills, a sound plays on a
      tell, and a screenshot of it.
- [ ] Send the request (contact page or Discord), with a logo or icon, a
      website link and, if there is one, a Discord invite.

## Suggested contact message (2026-11-07)

> Hello! We would like Times of Chaos considered for Mudlet's default game
> list. It is at timesofchaos.com:9000 (Telnet). The game sends GA at every
> prompt and speaks GMCP: Char.Vitals, Char.Status, Room.Info with numeric
> room ids, Comm.Channel, Client.Map (a full world atlas) and Client.GUI (a
> versioned interface with gauges, an embedded mapper with click-to-walk and
> tabbed chat; TOCGUI OFF hides it, and every new character is told so). It
> also supports Client.Media sounds, External.Discord, Char.Login, MSSP,
> MCCP and MTTS. Source and the package are in the public repository
> github.com/jeremydbean/toc2026. We would welcome any review feedback.

## Deployment Verification: 2026-09-16

Commit `6241b8e` was deployed to the Windows-hosted production VM after a
stopped-state backup. All 1,231 tracked state files matched before and after
installation. Both services passed health checks, and the public-hostname
handshake verified GMCP, map/interface advertisements, ping, and clean login
input. The final Python suite ran 201 tests successfully with two optional
runtime skips; seven JavaScript console tests also passed separately.

A fresh Windows Mudlet 5.0.1 profile downloaded and displayed the ToC interface.
However, its first connection disconnected during the bundled generic mapper's
login-prompt probing. An authenticated in-game map/gauge check and clean review
screenshot remain outstanding. Do not treat interface installation alone as a
completed client review. An independent external TCP probe returned no result,
so the successful public-hostname connection remains a local-network test.

The review request has not been sent. Confirm the sender identity before
contacting Mudlet; never include credentials, player data, or private logs.

## Verification commands

From the repository root:

```bash
bash scripts/validate.sh
python3 scripts/build_mudlet_package.py --check
python3 scripts/test_mudlet_handshake.py 127.0.0.1 9000
```

The handshake probe does not create or modify a player character. Run it only
against a server built from this revision.

## Suggested contact message (September 2026, superseded)

> Hello! We have completed Mudlet integration for Times of Chaos and would
> like to request review for the default game list. The game is available at
> toc.jeremybean.com:9000. It sends Telnet GA at every prompt; provides GMCP
> Char.Vitals, Char.Status, and Room.Info; automatically supplies a mapped
> newbie area through Client.Map; and installs a versioned interface with
> gauges and an embedded mapper through Client.GUI. Source and reproducible
> package assets are in the public toc2026 repository. We would appreciate any
> review feedback or additional requirements.

## External Reachability And Login Probe: 2026-09-16

An independent external TCP probe now succeeds. check-host.net reached
`toc.jeremybean.com:9000` from all eight nodes tried -- Miami 25 ms,
Vancouver 91 ms, Frankfurt 121 ms, Stockholm 126 ms, Chisinau 220 ms, Tel
Aviv 347 ms, and two in Jakarta around 1.3 s. The same service could not
reach port 9001 from any of five nodes, which is the intended result: the
dashboard must not be publicly exposed. Note that a probe from the host
network proves nothing here, because the site's public address is also the
A record, so any local connection is hairpin routed.

The cause of the Mudlet disconnect was found and fixed: a blank line at the
name prompt closed the socket with no message, which is what the bundled
generic mapper's login-prompt probing triggers. The prompt is now reissued.
A clean Mudlet profile should be retried against the public host; the
authenticated in-game map/gauge check and review screenshot are still
outstanding, and the review request has still not been sent.

## Deployment: 2026-09-16, commit a16edb9

The login-probe fix is live on the public server. Cutover followed the
Windows production runbook: stopped-state backup
(`state-20260916T180038Z.tar.gz`, with SHA-256 sidecar), a code rollback copy
of the previous binary, maintenance marker, service stop, binary install,
state comparison, then restart.

Only the compiled `merc` binary changed. The three commits since the previous
deployment touch `src/` alone; no area data, dashboard, or Mudlet asset was
altered. Player state was byte-identical across the swap: 1,209 files, the
same combined SHA-256 before and after.

Verified against the public host afterwards: a bare newline and a
whitespace-only line both answer `Name:` instead of dropping the connection,
prompts still carry `IAC GA`, and `scripts/test_mudlet_handshake.py` passes
end to end. check-host.net reached port 9000 from five of six nodes; the one
timeout was Saint Petersburg, a routing path that also fails to other US
residential addresses, and eight of eight nodes succeeded earlier.

Still outstanding: retry a clean Mudlet profile now that the disconnect is
fixed, capture the authenticated in-game map and gauge screenshot, and send
the review request. Installing the interface is not the same as a completed
client review.

## Deployment: 2026-09-16, commit 4e357b9

Package 1.0.5 and the refreshed MAP/MUDLET help are live. 1.0.5 makes the
mapper paint itself on arrival rather than waiting for the player to click
in the window. Cutover followed the
Windows production runbook: a clean build from `main` in `/srv/toc/build`,
`--check-area` against the build tree, a code rollback copy of the previous
binary and help file in `/var/backups/toc`, maintenance marker, service stop,
install, `--check-area` again against the live tree, state comparison, marker
removed, restart.

Player state was byte-identical across the swap: combined SHA-256
`6d721306dda2c8b6...` before and after.

Verified against the public host afterwards: the GMCP handshake advertises
`Client.GUI {"version":"1.0.5"}` and `Client.Map` pointing at the world atlas,
both URLs return HTTP 200 (19,059 and 1,667,686 bytes), and the published
`.mpackage` contains the `tocgui atlas` alias and `loadAtlas` at 1.0.5.

Two CI failures were resolved in the same window. The recovery script's rebuild
stage had been failing on GitHub runners since `f86c810`: `install -o toc -g
toc` needs root and an existing account, and a runner is neither, so the stage
fell through to the rollback. It now drops the ownership flags when they cannot
apply, and a new scenario forces the missing-account case on every host.
Separately, `test_package_lua_compiles` had been skipping everywhere for want
of a `lua` binary, so the package's Lua was never parsed by anything; CI now
installs `lua5.4` and the suite went from 8 skips to 7.
