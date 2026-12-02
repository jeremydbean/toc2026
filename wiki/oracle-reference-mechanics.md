# Game Mechanics And Formulas

The exact numbers behind attributes, skills, combat, regeneration, carrying
and experience, taken from the game's code. The in-game HELP pages say what
things do; this page says by how much. "d100" below is a roll of 1 to 100.
Your current attribute (SCORE's second number) counts spells and gear; what
you gain each level counts only your trained attribute plus gear (and
EMPOWER), never other spells. No attribute goes below 3 or above 30.

## What does strength do (STR table)

Strength adds to hitroll and damroll, sets the heaviest weapon you can wield
and how much weight you can carry.

| STR | to-hit | to-dam | carry base | max weapon weight |
|----|----|----|----|----|
| 3 | -3 | -1 | 10 | 3 |
| 5 | -2 | -1 | 55 | 5 |
| 8 | 0 | 0 | 100 | 8 |
| 10 | 0 | 0 | 115 | 10 |
| 13 | 0 | 0 | 130 | 13 |
| 14 | 0 | +1 | 140 | 14 |
| 15 | +1 | +1 | 150 | 15 |
| 16 | +1 | +2 | 165 | 16 |
| 17 | +2 | +3 | 180 | 22 |
| 18 | +2 | +3 | 200 | 25 |
| 19 | +3 | +4 | 225 | 30 |
| 20 | +3 | +5 | 250 | 35 |
| 21 | +4 | +6 | 300 | 40 |
| 22 | +4 | +6 | 350 | 45 |
| 23 | +5 | +7 | 400 | 50 |
| 24 | +5 | +8 | 450 | 55 |
| 25 | +6 | +9 | 500 | 60 |
| 27 | +7 | +10 | 600 | 70 |
| 30 | +9 | +12 | 750 | 85 |

The to-hit and to-dam bonus is added to your hitroll and damroll. "Carry
base" goes into the weight limit (see "How much can I carry"). A weapon
heavier than the last column cannot be wielded; below STR 6 a too-heavy
weapon you hold drops. STR also adds to BASH (+1 per point) and makes you
harder to DISARM (attacker loses 2 per point of your STR); SMITE gets +10
chance above STR 22.

## What does intelligence do (INT table)

INT sets how much each PRACTICE session teaches, how fast skills improve with
use, and your base mana per level. Mana regained per tick uses INT + WIS.

| INT | learn rate | INT | learn rate |
|----|----|----|----|
| 3 | 8 | 19 | 44 |
| 5 | 10 | 20 | 49 |
| 8 | 13 | 21 | 55 |
| 10 | 17 | 22 | 60 |
| 12 | 22 | 23 | 70 |
| 13 | 25 | 24 | 80 |
| 15 | 31 | 25 | 85 |
| 16 | 34 | 27 | 95 |
| 17 | 37 | 28 | 100 |
| 18 | 40 | 30 | 120 |

- A practice session raises a skill by learn rate / the skill's rating
  (at least 1). INT 18 and a rating 4 skill: 10% a session.
- The same number is the base mana per level (see "Hit points, mana and
  moves gained per level").
- INT 17 or more adds 4 to 6 extra mana every level.

## What does wisdom do (WIS table)

Wisdom sets how many practice sessions you get each level, and adds to mana
per level and mana regained each tick (with INT).

| WIS | practices per level |
|----|----|
| 3-4 | 0 |
| 5-14 | 1 |
| 15-17 | 2 |
| 18-21 | 3 |
| 22-24 | 4 |
| 25-27 | 5 |
| 28-29 | 6 |
| 30 | 7 |

Below level 20 each level also has a (15 - level/5)% chance of one bonus
practice. Unspent practices are kept; GAIN CONVERT turns 10 into one train.

## What does dexterity do (DEX table)

Dexterity lowers (improves) all four armour classes while you are awake,
raises how many items you can carry, and adds movement.

| DEX | AC change | DEX | AC change |
|----|----|----|----|
| 3 | +40 | 20 | -50 |
| 5 | +20 | 21 | -60 |
| 6 | +10 | 22 | -75 |
| 7-14 | 0 | 23 | -90 |
| 15 | -10 | 24 | -100 |
| 16 | -15 | 25 | -110 |
| 17 | -20 | 27 | -130 |
| 18 | -30 | 28 | -140 |
| 19 | -40 | 30 | -165 |

Also: items you can carry = 18 + 2 x DEX + level. Moves regained asleep get
+DEX (resting +DEX/2). DEX counts in moves per level with CON. Combat skills:
DIRT KICK and TRIP add your DEX and subtract the victim's (x2 for dirt, x1.5
for trip); BASH subtracts the victim's DEX x 4/3; DISARM adds yours.
FATALITY gets +1% above DEX 22 and +1% more above 24; SMITE +10 above 24.

## What does constitution do (CON table)

Constitution adds hit points every level and hit points regained each tick,
and counts in moves per level with DEX.

| CON | HP bonus per level |
|----|----|
| 3 | -2 |
| 4-6 | -1 |
| 7-13 | 0 |
| 14-15 | +1 |
| 16-17 | +2 |
| 18-19 | +3 |
| 20-21 | +4 |
| 22-23 | +5 |
| 24-25 | +6 |
| 26-27 | +7 |
| 28-29 | +8 |
| 30 | +9 |

The bonus is added before the level's 10% trim (see "Hit points, mana and
moves gained per level"). Hit points regained per tick start from CON +
level/2 (see "How fast do I regenerate").

## What are the stat maximums by race and class

Order: STR / INT / WIS / DEX / CON.

| Race | Start | Train maximum |
|----|----|----|
| Human | 13/13/13/13/13 | 18/18/18/18/18 |
| Elf | 12/15/13/14/11 | 17/19/18/18/18 |
| Dwarf | 14/13/12/12/15 | 20/16/18/16/19 |
| Hobbit | 10/13/14/16/12 | 16/18/18/19/17 |
| Saurian | 14/12/12/13/13 | 17/18/18/17/18 |

- Your class's prime attribute trains 2 higher (3 for humans). Primes:
  mage INT, cleric WIS, thief DEX, warrior STR, monk CON, necromancer INT.
- Gear and spells can lift an attribute to the train maximum + 4 (+2 more
  for the prime, +1 more for humans), never above 30.
- Example: a human warrior trains STR to 21 and can reach 25 with gear; an
  elf mage trains INT to 21 and can reach 25.
- A remort restarts every attribute at 13.

## How is skill success worked out

Most skills roll d100 against your skill percent: the usual test is "succeeds
if the roll is below your skill", so a skill at 75% works about 74% of the
time. Some commands add or subtract for level, attributes or size (BASH,
TRIP, DIRT KICK, DISARM, SHOVE), shown in their HELP pages.

- A skill counts as 0 until you reach your class's level for it.
- BERSERK lowers your skill checks by half your level while it lasts.
- Spells: CAST fails ("You lost your concentration") if d100 is above your
  spell percent, and then costs half the mana. A spell at 90% fails 10% of
  the time.
- Spell mana cost = 100 / (2 + your level - the spell's level for your
  class), never below the spell's minimum. It falls as you outlevel it.
- Staff never fail a chance-based skill; instant kills and saving throws
  still roll.

## How do skills improve with use

Every use of a known skill (from 1% to 99%) may teach you a little:

1. First a chance, in thousandths: (10 x INT learn rate) / (4 x rating x
   M) + your level. M is the skill's difficulty, 1 to 8: 1 for spells,
   backstab, bash, kick, trip and disarm; 2 for dirt kick, steal and pick
   lock; 3 for hide and sneak; 5 for weapon hits, second attack and dual
   wield; 6 for parry, dodge, shield block, third attack and enhanced
   damage; 8 for fast healing and meditation.
2. If that passes: on a success you gain 1% with chance (100 - skill)%,
   kept between 5% and 95%. On a failure you gain 1 to 3% with chance
   skill/2 %, kept between 5% and 30%.

Each improvement also gives 2 x the skill's rating in experience. The
rating is the skill's GAIN cost for your class: a lower rating learns
faster. Skills improve with use all the way to 100%; practice stops at 75%.
Nothing improves in the training yard.

Example: INT 18 (learn 40), level 20, weapon rating 4: 400/(16 x 5) + 20 =
25 in 1000, so 2.5% of hits get a chance; at 80% skill one in five of those
gains a point.

## How does practice work (adept level and cost)

- PRACTICE <skill> at a guildmaster who teaches it spends 1 practice session
  and raises the skill by INT learn rate / the skill's rating, at least 1.
- Every class practises to 75% (adept); past that only use raises it.
  PRACTICE <skill> MAX spends sessions until 75%.
- You get practices each level from WIS (see the WIS table), plus a chance
  of one more below level 20.
- Heroic grip practises only part way; the rest comes from disarm attempts.

## What do train and gain cost

- You get 1 training session each level, plus below level 20 a (15 -
  level/5)% chance of a second.
- TRAIN at a trainer: 1 session = +1 to an attribute (up to your train
  maximum), or +10 maximum hit points, or +10 maximum mana. TRAIN HP 10 adds
  100 hit points. No limit on HP or mana trains.
- GAIN <skill> at a guildmaster costs as many trains as the skill's rating
  for your class (GAIN LIST shows it); the skill starts at 1%. Spells are
  bought only as whole groups, at the group's cost.
- GAIN CONVERT: 10 practices become 1 training session. There is no
  conversion the other way (heroes can EXCHANGE spare experience for
  practices with Freddy the training guru).

## Hit points, mana and moves gained per level

Each level (attributes here are trained + gear, not spells):

- Hit points = CON bonus + the larger of your class's minimum and (half a
  roll in your class's range + half a roll in your guild's class range),
  then x 0.9, at least 1, then + your number of remorts.
  Class ranges: mage 6-10, cleric 7-12, thief 8-13, warrior 9-14, monk
  6-13, necromancer 6-10. No guild counts as your own class.
- Mana = your INT learn rate (the INT table), times 0.75 for a monk or a
  mixed caster/non-caster class and guild, halved for a warrior or thief in
  a warrior or thief guild; then x 0.9, at least 1, + remorts; INT 17+ adds
  4 to 6. (Mage, cleric, monk and necromancer are casters.)
- Moves = a roll of 1 to (CON + DEX)/6, x 0.9, at least 6, + remorts.

Example: a CON 18 warrior in the warriors' guild gains 10 to 15 hit points a
level before remorts. TRAIN HP adds 10 a session on top.

## How is hit chance worked out (hitroll and armour class)

Each swing rolls a face from 0 to 19. Work out:

- Class base = 18 minus (level x K / 32), K = 12 mage and necromancer, 16
  cleric, 18 monk, 22 thief, 26 warrior. At level 50: mage 0, cleric -7,
  monk -10, thief -16, warrior -22.
- Attack number = class base - hitroll x weapon skill/100 + 5 x (100 -
  weapon skill)/100.
- Need = attack number - target's armour class / 10.

You hit if the face is at least Need; face 0 always misses and face 19
always hits. So hit chance = (20 - Need) x 5%, between 5% and 95%. Each
point of hitroll is +5%; each 10 points of the target's AC is -5%. Armour
below -170 counts only a fifth for each point past -170.

Modifiers: a target you cannot see counts 40 AC better; a target sitting or
resting is 20% easier to hit, sleeping or stunned 50% easier. Against
monsters, characters below level 10 get +5%, and below level 5 +10%.

Example: a level 50 warrior with hitroll 40 and a sword at 100% has attack
number -62, so hits 95% of the time against anything up to AC -400.

## How is melee damage worked out (damroll and enhanced damage)

For each blow that lands, in order:

1. Weapon dice x weapon skill/100; +5% if nothing is held in the shield
   slot. Bare hands: monk 1 + level + 4 x skill/100 up to 2 x level x
   skill/100; others 1 + 4 x skill/100 up to 2/3 level x skill/100.
2. x2 against a sleeping target, x1.5 against one sitting or resting.
3. Backstab multiplier (see backstab section).
4. Enhanced damage (not on backstab or circle): roll d100; if the roll is
   at or below your skill, damage goes up by roll/2 percent. At 100% it
   always fires and adds 0.5% to 50% (about 25% on average).
5. Weapon flags: flaming, frost and vampiric +10% each; sharp doubles the
   blow skill/8 % of the time; vorpal triples it skill/20 % of the time.
6. Weapon mastery (warriors and thieves with a wielded weapon, not on
   backstab): + level x 4% in your class's own guild, level x 3% otherwise,
   up to level 59.
7. + damroll x weapon skill/100. Minimum 1.

Then the target's defences apply (see "How much do sanctuary and armour
reduce damage").

## How many attacks do I get each round

A combat round is 3 seconds. Each round a player swings:

- 2 blows always, +1 if hasted.
- Second attack: d100 below skill/2, so 49% at 100% skill.
- Dual wield (second weapon in the shield slot): d100 below (dual wield
  skill + that weapon's skill)/5, so 39% at 100% and 100%.
- Saurians: a tail blow 14% of rounds.
- Third attack (full warriors): d100 below skill/4, so 24% at 100%.
- Each round with FORCE SWORD: 30% chance of an extra energy strike.

A backstab round stops after the opening blows (no second or third attack).
Monsters attack by their own rules, by level and flags.

## What are the parry, dodge and shield block chances

Each blow aimed at you is checked in this order; the first that succeeds
stops it completely:

1. Hobbit duck: 13% (players only).
2. Parry: you need a wielded weapon (monks do not).
3. Dodge.
4. Shield block: you need a shield, or a weapon in the shield slot.

Parry, dodge and shield block each succeed when d100 is below: your skill/2
+ your level - the attacker's level. At 100% skill against a same-level foe
that is 49%; 10 levels above them, 59%. You cannot defend while asleep.
Monsters defend with their level (at most 30) + the level difference, no
skill needed. Spells and special attacks are not parried or dodged.

A shield block now and then dents a shield (and very rarely shatters it into
your pack); REPAIR mends it.

## What does weapon proficiency do

Your skill in the weapon you hold (sword, dagger, etc.; HAND TO HAND bare
handed) affects only your own attacks:

- Hitroll counts at skill%, and below 100% you lose up to 5 faces (25%)
  more: at 0% skill hitroll gives nothing and you miss 25% more.
- Weapon dice and damroll both count at skill%: at 60% you do 60% of each.
- Sharp and vorpal weapons trigger skill/8 % and skill/20 % of the time.
- The off-hand weapon's skill sets dual wield's extra-attack chance.

It does not change your parry, dodge or shield block chance, and does not
reduce damage you take. Each landed blow can improve it.

## How much do sanctuary and armour reduce damage

After a blow gets past parry/dodge/block:

- Sanctuary halves it.
- Protection evil (attacker is evil): -1/4, or -1/16 with sanctuary.
- Divine protection: -1/4; with sanctuary -1/16; with sanctuary and
  protection -1/8.
- Resistant -1/3; vulnerable +1/2; immune nothing.
- Armour: the blow becomes a random number between (blow + (AC - 100)/12)
  and the blow, so up to 8 off at AC 0, 16 at -100, 25 at -200 (against a
  monster the divisor is 3, not 12). Never below 1 from armour.

Mental (psionic) damage ignores sanctuary and protection and is cut by
psionic defences instead.

## What is the backstab multiplier and fatality chance

- BACKSTAB lands its opening blows if d100 is below your backstab skill
  (always against a sleeping victim). Each blow is multiplied by 2 + level/15,
  or 2 + level/10 with a dagger: at level 30, x4 (dagger x5); at level 50,
  x5 (dagger x7). A sleeping victim also takes double.
- Backstab skill also helps the blows hit: 1 face (5%) per 10% of skill,
  so +50% at 100%. Backstab blows cannot be parried or dodged.
- A victim below a third of their hit points cannot be backstabbed.

FATALITY is checked first on every backstab (full thieves):

- chance = fatality skill / 20 (5 at 100%), +1 if DEX above 22, +1 more if
  DEX above 24, +3 against a monster 10+ levels below you.
- Halved against players, doubled against a sleeping victim.
- 0 if the victim is higher level than you, and never against the training
  dummy, treasure goblin, Ganon, Gohma and a few warded beings.
- Luck adds 2 per point of yours and subtracts 2 per point of the victim's.

So at 100% fatality: 5%; 7% with DEX 25+; 10% against a monster 10 levels
below; 20% if that monster is asleep. Against a player: 2-3%, doubled
asleep. A fatality kills outright.

## How fast do I regenerate hit points, mana and moves

A tick comes every 40 to 80 seconds (about a minute). Each tick:

- Hit points = (CON + level/2, at least 6) + your class's top HP roll (mage
  and necromancer 10, cleric 12, thief and monk 13, warrior 14). Fast
  healing: roll d100; if below your skill, add that roll as a percent.
- Mana = (WIS + INT + level) x 3/4, with meditation the same way. x 0.75
  for a monk or mixed caster class/guild; halved for a warrior or thief in
  a non-caster guild.
- Moves = level (at least 25), + DEX asleep or DEX/2 resting.

Position (hit points and mana): asleep full, resting x 0.75, sitting or
standing x 1/3, fighting x 1/5. Moves have no fighting penalty.

Then: hungry halves, thirsty halves again; poison /4; plague /8; haste /2.
A healing room doubles hit points, a mana room doubles mana. A good
alignment adds 5% hit point regeneration per tier (Kind, Virtuous,
Paragon). Nothing regenerates while an effect forbids recovery.

## How do hunger and thirst work

- Hunger and thirst each run from 48 (full) down to 0, one point a tick.
  EAT and DRINK fill them again.
- At 0 you regenerate half as fast for each (both: a quarter).
- Each tick starving costs 2% of your maximum hit points, +1% each tick in
  a row, up to 8%. Each tick parched costs 3%, rising to 10%. Both together
  add up. It never takes you below 1 hit point.
- Starving or parched you cannot SLEEP, and it wakes you (magic sleep
  holds).
- Not counted while link-dead, in the void, in Limbo or the Oracle's
  sanctum.
- Heroes (level 51+), anyone with one remort or more, and staff never get
  hungry or thirsty. The first remort removes hunger and thirst for good.

## How much can I carry (weight and item limits)

- Weight limit = (STR carry base + level x 2.5) x 1.5. Example: STR 18,
  level 10: (200 + 25) x 1.5 = 337; STR 18 level 50: 487; STR 25 level 50:
  937. The STR table has the carry base.
- Item limit = 18 + 2 x DEX + level.
- Third remort: both limits doubled. Fifth remort: no practical limit.
- Coins weigh 1 per 100. A container counts with everything in it.

SCORE shows both against what you carry.

## How much experience does a level take

Your experience per level (E) = 2000 + your race's cost for your class +
the same race cost again for your guild (no guild: nothing).

| Race | Mage | Cleric | Thief | Warrior | Monk | Necro |
|----|----|----|----|----|----|----|
| Human | 0 | 0 | 0 | 0 | 75 | 0 |
| Elf | 100 | 125 | 150 | 200 | - | 150 |
| Dwarf | 200 | 150 | 150 | 125 | 150 | - |
| Hobbit | 200 | 150 | 125 | 150 | - | - |
| Saurian | 200 | 150 | 250 | 200 | - | - |

- Up to level 50, reaching level L+1 needs (L+1) x E total experience:
  every level costs E. Example: elf thief in the thieves' guild, E = 2300.
- Experience stops at level 50. Level 51 (hero) is bought with quest points
  (AQUEST BUY HERO).
- Heroes level by experience again: the total for the next level from 51
  is 51 x E + 10,000; from 52, +25,000; 53, +45,000; 54, +70,000; 55,
  +100,000; 56, +135,000; 57, +175,000; 58, +220,000.
- Level cap: 54 + your number of remorts (59 after the fifth). At the cap,
  and at level 50, experience no longer changes at all.

## How much experience does a kill give

Base by the monster's level minus yours: -12: 1, -11: 2, -10: 5, -9: 10,
-8: 15, -7: 25, -6: 35, -5: 45, -4: 60, -3: 100, -2: 125, -1: 150, same
level: 175, +1: 200, then +50 for each level more. 13 or more levels below
you: nothing.

Then:

- Alignment: a bonus for slaying the other side (see ALIGNMENT).
- Levels 1-5: x 25/(level + 4); levels 6-9: x 15/(level + 4).
- Above level 35: x 15/(level - 10); then levels 36-53 and 55 get x 2.5,
  56-57 x 2.75, 58 x 2.5.
- +15% for a monster with sanctuary, magic immunity, a special program or
  summoning.
- A random 75% to 125%.
- Groups: x your level / the group's total levels, x 1.15 for 2 members,
  1.25 for 3, 1.3 for 4, 1.25 for 5-6.
- Then rested experience, and gear or EMPOWER experience bonuses (a percent
  added to every gain).

## What experience do I lose for dying, fleeing or recalling

- Death to a monster, or by your own doing (poison, traps, drowning): you
  lose 1/16 of the experience you have earned into your current level
  (experience above level x E), at least 1.
- Killed by a FATALITY: you lose half of it.
- Killed by another player otherwise: no experience lost.
- FLEE that works: 10 experience. It makes 8 tries at random directions.
- RECALL out of a fight: 25 experience (50 if link-dead), and halves your
  movement.
- You never lose a level from experience loss, and experience never drops
  below one level's worth.
- At level 50 and at your hero level cap, experience does not change, so
  these cost nothing.

WIMPY makes you flee automatically below the hit points you set (at most
half your maximum); it costs the same 10 experience.
