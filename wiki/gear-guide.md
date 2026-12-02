# Gear Guide

What every property on a piece of gear does, in the game's own numbers, and
what each class should look for. The in-game pages are shorter: `help gear`
lists them, and `help gear focus` is the class summary. Every figure here is
read from the source (`src/fight.c`, `src/combat_rules.c`, `src/handler.c`,
`src/update.c`, `src/magic.c`, `src/const.c`); if the code changes, change
this page and the help with it.

`identify`, `lore` and `compare` are how a player reads an item. `compare`
works the whole model below for the character in front of it
([Gear Comparison](gear-comparison.md)).

## What an item can carry

| On the item (`identify`) | What it does | Help |
|---|---|---|
| strength, intelligence, wisdom, dexterity, constitution | the attribute, while worn | `STATS` |
| hit roll | to-hit: +5% of blows land per point | `HITROLL` |
| damage roll | +1 to every blow that lands | `HITROLL` |
| armor class | all four armour classes (negative is better) | `ARMOR CLASS` |
| save vs spell / breath / rod / paralysis / petrification | one shared saving throw | `SAVES` |
| hp, mana, moves | the maximum of that pool | `HIT POINTS` |
| weapon flags | flaming, frost, vampiric, sharp, vorpal, two-handed | `WEAPON FLAGS` |
| a spell while worn | sanctuary, haste, invisibility, detect invis, fly | `ITEM AFFECTS` |
| a damage cut | the Hyrule relics | `RELICS` |
| sex | changes it while worn | |
| age, class, level, height, weight, gold | nothing: `affect_modify` ignores them | |

The world's objects, counted with `webadmin/area_reader.py` on 2026-12-01:
707 hitroll and 682 damroll applies, 318 mana, 308 hp, 258 armour class,
235 strength, 224 dexterity, 198 save vs spell, 140 moves, 88 save vs breath,
about 120 each of intelligence, wisdom and constitution. Only two items carry
a spell bit (the Master Sword's haste, the Red Ring's sanctuary) and twelve
the add-affect flags (invisibility, detect invis, fly). Weapon flags: sharp 80,
two-handed 67, vorpal 35, flaming 29, vampiric 20, frost 14. No object grants
an immunity, resistance or vulnerability; `APPLY_IMMUNITY` is used only by
spells (IRON SKIN and the like).

An item's level is the level you must be to wear it. Items can also refuse
an alignment (anti-good/neutral/evil zaps you) or a race (`dwarf-only`).

## Hitroll

`one_hit` rolls a d20 (0-19). A 0 always misses, a 19 always hits; otherwise
the blow misses when the roll is below `thac0 - victim_ac`, where

- `thac0` runs from the class's level-0 figure (18 for everyone) toward its
  level-32 figure and on past it: warrior -8, thief -4, monk 0, cleric 2,
  mage and necromancer 6. At level 50 that is -22 for a warrior, -16 for a
  thief, -10 for a monk, -7 for a cleric and 0 for a mage or necromancer
  (`interpolate`): with the same gear a warrior's roll is 22 points easier
  than a mage's;
- `thac0` drops by `hitroll * skill / 100`, where skill is the weapon skill in
  use (hand to hand bare-handed), and rises by up to 5 for a skill under 100;
- `victim_ac` is the defender's armour class for the blow's damage type / 10.

So **one point of hitroll is one more face of twenty: 5% more blows land**,
capped at 95%. Strength adds `str_app[].tohit`: +2 at 18, +3 at 20, +4 at 21,
+6 at 25, +9 at 30. BLESS adds level/8; BERSERK and FRENZY add more. Backstab,
smite and circle get up to 10 more from their own skill (`strike_thac0_bonus`).

## Damroll

`dam += GET_DAMROLL(ch) * min(100, skill) / 100` is the **last** step of a
blow, after:

1. weapon dice x skill% (x1.05 with no shield) -- or, bare-handed, a monk's
   `level + 1 + 4*skill% .. 2*level*skill%` and anyone else's
   `1 + 4*skill% .. 2*level/3*skill%`;
2. x2 against a sleeping victim, x1.5 against one not yet fighting;
3. backstab x(2 + level/15), x(2 + level/10) with a dagger; circle at half that;
4. enhanced damage: up to +50% of the blow;
5. weapon flags (+10% each for flaming, frost, vampiric; sharp doubles on
   skill/8 % of blows; vorpal triples on skill/20 %);
6. weapon mastery, warriors and thieves only, not backstab or circle:
   +4% of the blow per level in the class's own guild (236% at 59), +3%
   otherwise (177%).

Damroll is never multiplied by any of those. Strength adds `str_app[].todam`:
+3 at 18, +5 at 20, +6 at 21-22, +9 at 25, +12 at 30. A player swings twice a
round, three times hasted, plus second attack (skill/2 %), dual wield and,
for a warrior in the warriors' guild, third attack -- so damroll is worth
more the more blows a class gets. Spells use neither hitroll nor damroll.

## Armour class

Every character starts at 100 in each of four armour classes (pierce, bash,
slash, exotic/"magical"). An armour item's value for each is subtracted,
multiplied by where it is worn (`apply_ac`): x3 on the body, x2 on head, legs
and about the body, x1 everywhere else. "armor class" applies on gear and
spells (ARMOR, SHIELD, STONE SKIN) add to all four; negative is better.
Dexterity adds `dex_app[].defensive` while awake: -30 at 18, -50 at 20, -60
at 21, -110 at 25, -165 at 30 (and +10 to +60 below 7).

Two effects:

- **To-hit.** `victim_ac = AC/10`; each 10 points removes one face of the
  attacker's d20 (5%). Below -170 the excess counts a fifth
  (`(victim_ac + 17) / 5 - 17`).
- **Damage cut.** After the wards and immunity, every landed blow (spells
  included, against the exotic AC) is rolled uniformly between
  `dam + (AC - 100) / 12` and `dam` against a player, `/ 3` against a mobile
  (`blow_armor_floor`). At AC 0 a blow loses 0-8 (4 on average), at -100
  0-16, at -200 0-25. A fixed cut: large against small blows, small against
  big ones.

## Saving throw

`saves_spell`: `save = 50 + (victim level - caster level - saving_throw) * 5`,
clamped 5..95; a berserk victim adds level/2. All five gear saves (`save vs
spell`, `breath`, `rod`, `paralysis`, `petrification`) add to the one
`saving_throw`; lower is better, and -10 is +50 points of chance. Most
offensive spells in `magic.c` and `magic2.c` ask it: damage spells halve,
afflictions fail. Psionic powers do not; they use the target's mental
IMM/RES instead (`psionic_ward_check`). COMPARE shows the figure, SCORE does
not.

## Hit points, mana, moves

Gear's hp/mana/moves applies go through `pool_max_adjust`: the maximum, while
worn. Per level (`advance_level`):

| | gained per level |
|---|---|
| hit points | `con_app[].hitp` (+3 at CON 18, +4 at 20, +6 at 25) + the average of a roll in the class's and the guild's range (mage 6-10, cleric 7-12, thief 8-13, warrior 9-14, monk 6-13, necromancer 6-10), x0.9 |
| mana | a roll from `int_app[].mana_gain` up to (INT+WIS)/3 for a full caster, /4 x3/4 for a mixed class-and-guild, /5 halved for a warrior or thief in a fighters' guild, (INT+WIS)/2 x3/4 for a monk; x0.9; +4..6 more at INT 17+ |
| moves | 1 to (CON+DEX)/6, at least 6 |
| practices | `wis_app[].practice` (3 at WIS 18-21, 5 at 25) |

Each pool also gains one per remort. **The stats used are `get_level_stat`:
trained stat plus worn gear (and EMPOWER), never other spells** -- wearing
CON/INT/WIS gear when a level lands raises these permanently.

Regeneration per tick (`hit_gain`, `mana_gain`): hit points
`max(6, CON + level/2) + class hp max`; mana `(WIS + INT + level) * 3/4`, x3/4
for a monk or a mixed class-and-guild, /2 for a pure fighter. Sleeping is
full, resting 3/4, standing 1/3, fighting 1/5. Haste halves both; hunger and
thirst each halve; poison /4; plague /8.

## Attributes

`get_curr_stat` = trained + gear + spells, capped at the race maximum + 4
(+2 for the class's prime attribute, +1 for a human), never above 30.
Training reaches the race maximum (+2 prime, +3 for a human's prime), so gear
can add about 4 that training cannot. See `help stats` for what each does.

## Weapon flags

As `help weapon flags`: flaming and frost each +10% and turn a physical blow
into fire / cold (flaming wins on a weapon with both); vampiric +10% and heals
a twentieth of what the blow takes, nudging alignment toward evil; sharp
doubles on skill/8 % of blows; vorpal triples on skill/20 %; two-handed takes
both hands. There are no poison or shocking weapon flags in this game.

## Resistances

`check_immune`: a specific kind (fire, slash ...) wins over the broad WEAPON or
MAGIC bit. Immune: none lands; resistant: a third off; vulnerable: half again.
They come from race and spells, never gear. The Hyrule relics cut damage
instead: Red Ring a fifth (with sanctuary), Blue Ring a tenth, both 28%; the
Mirror Shield 15% of non-blow damage.

## Item affects

Spell bits on gear (`F` records) last while worn: sanctuary halves every
non-mental blow; haste gives a third blow each round, -25/-20 to being tripped
or dirt-kicked, but halves hp and mana regeneration. Add-affect items
(`ITEM_ADD_AFFECT` with `ADD_INVIS`, `ADD_DETECT_INVIS`, `ADD_FLY`) set a
1000-tick timer when first worn and crumble when it runs out.

## Carrying

Weight `(str_app[].carry + level * 5/2) * 1.5`; items `18 + 2 * DEX + level`;
both doubled from the third remort, unlimited from the fifth. The heaviest
weapon is `str_app[].wield` (15 at STR 15, 25 at 18, 35 at 20, 60 at 25).
Carried weight counts in BASH.

## What each class should look for

COMPARE's damage model weighs spells by class: mage and necromancer 85%,
cleric 50%, monk 15%, thief and warrior none, leaning 30% toward the guild's
class. Toughness counts a quarter as much as damage.

### Mage

- Damage spells are set by level and skill, never by gear: gear buys **more
  casts**. Mana first, then INT and WIS (mana per level when levelling, mana
  back each tick, INT for practice gains; INT 17+ when levelling is 4-6
  mana a level).
- Fewest hit points (6-10 a level): hp, armour class and **saves** keep you up.
- Hitroll and damroll are near worthless: thac0 6 at level 32, two blows with
  a dagger.

### Necromancer

- As the mage: mana, INT, WIS, then hp, AC and saves.
- No melee skills at all (no second attack, parry or enhanced damage); the
  undead you raise fight with their own figures, not yours.

### Cleric

- Prime WIS: practices per level and mana with INT; trains highest.
- Half caster: mana for healing, then hitroll and damroll for the mace
  (thac0 2 at 32, second attack at 22, enhanced damage at 31).
- Saves matter for a healer who must keep standing.

### Thief

- Backstab multiplies the weapon's dice by 2 + level/10 with a dagger (7 at
  level 50), 2 + level/15 otherwise; damroll is added after. **The dagger's
  dice are the stab.** Weapon mastery multiplies every other blow's dice.
- Hitroll lands the stab (thac0 -4 at 32); damroll counts on every other blow,
  and dual wield (17) adds blows.
- DEX is prime: AC, items carried, resisting bash, trip and dirt kick, and
  FATALITY's chance (+1 at DEX 23, +1 more at 25).
- No mana to speak of.

### Warrior

- Best accuracy (thac0 -8 at 32). Weapon mastery adds up to 236% of the
  weapon's dice in the warriors' guild, 177% outside it, so **weapon dice
  matter as much as damroll** at high level; damroll is flat but lands on
  many blows (two, haste, second and third attack).
- STR: hit and damage, carrying, the heaviest weapon, bash; SMITE +10 at
  STR 23 and +10 more at DEX 25.
- HP and AC: the front line. No shield adds 5% to weapon dice; a shield adds
  armour and shield block. Haste is a full extra blow every round.

### Monk

- Bare hands: `level + 1 + 4*skill% .. 2*level*skill%` per blow (55-100 at
  level 50 with full hand to hand), far above any weapon's dice; a wielded
  weapon replaces that with its dice, and STEEL FIST forbids one. Skip
  weapons.
- Hitroll and damroll from every other slot are the gear that raises monk
  damage (thac0 0 at 32; both count at the hand to hand skill).
- CON is prime: hit points per level and back per tick. It does **not** feed
  fist damage (the website's Gear Finder weighed it as if it did until
  2026-12-02; its weights now follow this page).
- DEX and AC keep blows off you; monks parry bare-handed. Mana is for IRON
  SKIN (45) and STEEL FIST (15).

### Guilds and remorts

- Weapon mastery: 4% a level in your own class's guild, 3% otherwise.
- Hit points a level average the class's and the guild's ranges.
- Mana: a full caster (M/M, C/C, M/C, C/M) gains and regains the most; a
  mixed class and guild three quarters; a warrior or thief in a fighters'
  guild half.
- W/W alone gets third attack.
- Each remort adds one hp, mana and move a level; the third doubles carrying
  and the fifth lifts it. A new life is a new class, so its focus changes.
