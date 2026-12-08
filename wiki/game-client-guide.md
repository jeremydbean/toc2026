# Times of Chaos Game Client Guide

Times of Chaos supports traditional Telnet clients, a first-party browser
client, and an official Mudlet interface. Mudlet is the desktop option with an
automatic exploration map; the browser client prioritizes zero-install play.

## Mudlet And Automatic Mapping

Create a Mudlet profile for the game host on port `9000`. For the public host,
use `timesofchaos.com`; for local development, use `localhost`. Leave
**Enable GMCP** and **Allow server to install script packages** enabled. The
server advertises the official interface and the world map when GMCP
is negotiated, and a changed package version updates existing installations.
The map shows only what the character knows -- rooms walked into, areas whose
maps they hold, Dresden and the starting areas -- from GMCP `Map.Known`
(`mudlet/README.md`, "The fog").

The interface includes HP, mana, endurance, and experience gauges across
the top, character status, room status, and an embedded mapper. Each part is built on its own: if one fails in some
Mudlet version, the rest still appears and the failure is printed in the
main window. `Room.Info` adds rooms as they are
visited and refreshes the room name, area, terrain, and visible directional
exits on later visits. If an exit is removed or retargeted by a world update,
the mapped room is reconciled the next time the client receives its data.
Same-room data changes are also sent without requiring the character to move.

The map deliberately does not reveal secret exits or rooms the character
cannot see. Portals, `enter` routes, teleports, and scripted movement may not
draw normal directional links. Deleted rooms that cannot be revisited may stay
in the local map. The game text and `exits` remain authoritative: a secret way
is found by reading the room and acting on what it names (OPEN the thing it
describes, CLIMB, PUSH and the like), not by `search`, which only checks a
container or door for traps.
Map data is saved in the Mudlet profile rather than the character file.

Mudlet provides these local aliases:

```text
tocgui status
tocgui off
tocgui on
```

They report package/GMCP status (with the list of the other `tocgui`
commands), hide the interface, and restore it. Mapping continues while the
interface is hidden. `tocgui mapcheck` says what the map shows where you
stand and anything wrong with it; `tocgui levels on|off` chooses whether
Mudlet draws the floors above and below yours; `tocgui atlas` explains
loading the world map over the profile's own, which `tocgui atlas confirm`
does after saving a backup. If the package does not appear,
confirm both profile options above and reconnect. Manual assets and build
instructions are in [the Mudlet directory](../mudlet/README.md).

The Times of Chaos web client is a first-party MUD client served by the same
private web service as the administration dashboard. It works in current
desktop and mobile browsers and does not download third-party scripts, fonts,
or terminal libraries.

### Random Dungeon Floors

A random dungeon's floor (`HELP DUNGEON`) is drawn as it is explored, in a map
area of its own named `Dungeon <run>-<floor>`: only the rooms you have entered
on that floor and their ways out (unexplored stubs), the stair down once you
have seen it open, and a vault or the boss's chamber once you have entered it
or seen it through an exit. Marks: `E` entry, `v` stair down, `V` vault, `S`
shrine, `B` boss. The package deletes that area when you leave the floor or the
run ends, so no dungeon stays in the profile's saved map; one left by a closed
Mudlet is swept at the next start, connection or exit. Nothing is printed, so
a screen reader hears no difference. `tocgui note` refuses a dungeon room (its
number is another run's next time).

The game sends it only to a client whose `Core.Supports` names `Dungeon 1`
(the package does, from 1.5.21): `Dungeon.Map` (the whole revealed floor:
`run`, `floor`, `floors`, `name`, `area`, `here`, `rooms`) on arrival, a new
connection or a package reload; `Dungeon.Room` (`run`, `floor`, `area`, `here`,
and `rooms`: the room stood in and any vault or boss chamber it shows) as you
move or the room changes; and `Dungeon.End` (`run`, `floor`, `area`, `reason`
`floor`, `left` or `ended`) when the floor the client holds is left. Each room
is `num`, `name`, `x`, `y`, `z`, `environment`, `kind` (`room`, `entry`,
`stairs`, `vault`, `shrine`, `boss`), `visited`, and for a room entered its
`exits` and `doors`. `Room.Info` for a dungeon room then carries `map` with the
same area and square. Source: `src/dungeon_map.c`.

`Dungeon.Status` (Dec 7, 2026; package 1.5.25), to the same clients, is what
DUNGEON's first line says, as numbers, sent whenever it changes: in a run
`run`, `floor`, `floors`, `level`, `cleared` and `total` (the floor's foes, as
DUNGEON counts them), `left` (minutes), `stairs` (the stair is open),
`complete` (the boss is slain) and `inside` (false while out of it, after a
death); out of one `{"run":0,"cooldown":N}`, the minutes until DUNGEON START.
Source: `dungeon_gmcp_status` in `src/dungeon.c`.

One creature of each run's first floor carries a tattered dungeon map. While
you hold it, every floor of that run is sent whole (`"whole": true` on
`Dungeon.Map` and in `Room.Info`'s `map`: every room with its exits, the stair
and vaults marked); put away, the floor as walked comes back. `LOOK MAP` or
`READ MAP` draws the floor in text for any client (a screen reader hears it in
words). It never leaves its run.

From 1.5.22 the same `Dungeon 1` also adds a `dungeon` field to each dungeon
item in `Char.Items` (any other client's list is unchanged): a piece's
`quality` (`junk` to `legendary`) and `rank` (0-5), `bound`, `binds` (an epic
or legendary not yet taken), its `sockets` field (the stones set, filled
first, `""` for one standing empty), `hidden` (from 1.5.26: `true` while an
unidentified hidden affix waits to be awakened, `false` otherwise) and `power`
(a legendary's); a stone's `gem`, `type`, `grade` and `level`. The package's
Items pane draws each in its quality's colour, with what is set in it, bound,
hidden and power after it. Source: `src/dungeon_gmcp.c`.

### Screen Readers And Notes

`screenreader` in the game takes out colour, lines drawn only to decorate and
box borders, keeping every word; in Mudlet, `tocgui reader on` hides the
package's panes and map window as well.

`screenreader combat full|brief|quiet` thins the lines a fight prints:
`full` sends every blow, `brief` only your own and those at you that land,
and `quiet` none except a blow that takes a tenth of your health or more.
Deaths, kills, fleeing, warnings, prompts, tells and channels always come.
`screenreader combat` alone shows the setting. It is a game setting saved
with your character, not a client option, so it applies in Mudlet, a plain
telnet client and the browser client alike, and it works with screen reader
mode off -- useful for anyone who finds fights too noisy.

In Mudlet, `tocgui note <text>` keeps a note of your own on the room you stand
in; `tocgui notes` lists them, never naming a room your map does not show.

## Open The Client

The automated installation starts the client at:

```text
http://127.0.0.1:9001/client
```

The live server runs the same client. From any device, open:

```text
https://timesofchaos.com/client
```

No port is needed: Caddy serves it on the standard web ports with a real
certificate, and `http://` is redirected to `https://`.

The launchers can open it directly:

```powershell
.\toc.ps1 play
```

```bash
./toc.sh play
```

`open` remains an alias for `play`. Use `toc.ps1 admin` or `toc.sh admin` to
open the full operations dashboard.

Remote players must be able to reach the web service securely for the browser
client to work. Keep the administrative service private by default. If the
client is published, put it behind HTTPS and an access-controlled reverse
proxy; the game WebSocket uses the same origin as the page.

Traditional MUD clients can continue connecting directly to the game host and
port, normally `localhost:9000`.

The browser client does not currently include the Mudlet automatic mapper.

## Play Workspace

The client connects automatically when opened. The header reports Connecting,
Connected, Game unavailable, or Disconnected. Use **Connect** and
**Disconnect** to control the session manually. Unexpectedly closed sessions
reconnect when the Reconnect preference is enabled.

The terminal supports:

- standard and bright ANSI foreground colors
- standard and bright ANSI backgrounds, reverse video, and text attributes
- all 256 indexed colors and exact RGB colors (semicolon or colon SGR syntax)
- Telnet ECHO negotiation for password fields
- output split across network frames
- server-driven paging for long command output
- bounded display and transcript buffers
- optional line wrapping and timestamps
- adjustable fixed terminal text size
- local command echo

The command line sends normal input when Enter is pressed. Up and Down move
through the current session's command history. Password input is masked and is
never added to history, local echo, aliases, or the downloaded transcript.
Submitting an empty command sends a single terminal newline without adding a
blank command to local echo, history, or the transcript.
Separate normal commands with semicolons to run them in order, for example
`look; north; get sword`. The line goes to the game as typed and the game
splits it, the same way Mudlet's lines are split. Empty segments are ignored,
and a line may hold up to 20 commands. Semicolons inside matching single or
double quotes remain part of that command; use `\;` for a literal unquoted
semicolon. An ALIAS or a password line is never split, and the BUILD wizard
gets a semicolon-holding answer whole. Command history stores the line as one
entry, and local echo shows it as sent.
Clicking the terminal focuses the command line for immediate typing. Selecting
terminal text keeps the selection active so it can still be copied.

The desktop command panel includes movement, character, and combat actions.
Mobile layouts keep a compact command strip beneath the input. Every quick
action uses the same command path as typed input.

## Routes

The Routes panel lists every published way to walk somewhere, named for the
zone with its builder in brackets -- `Moria (Alfa)` -- so the list reads and
sorts by destination rather than by whoever built it. The same list appears in
the dashboard's Routes view and both read the public `/api/directions`.

Clicking a set of directions sends it to the game. **Copy** puts it on the
clipboard instead, for pasting into another client.

Tick **Mudlet style** to separate the copied commands with `;;` instead of
`;`. Mudlet treats a single semicolon as ordinary text and needs two to break
one line into several commands, so directions copied without this ran as one
long nonsense command. The setting is remembered in the browser and changes
only what is shown and copied: the client's own send button always uses the
stored single-semicolon form, and `/api/directions` is unchanged, so anything
else reading the feed is unaffected.

## Aliases

Open **Session**, then use **Add** under Aliases. An alias contains:

| Field | Purpose |
|---|---|
| Alias | The first word typed in the command line |
| Command | The game command sent in its place |
| Pin | Adds a one-tap button above the command line |

Use `{args}` where arguments should be inserted. For example:

```text
Alias:    ca
Command:  cast 'armor' {args}
```

`ca Jeremy` sends `cast 'armor' Jeremy`. If a command has no `{args}` marker,
arguments are appended to it. Expansion occurs once; aliases do not expand
other aliases recursively.

Aliases and display preferences are stored only in that browser profile. They
are not written to character files or the server.

## Transcript

The download control in the header saves the current bounded session transcript
as UTF-8 text. ANSI control sequences, Telnet negotiation, and password input
are omitted. **Clear terminal** clears both the visible output and the current
download buffer.

## Administration

Open the command panel and select **Admin**. Default local installations unlock
this panel automatically through an HttpOnly browser session; the permanent
admin token is not exposed to client JavaScript. Remote deployments and local
installations with `WEB_ADMIN_LOCAL_UNLOCK=0` use the server's
`WEB_ADMIN_TOKEN`. Manual token entry uses session storage by default;
**Remember on this browser** uses local storage until the token is cleared.

The embedded admin workspace provides:

- game reachability, player-save count, area warnings, and room totals
- live, filterable Server Info and WizInfo activity with bounded history
- protected player lookup with character, resource, combat, and equipment data
- level-targeted WizInfo announcements
- validated immortal command queueing
- authenticated live logs and bounded log snapshots
- backup creation and recent backup archive status
- atomic dashboard area-data refresh
- confirmed game shutdown

Manual tokens are sent in `X-Admin-Token` headers or as the first message on the
protected log and server-activity WebSockets. Local auto-unlock uses an
HttpOnly, SameSite=Strict
cookie. Neither form is included in a URL. Select **Lock** to clear the current
session and browser token storage. Reloading a loopback page can establish a
new local session while local auto-unlock remains enabled.

Use **Dashboard** inside the admin panel for full world search, area maps,
health findings, gear analysis, and the complete operations interface.

## Client Security

- The game and log WebSockets accept same-origin browsers. Native clients
  without an Origin header remain compatible.
- Additional trusted browser origins require `WEB_ALLOWED_ORIGINS`, as a
  comma-separated list of complete origins such as `https://mud.example.com`.
- Oversized and binary browser-to-game frames are rejected by the bridge.
- Server output is rendered through text nodes. ANSI data becomes fixed CSS
  classes and validated hexadecimal color properties, never HTML. Unsupported
  control strings, such as terminal titles and hyperlink metadata, are discarded.
- Administrative routes remain disabled when `WEB_ADMIN_TOKEN` is unset.

Do not publish the administration listener directly to the Internet. Use TLS,
network access controls, and a reverse proxy or VPN when remote access is
required.

## Troubleshooting

### Game Unavailable

Check the full dashboard's game status, then confirm `MUD_HOST` and `MUD_PORT`
for the web service. In Docker, the web service and game normally share one
container and use internal port `9000`.

### The Page Loads But The WebSocket Fails

Confirm the reverse proxy forwards WebSocket upgrades for `/ws`, `/ws/logs`,
and `/ws/events`.
The public page and WebSocket must use the same host. Add a deliberately
different trusted origin to `WEB_ALLOWED_ORIGINS` only when the deployment
requires it.

### Admin Unlock Is Rejected

Read `WEB_ADMIN_TOKEN` from the host's private `.env` file. Restart the web
service after changing it. A missing token disables protected administration;
an incorrect token is rejected. For local automatic access, also confirm
`WEB_ADMIN_LOCAL_UNLOCK=1`, `WEB_ADMIN_BIND=127.0.0.1`, and that the page was
opened with a loopback hostname rather than a LAN address.

The live host deliberately sets `WEB_ADMIN_LOCAL_UNLOCK=0`, so manual token
entry is expected there; its token lives in `/etc/toc/web.env` and survives
deploys. Read it with `sudo` on the host without printing it anywhere shared,
and paste it into the authentication dialog. **Remember on this browser** keeps it
in that browser profile until **Lock**, browser-data clearing, or token rotation.

### The Address Refuses The Browser

Use `https://timesofchaos.com/` for the dashboard or
`https://timesofchaos.com/client` for play. If those fail, confirm the
proxy, the service and its listener (loopback only) on the host:

```bash
systemctl status caddy toc-web
ss -ltn 'sport = :9001'
```

The live host should show `127.0.0.1:9001` only, with Caddy on 80 and 443 in
front of it (`ss -ltn 'sport = :443'`). The generic Docker/default profile
also shows `127.0.0.1:9001` and requires a local browser or SSH tunnel.

### Colors Look Wrong

Use `COLOR ON` to enable ANSI output and `COLOR LIST` to see the named choices.
For example, `COLOR GOSSIPS ORANGE` selects one of the 24 extended colors.
Both web consoles support the classic 16-color palette, all 256 indexed colors,
and exact RGB colors. Unsupported terminal cursor-control sequences are ignored.

The admin dashboard's **Game console** also renders ANSI colors and text
attributes, including sequences split across incoming network messages. Refresh
the admin page after a web asset update. Clear removes visible scrollback without
changing the current game color; reconnecting resets terminal decoding state.
The player client's Clear also resets its display color without changing server
settings or password masking. An unfinished sequence from a disconnected
session cannot consume text from the new connection.

The C server converts its internal `{HH}` color markers before sending output;
the browser client intentionally parses ANSI only. Seeing literal markers such
as `{0D` or `{0F` indicates an outdated server binary or a server output path
that bypassed `send_to_char()`/`page_to_char()`. Rebuild and restart first, then
report the exact command if the markers remain.

## Related Guides

- [Player Guide](player-guide.md)
- [Web Admin Guide](web-admin-guide.md)
- [Hosting Guide](hosting-guide.md)
- [Operator Guide](operator-guide.md)
- [Security Policy](../.github/SECURITY.md)
