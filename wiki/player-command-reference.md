# Player Command Reference

This page groups the player-facing command surface by purpose. It is a map, not
a replacement for live help. Commands can depend on level, class, guild, race,
learned skill, position, equipment, room, NPC, or server rules.

Use these discovery commands first:

```text
commands
help <topic>
skills
spells
groups
gainlist
teachlist
socials
autolist
```

The interpreter usually accepts unambiguous prefixes, but full command names
are safer for `quit`, `delete`, `password`, `remort`, PK actions, purchases, and
staff-assisted recovery. Multiword spell names need no quotes - `cast` takes
the longest run of leading words that names a spell and treats the rest as
the target - though quoting still works:

```text
cast cure light self
cast 'cure light' self
```

Many character and object lookups support a numbered keyword such as
`2.guard` or `3.sword` when several visible targets share a name.

## Direction And Travel

| Commands | Use |
|---|---|
| `north`, `east`, `south`, `west`, `up`, `down` | Cardinal and vertical movement |
| `northeast`, `northwest`, `southeast`, `southwest` | Diagonal movement |
| `n`, `e`, `s`, `w`, `u`, `d`, `ne`, `nw`, `se`, `sw` | Direction abbreviations |
| `exits`, `look <direction>` | Inspect known routes |
| `run <direction> [distance]` | Move repeatedly in one direction, default/max 30 |
| `speedwalk <route>` | Follow compact lowercase routes such as `3n2e1s` |
| `walkto <place>` | Walk to an area, a guild hall, a guildmaster or trainer, the guild clerk, or the Temple from wherever you stand, a room every half second; any other command stops you |
| `walkto`, `walkto guilds`, `walkto trainers`, `walkto areas` | List the places `walkto` knows |
| `walkto quest` | Walk to the area your quest is in |
| `walkto hermie` | Walk to Hermie, the free spellup healer, wherever she stands |
| `walkto stop` | Stop walking |
| `enter <portal>` | Step into a portal in the room (`enter portal`); some charge or need an item |
| `climb`, `crawl`, `jump` | Use area-defined movement features |
| `ride`, `mount`, `dismount` | Control supported mounts |
| `track <target>` | Use tracking skill where available |
| `search <container\|direction>` | Check a closed, locked container or door for traps and disarm one (search skill); not a room search for hidden exits |
| `recall`, `/` | Pray for transport to your recall point; a curse blocks it |
| `recall set` | Make this room your recall point (once per 30 minutes) |
| `recall default` | Send your recall point back to the Temple |
| `recall where` | Show your recall point and when you may move it |
| `where`, `where corpse`, `areas`, `scan` | Orient within the world; `where corpse` locates your corpses (including inside random dungeons) |
| `astral walk`, `project`, `shift`, `telekinesis`, `tk` | Specialized psionic travel, scouting, and retrieval when learned |

Contextual movement may also be attached to `push`, `pull`, `move`, `turn`,
`flip`, `burn`, or a specific noun described in the room.

## Observation And Character Information

| Commands | Use |
|---|---|
| `look`, `examine`, `read` | Inspect the room, targets, or text; `read` a Hyrule compass points toward the Triforce chest |
| `listen <direction>` | Listen through a closed, non-secret door for anyone beyond it (Listen at Door skill) |
| `score`, `attribute`, `affect` | Level, stats, resources, and active effects |
| `maps [all]`, `read <map>` | The maps you hold and how much of each area you have walked; `read` an area's map to learn it (the Mudlet map shows only what you know) |
| `alignment`, `devote light/dark/balance` | Your alignment tier, its perks and how to move it; `devote` works at the Temple |
| `achievements [view]` | Points and progress for levels, bosses, relics, crafting, economy, unusual deaths, quests, exploration, and Hyrule |
| `redeem` | Spend achievement marks on cosmetic and convenience perks |
| `souvenirs` | A keepsake of each area you have walked end to end; cosmetic, nothing carried |
| `diary [yesterday \| yyyy-mm-dd \| list]` | Your day written down: time played, levels, kills, deaths, quests, achievements, skills, areas, things gained, coin in and out (the last 30 days) |
| `equipment`, `inventory`, `worth` | Worn items, carried items, and carried coin with experience to level (`balance` shows the bank) |
| `errand`, `errand take <1-3\|all>`, `errand abandon <1-3>`, `errand expedition [abandon]` | Three starter errands (levels 1-10, paid once) and, from level 5, a daily expedition to an area at your level |
| `hunting`, `hunting <level>` | Up to five creatures to hunt at a level, one an area, with the `walkto` to each: kill time and experience an hour, measured from players' kills where enough exist, else estimated |
| `consider <target>` | Size up a fight before starting it; counts your skills and spells once it has seen three of your solo kills |
| `danger` | Danger Sense: the other players in your area, roughly how far, and how many are stealthed |
| `compare <item> [item]`, `compare upgrades [slot]`, `compare profile` | Which gear makes you hit harder; the best gear you can get today |
| `cast identify <object>` | Identify a carried, worn, or floor item with a tooltip card and `compare` verdict, awakening any hidden dungeon affix; knowing `identify` also tags upgrades `(Upgrade)` |
| `lore <object>` | Inspect an item with lore knowledge (senses a hidden dungeon power without awakening it) |
| `count` | Show population/count information supported by the game |
| `time`, `weather` | World time and environmental state |
| `holidays`, `holidays <year>`, `holidays on <yyyy-mm-dd>` | The holiday on now and this year's dates; another year's; what one day is |
| `who`, `whois`, `wizlist` | Connected players and staff information |
| `info`, `news`, `changes`, `motd`, `story` | Server and world notices |
| `credits`, `rules` | Attribution and conduct rules |

## Inventory And Equipment

| Commands | Use |
|---|---|
| `get`, `take` | Pick up an object or retrieve it from a container |
| `pick` | Pick a lock on a door or container; a lock that cannot be picked says so at once |
| `put` | Place an object in a container |
| `stash`, `stash put <item>\|all`, `stash get <item>`, `stash buy`, `stash link <character>` | Storage that survives reboots: items go in from anywhere and come out at the Temple altar; `stash buy` adds room; two of your characters may share |
| `drop` | Drop an object, or coins: `drop 20 gold` |
| `give` | Give an object or coins: `give 5 silver guard` |
| `wear`, `wield`, `hold` | Equip an object; `hold` takes wands, staves and other held items (a light goes in the light slot) |
| `secondary` | Equip or manage a secondary weapon where allowed |
| `remove` | Unequip an object |
| `sacrifice <object>`, `sacrifice <object> all`, `junk <object>` | Destroy an object lying on the ground for a little copper (`junk` is `sacrifice`). A corpse or container that still holds anything needs `all`, which gives the gods its contents too; a player's corpse that holds anything is always refused |
| `open`, `close`, `lock`, `unlock`, `pick`, `doorbash` | Operate doors and containers |
| `fill`, `drink`, `eat`, `feed` | Food, drink, and containers |
| `quaff`, `recite`, `brandish`, `zap` | Activate potions, scrolls, staves, and wands |
| `brew`, `concoct`, `scribe` | Create class-supported consumables |
| `shoot` | Fire a bow at an adjacent target; in Hyrule, its bow (with a quiver, a gold coin a shot) or a boomerang at an enemy in the room; or the Silver Arrow finisher |
| `bomb`, `burn`, `flip`, `play`, `pull`, `push`, `move`, `turn` | Item or area-specific interactions; in Hyrule `bomb` and `burn` also strike an enemy |
| `hearts` | Your Hyrule heart count, which the White and Magical Swords ask for |

Normal bow shooting requires Archery, targets visible mobiles through open
adjacent exits, and does not use a separate ammunition item. Shots can improve
Archery, and normal ranged attacks cannot target players. In Hyrule, a level 54
or higher character wielding the Silver Arrow can use `shoot ganon` in the same
room after Ganon flashes red. That special shot requires no Archery skill and
does not consume the Arrow.

## Shops, Services, Money, And Games

| Commands | Use |
|---|---|
| `list` | List a shop, healer, or context-specific service |
| `buy`, `sell`, `value` | Trade with a shopkeeper; `sell` is immediate, so `value` first |
| `repair <item>`, `repair all`, `repair quote <item>\|all` | Repair a worn or carried item at a smith, or everything you can afford, cheapest first; `quote` shows the price anywhere, free |
| `heal` | List or buy healer services |
| `buff [spell\|group]` | Ask Hermie, the free healer, for her spells, when she is about |
| `dungeon [start\|enter\|join\|leave\|return\|shrine\|status]` | Random dungeon runs from Hollis Vane's hall (`dungeon enter` is `dungeon start`) |
| `socket`, `unsocket`, `combine`, `gems`, `salvage`, `reforge`, `add socket`, `identify` | Mirabel Ashgrove's dungeon jeweler services (`salvage <junk\|common\|magic\|rare>` / `all.<quality>` for exact quality; `all <quality>` / `<quality> all` for that quality and lower; `identify` wakes hidden affixes) |
| `donate` | Send an eligible object to donation handling |
| `balance`, `deposit`, `withdraw` | Use a bank |
| `exchange`, `convert` | Convert supported currency or resources |
| `gamble`, `slots`, `bet`, `roulette`, `poker` | Use supported gambling NPCs or rooms |

Invoke a command without enough arguments to see its local syntax. Shop and
bank commands require the appropriate NPC or room.

## Combat

| Commands | Use |
|---|---|
| `kill`, `hit` | Start a fight with a creature; both refuse players |
| `murder` | Attack a player; the victim yells and it is logged. `mur`/`murde` only say to type it in full |
| `cast` | Cast a known spell |
| `flee` | Attempt to escape combat |
| `wimpy`, `wimpy <number>` | Try to flee automatically when a blow leaves you below that many hit points (`wimpy` alone: a fifth of your maximum) |
| `wimpy afk`, `wimpy afk flee\|recall\|off` | Show or set what to try if you are attacked while AFK; see [AFK and idling](#afk-and-idling) |
| `rescue` | Attempt to redirect an ally's opponent |
| `backstab`, `bs` | Thief-style opening attack when available |
| `bash`, `trip`, `dirt`, `disarm`, `kick` | Common physical control and attacks |
| `berserk`, `smite`, `shove` | Specialized physical abilities |
| `blinding`, `fists`, `stunning`, `nerve`, `steel`, `crane`, `iron` | Monk martial arts, unarmed: Blinding Fists is a flurry of four to six blows, Stunning Blow stuns, Nerve Damage lowers dexterity and stops natural recovery |
| `confuse`, `ego whip`, `mindblast`, `nightmare`, `pyrotechnics`, `torment` | Specialized magical or psionic combat |
| `mindbar`, `mindleech`, `enervate`, `psionic`, `psychic`, `transfusion` | Specialized psionic defense, draining, and healing abilities |
| `topten` | The leading player killers |
| `dummy`, `dummy report`, `dummy leaderboard` | The training yard: set up the dummy, read a run, see the benchmark board (down then south from the Oak Tree Square) |

This is not a skill list. `skills` and `spells` are authoritative for the
character because learned commands and level gates vary by build.
See the [Psionics Guide](psionics.md) for all 17 powers and their costs.

## Rest, Visibility, And Position

| Commands | Use |
|---|---|
| `stand`, `sit`, `rest`, `sleep`, `wake` | Change position and recovery state |
| `hide`, `sneak`, `stealth`, `visible` | Control learned visibility states |
| `levitate` | Use learned levitation |
| `arrive`, `depart` | Customize supported arrival/departure behavior |

Many commands require standing, resting, or fighting. If a valid command is
rejected, check position and active effects with `score` and `affect`.

## Advancement, Guilds, And Remorts

| Commands | Use |
|---|---|
| `leveling` | Review advancement state |
| `practice` | List or improve abilities with a trainer |
| `train` | Improve supported attributes/resources |
| `groups` | Review skill groups |
| `gain`, `gainlist`, `teachlist` | Buy skills; list what you can learn and where; list who can practise what you know |
| `gain convert` | Turn ten practices into one training session; `gain` spends sessions, and says what a skill costs and what you have when you are short |
| `join` | Join a guild at Melancholy the guild clerk, levels 3 to 5, one gold; a castle head adds castle members |
| `join switch <guild> [confirm]` | Once, first life, level 15 or below: change guild, with what only the old guild gave taken back and its cost refunded |
| `remort` | Begin a new life at level 3 from levels 54-58 (`help remort`, `help 'remort gifts'`, `help 'remort classes'`) |
| `outfit` | Request supported starter equipment |
| `roll` | Use character-roll behavior where allowed |

Choose a guild before level 6. See [Player Guide](player-guide.md) for the exact
remort thresholds and class/race restrictions.

## Groups And Followers

| Commands | Use |
|---|---|
| `follow` | Follow another character or stop following self |
| `group` | Review or change group membership |
| `lfg`, `lfg on\|off`, `lfg list` | Mark yourself looking for a group for an hour; list who is looking near your level and the helpers on |
| `helper`, `helper on\|off` | From level 10, mark yourself glad to help newer players (kept between logins) |
| `gtell` | Send a group message |
| `report` | Say your current and maximum hit points, mana and endurance, and your experience, to the room |
| `order` | Command your charmed followers; a charmed player obeys only for what happens in the room |
| `split` | Split coins with the group: `split 30 silver` (gold if no kind is named) |
| `autoassist`, `autosplit` | Toggle automatic group behavior |
| `nofollow`, `noloot` | Set follower and corpse-loot preferences |
| `nosummon` | Refuse supported summon effects |

## Communication And Notes

| Commands | Use |
|---|---|
| `say`, `'` | Speak in the current room |
| `tell`, `reply` | Private conversation |
| `gossip`, `question`, `shout`, `yell`, `music` | Public or regional channels |
| `gtell` | Group channel |
| `emote`, `pose` | Role-play actions |
| `note` | Use the in-game note system |
| `channels` | Review channel settings |
| `quiet`, `deaf` | `quiet`: only says and emotes; `deaf`: no tells. `shout` alone toggles hearing shouts |
| `ignore <player>`, `ignore`, `ignore clear` | Stop hearing a player (up to 20; kept between logins); the same again takes them off |
| `beep` | Staff-level or context-limited alert command |
| `afk`, `afk <message>` | Mark yourself away; tellers see your message. `afk` again, a new command, a step elsewhere, or a tell you send clears it. The game also marks you after about ten minutes without a new command; see [AFK and idling](#afk-and-idling) |

Some channel commands are level-gated or may be disabled by local rules.

### AFK and idling

Two separate clocks run while you are away:

- **Auto-AFK** marks you AFK after about ten minutes without a *new*
  command. A client re-sending the same few lines does not count as play
  unless it walks you somewhere. Your next new command, or a step of your
  own, clears it. AFK never logs you out, and while you are AFK
  pickpockets leave your purse alone.
- **The idle limit** counts game ticks with no input at all: 30 ticks, plus
  2 for every five levels, doubled from your third remort (level 50 with no
  remorts is 50 ticks; level 56 with three is 104). A tick is 40 to 80
  seconds, so treat these as rough times, not exact minutes. Past the limit
  a connected player goes to the void and a link-dead one is saved and
  logged out. Staff are exempt.

`wimpy afk flee` or `wimpy afk recall` sets what to try if something attacks
you while you are AFK: flee at the first blow, whatever your hit points, or
recall. It is an attempt under the usual rules, not a guarantee: a failed flee
is tried again at the next blow, a recall from a fight costs what `recall`
costs, and a room that blocks recall still blocks it. `wimpy afk off` turns it
off; the setting is saved.

## Quests And PK

| Commands | Use |
|---|---|
| `aquest` | Main automated quest command family: kill or recover quests, rush and emergency contracts, a streak bonus |
| `pkill <password>` | Become a player killer for good, from level 15 (staff can lift it; a remort clears it) |
| `steal` | Attempt theft; rules and consequences apply. A fumble is bad luck; "too wary" means the target is beyond your level |
| `murder` | Explicit player-hostile attack |

Use `rules`, `help pkill`, `help aquest`, and local staff guidance before taking
an irreversible action.

## Preferences And Output

| Commands | Use |
|---|---|
| `autolist` | Show automatic settings |
| `autoexit`, `autogold`, `autoloot`, `autosac`, `autosplit`, `autoassist` | Toggle automatic actions |
| `brief`, `compact`, `scroll` | Control output density and paging |
| `color` | Configure color |
| `damagenumbers` | Toggle numeric damage display |
| `screenreader`, `screenreader on\|off` | Text for reading aloud: no colour, no decorative lines or box borders, every word kept; saved with your character |
| `screenreader combat`, `screenreader combat full\|brief\|quiet` | How many blow lines you get: every one, only yours and those at you that land, or none but a blow that takes a tenth of your health. A saved game setting, so it works in every client and with screen reader mode off; deaths, warnings, prompts and speech always come |
| `prompt` | Configure the command prompt |
| `alias` | Manage server-side aliases; one may run up to ten commands separated by `;` |
| `description`, `title` | Customize character presentation; a title you set stays through levels until `title default` |

`AUTOGOLD` takes currency directly from a defeated mobile's corpse when
`AUTOLOOT` is off. `AUTOSAC` sacrifices only empty corpses; anything that was
not selected or could not be carried remains safely in the corpse.

## Client Features

`map`, `mudlet`, `gmcp`, and `webclient` are help topics rather than game
commands. The official Mudlet package provides gauges and an automatic mapper;
its local `tocgui status`, `tocgui off`, and `tocgui on` aliases inspect or
toggle that interface. The first-party browser client provides aliases,
semicolon command chains, quick actions, reconnect support, and transcript
download, but does not currently include Mudlet's automatic mapper. See the
[Game Client Guide](game-client-guide.md) and the corresponding live help.

## Character And Session Management

| Commands | Use |
|---|---|
| `save` | Save now. The game also saves you every tick (typically 40 to 80 seconds) and when you quit. Keys other than Hyrule's small keys, blank maps and quest recovery items are never saved |
| `quit` | Save and leave the game. If that first save definitely fails, you stay in the game with nothing lost and are told to try `quit` again |
| `qui` | Only a reminder: `quit` must be typed in full (`quie` is `quiet`) |
| `password` | Change the character password |
| `delete` | Begin permanent character deletion; read every confirmation |

Use a unique password. Passwords are stored as SHA-512 crypt hashes and a new
one counts every byte; a password carried over from the old DES format counts
only its first eight until it is changed. The password travels over unencrypted
Telnet.

## Feedback And Help

| Commands | Use |
|---|---|
| `help <topic>` | Search in-game help |
| `adventure` | A few things you might do next, each with its command or `walkto`: Mud School, first fight, training, the guild choice, a quest, areas at your level, company. Read-only; never sent unasked |
| `adventure return`, `adventure back` | Coming back: how long you were away, what you left under way (a quest and its time left, errands or an expedition, the next Triforce piece, rested experience), whether a quest is ready, the next command to type, and the tutorial hints you have already had. It never names a quest target, a place you have not been told of, or a hint you have not earned |
| `tutorial`, `tutorial on`, `tutorial off`, `tutorial next`, `tutorial <topic>` | The new-player hints: status, turn them on or off (progress is kept), show the next one now, or one you have had again |
| `commands` | Show currently available commands |
| `socials` | List social actions |
| `bug` | Report incorrect behavior |
| `typo` | Report text or spelling problems |
| `idea` | Submit a suggestion |
| `rules` | Read conduct rules |
| `credits` | Read codebase attribution |

When reporting a problem, include the room name/vnum if visible, the command,
the exact response, the expected result, and whether it is repeatable. Never
include a password or raw player file.

## The Oracle

An in-game seer who answers questions about the game.

| Commands | Use |
|---|---|
| `pray` | Go to the Oracle's sanctum (one seeker at a time) |
| `say <anything>` | In her sanctum, everything you say is said to her |
| `ask <question>` | The same, as a command |
| `say done` | Return to where you prayed (or go `down` through the beads) |
| `say wrong` | Report her last answer as wrong (filed for staff; she stops giving it) |

- She knows commands, classes, races, remorts, skills, areas, leveling, and
  what gear to seek for your class and level, and she has read the game's
  help. She can see what players and creatures wear, where things are right
  now, and where items drop. Follow-up questions in one audience work.
- She answers only questions about Times of Chaos, and keeps answers short.
- An audience lasts at most five minutes, less if you fall silent. However it
  ends, you return to where you prayed. Only a player killer comes back
  dazed (a minute, unless they prayed from a safe room).
- You cannot pray in battle, while something or somebody hunts you, or from
  a death trap; after a `flee` PRAY waits three minutes, ten after any fight
  with another player.
- Repeated off-topic questions make her leave; the gods may bar a troublemaker.

## Related Guides

- [Player Guide](player-guide.md)
- [Advanced Gear Comparison](gear-comparison.md)
- [Hyrule: First Quest](hyrule-area.md)
- [Wiki Home](Home.md)
