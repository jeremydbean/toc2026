# Times of Chaos Player Guide

This guide is for a player arriving in Times of Chaos for the first time. It
explains the normal progression loop and the systems that are easy to miss in a
classic text MUD. The live game remains authoritative: use `help <topic>` for
exact syntax and `commands`, `skills`, `spells`, `groups`, `gainlist`, and
`teachlist` for options available to the character currently logged in.

## Before You Connect

ToC uses plain Telnet. Your login name, password, commands, and game output are
not encrypted between your client and the server. The server stores passwords
as SHA-512 crypt hashes, and a password you set now counts every character. A
character made before November 2026 whose password has not been changed since
still has the old DES limit -- only the first eight characters count -- until
you choose a new one with `password`.

- Use a unique password that you have never used for email, banking, work, or
  another game.
- If your character is older than November 2026 and you have not changed its
  password since, set a new one with `password`: only then does every
  character of it count. Use a random mix rather than a word or reused phrase.
- Do not enter a sensitive password into aliases, triggers, logs, screenshots,
  or support messages.
- Ask the host whether they provide a TLS-wrapped connection, VPN, or secure web
  client if network privacy matters.

## Connecting

A dedicated MUD client provides better color, scrollback, aliases, triggers,
and reconnect handling than a raw Telnet program. Common choices include
Mudlet, TinTin++, MUSHclient, and CMUD. Configure:

| Setting | Value |
|---|---|
| Host | `timesofchaos.com` (or `localhost` for your own server) |
| Port | `9000` (plain Telnet) or `9443` (TLS; tick **Secure** in Mudlet) |
| Protocol | Telnet/MUD (or Telnet over TLS on `9443`) |
| Character set | Latin-1 or automatic |
| Local echo | Off unless the client requires it |

You can also play in the browser at `https://timesofchaos.com/client`, or make
a website account at `https://timesofchaos.com/` to create new characters in
the guided **Create Character** wizard, link existing characters, browse the
**Armory**, build a custom **Prompt**, reset an offline linked character's
game password, and launch the browser client without retyping your character
password. See [Website Accounts](website-accounts.md).

Raw `telnet <host> 9000` is useful for a connectivity check, but many current
Windows installations do not enable the Telnet client by default.

Mudlet is the recommended desktop client when you want gauges and automatic
mapping. Enable GMCP and server-installed packages in the profile; the server
then supplies the interface and the world map, which shows what your character
knows (see Maps And Exploration). In game, use `help mudlet`, `help map`,
`help maps` and `help gmcp` for current behavior and limitations.

## Creating A Character

Follow the login prompts to choose a new name, password, sex, race, and class.
Names and passwords are stored in a character file, so choose a stable name and
the unique password described above.

### Classes

| Class | Primary attribute | Starting weapon | General identity |
|---|---|---|---|
| Mage | Intelligence | Dagger | Broad arcane spellcasting and mana use |
| Cleric | Wisdom | Mace | Divine magic, healing, support, and durability |
| Thief | Dexterity | Dagger | Stealth, backstab, utility, and opportunistic damage |
| Warrior | Strength | Sword | Weapon damage, armor, attacks, and front-line control |
| Monk | Constitution | Dagger | Unarmed techniques, mobility, and mixed physical/mystic play |
| Necromancer | Intelligence | Dagger | Death-oriented spellcasting and specialized magic |

Monks may be Human or Dwarf. Necromancers may be Human or Elf. Other classes
can use any playable race.

### Races

Stats below are ordered `STR / INT / WIS / DEX / CON` and show base values,
then racial maximums. Equipment, training, spells, and other systems can modify
the effective value.

| Race | Base stats | Maximums | Innate traits |
|---|---|---|---|
| Human | 13 / 13 / 13 / 13 / 13 | 18 / 18 / 18 / 18 / 18 | Balanced baseline |
| Elf | 12 / 15 / 13 / 14 / 11 | 17 / 19 / 18 / 18 / 18 | Sneak, infrared, magic/poison resistance, iron vulnerability |
| Dwarf | 14 / 13 / 12 / 12 / 15 | 20 / 16 / 18 / 16 / 19 | Bash, infrared, magic/disease resistance, drowning vulnerability |
| Hobbit | 10 / 13 / 14 / 16 / 12 | 16 / 18 / 18 / 19 / 17 | Hide, poison/disease resistance, wind vulnerability, small size |
| Saurian | 14 / 12 / 12 / 13 / 13 | 17 / 18 / 18 / 17 / 18 | Infrared, poison immunity, fire resistance, cold vulnerability |

Race also affects advancement costs for some class and guild combinations. Use
the creation screens and in-game help when optimizing a particular build.

## Your First Session

After entering the world, run this short orientation sequence:

```text
look
score
equipment
inventory
achievements
autoexit
autogold
autoloot
commands
skills
spells
areas
save
```

New characters start with the **tutorial** on. It walks you through Mud School
room by room to its end, where the educated goblin holds the Mud School
diploma (held, it adds 10 to intelligence, wisdom and constitution), then
gives short hints tied to what just happened -- your first steps, picking up and
wearing gear, `consider`, `wimpy` and your first fight, kill and death,
`train`, `practice` and `gainlist` at a new level, `walkto` and `recall`,
the guild choice at level 3, and the optional `pkill` at level 15. One hint
at a time, never in a fight, a `walkto` or a page of text. `tutorial next`
shows one now, `tutorial <topic>` one you have had again, `tutorial status`
your progress, `tutorial off` stops them and `tutorial on` picks up where you
left off (characters made before it start with it off). While you make a
character, `help` at the class or alignment question reads about the choices
without making one.

Three small paid jobs help a first session along: `errand` lists them and
`errand take all` takes them -- slay three of Mud School's creatures, carry
Melancholy's letter to the questmaster above the oak (`walkto square`, then
`up` four times), and see four
landmarks of Dresden (the square, the Temple altar, the training yard and
the Hall of Heroes). Each pays once, up to level 10. From level 5,
`errand expedition` names an area made for your level and two or three of its
creatures to slay, once a day. `help errand` has the details.

At any time, `adventure` lists a few things you might do next, each with
the command or `walkto` that gets you there, and only what applies to you:
Mud School and its diploma (or putting on the one you have), your first
fight, practices and trains to spend, the guild choice at levels 3-5, the
errands and expedition you have under way (and whether more are on offer), a
quest (whether one is ready, or how to check on yours -- never its target),
up to three areas made for your level that you have not entered or not yet
walked end to end, and your group or how many players near your level are
on (a count, never names). It is only a list: it changes nothing, is never
sent unasked, and leaves the tutorial on or off as you set it. Every line is
plain text within 80 columns, so it reads the same in any client.

Coming back after a break, `adventure return` (or `adventure back`) recaps
where you left off: how long you were away; a quest under way and its minutes
left; errands or an expedition you took; your next Triforce piece, if you have
begun Hyrule; rested experience waiting; whether a new quest is ready; the one
command to type next; and the tutorial hints you have already had (`tutorial
<topic>` shows one again). It is spoiler-free: it names no quest target, no
place you have not been told of, and no hint you have not earned yet.

Then:

1. Read room descriptions and signs. Builders often place directions and
   mechanics in prose rather than a separate quest tracker.
2. Find opponents near your level and use `consider <target>` before attacking.
3. Return to a trainer or guildmaster when you have practices, trains, or new
   skills available.
4. Mages, clerics, thieves and warriors: choose a guild at level 3, 4 or 5
   (`help guilds`, `gainlist preview <class> <guild>`, `walkto melancholy`,
   `join <guild>`).
5. Use `save` after meaningful progress and before disconnecting.

`score`, `attribute`, `affect`, `worth`, `equipment`, and `compare profile`
together provide the clearest picture of the character.

## Reading The World

Core observation commands:

| Command | Purpose |
|---|---|
| `look` | Redisplay the room |
| `look <target>` | Inspect a character, object, feature, or direction |
| `examine <object>` | Inspect an object and, where relevant, its contents |
| `exits` | Show obvious exits |
| `scan` | Look for nearby characters |
| `where` | Find visible nearby players or landmarks supported by the area |
| `areas` | Show level ranges and area names |
| `consider <target>` | Estimate how dangerous an opponent is |
| `lore <object>` | Use lore knowledge to inspect equipment |
| `read <thing>` | Read notes, signs, boards, and readable objects |
| `search <container\|direction>` | Check a closed, locked container or door for a trap and disarm it (the search skill); a fumble can spring it. It does not find hidden exits |

Descriptions matter. A room can support `climb`, `crawl`, `jump`, `enter`,
`push`, `pull`, `move`, `turn`, `flip`, `burn`, or another contextual action
without presenting it as a normal compass exit.

## Movement

ToC supports ten directions:

```text
north east south west up down northeast northwest southeast southwest
n     e    s     w    u  d    ne        nw        se        sw
```

Useful movement commands:

```text
run <direction> [distance]
speedwalk <route>
enter <target>
climb <target>
crawl <target>
jump <target>
track <target>
recall
```

`run` moves up to 30 rooms in one direction; the default distance is 30.
`speedwalk` accepts compact lowercase direction tokens, for example:

```text
speedwalk 3n2e1s
speedwalk 2ne4w1d
```

Each count is capped at 30, and movement stops when ordinary movement fails,
combat starts, or the character can no longer continue. Use short routes in
unfamiliar areas because traps, aggressive mobiles, closed doors, and movement
costs still apply.

Door and container commands include `open`, `close`, `lock`, `unlock`, `pick`,
and `doorbash`. Most accept a direction or object name. Hidden doors may need to
be discovered before the normal door commands can target them.

Some locks cannot be picked at all, and `pick` says so on the first try. A
fumble -- the pick slipping, the tumblers dropping back -- means the lock can
open and the roll missed, so trying again is worth it. Most locked doors in the
world are of the first kind; a key or `doorbash` is the way through them.

### Maps And Exploration

The Mudlet map shows what your character knows: every room you have walked
into, every room of an area whose whole map you hold, and all of Dresden, Mud
School and Limbo. Everything else stays hidden until you find it.

- **Map items.** A slain monster now and then drops the map of the area it fell
  in. `read map` learns it for good and uses the parchment up; a map you already
  know is left whole, to sell or give away.
- **The wandering cartographer.** Odric Penwhistle turns up now and then in one
  of the world's areas for half an hour or so. Nothing finds him from afar, he
  fights back, and he drops the whole map of the area he falls in.
- **Hyrule.** Each dungeon's own map, found inside it, fills in that dungeon.
- `maps` lists the areas you hold a map of or have set foot in, with how many of
  each area's rooms you have walked; `maps all` lists every area. Walk into
  every room that counts of an area of ten rooms or more -- death traps, guild
  halls and newbie or hero rooms do not -- and it is explored.

Ten exploration achievements reward maps held (1, 5, 10 and 25), areas
explored (1, 5, 10 and 25), the cartographer's defeat and all three together.
See `help maps`.

Every area walked end to end also leaves a keepsake: `souvenirs` lists one
per area -- a sketch, a pressed flower, a pebble from one of its rooms --
chosen for your character alone, the same each time, and weighing nothing.
Areas explored before souvenirs existed count too.

### Recall

`recall`, or `/`, prays for transport to your recall point. It halves your
movement (out of a fight, only up to level 57), it can fail on a skill check,
and about one recall in twenty-five drops you in a random eligible room
instead, so it is a good escape, not a guaranteed one. Recalling out of a
fight also costs 25 experience. From the third remort on it always succeeds
and never misfires.

Your recall point starts at the Temple of Devota in Dresden, and you can move
it:

| Command | Effect |
| --- | --- |
| `recall set` | Make the room you are standing in your recall point |
| `recall default` | Send it back to the Temple |
| `recall where` | Where it is now, and whether you may move it yet |

Pick somewhere you keep going back to: a hunting ground you are working
through, a questmaster, the shop you live out of. A room has to be one recall
works in, so no-recall rooms, jails, death traps and private rooms are all
refused.

You may move your recall point once every 30 minutes, and not while you are
fighting or while the blood is still up from a fight. `recall default` is
exempt from all of that - you can always send it back to the Temple, so a
choice you regret can never strand you.

`word of recall` is a different journey, and the differences are the reason
to carry it. It always goes to the Temple whatever you have set, so between
the spell and the skill you have two places to reach in a hurry. It also
works while you are cursed, where `recall` does not: a curse silences your
own prayer but has no hold over somebody else's magic. A scroll or potion of
recall carries the same spell and behaves the same way. The Recall Ring, and
being pulled to safety while link-dead, also go to the Temple.

Some areas disable recall and provide their own exit path. In Hyrule that is
the nine dungeons: inside a `Level N` dungeon, recall will not take you out,
and you leave the way you came. The Hyrule overworld, its sword caves, shops,
repair rooms, money games, warp halls and both mazes allow recall. The Lost
Woods let you out east and the Lost Hills west, as on the NES; any other
wrong turn walks you back to the start of the maze. Do not enter a
dangerous one-way area assuming `recall` will always rescue you.

## Combat

Start with `consider <target>`, then use `kill <target>` for a normal NPC fight.
CONSIDER weighs both sides' weapons, armour, hit chance and defences, and once
you have killed three foes alone it adds the damage your own skills and spells
did a round in your recent fights, and says how much; it learns again as you
level. Fleeing and luck are not in it, so treat its verdict as a guide.
Class and guild abilities appear in `skills` and `spells`; read each relevant
help topic before spending practices.

To find something to fight, `hunting` names up to five creatures worth hunting
at your level (or `hunting <level>` for any level 1-59), each in a different
area with the `walkto` that reaches it, and how long a kill takes and the
experience an hour it comes to. A creature marked **measured** is timed from
players' own kills near that level, shown only once at least three characters
have hunted it and never naming anyone; the rest are **estimated** from the
creature itself. It deliberately spreads its picks -- the quickest, the safest
and the least crowded each get a place -- so a level's players are not all
sent to the same rooms. `help 'hunting grounds'` is a hand-written guide to a
few areas.

Common combat controls:

| Command | Purpose |
|---|---|
| `kill <target>` | Begin ordinary combat |
| `cast '<spell>' [target]` | Cast a known spell |
| `flee` | Attempt to leave combat |
| `wimpy <hp>` | Automatically attempt to flee below a hit-point threshold |
| `wimpy afk flee\|recall\|off` | What to try if you are attacked while AFK (see [Communication](#communication)) |
| `rescue <ally>` | Attempt to take over an ally's opponent |
| `report` | Report current resources to the group |
| `autoassist` | Toggle automatic entry into supported allied combat |
| `shoot <target>` | Fire a wielded bow at a visible mobile through an open adjacent exit |

Current bow combat requires a bow and the archery skill. It does **not** consume
or require a separate ammunition object, and normal ranged attacks cannot
target players. Successful and missed shots can improve Archery. On a
successful hostile shot, an NPC may move toward the archer and retaliate.

`murder` is the explicit player-hostile form of attack and can carry PK
consequences. Read `help pkill`, `help murder`, and the server rules before
using it.

### The Training Yard

A dummy that cannot be killed, for finding out what your gear and spells
actually do. From the centre of the Oak Tree Square go `down`, then
`south`; `north` walks back out, and in Mudlet `walk dummy` takes you
there. The yard takes one fighter at a time.

`kill dummy` starts the standard fight: twenty-five rounds against a dummy
at your level that dodges, parries, blocks and hits back. Neither of you
can die there, nothing is learned there, and when the run ends you are put
back the way you were when it began rather than healed. The report breaks
the fight down attack by attack, both ways, and the standard fight is
ranked on `dummy leaderboard`. `dummy` alone shows every setting; change
any of them and the run is not ranked. See `help dummy`.

### Rest And Recovery

Use `rest`, `sit`, `sleep`, `stand`, and `wake` to control position and recovery.
Food, drink, healers, potions, spells, regeneration, and equipment can affect
recovery. After the first remort, hunger and thirst conditions are disabled by
the remort system.

Hunger and thirst each halve your healing, and left alone they hurt: each tick
spent starving takes 2% of your maximum hit points, rising a point a tick to
8%, and each tick parched takes 3%, rising to 10%. They never take you below
one hit point, and eating or drinking starts the count over. You cannot
`sleep` while starving or parched, and either wakes you. Heroes, remorted
characters and staff are spared, and nothing is taken while you are
link-dead, idling in the void or in the Oracle's sanctum. See `help hunger`.

### Death And Corpses

Death behavior can vary with character state, area, and PK context. Read the
messages shown at death, use `where` and room descriptions to navigate, and ask
another player for retrieval help when needed. Avoid quitting in the middle of
recovery unless the game explicitly says it is safe. Saving protects persistent
character state but is not a substitute for recovering carried equipment.

Your corpse lasts a week of real time and survives restarts. You and staff may
always take from it. While you are in the game your group may too, and so may
anybody if you have typed `noloot` since the death to give leave -- every
death takes that leave back. While you are logged out or link-dead nobody
else may touch it, whatever `noloot` says, and no monster or charmed follower
ever may. Killers are lootable: a WANTED player's corpse has no owner and is
anybody's, logged in or not. Having `pkill` on is not enough -- a player
killer who is only attacked is protected like anyone. `help death` has the
details.

A corpse that still holds anything cannot be sacrificed by accident:
`sacrifice <corpse>` refuses and says what is inside, and `sacrifice <object>
all` is needed to give the gods a container or a monster's corpse together
with its contents. A player's corpse that holds anything is refused even with
`all`, and an empty one only by those allowed to loot it, because it is what
brings its owner back.

Two spells bring a dead player back to their corpse's belongings:

- **Raise Dead** (`cast 'raise dead' <corpse>`) pulls the owner to the caster
  without asking them and hands back what they can carry; the rest falls to
  the floor. It fails if the owner is offline, has `nosummon` on, or stands
  where a summons cannot reach. Clerics and necromancers learn it.
- **Resurrection** (`cast resurrection <corpse>`) asks first. The owner is
  offered the return wherever they are; `accept` brings them to the corpse at
  one hit point with everything it held, and `decline` or two minutes'
  silence lets it fade. Any Cleric may learn it: a cleric by class in any
  guild, or any class in the cleric guild, at the usual level (40 for a
  primary cleric) and with the usual practice and mana. See `help
  resurrection`.

Either way the corpse is used up, and nothing moves unless the owner's file
saves what they were given.

## Advancement

Experience advances the character through mortal levels. `leveling` summarizes
the progression state; `score` shows experience and level information.

### Practices, Trains, Groups, And Gain

- `practice` lists or improves individual abilities where a trainer supports
  them.
- `train` improves supported attributes or resources.
- `groups` lists skill groups known or available to the character.
- `gain`, `gainlist`, and `teachlist` expose guildmaster and trainer options.
  `gain` spends training sessions, not practices; when you are short it says
  what the skill costs and what you have, and `gain convert` turns ten
  practices into one session.
- `skills` and `spells` reflect the character's current class, guild, level,
  and learned percentages.

Do not spend every resource immediately. A future skill group, stat increase,
or guild choice may be more valuable than a marginal early improvement.

### Guild Choice

The primary class and guild are separate build dimensions for most characters.
A guild grants a different advancement path and cross-class access. Mage,
Cleric, Thief, and Warrior are valid optional guild choices. Monk and
Necromancer use their class-specific path and do not select one of those four
guilds.

Joining is possible from level 3 with Melancholy the guild clerk
(`walkto melancholy`, then `join <guild>`, one gold), and `gainlist preview
<class> <guild>` shows a build first. The game warns at level 5. If the
character still has no guild upon reaching level 6, the game assigns the guild
matching the primary class, free, with that guild's starting group.

One change is allowed: in a first life, at level 15 or below, a mage, cleric,
thief or warrior may `join switch <guild>` at Melancholy. Alone it lists what
would go and what would come back and changes nothing; `join switch <guild>
confirm` does it. What only the old guild gave or sold is taken back -- its
own group, and anything bought from a trainer the new guild will not sell to
you -- and every train GAIN took and every practice spent on those comes
back; the new guild's starting group is free, and everything else stays as it
was. A snapshot is taken first, and it cannot be done twice. After that the
choice is over until a remort.

### Heroes, Remorts, And The Mortal Cap

Hero status begins at level 51. Mortal progression is intentionally staged by
remorts:

| Life | Required level to remort | Result |
|---:|---:|---|
| Original | 54 | First remort, return to level 3 |
| Remort 1 | 55 | Second remort, return to level 3 |
| Remort 2 | 56 | Third remort, return to level 3 |
| Remort 3 | 57 | Fourth remort, return to level 3 |
| Remort 4 | 58 | Final remort, return to level 3 |
| Remort 5 | 59 | Absolute mortal maximum; no further remort |

Levels 60-70 are immortal/staff trust levels.

The command syntax is:

```text
remort <password> <class> <guild> <race>
```

Use `none` for the guild when choosing Monk or Necromancer. The class, guild,
and race arguments require at least two characters. Necromancer and Monk race
restrictions still apply. Before the final remort, the new class must differ
from every earlier life's class; the game explains currently valid choices when
it rejects a duplicate.

Remorting is a major rebuild: level returns to 3, base permanent stats reset,
skills and groups are rebuilt for the new path, resources and progression
bonuses change, and status effects are cleared. Every item you own is kept,
worn gear included -- though most of it will out-level you until you climb
back up. Always read `help remort`, save, and confirm the host has a recent
backup before committing. The password entered in the command crosses
the same unencrypted Telnet connection as every other command.

Each remort also leaves a permanent gift. Gifts accumulate: every later life
keeps everything earlier ones gave.

| Remorts taken | Gift |
|---:|---|
| 1 | Hunger and thirst no longer affect you: you never get hungry or thirsty again |
| 2 | Psionics: one power from each of the four disciplines |
| 3 | Two powers per discipline; you may stay idle or link-dead twice as long before being dropped; you can carry twice the items and twice the weight; recall always succeeds and never throws you to a random room |
| 4 | Three powers per discipline; the Shadowmeld skill at 50% |
| 5 | All 17 psionic powers; no carrying limits; the fifth remort may pick any class, even one you have already lived as |

The guild is never restricted, only the class.

### Necromancers And The Undead

A necromancer raises servants that fight alongside them. `create skeleton`
from level 15, `create wraith` from 30, and `create vampire` from 45.

None of the three needs a corpse. Cast with nothing to hand and the spirit
arrives thin. Cast where a mobile's corpse is lying and the servant is half
again as strong, lasts twice as long, and carries part of what the dead
thing was worth into its own level, so raising something formidable beats
raising a rat. Name a corpse to pick one, or name nothing and any corpse in
the room is used.

Servant strength follows your level, not the corpse's. Your servants share a
budget of ten: a skeleton costs 2, a wraith 5 and a vampire 10, so five
skeletons, two wraiths, one vampire, or a wraith and two skeletons.

`animate parts` (level 5) throws something dead at whoever you are fighting.
A dismembered part in the room - the kind `butcher` leaves - is what gets
thrown and does the most damage; a heart hurts worst, then an arm or leg,
then guts, then a head. Without one, gore is pulled out of the air instead:
weaker, but it always works.

`butcher` and `raise dead` still need a corpse, because cutting up a body
and resurrecting a dead player are what those spells do.

### Psionics

Beginning at remort 2, a character receives one random power from each of four
psionic disciplines. Powers stack and are never taken away: the third remort
brings each discipline to two, the fourth to three, and the final remort grants
all 17. These abilities use
mana and include mental attacks, temporary defenses, healing, scouting,
teleportation, and item retrieval. Practice them with Salir the Monk in the
Study of the Sage, in the Astral Plane. See the [Psionics Guide](psionics.md)
for the complete power list, costs, defensive interactions, and protected-room
rules.

### Alignment

Alignment runs from -1000 to 1000 in seven tiers: Fiend, Vile and Ruthless
of the dark; Balanced; Kind, Virtuous and Paragon of the light. You pick a
starting side at creation, and from then on you are what you slay: killing
evil moves you toward the light, killing good toward the dark, and killing
neutral creatures moves nothing. Foes far below your level count for half or
nothing. A quest target of either side moves you further, and `devote light`,
`devote dark` or `devote balance` at the Temple steers you on purpose for an
offering, once every thirty minutes.

Each tier gives more the further it is from the middle. The light
regenerates hit points faster and deals more holy damage; the dark's weapon
blows drain a little life and its negative damage hits harder; the balanced
take less holy and negative damage. Slaying the other side pays 10% more
experience per tier, and no kill ever pays less. Shopkeepers of your side
charge up to 10% less (never below what an item is worth); those of the other
side charge 10% more and pay 10% less for what you sell.
Gear marked anti-good, anti-evil or anti-neutral still refuses that side;
`identify` says who may wear it. Type `alignment` to see your tier, how far
the next one is, what it gives you and when you may next devote.

## Achievements

Achievements provide permanent, noncombat progression for a character. They
award points, an earned date, and a nearby-player announcement, but no stats or
equipment power. Start with:

```text
achievements
achievements character
achievements incomplete
achievements encounters
achievements collection
achievements economy
achievements hyrule
```

The 470-entry catalog covers character levels and remorts, play time, mobile
and player kills, named world bosses, rare relics, crafting, unusual deaths,
close calls, quest completions and streaks, exploration and maps, banking and
casino feats, the tutorial, and the full Hyrule campaign. The full list, with
how each is earned, is in [the achievements guide](achievements.md).
Hidden achievements show neither title nor requirement until earned. Credit
for every listed boss is shared with grouped players present in the boss room,
so healers and support characters do not need the final hit.

The default summary pairs categories in two columns and shows the five newest
unlocks without normally interrupting the overview with a paging prompt.
Category, earned, incomplete, all, and search views remain scrollable.

Existing characters receive credit for facts the old save format already
knows: level, remorts, play time, qualifying player kills, current quest
streak, bank balance, carried money, casino totals, and qualifying rare or
Hyrule items still carried, including items inside containers. Lifetime
mobile-kill, quest-completion, and all-cause death totals start when the new
system begins recording them; old saves did not preserve those totals.
`score` shows a compact total, while `achievements` shows dates and progress.
See [Achievement System](achievements.md) for the full behavior.

## Equipment And Items

Basic inventory commands:

```text
inventory
equipment
get <object> [container]
put <object> <container>
drop <object>
give <object> <person>
wear <object>
wield <object>
hold <object>
remove <object>
examine <object>
value <object>
repair <object>
```

Magic and consumable object commands include `quaff`, `recite`, `brandish`,
`zap`, `eat`, `drink`, `fill`, `brew`, `scribe`, and `concoct`. The item type,
class skills, charges, and room rules determine whether each command works.
The herbs and spell components that `brew`, `concoct` and `scribe` use turn up
on the ground all over the world (never in Hyrule) and never wither; one
nobody picks up within a day moves on to another area. `brew preview` and
`concoct preview` say what you could make, for free.

### Compare

```text
compare <item>            against what you wear there, or the empty slot
compare <item-a> <item-b> two items against each other
compare upgrades [slot]   the best gear you could wear today, and where it is
compare profile           how your damage is made
compare defense ...       rank by toughness instead of damage
```

`compare` ranks gear by how much harder it makes you hit -- weapon damage per
round for fighters, mana to cast with for casters -- and uses toughness to
settle close calls. It works from your own level, skills, stats and what you
already wear, and says plainly when you cannot use something yet.
`compare upgrades` searches every piece of gear a mob in the world carries or
sells. Rare, epic, and legendary pieces from the random dungeons carry a hidden
affix (tagged `(+1 hidden)` in `compare`) that stays dormant until awakened by
`cast identify` (which works on carried, worn, and floor items and prints a
tooltip card with a `compare` verdict), a dungeon identify scroll, or Mirabel
Ashgrove's `identify` service. Characters who know `identify` also see
`(Upgrade)` next to gear upgrades in `look`, `inventory`, and `examine`. See
[Gear Comparison](gear-comparison.md) for the complete model.

### What Gear Gives

`help gear` lists everything an item can carry -- attributes, hitroll and
damroll, armour class, saving throws, hit points, mana and moves, weapon flags
and spells while worn -- with a page for each, and `help gear focus` says what
each class should look for. The [Gear Guide](gear-guide.md) has the numbers
behind both.

## Shops, Currency, And Banking

Shop commands include `list`, `buy`, `sell`, `value`, and `repair`. Healers use
`heal` to list or purchase services. Currency can exist in multiple
denominations; `worth` summarizes carried money.

`list` shows each price in the denominations it will actually cost, written
short: `1c`, `5g 20s`, `3p`. Prices are counted in copper, so a shop can
charge as little as a single copper coin - the bread in Mud School does.

Shops are priced for the people who use them. A shelf in a starting area is
counted in coppers and silvers, because the mobiles around it carry coppers
and silvers; the same shelf one bracket up is counted in gold. As a rough
measure, an ordinary piece of gear costs about as much as thirty or forty
kills of something your own level, and a meal costs a few. If a shop looks
unreachable, it is probably not meant for you yet.

`repair` works on gear you are wearing as well as gear in your pack, so you do
not have to take a dented breastplate off to have it seen to. The smith quotes
a price from how worn the item is and how high a level it is, in the same
denominations the shops use, and restores the item to full condition --
armour values included, which blows, heat or acid can file down. `repair all`
mends everything that needs it, cheapest first, as far as your purse goes, and
`repair quote <item>` or `repair quote all` shows the price anywhere, free.
Nothing is destroyed by damage or by repair: a piece worn to nothing must be
mended before it can be worn again, and always can be. Repair never changes
what an item sells for; a shop pays a third for a broken piece.

Banks support:

```text
balance
deposit <amount> [platinum|gold|silver|copper]
withdraw <amount> [platinum|gold|silver|copper]
convert
```

If the denomination is omitted, `deposit` and `withdraw` use platinum. The bank
stores exact copper value, charges no transaction fee, and saves successful
deposits and withdrawals immediately. Balances of at least 1 platinum earn 0.25%
per real day while the character is in the game, with at most seven elapsed
days paid in one catch-up. `convert` exchanges carried value upward into the
fewest practical coins.

The game also contains `gamble`, `slots`, `bet`, `roulette`, and `poker`; use
them only where the relevant game operator is present. Hi/Lo and roulette bets
range from 1 to 100,000 gold and require confirmation above 500 gold. Video
poker accepts 5 to 200 gold.

## Holidays

The world keeps a calendar of holidays, after World of Warcraft's: the
Lunar Festival, Love is in the Air, St. Patrick's Day, Noblegarden (Easter
week), Children's Week, the Midsummer Fire Festival, Pirates' Day,
Brewfest, Hallows End, the Day of the Dead, Pilgrim's Bounty
(Thanksgiving week) and Winter Veil. `HOLIDAYS` lists this year's dates;
`HOLIDAYS 2027` another year's, and `HOLIDAYS ON 2027-03-28` what any one
day is. The dates follow the server's own clock and time zone.

While one is on, a vendor and a decoration stand in the Oak Tree Square,
the creatures of the world now and then carry the holiday's treat, and
TIME and your login say so. Some treats do something:

| Holiday | Treat | What it does |
| --- | --- | --- |
| Lunar Festival | red envelope | `OPEN` it: lucky money, about three kills' coin |
| Love is in the Air | red rose (bought) | `GIVE` it to another player: you are both blessed |
| St. Patrick's Day | four-leaf clover | `EAT` it: a point of luck, for at least 30 hours |
| Noblegarden | painted egg | hidden all over Dresden; `OPEN` it for a sweet, a toy or coin |
| Midsummer | festival firework | `DROP` it: it bursts over the whole area |
| Brewfest | festival keg | `DRINK` from it in the square, free |
| Hallows End | trick-or-treat candy | `EAT` it: a treat, or a harmless trick |
| Day of the Dead | sugar skull | `EAT` it: see the invisible and the hidden |

Clovers, candy hearts and trick-or-treat candy can be eaten even when you
are full. Luck works like a spell: `affects` shows its points (three at most)
and the hours left, it is saved when you leave, and it ends when the hours run
out or you die. While it lasts it leans many rolls your way -- a pot of gold
from a kill (one in ten a point), map drops, rush and emergency quests, a
second chance at a lost gamble, fewer misfired recalls -- and nothing spends
it. `HELP LUCK` lists them all, and `HELP HOLIDAYS` the whole calendar.

In Pilgrim's Bounty a giant turkey comes once for every character of level 40
or more who is playing (not one who is AFK or idle), carries them off to
another part of the area and lands beside them. `kill turkey` for its feast --
coin, roast turkey and a piece of its own gear made for your level -- or walk
away and it leaves. `HELP GIANT TURKEY` has the details.

## Groups And Social Play

Use `follow <leader>`, `group <name>`, `gtell <message>`, `report`, `rescue`,
`split`, `autosplit`, and `autoassist` to coordinate. `nofollow` prevents
unwanted followers, and `noloot` decides whether players outside your group may
loot your corpse while you are in the game (see Death And Corpses).

To find company, `lfg` marks you as looking for a group for an hour (or until
you join one -- it does not come back when the group breaks up); WHO shows it, and `lfg list` lists who else is looking within
ten levels of you, and the helpers on. From level 10, `helper` marks you as
glad to help newer players: it is kept between logins, WHO shows it, and you
hear when someone turns LFG on (at most once every ten minutes each). Both
are opt-in, and nobody either of you ignores is shown or told.

Group before the fight, confirm who is leading, decide whether autoloot and
autosac are appropriate, and keep enough movement to retreat. Experience,
currency splitting, assists, rescues, and kill ownership depend on group state.

## Communication

Common communication commands include:

```text
say <message>
' <message>
tell <player> <message>
reply <message>
gossip <message>
question <message>
yell <message>
gtell <message>
emote <action>
note ...
```

Use `channels` to review channel state, `quiet` to hear only says and emotes,
`deaf` to stop tells, `shout` alone to stop shouts, `ignore <name>` for a
player, and `afk [message]` when stepping away. A new command, a step you take
or a tell you send clears AFK, and about ten minutes without a new command
marks you AFK anyway (a client re-sending the same few commands does not
count); pickpockets leave AFK players alone. AFK never logs you out. The idle
limit is separate and much longer: 30 ticks with no input at all, plus 2 for
every five levels, doubled from your third remort. Ticks vary from 40 to 80
seconds, so that is a rough time, not an exact one. Past it you are moved to
the void, or saved and logged out if your link was lost.

`wimpy afk flee` or `wimpy afk recall` tells the game what to try if something
attacks you while you are AFK, and `wimpy afk off` turns it off. It is an
automatic attempt, not a guarantee: a flee can fail (it is tried again at the
next blow), and a room that blocks recall still blocks it. Read `rules` and
`help rules` before using public channels or PK systems. Report content
problems with `bug`, `typo`, and `idea`.

## Quests And Player Killing

`aquest` is the main quest command family; invoke it without arguments and read
`help aquest` for the current subcommands and eligibility. `info`, `points`,
`time` and `gamble` answer wherever you are standing; requesting, turning in,
aborting and shopping are business with a questmaster and need one present.
Every subcommand abbreviates to its first letter. Quest points and rewards are
distinct from ordinary shop progression.

A quest is to kill a creature or to recover an item. The items carry the crests
of the game's immortals -- Trinidad's journal, Soulcrusher's amulet, Eclipse's
crown, Gravestone's sceptre, Tifarah's heart and the Signet of Killuminati --
and each is bound to you and vanishes when the quest ends. Most quests allow 10
to 30 minutes; about one in five is a RUSH (5 to 8 minutes, double points) and
one in twenty an EMERGENCY (5 minutes, five times the points). Quests in a row
build a streak bonus of +10% each, up to 50% more points. Abandoning a quest, quitting
on one or running out of time ends the streak, except an EMERGENCY that runs
out of time, which keeps it. The wait between quests runs while you are logged
out too.

The questmaster never sends you into Hyrule -- it is too large and too new to
be fair as a quest target, and its dungeons do not let you recall -- nor to the
Training Dummy Yard, whose dummy cannot die, nor to Azeroth, Descent to Hell,
the Keep of Mahn-Tor or the Voyage Across Sea, the quests players lost most. Every other area can come up.

`pkill` controls or reports player-killing state according to the live rules.
PK commands, theft, hostile spells, charm, grouping, and corpse handling may
have consequences that differ from NPC combat. Read `rules`, `help pkill`, and
the host's local policy before opting in or attacking another player.

## Hyrule: First Quest

Hyrule is a generated 446-room campaign modeled after the first quest of the
original Legend of Zelda. It contains a 128-room overworld, nine dungeons and
cellars, level-scaled progression, canonical bosses and enemies, hidden
interactions, dungeon maps and compasses, boss keys, the Triforce route, and
return portals.

- Enter through the arcade cabinet portal; the campaign begins at its intended
  Zelda 1 entrance rather than through a normal world road.
- Recall works everywhere in Hyrule except inside the nine `Level N`
  dungeons; walk out of a dungeon the way you came in. The secret-tree return
  and the post-Ganon portal are the other ways home.
- The dungeons climb from Level 1 (character levels 2-8) to Death Mountain
  (53-59), and the land around each dungeon matches it. What you find in a
  place -- chest gear, a boss's Heart Guard and weapon, a shop's wares -- is
  usable at that place's level. The first eight guardians also leave a Heart
  Container, and ordinary enemies sometimes drop gold coins, a heart, a bottled
  fairy or a clock-flask (quaff the last three).
- The dungeons are done in order. Each needs the previous dungeon's Triforce
  piece to enter and its treasure to reach the guardian; the guardian's death
  gives every player it credits a key of their own to the locked room behind
  it, where a locked chest holds this dungeon's piece and treasure. Taking the
  piece spends the key, and a key is lost at `quit`. `help hyrule` has the
  whole chain. An ordinary character at the top of a dungeon's band, with
  no buffs, wins about two fights in three against the first seven
  guardians; Level 8's is a fight for two and Ganon one for three or four
  strong heroes. Go well above the band, or go with friends.
- Ganon is a fight for three or four strong heroes, ideally with two Silver
  Arrows: he blinks about the dark throwing fireballs no parry stops, and heals
  if left alone. No one fighter overwhelms him: in each round of combat a
  player, their pets with them, takes at most a fiftieth of his health.
  His Golden Key opens Zelda's chamber and the great chest there, which holds
  the ninth piece and the Master Sword, level 58, the finest blade a mortal
  can wield, which hastens its wielder.
- The Red Ring of Hyrule lies in Death Mountain's deepest cellar; worn, it
  gives sanctuary and takes a fifth off all damage. `combine triforce` joins
  the nine pieces into The Triforce, worn in the light slot, which
  shows you what a level 59 hero with holy light would see. `help ganon` has
  the details.
- A dungeon map, looked at or read, draws its floor plan: where you stand, the
  guardian's chamber, the locked Triforce chest, and what the guardian's door
  needs. Its compass, inside its own dungeon, names the first step toward the
  Triforce chest and how many rooms away it and the guardian are.
- Hidden ways open only to the NES's act with its tool: BOMB a cracked wall
  (each blast uses a bomb), BURN a bush with a lit candle, PUSH an Armos or a
  gravestone, PLAY the Recorder at Level 7's lake. OPEN will not shift them.
- Every Hyrule item does something: bombs, the bow and arrows (a gold coin a
  shot), boomerangs, candles, bait, the Recorder, the Magical Rod and Book,
  potions, keys, rings and the Magical Shield. `help hyrule items` lists them.
- The caves keep the NES's rules, once per character: the money caves pay as
  you walk in, the take-any caves give a Heart Container or a red potion, and
  the White and Magical Swords want 5 and 12 hearts (`hearts`). `help hyrule
  secrets` has them all.
- Every guardian also drops three pieces from its own table of ten or eleven,
  each the best a character of its band can find.
- Other weapons and spells can wound Ganon, but no normal attack can kill him.
  Normal strikes with the wielded Silver Arrow use full weapon mastery and do
  the Arrow's own damage; it is the finishing shot, not a bigger blow.
- The Silver Arrow requires level 54. It does not require immortal status.
- At one hit point Ganon turns bright red, all combat with him stops, and he
  remains stunned. Keep the Silver Arrow wielded and type `shoot ganon` in his
  room to deliver the final blow. This special shot always lands, requires no
  Archery skill, and does not consume the Arrow. `Look ganon` repeats the
  instruction during this vulnerable phase.
- Ganon's death gives every player it credits the Golden Key, and his corpse
  holds his crown and trident, three pieces of his drop table, and one random
  mortal relic:
  the Hero's Tunic, Mirror Shield, or Pegasus Boots. Their levels range from
  54 through 56, and each has a real defensive, recovery, or travel passive
  described by `examine` and modeled by `compare`. The Red Ring of Hyrule is
  found in Death Mountain's cellar, and the Blue Ring of Hyrule is bought
  from the ring shop.
- The Blue Ring of Hyrule (level 45) and the Red Ring stack -- 28 percent
  less damage worn together -- but only one of each may be worn. The Mirror
  Shield's nonphysical ward stacks with both.

The full level bands, dungeon order, commands, generated-data workflow, and
spoiler-conscious mechanics are in [Hyrule: First Quest](hyrule-area.md).

## The Oracle

`pray` draws you out of the world into the sanctum of the Oracle, a seer who
answers questions about the game. Everything you `say` there is said to her
(`ask <question>` works too). `say done`, or stepping `down` through the bead
curtain, returns you to where you prayed. She attends one seeker at a time.

- She knows commands, classes, races, remorts, skills, areas, leveling, and
  what gear to seek for your class and level, and she has read the game's own
  help. She can see what players and creatures are wearing, where an item or
  creature is right now, and where an item drops -- but only what you could
  see yourself. She never reveals staff, anyone stealthed, shadowmelded or
  hidden from you, or what is in another player's pack.
- She remembers what you asked earlier in the same audience, so a follow-up
  ("and for a mage?") works.
- If an answer is wrong, `say wrong`. The exchange is filed as a bug report
  for the staff, and she stops giving that answer.
- She answers only questions about Times of Chaos and keeps them brief.
- An audience lasts at most five minutes, less if you fall silent. However it
  ends -- done, silence, time, or her walking out on off-topic questions --
  you return to where you prayed. A player killer comes back dazed for a
  minute (every command but `quit` refused) unless they prayed from a safe
  room such as the Temple altar; nobody else is dazed.
- It is never an escape: you cannot pray in battle, while something or
  somebody hunts you, or from a death trap, and after you `flee` she waits
  three minutes -- ten after any fight with another player.
- Asking her a question earns the Seeker of Answers achievement.

## Character Settings

Useful preference commands include:

- `autolist` to review automatic behavior.
- `autoexit`, `autogold`, `autoloot`, `autosac`, `autosplit`, and `autoassist`.
- `brief`, `compact`, and `scroll` for output density.
- `color` for color settings.
- `damagenumbers` for numeric combat output.
- `screenreader` for text that reads well aloud (no colour, decorative lines or
  box borders, every word kept), and `screenreader combat full|brief|quiet` for
  how many blow lines you see. The combat setting is saved with your character,
  so it works in every client and with screen reader mode off.
- `diary` for your day written down: time played, levels, kills, quests,
  achievements and coin in and out, for the last 30 days.
- `prompt` for prompt formatting.
- `description` and `title` for character presentation where allowed.
- `nosummon`, `nofollow`, `noloot`, `wimpy`, and `wimpy afk flee|recall|off`
  for safety preferences.

`AUTOGOLD` collects currency even when `AUTOLOOT` is off. `AUTOSAC` only
sacrifices empty corpses, so boss drops and anything you cannot carry remain in
the room instead of being destroyed.

Avoid aliases or triggers that spam movement or combat without checking game
state. A compact route still passes through every room and can trigger every
normal hazard.

## Saving, Quitting, And Passwords

The game saves you every tick (typically 40 to 80 seconds) and when you quit,
so `save` is only needed when you want a save right now: after leveling,
changing equipment, training, receiving important items, or completing a
difficult objective. Use the full `quit` command when leaving; `qui` only
reminds you to spell `quit` out, and `quie` is the shortest way to type
`quiet`. If the save `quit` makes first definitely fails, you stay in the
game with nothing lost; wait a moment and type `quit` again.

Change a password with the documented `password` command, using a unique value.
A new password counts every character. A password carried over from the old DES
format counts only its first eight until you change it, so changing only later
characters of such a password does not change it. Do not share character
files: they contain the password hash and persistent game state.

## Troubleshooting

### I Cannot Connect

Confirm the host, port, and protocol. The first-party browser client is normally
`http://127.0.0.1:9001/client`; a traditional MUD client normally uses game port
9000. Test whether the server is online and check local firewall or VPN rules.
Do not enter the web-client URL as the host in a traditional MUD client.

The live server is `timesofchaos.com`: play in a browser at
`https://timesofchaos.com/client`, or point any traditional MUD
client at `timesofchaos.com` port `9000`. The older name
`toc.jeremybean.com` reaches the same game.

### My Password Is Rejected

Check capitalization and character name first. Ask an operator for account
recovery; do not send the password or player file in a public channel. A
password set since November 2026 counts every character, so a typo anywhere in
it is a different password; one carried over from the old DES format still
counts only its first eight until you change it.

### A Command Is Missing

Use `commands` and `help <command>`. Some commands require a minimum level,
class, guild, skill, position, room feature, NPC, or held object. `skills`,
`spells`, `gainlist`, and `teachlist` show character-specific access.

### I Am Lost

Use `look`, `exits`, `where`, `areas`, `scan`, and room descriptions. Backtrack
one move at a time. Recall takes you to your recall point, but it can fail and
some areas disable it, so it should not be the only plan. In Mudlet, the official mapper records rooms
as you explore, but it intentionally omits undiscovered secrets and may not draw
special scripted routes. Ask on a suitable help channel when stuck.

### My Equipment Looks Worse After A Swap

Run `compare <item>` before swapping: it shows what changes on the score
sheet and whether you hit harder. Its verdict names anything that stops you
using the item (level, race, alignment, weight, two-handed conflicts).

### The Client Shows Odd Characters

Select Latin-1 or automatic encoding and enable ANSI color support. If prompts
double or typed characters echo twice, disable local echo in the client.

## Quick Reference

```text
help <topic>              exact live help
commands                  commands available at your level
skills / spells           current learned abilities
score / attribute         character progression and stats
equipment / inventory     worn and carried objects
look / exits / scan       immediate surroundings
areas / where             world orientation
consider <target>         danger estimate
compare upgrades          best gear you can get today
save                       persist progress
rules                      local conduct and PK rules
bug / typo / idea          send feedback to staff
```

See [Player Command Reference](player-command-reference.md) for commands grouped
by purpose and [Wiki Home](Home.md) for every guide.
