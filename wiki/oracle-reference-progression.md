# Progression, Quests, Death And Money

Exact numbers for heroes, remorts, quests, dying, the stash and the bank,
where to level, holidays and channels. HELP pages in the game have the
same rules in short form: HELP REMORT, HELP AQUEST, HELP DEATH, HELP
STASH, HELP BANK, HELP HOLIDAYS, HELP RULES.

## How do I become a hero, and what do hero levels cost in experience

- Experience stops at level 50. Level 51, the hero level, is bought from
  the questmaster at level 50 exactly: `aquest buy hero`, 7000 quest
  points, or 5000 quest points if you have remorted at least once.
- From 51 experience levels you again, up to a cap of 54 plus your number
  of remorts: 54 before any remort, 55 after the first, up to 59 after
  the fifth. At the cap experience no longer counts.
- Every level costs the same experience, hero levels included: 2000 per
  level, plus a race amount for your class and the same again for your
  guild. A human pays 2000 for every class (a monk 75 more, and 75 more
  for the monks' guild). Other races pay from +100 to +250 per class and
  per guild, so the most any character pays is 2500 a level. Your race's
  HELP page lists it.
- Heroes may trade spare experience for practices with Freddy the
  training guru (`walkto guru`): `exchange` turns 5000 experience into 5
  to 7 practices, and only experience above the start of your current
  level can be spent, so it never costs a level.
- Heroes have their own channel: `hero <message>` or `= <message>`.
- Heroes see three extra items in the quest shop (see the quest shop
  section).

## When can I remort, how many times, and what does it cost

- Remort needs no quest points, coin or items. It needs the level cap:
  level 54 for the first remort, 55 for the second, 56, 57, and 58 for
  the fifth and last. There are five remorts; after the fifth your cap is
  59 and there is no sixth.
- Syntax: `remort <password> <class> <guild> <race>`. Not from a jail
  cell, and not while an automatic quest is out (finish or abort it).
- Class: each life must be a class you have not lived before, until the
  fifth remort, which may pick any class. A refused class is answered
  with the list still open to you.
- Guild: free every time: mage, cleric, thief, warrior or none, as often
  as you like. Monks and necromancers have no guild and must give none.
  A mage, cleric, thief or warrior who picks none is put in their own
  class's guild, free, at level 6.
- Races: human, elf, dwarf, hobbit, saurian. Monks may be dwarf or human;
  necromancers elf or human. Saurians cannot be monks or necromancers.
- Class and guild may be shortened to two letters or more.
- Example: `remort mypassword thief warrior elf`.

## What do I keep and lose when I remort

Reset:
- You start at level 3 in the Temple with every permanent stat at 13.
- Spells, skills, groups and affects are gone; the new class's are
  rebuilt. Psionic powers come back at 1% to practise again.
- Your player-killer flag and WANTED are cleared.
- Hit points, mana and movement start at 200 each per remort taken (200
  after the first, 1000 after the fifth).
- A class title is replaced; a title you chose yourself is kept.

Kept:
- Coin, bank balance, quest points, stash and every item. Gear the level
  3 you cannot wear goes into a bag in your stash; NODROP and timed items
  stay in your pack. Empty light, body, shield and weapon slots get the
  newcomer's outfit.
- Unspent practices and trains are kept, and the new life's are added on
  top (see the gifts table).
- Your pet comes with you; other charmed followers leave and raised
  undead crumble.
- Each past life gives a LEGACY pick: one ability of the class you left
  that your new class cannot learn, kept in every later life
  (`help legacy`).

## Remort gifts, starting practices and trains, and level caps by remort

| Remort | At level | New cap | Start HP/Mana/Move | +Practices | +Trains | Extra HP/Mana/Move per level |
|---|---|---|---|---|---|---|
| 1st | 54 | 55 | 200 each | 17 | 10 | +1 |
| 2nd | 55 | 56 | 400 each | 19 | 12 | +2 |
| 3rd | 56 | 57 | 600 each | 21 | 14 | +3 |
| 4th | 57 | 58 | 800 each | 23 | 16 | +4 |
| 5th | 58 | 59 | 1000 each | 25 | 18 | +5 |

Gifts add up; every life keeps those before it:
- 1st: hunger and thirst no longer touch you.
- 2nd: psionics, one power from each of the four disciplines.
- 3rd: a second power per discipline and Psychic Scream; twice the
  carrying room; twice as long before the idle void takes you; RECALL
  never fails (recalling from a fight still costs experience).
- 4th: a third power per discipline, Dominate Mind, and Shadowmeld at 50%.
- 5th: every psionic power (Psionic Storm among them), Ascendance at 20%,
  no carrying limit, and a free choice of class.

Psionic powers open at their own level, from 17 to 49.

## How do I get a quest, and what are rush and emergency quests

- Questor Thews, the questmaster, waits in a globe above the great oak:
  `walkto square`, then `up` four times. `aquest request` there.
- `aquest info`, `points`, `time` and `gamble` work anywhere; request,
  complete, list, buy and abort need a questmaster.
- A quest is to kill a creature or to recover an item. The target is no
  higher than your level (and at least level 3, or level 1 if you are
  below level 6). Your group in the room shares a kill.
- Never sent to Hyrule, the Training Dummy Yard, Azeroth, Descent to
  Hell, the Keep of Mahn-Tor or the Voyage Across Sea, nor to shopkeepers,
  trainers, holiday bosses or anything nobody may attack.
- `walkto quest` walks you to the area your quest is in.

| Kind | Chance | Time limit | Reward |
|---|---|---|---|
| Ordinary | the rest | 10 to 30 minutes | normal |
| RUSH | 1 in 5 (20%) | 5 to 8 minutes | double points and coin |
| EMERGENCY | 1 in 20 (5%) | 5 minutes | five times points and coin |

Each point of LUCK (St. Patrick's clovers) adds 10% to the rush chance
and 3% to the emergency chance. Warnings come at 5, 4, 3 and 2 minutes
left. Quest "minutes" are game ticks of roughly a minute.

## How many quest points does a quest pay: streak bonus and gamble

- Base: 10 to 40 quest points, at random. A rush doubles it, an emergency
  multiplies it by five (never both). Then the streak bonus is added.
- Coin: a hunt pays the coin of 2 to 6 kills at your level, a recovery 3
  to 6; rush doubles it and emergency multiplies it by five.
- Streak: each ordinary quest completed in a row raises the bonus on the
  next one's points:

| Quests in a row | Bonus per quest | Bonus reached |
|---|---|---|
| 1 to 5 | +10% each | 50% at 5 |
| 6 to 15 | +5% each | 100% at 15 |
| 16 to 30 | +3% each | 145% at 30 |
| 31 to 50 | +2% each | 185% at 50 |
| beyond 50 | +1% each | capped at 300% |

(The quest shop's own list still says "max +50%"; the real cap is 300%.)

- Gamble: after each ordinary quest the points are offered double or
  nothing. `aquest gamble yes` is a 50% chance of double, otherwise zero;
  `no` keeps them; `never` always keeps them with no offer; `ask` brings
  the offer back. You must settle it before your next quest. Each point
  of luck gives a lost gamble a 1 in 10 chance of a second toss.
- `aquest info` shows your quest or wait, points, gamble and streak.

## How long must I wait between quests, and what if I fail, abort or quit

| Event | Wait before next quest | Streak |
|---|---|---|
| Completed | 15 minutes below level 50, 5 at 50+ | kept, +1 |
| Ran out of time | 15 below 50, 5 at 50+ | lost |
| Emergency ran out of time | 15 below 50, 5 at 50+ | kept |
| `aquest abort` | 15 below 50, 7 at 50+ | lost |
| Quit with a quest out | 15 below 50, 5 at 50+ | lost |

- The wait keeps counting down while you are logged out.
- Quest items are bound to you and vanish when the quest ends.
- Completed quests can be turned in to any questmaster.
- Daily quests never touch this wait or the streak (see daily quests).

## What does the quest shop sell, and for how many quest points

`aquest list` at the questmaster; `aquest buy <item>`.

| Item | Cost | Buy with |
|---|---|---|
| Potion of Sanctuary | 150 qp | `aquest buy sanctuary` |
| Potion of Extra Heal | 450 qp | `aquest buy heal` |
| Jug O' Moonshine | 450 qp | `aquest buy moonshine` |
| Potion of Power | 450 qp | `aquest buy power` |
| Potion of the Giant | 450 qp | `aquest buy giant` |
| Scroll of Farslay | 600 qp | `aquest buy farslay` |
| 1 to 3 practices | 500 qp | `aquest buy practices` |
| Hero level 51, never remorted | 7000 qp | `aquest buy hero` at level 50 |
| Hero level 51, remorted | 5000 qp | `aquest buy hero` at level 50 |

Heroes (level 51+) only:

| Item | Cost | What you get |
|---|---|---|
| Legendary Boon | 750 qp | 2 to 4 practices and 8,000 to 15,000 gold |
| Keepsake Trophy | 600 qp | a trophy item |
| Surprise Cache | 500 qp | 2 or 3 random potions |

Reading a Scroll of Farslay makes you WANTED (`help 'scroll of
farslay'`). Dungeon runs also pay quest points (see the dungeon pages).

## Daily quests: how many a day, what they pay, and daily points

- `aquest daily request` at a questmaster. Three a day; the day turns
  over at midnight UTC. Same kinds of target as ordinary quests, 30
  minutes each, never a rush or emergency.
- Each daily pays coin and 1 daily point; finishing all three in one day
  pays 1 more.
- Daily streak: days in a row with all three done. A full day then pays
  extra: +1 from 7 days, +2 from 14, +3 from 30, +4 from 100.
- Spend daily points with `aquest daily buy train [n]` (160 points a
  train) or `aquest daily buy practice [n]` (16 points a practice). A
  month of every daily buys about one train.
- Daily points are not quest points.
- A daily never touches your quest streak or the wait between ordinary
  quests; you may take one while that wait runs.
- A daily that runs out of time costs nothing but that try. Abandoning
  one, or leaving the game with one out, means a 10 minute wait before
  the next daily.
- `aquest daily` shows your dailies, streak and points.

## What do I lose when I die, and where do I wake up

- You wake in the Death Room, just above the Temple altar, resting, with
  every spell and affect gone (luck too).
- Experience: a death to a monster or to your own doing costs a
  sixteenth of the experience you have earned into your current level;
  a FATALITY costs half of it. You never lose a level. A death to another
  player costs no experience.
- Your coin stays with you. Everything else you carried and wore stays in
  your corpse where you fell. Go back and `get all corpse`.
- Your bank, stash and quest points are untouched.
- A WANTED player killed by a player who is not WANTED loses the WANTED
  flag.
- Arena deaths are not real: you appear at the Temple altar at 1 hit
  point with everything you carried, no corpse and no experience lost.

## How long does my corpse last, who can loot it, and how do I get it back

- A player's corpse lasts a week of real time and survives reboots. When
  it rots, what it held falls to the floor; keys and some items crumble
  sooner. Nothing can be taken until your death has been saved ("still
  being laid to rest").
- Who may loot it: you and staff, always; never a monster, a charmed
  follower or a pet. While you are online: your group, and anybody if you
  have typed `noloot` since this death to give leave (every death turns
  protection back on). While you are logged out or link-dead: nobody
  else. If you were WANTED, anybody, online or not. PKILL alone does not
  make a corpse lootable.
- A player's corpse holding anything cannot be sacrificed or donated.
- Raise Dead (`cast 'raise dead' <corpse>`): pulls the owner to the
  caster without asking and returns what they can carry; the rest drops.
  Fails if the owner is offline, has NOSUMMON on, is fighting or asleep,
  or is somewhere summons cannot reach. Not on your own corpse. Full
  clerics from level 31, necromancers from 29.
- Resurrection (`cast resurrection <corpse>`): asks the owner wherever
  they are; `accept` brings them to the corpse at 1 hit point with all it
  held, `decline` or two minutes' silence lets it fade. Clerics by class
  in any guild, any class in the cleric guild, or a LEGACY pick. Minimum
  level: cleric 40, mage 45, others 50.
- Either spell uses up the corpse.

## What is a death trap

- A room that kills whoever stays: a pit, spikes, a bottomless fall. The
  room description is usually the only warning.
- You have about two seconds: the first moment knocks you down and takes
  half your hit points ("Your fate has been sealed!"), the next kills
  you. Leave the way you came at once.
- It is an ordinary death, and the corpse lies in the trap room, which is
  why gear there is hard to recover.
- WALKTO never walks into one, teleport and gate never land you in one,
  and you cannot set a recall point in one.

## How much does more stash space cost (stash slots and prices)

- The stash is at the Temple altar, one step west of where RECALL lands
  you. `stash put` works from anywhere; `stash get` and `stash buy` only
  at the altar. Room counts items, not weight: a full bag is one item.
- You start with 50 slots. Each `stash buy` adds 25 slots, up to 500.
  `stash buy <number>` buys several steps. Purchase number N costs 250 x
  N x N gold:

| Buy | Slots after | Cost (gold) | Total spent |
|---|---|---|---|
| 1 | 75 | 250 | 250 |
| 2 | 100 | 1,000 | 1,250 |
| 3 | 125 | 2,250 | 3,500 |
| 4 | 150 | 4,000 | 7,500 |
| 5 | 175 | 6,250 | 13,750 |
| 6 | 200 | 9,000 | 22,750 |
| 8 | 250 | 16,000 | 51,000 |
| 10 | 300 | 25,000 | 96,250 |
| 14 | 400 | 49,000 | 253,750 |
| 18 | 500 | 81,000 | 527,250 |

- `stash` shows the next price. `redeem stash` also adds 25 slots for 40
  achievement marks; it counts as a step, so later gold prices go on
  from there.
- Timed items and corpses are refused. You can link stashes with your
  other characters, up to eight links (`help stashlink`).

## Bank, interest and coin denominations (copper, silver, gold, platinum)

- 100 copper = 1 silver, 100 silver = 1 gold, 100 gold = 1 platinum (so
  1 platinum = 10,000 silver = 1,000,000 copper).
- In a bank room: `balance`, `deposit <amount> [coin]`, `withdraw
  <amount> [coin]`, `convert`. With no coin named, deposit and withdraw
  use platinum. There is no BANK command.
- No fees. Each deposit and withdrawal saves you at once.
- Interest is 0.25% per real day on a balance of 1 platinum or more, paid
  while you play and caught up for at most 7 days away.
- Your balance is kept through deaths and remorts.
- Where a banker stands, player killers are refused.
- `worth` shows the coin you carry, not the bank.

## Where should I level at 1 to 10

The level ranges are the areas' own suggested ranges (the `areas`
command shows them). `walkto <area>` walks you there; the website's
Leveling guide and `hunting` list good creatures for your level.
CONSIDER before you fight.

- Mud School (1-5): start here; keep the diploma.
- Dwarven Day Care (1-5)
- Froboz Factory (1-8)
- Smurf Village (1-10)
- The Rats Lair (2-10)
- Haon Dor (5-10)
- The Chessboard (2-15)
- Gnome Village, Miden'nir, Moria, Mob Factory, Fire Newts, Gangland
  (each 5-15)
- Plains of the North (1-20)
- Hyrule's first dungeon is for levels 2-8 (`help hyrule order`).

## Where should I level at 10 to 20

- Troll Den and Faerie Ring (10-15)
- Dwarven Catacombs (10-20; HELP HUNTING says 8-14 for templar pages,
  spelunkers and mist)
- Holy Grove and Valley of the Elves (5-20)
- Thalos, Ancalador and Dwarven Kingdom (10-25), The Underdark (10-23)
- Sands of Sorrow, Old Marsh and The HighLands (15-25)
- Town of Solace (5-35; townguards around 13-16)
- Arachnos (15-30; young, drone and wolf spiders around 15-20)
- Sewer and Werith's Wayhouse (5-30, mostly the low end)
- Hyrule dungeons 2 and 3 (8-14 and 14-20)

## Where should I level at 20 to 30

- Mushroom Grove (20+; drow females around 17-22)
- Drow City, Dylan's Area (15-25)
- Galaxy (20-30), Glass Fortress (20-35)
- Gelidia (5-25), Strange Campus and The Astral Plane (15-35)
- High Tower of Sorcery and Wyvern's Tower (10-30)
- Elemental Canyon and Dragon Tower (5-30)
- Mega-City One and The Great Pyramid (5-35), New Thalos (10-35)
- Rome (8-40)
- Korzath's Fortress (5-50; security guards around 24-32)
- Hyrule dungeon 4 (20-27)

The Keep of Mahn-Tor (5-35) is harder than its range: quests no longer
go there because so many were lost.

## Where should I level at 30 to 40

- Coven (25-35; witches around 28-34)
- The Upper Argo (30-44; Orgeem imps around 30-36, avoid the dragoneers
  and trolls)
- Camelot (25-52), Kerofk (25-55)
- The Ice Keep (15-55), The Abandoned Cathedral (9-45)
- The Abyss (30-50), Tritia (25-50), The Prison (5-50)
- The Land of Oz (5-45), Ultima (5-50), The Emerald Forest (10-50)
- Hyrule dungeons 5 and 6 (27-33 and 33-40)

## Where should I level at 40 to 50

- Pirate Ship (35-60; midshipmen, drunk pirates and swashbucklers around
  33-50; the drunks attack on sight)
- Sea of Serenity (35-50)
- The Tombs of Tarin (30-55)
- Assassins Guild (45-60)
- The Glitter Palace (10-60, hardest deep inside)
- Kerofk and Camelot (upper ends)
- Hyrule dungeons 7 and 8 (40-46 and 46-52)

Descent to Hell (30-50; most of its creatures are 42-54) and Azeroth
(15-60) are much harder than their ranges suggest: quests no longer go
there because so many were lost.

## Where should heroes level (level 51 and up)

- Hero areas: The Lonely Mountain, The Ashen Wastes, City Of LUD and
  Battleground.
- Valhalla (51-70).
- Assassins Guild (45-60).
- Hyrule's ninth dungeon (53-59).
- The Dungeons (instanced runs; see the dungeon pages) give experience
  and quest points.
- Holiday bosses (Hallows End and Winter Veil) are group fights.

Remember the cap: 54 plus your remorts. At the cap, experience no
longer counts; quest points, gear and achievements still do.

## Which holidays are there, and when do they run

`holidays` lists this year's dates, `holidays <year>` another year's,
`holidays on <yyyy-mm-dd>` any one day. Dates follow the server clock.

| Holiday | Dates |
|---|---|
| Winter Veil | Dec 16 - Jan 6 |
| Lunar Festival | Jan 21 - Feb 4 |
| Love is in the Air | Feb 7 - Feb 20 |
| St. Patrick's Day | Mar 14 - Mar 17 |
| Noblegarden | the six days before Easter, and Easter Sunday |
| Children's Week | Apr 30 - May 6 |
| Midsummer Fire Festival | Jun 21 - Jul 5 |
| Pirates' Day | Sep 19 |
| Brewfest | Sep 20 - Oct 6 |
| Hallows End | Oct 18 - Nov 1 |
| Day of the Dead | Nov 2 - Nov 3 |
| Pilgrim's Bounty | Thanksgiving week, Monday to Sunday |

During every holiday a vendor (sells only, never buys) and a decoration
stand in the Oak Tree Square, creatures now and then carry the
holiday's treat, and TIME and your login mention it.

Hallows End and Winter Veil also swap Dresden, Limbo and Miden'nir for
decorated versions with renamed creatures. That needs a restart, so the
game restarts itself between 3 and 4 in the morning, New York time, on
the first day of each and on the day after each ends, with warnings five
minutes and one minute before; everyone is saved.

## Holiday treats: what drops, how often, and what they do

Chance that a creature you kill carries the treat:

| Holiday | Treat | Chance | Use |
|---|---|---|---|
| Winter Veil | a small wrapped gift | 15% | |
| Lunar Festival | red envelope | 10% | OPEN: lucky money |
| Love is in the Air | candy heart | 10% | EAT: a blessing |
| St. Patrick's Day | four-leaf clover | 8% | EAT: a point of luck |
| Noblegarden | painted egg | 4% | OPEN; also hidden around Dresden |
| Children's Week | lollipop | 10% | EAT: casts a spell |
| Midsummer | festival firework | 8% | DROP: bursts over the area |
| Pirates' Day | grog | 10% | |
| Brewfest | autumn ale | 10% | a free keg to DRINK from in the square |
| Hallows End | trick-or-treat candy | 15% | EAT: treat or harmless trick |
| Day of the Dead | sugar skull | 10% | EAT: see the invisible and hidden |
| Pilgrim's Bounty | pumpkin pie | 10% | EAT: casts a spell |

Love is in the Air's vendor sells red roses: GIVE one to another player
and you are both blessed. Luck lasts at least 30 hours per clover, up to
three points, and ends when you die (`help luck`). Each holiday has its
own creatures in the BESTIARY (`bestiary holidays`), counted only while
it lasts.

## Holiday bosses and visitors: Headless Horseman, Father Winter, giant turkey

- During Hallows End the Headless Horseman, and during Winter Veil
  Father Winter, may ride into Dresden's Oak Tree Square, announced to
  the whole world. On average one comes about every 48 hours; it yells
  taunts at its area and leaves after two real hours if nobody kills it.
  It is a group fight.
- LOOK at the boss to see what it drops. Its weapon and its armour piece
  each drop half the time; if neither does, a trinket (pumpkin charm or
  snowflake pendant) drops instead, three times in four. One time in
  twenty it also leaves a cake that gives 1 train when eaten.
- Pilgrim's Bounty: a giant turkey comes once for every player of level
  40 or more, not while AFK, idle, fighting, jailed, in a safe room or
  where recall is blocked. It carries you to another part of the area.
  `kill turkey`: it is two levels above you with twice the usual hit
  points. Its feast: coin, roast turkey and one or two pieces of its own
  gear made for your level. Walk away and it leaves a few minutes later;
  either way it does not come again until next year.

## Which public channels are there, and how do I turn them on or off

| Channel | Command | Who hears |
|---|---|---|
| Gossip | `gossip <msg>`, `chat`, or `. <msg>` | everyone with it on |
| Question | `question <msg>` | players with Q/A on, for help |
| Music | `music <msg>` | everyone with it on |
| Leveling | `leveling <msg>` | congratulations on levels |
| Info | `info` (listen only) | game announcements |
| Shout | `shout <msg>` (level 3+, 3 seconds each) | the whole world |
| Yell | `yell <msg>` | your area |
| Hero | `hero <msg>` or `= <msg>` | heroes, level 51+ |
| Castle | `castle <msg>`, `cc`, `-` | your castle (PK guild) |
| Castles | `cgos <msg>` | every castle |
| Group | `gtell <msg>` | your group |

- Type a channel's name alone to turn it off or on; speaking on gossip
  turns it on. `channels` shows what you hear.
- `quiet` turns every channel and tells off; `deaf` stops tells only;
  `shout` alone stops shouts (and then you cannot shout).
- Channel lines are written to the channel log, which is published with
  the game's logs. Tells are private and never in the shared history or
  channel log.

## How do I see what I missed on channels (HISTORY), and how do I ignore someone

- `history`: the last 20 lines from every channel you can hear, oldest
  first, with times. `history <number>` up to 100, `history <channel>
  [number]` one channel, `history tell` your own tells, `history list`
  what is held.
- Kept: gossip, shout, yell, question, music, leveling and hero. Each
  channel keeps its last 30 lines; your tells the last 20. SAY is never
  kept. A line "--- while you were away ---" marks when you last left.
  A reboot clears it.
- `ignore <player>` (again to remove), `ignore` to list, `ignore clear`.
  Up to 20 players. Their says, emotes, tells, group tells, channel lines
  and notes no longer reach you and drop out of your history; their
  tells are answered "<you> is ignoring you." Staff cannot be ignored.
  It does not stop their attacks, spells or socials.
- Report harassment with a NOTE to the staff.

## What are the rules, and what etiquette is expected on channels

From HELP RULES; for anything not written, use common sense.
- No foul or abusive language on any public channel, or in SAY and EMOTE
  in public places. On private channels, stop using language someone
  tells you they find offensive.
- No sexual harassment of any kind; it can mean deletion.
- No cheating: no exploiting bugs and no accepting favours from the
  gods. Found a bug? Report it with `bug` and do not use it.
- If an immortal speaks to you, listen and do as told.
- This is a player-killing MUD. Choosing PKILL is permanent and
  complaints about being killed after choosing it are not heard.
- Do not bring aggressive monsters to lower-level areas, and above all
  do not charm aggressive monsters and bring them into Dresden.
- Punishments include confiscating anything gained by breaking a rule.
- Use `question` for help questions, `gossip` for general chat, and
  `leveling` to congratulate; nobody speaks on `info`.
