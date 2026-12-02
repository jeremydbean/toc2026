# Hyrule: First Quest

## Status

Hyrule is a generated level 1-59 campaign based on the First Quest from the
original *Legend of Zelda*. It replaces the old ToC2 room layout while retaining
the useful Hyrule mobile and object catalog.

| Property | Value |
| --- | --- |
| Area file | `area/hyrule.are` |
| Reserved vnums | rooms and objects `30200-30799`; mobiles `30200-30345` and generated enemies `31000-32459` |
| Entry object | the arcade cabinet `15063` (`campus.are`) in Campus room `15068`; Hyrule's own `30285`, a second portal to the same room, was retired on 2026-10-27 |
| Arrival | Overworld screen `H1`, room `30200` |
| Exit model | Secret return tree, post-Ganon return light, and recall from the overworld |
| Recall | Blocked only inside the nine dungeons (`30400-30645`) |
| Level range | `1-59` |
| Canonical geometry | 128 overworld screens plus 246 dungeon rooms and cellars |
| Generated area size | 446 rooms and 1,500 reset records (counted 2026-11-12) |

There is no walking exit from the main world into Hyrule. Players arrive by
entering the arcade cabinet, matching the intended "teleported into Zelda"
opening. They can leave through the burned secret tree at `E2` or the return
light in Zelda's room after Ganon.

## Sources Of Truth

Do not hand-edit generated rooms or resets in `area/hyrule.are`. The checked-in
source chain is:

1. `data/hyrule_first_quest.json` stores normalized screen, room, encounter,
   door, landmark, shop, secret, and progression data. Its encounters are what
   the NES screen or room shows, not what the MUD spawns (see Population).
2. `data/hyrule_room_prose.json` holds every room's name and description,
   written from the NES screen or dungeon room it stands for. Keys are the
   manifest coordinate for the overworld, `L<level>:<coordinate>` for dungeon
   rooms, `L<level>:cellar:<coordinate>` for block-stair cellars, and named
   `special` entries for caves, shops, and secrets. Descriptions are one
   paragraph; the generator wraps them at 75 columns and prefixes dungeon names
   with `Level N: `. A missing entry stops the build.
3. `data/hyrule_mob_prose.json` holds what the enemies and bosses look like:
   each enemy kind's room line and description (shared by every band of that
   kind), and each boss's room line and description, written from the NES
   game. A kind with no entry stops the build.
4. `scripts/build_hyrule_area.py` combines those with the retained area
   catalog and writes `area/hyrule.are`. It also owns every enemy record, the
   bosses' stat lines, the boss weapons, the Master Sword, the Triforce, the
   Heart Containers, and the enemy drops.
5. `tests/test_hyrule_progression.py` checks geometry, placement, progression,
   reachability, resets, services, and generation idempotence;
   `tests/test_hyrule_relic_powers_live.py` plays the worn powers in a running
   game.

The manifest itself is built by `scripts/build_hyrule_manifest.py`. Its image
diagnostics come from:

- [NESMaps First Quest maps](https://www.nesmaps.com/maps/Zelda/Zelda.html)
- [Nintendo's Zelda manual](https://www.nintendo.co.jp/clv/manuals/en/pdf/CLV-P-NAANE_en.pdf)
- [The Video Game Level Corpus](https://github.com/TheVGLC/TheVGLC)
- [zelda1-disassembly](https://github.com/aldonunez/zelda1-disassembly)
- [GameFAQs First Quest guide](https://gamefaqs.gamespot.com/nes/563433-the-legend-of-zelda/faqs/75987/quick-guide)

Reference images and sprite sheets are audit inputs and are deliberately not
committed. The normalized JSON contains the data needed for ordinary builds.

## Coordinate System

The manifest uses columns `A-P` and rows `1-8`, with `H1` as the southern
starting screen. Printed Zelda guides usually number from north to south, so a
guide coordinate `(column, row)` becomes `(column, 9 - row)` in the manifest.

Examples:

| First Quest guide | Manifest | Landmark |
| --- | --- | --- |
| `H8` | `H1` | Starting cave |
| `N7` | `N2` | Level 8 |
| `F1` | `F8` | Level 9 |
| `K1` | `K8` | White Sword |
| `B3` | `B6` | Hero's Grave (the Master Sword's, now empty) |
| `O1` | `O8` | Letter |
| `E3` | `E6` | Power Bracelet |

Service landmarks also retain a `zelda_coordinate` field so reviewers can
compare them directly with a printed guide.

## Dungeon Progression

Each overworld movement crosses one original screen. Each dungeon movement
crosses one original room edge. Locked doors and shutters come from the
background door graphics. Bomb walls come from the matching 16x16 bomb markers
drawn on both adjoining rooms in the labeled maps, and lettered stair passages
come from the First Quest route references.

| Level | Player levels | Overworld | Entry | Rooms | Boss | Goal |
| --- | ---: | --- | ---: | --- | ---: | ---: |
| 1: The Eagle | 2-8 | `H5` | `30401` | `30400-30417` | `30413` | `30414` |
| 2: The Moon | 8-14 | `M5` | `30418` | `30418-30435` | `30435` | `30434` |
| 3: The Manji | 14-20 | `E1` | `30437` | `30436-30454` | `30449` | `30451` |
| 4: The Snake | 20-27 | `F4` | `30456` | `30455-30475` | `30470` | `30474` |
| 5: The Lizard | 27-33 | `L8` | `30476` | `30476-30499` | `30489` | `30493` |
| 6: The Dragon | 33-40 | `C6` | `30501` | `30500-30525` | `30519` | `30524` |
| 7: The Demon | 40-46 | `C4` | `30527` | `30526-30559` | `30546` | `30547` |
| 8: The Lion | 46-52 | `N2` | `30562` | `30560-30586` | `30574` | `30578` |
| 9: Death Mountain | 53-59 | `F8` | `30590` | `30587-30645` | `30607` | `30615` |

The bands are `LEVEL_BANDS` in `scripts/build_hyrule_manifest.py`, copied
into each dungeon's `recommended_levels`. Each overworld screen's
`recommended_level` comes from `world_level()` there: an inverse-square-
distance average of every dungeon's band midpoint, with the start screen
anchored at 1. Standing on a dungeon's screen gives that dungeon's midpoint,
so the ground around Level 8 is graded for the high forties even though it is
six screens from the start. The manifest builder needs reference images that
are not committed, so when the bands change, apply `LEVEL_BANDS` and
`world_level()` to the checked-in JSON as well.

### The Order Of The Dungeons

The nine dungeons are done in order, and each one needs something only the
one before it gives. Every dungeon works the same way:

1. **Entering** it from outside needs the previous dungeon's Triforce piece.
2. **Inside**, the way into the guardian's chamber needs the previous
   dungeon's treasure.
3. **The guardian** hands its dungeon's key to every player its death
   credits -- the killer, their group in the room, and anybody else in the
   room who fought it, however late they joined -- each a key of their own
   that cannot be given away. Whoever left the room before it fell has
   none. The key opens the locked door into the
   room behind the guardian, and the locked chest in that room.
4. **The chest** holds this dungeon's Triforce piece and its treasure: the
   piece opens the next dungeon, and the treasure gets you through it. Only
   a key holder can take the piece (Ganon's chest: the piece and the Master
   Sword); each takes a copy, the chest keeps its own for the rest of the
   party, and the claim spends the key.

Both gates are asked of the character moving, never of a door, so nobody can
hold the way open for anybody else. They are `hyrule_progress_gate` in
`src/act_move.c`, asked by `move_char` and by `do_enter` (portals), and they
pass if the character carries the item: in hand, worn, or one bag down --
or if it lies in their own player corpse, anywhere (2026-11-12: a death in a
dungeon must not lock its owner out of their own pieces). The stash and
anybody else's corpse do not count. Immortals pass by level, never a mortal's
trust, and a pet or charmed follower is asked about its master. Every dungeon room is `ROOM_NO_RECALL`, so gate,
summon, portal, astral walk, teleport, shift and earth travel cannot land
in one, and `goto` and `transfer` are staff commands.

| Level | To enter | Obstacle before the guardian (needs) | Tools inside, where the NES keeps them | Why it is faithful |
| --- | --- | --- | --- | --- |
| 1: The Eagle | nothing | none | The boomerang (`30232`), in the goriyas' room `D4`; the bow (`30222`), in the `B6` cellar | NES exactly: a Goriya's boomerang, and the bow under the ring of blocks. |
| 2: The Moon | Piece 1 | Dodongo's door is held by a lever across a pit; a thrown boomerang trips it (the boomerang or the Magical Boomerang) | The Magical Boomerang (`30410`), in the goriyas' room `D4` | The NES boomerang fetches and strikes what you cannot reach. |
| 3: The Manji | Piece 2 | Manhandla's lever is across a chasm only the Magical Boomerang reaches | The raft (`30411`), in the `A2` cellar | The Magical Boomerang's whole point in the NES is its range. |
| 4: The Snake | Piece 3, and the raft to reach the island | Black water floods the hall before the Gleeok: the raft | The stepladder (`30412`), in the `C5` cellar | NES exactly: the raft carries you to Level 4's island. |
| 5: The Lizard | Piece 4 | A one-square moat across Digdogger's doorway: the stepladder | The Recorder (`30413`), in the `B8` cellar | The stepladder bridges one-square gaps. Digdogger cannot be hurt until the Recorder shrinks it, as on the NES, and the Recorder is in this dungeon's own cellar. |
| 6: The Dragon | Piece 5 | Gohma's eye is armoured against everything but an arrow: the bow | The Magical Rod (`30245`), in the `B8` cellar | NES exactly: only an arrow finishes Gohma, and the bow came from Level 1. |
| 7: The Demon | Piece 6, and the Recorder's song to drain the lake | Two Digdoggers block the way to the guardian; the Recorder shrinks them | The Red Candle (`30414`), in the `C7` cellar | NES exactly: the Recorder drains Level 7's lake and shrinks Digdogger. |
| 8: The Lion | Piece 7, and a candle to burn the bush | The way to the guardian is utterly dark: the Red Candle | The Magic Book (`30415`, `B1` cellar) and the Magical Key (`30416`, `E7` cellar) | NES: the Red Candle lights dark rooms and burns Level 8's bush. |
| 9: Death Mountain | Piece 8 (and all eight pieces and a bomb at the door) | The doors before Ganon's lair: the Magical Key | The Silver Arrow (`A7` cellar) and the Red Ring (`H8` cellar); the great chest holds piece 9 (`30408`, Ganon's Power) and the Master Sword (`30200`) | NES: the Magical Key opens every lock in the last dungeons, and the Silver Arrow that finishes Ganon is in his own dungeon's cellar. |

Each guardian's chest holds its dungeon's piece and nothing else (Ganon's
the Master Sword too: `CHEST_PRIZES`). Until 2026-10-25 every tool lay in the
chest of the dungeon before the guardian that asks for it, with the bow moved
to Level 5 and the Recorder to Level 6, and six of the cellars above held
coins; the cellars and the goriyas' rooms hold them now (`MAJOR_ITEMS` and
`DIRECT_DUNGEON_ITEMS` in the manifest builder, `TOOL_SOURCES` in the area
generator). The guardian gates still ask for the same tool each did.

**The overworld must not ask for a tool before its dungeon gives it.**
Until 2026-10-04 Levels 1 and 2 stood behind raft crossings (`H5`-`I5`,
`M4`-`M5`) and the raft is Level 3's treasure, and Level 4's island behind a
stepladder crossing (`F3`-`F4`), which is Level 4's own -- so nobody without
a traded raft could start the chain. Those three are open now (stepping
stones, a ferry, a plank bridge), and `tests/test_hyrule_oracle.py` routes
from the entry to every dungeon carrying only what the dungeons before it
give. `tests/test_hyrule_walkthrough.py` plays the whole chain live as a
mortal: every walk, entrance, chest and returning light, the owl and the
Recorder.

**Nothing in Hyrule is aggressive** (owner, 2026-10-04). `calm_mobiles()` in
the generator takes `ACT_AGGRESSIVE` off every mobile record, kept or
generated; enemies fight back when attacked. A shutter still waits for its
room's enemies to die: `hyrule_room_has_guardian()` asks whether a Hyrule
enemy (not a bystander, not a pet) is in the room, no longer the flag.

**Enemies are on par with the world at their level.** `HIT_POINT_CURVE` and
`DAMAGE_CURVE` are the median hit points and damage a round of the world's
spawned mobiles; damage is divided by the attacks a kind makes a round (fast
races hit twice), and `BAND_HP_CALIBRATION` / `BAND_DAMAGE_CALIBRATION`
correct each band's mix of kinds so its enemies average 1.00 of the world
at the band's middle level. The overworld is graded along the routes: every
screen a player walks to reach dungeon N, carrying only what earlier dungeons
give, is graded for dungeon N's band, and every other screen takes the grade
of the nearest graded one (the start stays at 1). Re-grade with the same
rule if the overworld changes; the manifest builder cannot be rerun.

**A dungeon is on the Mudlet map once its map is found** (owner,
2026-10-04). `scripts/build_mudlet_package.py` leaves the nine dungeons' vnum
ranges off the starter map; the overworld stays. Getting a dungeon's map,
reading it, or walking into its dungeon with it in hand (once a session)
sends the floor plan as `Hyrule.MapRoom` GMCP messages, one per room -- a
whole dungeon does not fit `MAX_TELNET_SUBNEG` -- and `Hyrule.MapDone`
(`hyrule_send_map` in `src/hyrule.c`). The package places each room at its
plan position in a map area of its own, `Hyrule: Level N (<title>)`
(`hyrule_map_area_name`, `hyrule_map_place`: column x, row -y, z 0, cellars
at z -1; until 2026-11-12 the dungeons sat in the overworld's area on
z-level `-10 * level`) and links the exits at the end. Rooms walked without the map are still mapped as visited.

**Bombs where the walls want them.** A Hyrule enemy killed in or next to a
room with a bomb wall leaves a bomb one time in four
(`HYRULE_BOMB_DROP_CHANCE` in `src/hyrule.c`), up to the bag's capacity.

**The owl.** Leaving a dungeon you have won by its returning light, an owl
lands and says where the next dungeon is and what opens it
(`hyrule_owl_after_portal` in `src/hyrule.c`, called from `do_enter`). Its
directions are the generated routes; change the overworld and re-walk them.

**The Oracle knows the zone.** `webadmin/hyrule_oracle.py` gives her a guide
to how Hyrule plays here, the asker's progress (the game sends their room,
the dungeon they are on and the Hyrule items they carry with every
question), and walking routes from where they stand, with each seal's act
spelled out. Keep its `DUNGEONS` and `GUIDE` in step with this page.

**A chest is never relocked under somebody standing at it.** The reset that
refills a Hyrule chest skips one with a player in its room: a reset landing
between UNLOCK and OPEN locked it in their face.

After Ganon, `COMBINE TRIFORCE` joins the nine pieces into The Triforce
(see below). The Triforce counts as every piece, so its
holder can walk back into any dungeon.

The Magical Rod (Level 6) and the Magic Book (Level 8) stay in their cellars
as loot the chain does not need; the cellars whose treasure moved to a chest
hold gold coins instead.

**Nothing in the chain can be lost for good.** A guardian repops at every
area reset, ready to hand its key again at its next death, and its chest
relocks and refills at the same reset,
players or no players (`reset_area` makes an exception for Hyrule's chests,
since Hyrule is a single area and would otherwise refill nothing while anyone
was in it). So a character who dies, junks or sells a piece or a treasure
redoes the previous dungeon and has it again. Every treasure room also holds
its dungeon's way home -- the returning light, or Zelda's portal -- so being
locked in behind a door is not possible either.

The guardian's door is exit type 2 (pickproof) with a `D` reset of state 3,
magical like the golden door: its key opens it, and no pick, doorbash or random
trap gets round it. Small-key doors are type 2 with state 2. Neither may be
type 5, which `load_resets` resets as a trapped door; until 2026-10 every keyed
door in Hyrule was one.

**Pieces, keys and progression tools are NODROP** (owner, 2026-11-10:
nothing required for progression may be traded). A piece is the proof of
having done a dungeon; a key is the proof of having beaten its guardian;
and the tools -- the boomerangs, raft, stepladder, bow, recorder, red
candle, Magical Key and Silver Arrow -- are what the gates ask for. None
can be given, dropped, put in a container, sold or looted from somebody
else's corpse, or one character could carry another through. A tool lying
in Hyrule gives each player who picks it up a copy of their own, so a whole
party equips without waiting on a reset. Bombs, the shop's candle and small
keys can still be traded. Hyrule's small keys are kept through a quit; a
dungeon's own small keys crumble when you leave that dungeon, the shops' keys
do not, and a guardian's key lasts until its holder takes the chest's prize
(see the runtime rules under "Puzzle Commands" below).

**Entry levels.** There is no minimum level at any door. The gates already
make the order strict, and each dungeon's band is a warning in its own
right: its guardian is sized for a lone median character at the top of the
band (the last two for groups; see "Guardian Fights").
A floor (say, the band's bottom less two) would stop a level 10 trailing a
level 50 friend into Death Mountain for the experience, but it would also
stop a lower member of a group that has earned every piece together. It is
easy to add to `hyrule_progress_gate`; it is the owner's call.

### Item Levels

Every item a player can get sits at or below the band of the place it is first
found, and its stats are rescaled to that level (`ITEM_LEVELS`,
`gear_item_levels()` and `relevel_catalog_items()` in the generator):

- Each dungeon's map-room chest (`GEAR_STAGES`) holds gear spread across the
  levels its band adds, so with the Heart Guards every level from 1 to 59 has
  sourced gear and nothing sourced is above 59. Armour follows the catalog's own
  curve (an armour point per four levels); chest weapons average about 0.7 of
  their level.
- Each boss's Heart Guard is at the top of its dungeon's band (Ganon's crown at
  59).
- Caves, cellars, and quest items take the band of the screen or dungeon they
  open from: the Wooden Sword is level 1 (2d4), the small boomerang 4, the
  short bow 6, the White Sword 10 (wanted at five hearts, two guardians or
  two take-any caves in; it was 30 until 2026-10-26, unwieldable when
  earned), the Magical Boomerang 12, the raft 16, the stepladder 22, the
  Power Bracelet and Recorder 30, the Magical Rod 38, the Red
  Candle 42, the Magic Book and Magical Key 48, and each Triforce shard the
  bottom of its dungeon's band.
- A shop item takes the lowest band it is sold in.
- The Master Sword is level 58 and lies in Ganon's great chest, inside Death
  Mountain's band. It used to lie in the B6 graveyard, a band 6 screen, as the
  one item above its band; the grave is still there and holds nothing now.
- Each guardian's key and chest are at the bottom of its dungeon's band, and
  each tool sits at or below the band it is found in (the bow, level 6, in
  Level 1's cellar; the Recorder, level 30, in Level 5's).
- The Silver Arrow stays at level 54 (`HYRULE_SILVER_ARROW_LEVEL`), inside
  Death Mountain's band; the relics stay at 54-58, and the Red Ring of Hyrule
  (58) lies in Death Mountain's Red Ring Cellar.

`tests/test_hyrule_progression.py` walks every room, mobile, and container
source and fails on an item above its source's band, and on any sourced weapon
that matches its band's boss weapon.

### Hyrule's Bystanders

Everyone in Hyrule who is not an enemy is a person of their own: 78 records
from the `npcs` table of `data/hyrule_mob_prose.json`, vnums `30346-30423`
(`HYRULE_NPC_FIRST`-`LAST` in `src/merc.h` reserve `30346-30449`), plus Zelda
at `30338`. Seventeen dungeon old men, four cave old men, four take-any old
men, four hint-givers, fourteen moblins, twelve merchants, seven potion
sellers, nine door-repair men, five gamblers and two fountain fairies. The
old catalog records they replaced -- one old man (`30228`) for every old man's
room, one fairy (`30216`) for both fountains, one keeper per shop kind
(`30339-30345`) -- are retired. They are level 50-70 and fight nobody:
`is_hyrule_bystander()` in `src/fight.c` covers the whole range, so they are
safe from attacks and spells alike and cannot be farmed for experience.

### Enemies

Each NES enemy kind (`ENEMY_TYPES` in the generator) is generated once per
band it appears in, at vnum `31000 + code * 10 + (band - 1)`. A dungeon room
uses its dungeon's band; an overworld screen uses the band its own level falls
in. Within a band a kind's level is set by its rank -- keese and gels at the
bottom, darknuts, lynels, and lanmolas at the top -- and its hit points and
damage by its kind against an ordinary mobile of that level elsewhere in the
world (`HIT_POINT_CURVE`, `DAMAGE_CURVE`, read off the other area files). All
generated enemies are sentinel: an NES enemy holds its screen. None is
aggressive (`calm_mobiles()`, owner 2026-10-04).

**The bands were checked by play** (2026-10-04). The playtest warrior (see
"Guardian Fights") at the top of each band fought every enemy kind in its
dungeon and six spawned world mobiles of the band's levels -- the third and
two-thirds marks by damage at its bottom, middle and top level
(`tools/hyrule_playtest/world_controls.json`) -- **each fight in a fresh
server**. That last part matters: in one long run, a death skews every
fight after it, and the first pass read band 9's keese as a killer when
alone it cost five percent of the warrior's health. Run one fight per
server, as `PLAYTEST_ONLY=<vnum>` or `PLAYTEST_CONTROL=<vnum>` with the
`enemies` argument. Wins out of fights that finished:

| Band | Hyrule | World | Result |
| --- | --- | --- | --- |
| 6 (33-40) | 5 of 7 | 5 of 5 | hit points 1.1 -> 0.95 |
| 7 (40-46) | 6 of 10 | 1 of 6 | hit points 0.74 -> 0.85 |
| 8 (46-52) | 2 of 6 | 2 of 6 | unchanged |
| 9 (53-59) | 3 of 11 | 1 of 5 | unchanged |

The wizzrobes were the one kind that won every time, at band 6 and band 9
alike: `spec_cast_mage` casts acid blast up there on top of their blows.
They are glass cannons now, as on the NES -- melee 0.8 and 0.9 of an
ordinary mobile's, hit points 0.65 and 0.6 -- and after the change the
warrior won three of four at band 6 and one of four at band 9, the
world's own rate at that level. Bands 1 to 5 were already on par in the
earlier pass. From about level 40 the
world itself is more than a median warrior wins alone; Hyrule matches it,
it does not soften it.

The code is the offset of the single catalog record the kind used to be
(`30215` -> 15 for the like like), and `hyrule_enemy_kind()` in `src/fight.c`
maps any band back to it. That is how the like like's shield-eating, the
bubble's disarm, and the wallmaster's drag back to the entrance work at every
band. Change a code and you change which effect a kind has.

### Population

The manifest records the NES cast, and some NES rooms are crowded: eight
keese, six like likes, a wall of wizzrobes. A dungeon room keeps every kind it
had but fewer of each -- one for up to three, two for four to six, three for
seven or more, and one of each blade trap, patra, dodongo, or digdogger -- and
no more than three in all unless it has more than three kinds. Death Mountain
went from 254 dungeon spawns to 114, and all nine dungeons from 559 to 308.
The overworld already asked for at most two of anything and is unchanged.

### Bosses And Their Weapons

Bosses keep their catalog records and achievements; their stat lines are
generated (`BOSS_STATS`), and each has an NES attack (`BOSS_VOLLEYS`, see
Guardian Fights below). Each carries its Heart Guard and a weapon
(`BOSS_WEAPONS`) through `G` resets; its dungeon's key is no reset of its
own but a copy handed at its death to every player the kill credits
(`hyrule_guardian_slain`, see "Keys, Prizes And Tools" in `AGENTS.md`).

| Level | Boss | Boss level | Hit points | Weapon | Weapon level | Avg + damroll | Best existing |
| --- | --- | ---: | ---: | --- | ---: | ---: | --- |
| 1 | Aquamentus | 10 | 180 | Aquamentus horn-spear 3d6, +2 hit +1 dam | 8 | 11.5 | 10.0, the large mace |
| 2 | Dodongo | 16 | 290 | Dodongo tail-club 4d8, +2/+2 | 14 | 20.0 | 17.0, an icy dagger |
| 3 | Manhandla | 23 | 620 | Manhandla bloom-whip 6d9, +2/+2 | 20 | 32.0 | 28.0, a barbed whip |
| 4 | Gleeok | 30 | 1,880 | Gleeok twin-fang glaive 7d8, +3/+2 | 27 | 33.5 | 28.0, a barbed whip |
| 5 | Digdogger | 36 | 2,000 | Digdogger urchin flail 7d9, +3/+2 | 33 | 37.0 | 32.0, Hyrule's White Sword (level 30) |
| 6 | Gohma | 43 | 2,200 | Gohma eye-lance 7d10, +3/+1 | 40 | 39.5 | 33.5, a two-handed sword |
| 7 | ancient Aquamentus | 49 | 2,450 | Demon's dragonbone sword 9d9, +4/+4 | 46 | 49.0 | 42.0, A Glaive-Guisarme |
| 8 | ashen Gleeok | 55 | 9,200 | Lion's four-crowned axe 10d9, +9/+6 | 52 | 56.0 | 49.0, a flaming Light Saber |
| 9 | Ganon | 64 | 15,000 (67,500 until 2026-11-24, 12,000 until 11-25) | Trident of Ganon 11d10, +9/+3 | 59 | 63.5 | 54.0, the Power of the world |

"Best existing" is the best weapon a character of that level could otherwise
carry: every mobile-carried weapon in the world at or below the weapon's level,
scored as `value[1] * (value[2] + 1) / 2` plus damroll with the dashboard
parser, and Hyrule's own re-levelled weapons where they beat it. Each
boss weapon sits 10-20% above that mark, and the test holds it there.

### Boss Drop Tables

**Since 2026-10-04 every guardian drops a piece for every armour slot** but
the neck (its Heart Guard's) and, for Ganon, the head (his crown's): the five
below plus `BOSS_EXTRA_DROPS`, six more each (five for Ganon) in a second
block at `30700` (`BOSS_EXTRA_DROP_FIRST`, seven vnums a guardian), and three
pieces fall each kill. Every piece also carries mana (`BOSS_DROP_MANA` for the
first five), sized so that it is the best in its slot for a caster as well as
a fighter, and `tests/test_hyrule_boss_drops.py` measures both against the
whole world. The extra pieces were sized by a solver against the Gear Finder
at the top of each band: hitroll and damroll at about a twelfth of the level,
hit points to reach roughly 8% over the best warrior piece (never past the
test's ceiling), then mana to 6% over the best mage piece. When the Gear
Finder's caster weights were corrected (2026-12-02, `wiki/gear-guide.md`:
mana counts more, hp, hitroll and damroll less), sixteen pieces fell behind or
tied the best mage piece of their slot and took more mana, back to about 6%
over it (2 to 27 points; the generator's baselines now name the mage piece as
well). Mana weighs nothing for a warrior, so the warrior measure did not move.
A copy already in a player's hands gets the new figure too: worn gear's
applies are read from the prototype (`equip_char`), not saved with the
object. The weapons gained
hitroll (Levels 1, 2, 5, 6 and 9 lost to carrier-levelled weapons the
Gear Finder ranks) and mana (`BOSS_WEAPON_MANA`); the Heart Guards, armour
alone until then, gained `HEART_GUARD_APPLIES`.

Besides its key, Heart Container, weapon and Heart Guard, every guardian has
five armour pieces (`BOSS_DROPS` in the generator, vnums `30650-30694`), and
two of them, chosen at random, fell in its corpse each kill
(`hyrule_boss_drops()` in `src/hyrule.c`, called from `make_corpse`). Each is at
the top of its band (Ganon's at 58) and was sized against the best piece any
other source gives a warrior of that level in that slot, by the Gear Finder's
own scoring (`gear_item_score` in `webadmin/server.py`);
`tests/test_hyrule_boss_drops.py` measures the world again and keeps every piece
above that mark and within a quarter of it.

| Guardian | Piece | Slot | Armour | Applies | Score | Best elsewhere |
| --- | --- | --- | ---: | --- | ---: | --- |
| Aquamentus (8) | coat of Aquamentus scale | body | 4 | +1/+1, +13 hp | 22.6 | 21.0 a Rebel jumpsuit |
| | horn-crested helm | head | 2 | -2 save, +19 hp | 8.6 | 7.6 the propeller hat |
| | dragonclaw gloves | hands | 2 | +1/+1, +1 str, +14 hp | 15.3 | 14.0 swordsman's gloves |
| | Eagle-feather cloak | about | 2 | +2/+2, +1 dex | 21.0 | 19.5 a commoner's piwafwi |
| | green scale buckler | shield | 2 | -2 save, +36 hp | 10.0 | 9.0 an arsenal buckler |
| Dodongo (14) | Dodongo-hide jerkin | body | 7 | +1/+1, +22 hp | 33.4 | 31.25 a Standard military battle armor |
| | pebbled-hide leggings | legs | 4 | +1/+1, +4 hp | 16.8 | 15.5 Roman-style leggings |
| | Dodongo stompers | feet | 3 | +2/+2, +2 dex, +28 hp | 26.6 | 24.75 snakeskin boots |
| | crescent-buckled belt | waist | 3 | +2/+2, +12 hp | 21.4 | 19.75 a quick sheathe |
| | smoke-grey moonstone ring | finger | 3 | +1/+1, -2 save, +6 hp | 13.0 | 11.75 a dwarven golden ring |
| Manhandla (20) | thornvine greaves | legs | 6 | +2/+2, +23 hp | 32.6 | 30.5 blackened steel greaves |
| | mantle of Manhandla's petals | about | 6 | +1/+1, +3 dex, +25 hp | 28.0 | 26.0 the cloak of the psionic |
| | four-bloom gauntlets | hands | 5 | +2/+2, +2 str, +3 hp | 26.6 | 24.75 the Titanic Horns of Capricon |
| | Manji-cross bracer | wrist | 5 | +1/+1, +3 dex, +14 hp | 18.8 | 17.25 bracers of defence |
| | flower-crowned helm | head | 6 | +1/+1, -4 save, +8 hp | 23.2 | 21.5 a Roman combat helmet |
| Gleeok (27) | twin-dragon hauberk | body | 13 | +1/+1, +10 hp | 49.0 | 46.0 a bearskin coat |
| | coiled-snake shield | shield | 9 | +2/+2, -5 save, +15 hp | 30.0 | 27.95 a small round shield |
| | fang vambraces | arms | 6 | +2/+2, +1 str | 24.5 | 21.25 platinum arm bands |
| | twin-horned helm | head | 9 | +1/+1, -5 save, +7 hp | 29.4 | 27.5 a great war helmet |
| | serpent-scale greaves | legs | 9 | +2/+2, +30 hp | 40.0 | 37.5 etched steel leggings |
| Digdogger (33) | coat of urchin-spine mail | body | 16 | +2/+2, +33 hp | 70.6 | 66.65 Black velvet robes |
| | spined gauntlets | hands | 8 | +2/+2, +3 str | 31.5 | 28.75 obsidian gauntlets |
| | lizard-hide armguards | arms | 8 | +2/+2, +3 str | 31.5 | 29.25 black steel vambraces |
| | sand-lizard boots | feet | 8 | +2/+2, +4 dex, +18 hp | 31.6 | 29.5 Lamorak's spurs |
| | frilled lizard cloak | about | 11 | +1/+1, +1 dex | 31.0 | 28.5 an armored shirt of chainmail |
| Gohma (40) | bracer set with an amber eye | wrist | 10 | +3/+3, +3 dex | 37.0 | 34.55 a white bracer |
| | Gohma's carapace shield | shield | 13 | +3/+3, -2 save | 37.8 | 35.25 a dented tower shield |
| | dragon-crested helm | head | 13 | +1/+1, -2 save | 34.8 | 32.5 a wolf helm |
| | unblinking eye ring | finger | 10 | +2/+2, -5 save | 28.0 | 25.95 a sapphire ring |
| | pincer-toed boots | feet | 10 | +3/+3, +2 dex | 36.0 | 33.25 mithril boots |
| ancient Aquamentus (46) | demon-scale plate | body | 23 | +7/+7, +21 hp | 129.2 | 122.5 Knights of the Silver Hand Full Plate |
| | chipped-horn crown | head | 15 | +2/+2, -8 save | 49.2 | 46.0 an ancient Ranger Lord's Stetson |
| | demonclaw gauntlets | hands | 11 | +4/+4, +2 str | 48.0 | 44.5 Gauntlets of Bravery |
| | ancient-scale greaves | legs | 15 | +1/+1, +10 hp | 40.0 | 37.5 etched steel leggings |
| | demon-wing cloak | about | 15 | +4 dex | 34.0 | 31.5 an oiled cloak |
| ashen Gleeok (52) | ashen dragon plate | body | 26 | +9/+9, +4 hp | 150.8 | 143.0 Divine Breast Plate |
| | four-crowned lion shield | shield | 17 | +4/+4, -10 save, +15 hp | 56.0 | 52.85 a Ceresian kite |
| | lion-head girdle | waist | 13 | +4/+4, +34 hp | 51.8 | 48.75 a rib bone belt |
| | ash-grey dragon bracer | wrist | 13 | +5/+5, +2 dex | 55.0 | 51.0 an elven bracelet |
| | ember armguards | arms | 13 | +2/+2, +1 str | 31.5 | 29.25 black steel vambraces |
| Ganon (58) | Ganon's black gauntlets | hands | 14 | +4/+4, +3 str | 53.5 | 49.75 battle gloves |
| | boar-hide greaves | legs | 19 | +1/+1, +7 hp | 47.4 | 44.5 some corduroys |
| | Ganon's arm plates | arms | 14 | +5/+5, +1 str | 56.5 | 52.5 titanic arm plates |
| | the girdle of Power | waist | 14 | +5/+5, +17 hp | 57.4 | 54.0 a combat belt |
| | trident-chased bracer | wrist | 14 | +5/+5, +1 dex | 55.0 | 51.0 an elven bracelet |

"+1/+1" is hitroll and damroll. The score is the Gear Finder's warrior score;
"best elsewhere" is the top of the Finder's list for that slot at the piece's
level, the drop itself excluded since a make_corpse drop has no reset source
the Finder can see. For the same reason the area health check counts the 45
pieces under `object-has-no-source`, as it does the enemy-drop potions.

The first eight bosses also drop a Heart Container, as in the NES: a hold-slot
crystal at the top of the band giving twice that level in hit points, and from
the Lizard (Level 5) on a point of constitution. Ganon leaves none. Boss text
-- room line and description -- comes from `data/hyrule_mob_prose.json`, and
Level 1's guardian is plain "Aquamentus" now, the one-horned NES dragon rather
than the catalog's "Three-headed Aquamentus".

### The Master Sword

The Master Sword (`30200`, level 58) lies in Ganon's great chest in Zelda's
chamber, beside the ninth Triforce piece; the Golden Key Ganon drops opens both
the chamber and the chest. It is the best weapon a mortal can get
anywhere in the game, measured the boss-weapon way against every weapon at or
below level 59 that a mortal can get -- from a mobile, a room, a container, a
shop, or a quest reward:

| Weapon | Level | Dice | Hit/Dam | Score |
| --- | ---: | --- | --- | ---: |
| The Master Sword (now) | 58 | 13d9 | +5/+5 | 70.0 |
| Trident of Ganon | 59 | 11d10 | +9/+3 | 63.5 |
| The Master Sword (before) | 58 | 13d8 | +3/+4 | 62.5 |
| Lion's four-crowned axe | 52 | 10d9 | +9/+6 | 56.0 |
| The Power of the world (crypt.are), best outside Hyrule | 54 | 8d10 | +9/+10 | 54.0 |

Its weapon flags are sharp and vorpal (it was flaming and sharp; Ganon resists
magic, and a flaming blade's fire is magic to him). Its unique gift is haste
while wielded: an `F` record on the object, `A 0 0 V`. `load_objects` reads
ROM 2.4's `F` records now (`F` then `A <location> <modifier> <bits>`); only
`A`, the affected_by word, is understood. `equip_char` sets the bit and
`unequip_char` lifts it and then puts back whatever a spell, the race or other
worn gear still grants, so a hasted character who takes the sword off stays
hasted. Slow and dispel magic ask `equipment_grants_affect()` before stripping
haste or sanctuary by hand, so worn powers last exactly as long as they are
worn. IDENTIFY lists them as "Grants haste while worn."

### Ganon's Fight

Ganon is a fight for three or four of the best (owner, 2026-11-18: "tweak
ganon to die to a team of ~3-4 of the highest geared mortals"). Copies of
the four best-geared mortals' own characters -- their gear, skills and
stats, with no staff trust -- were played against him in throwaway worlds
with Hermie's buffs (see "The Best Mortals Against Ganon" below): a party
of three or four should win, a pair should not, and one may try but should
expect to die. Before that (2026-11-13, owner) he was sized for three
median level 59s without Hermie, and before that for three median players
with her. The numbers:

- **Level 64, 15,000 hit points (67,500 until 2026-11-24, 12,000 until 11-25), armour -40 (-400 in game), average blow 100,
  sanctuary and haste as before; no longer hidden.** The catalog's hide
  (`Q`) is taken off (`GUARDIAN_AFFECTS_REMOVED`): only detect hidden saw
  past it, which Hermie's detects gave everybody, so without her a group of
  fighters could not even attack him. Level 64 parries and dodges a
  level 59 35% of the time each (`min(30, level) + level - 59`), so about four
  in ten blows land. The armour shaves about 80 off each ordinary blow, the
  Silver Arrow's among them since 2026-11-24.
- **`spec_ganon` (`src/special.c`) replaces the necromancer's spell list.**
  Every mobile pulse (four seconds) he blinks to another spot in the dark and
  throws four fireballs of 200-245 (250-305 from 2026-11-18, 130-170 from 2026-11-13, 290-385
  before), each at a random player in the fight: anyone fighting him or
  grouped with someone who is, **whether or not he can see them** -- blind,
  in the dark or facing an invisible fighter, he throws all the same (until
  2026-11-18 sight decided it, and a kick of dirt silenced him). Only staff
  wizinvis above his level are passed over. A fireball is a spell
  blow, so parry, dodge and shield block do nothing; sanctuary halves it, the
  Red Ring takes a fifth, the Blue Ring a further tenth, and the Mirror
  Shield three twentieths. His melee is
  ordinary, and a hero with every defence learned turns most of it aside --
  the fireballs are the fight.
- **Left alone, he heals** -- and since 2026-11-03 so do the guardians of
  Levels 7 and 8. Out of a fight he recovers a tenth of his health
  every pulse, as the NES Ganon is whole again when you come back, so
  wounds cannot be banked by running out to rest. A collapsed
  Ganon (one hit point, `HYRULE_GANON_STUNNED` in his `hyrule_state`; it was
  `AFF2_NO_RECOVER` until 2026-11-10, which NERVE DAMAGE and NIGHTMARE also
  lay) does not heal: the finishing shot still waits. Nor does one knocked
  down mid-fight (2026-11-24): only a Ganon with nobody fighting him heals.

**The Silver Arrow only finishes him** (owner, 2026-11-24). Until then
each landed Silver Arrow blow took a thirty-fifth of his health (a tenth
until 2026-11-18, when one hasted thief landing several a round ended him in
three rounds), so thirty-five of them fixed the length of the fight. Now it
strikes during the fight as the weapon it is -- 4d14 with the wielder's
damroll, with full mastery so it lands -- and his hit points are worn down
by everybody's blows alike. Its one power is the end: SHOOT GANON at the
collapsed Ganon, which always kills.

**Measured, 2026-11-24** (owner: "lower ganon's hp so 3-4 players can
still beat him", then "maybe ganon shouldn't hit as hard?"). The first
step, 22,500 hit points, was an estimate; then it was played with
`tools/hyrule_playtest/ganon_group.py`: synthetic human warriors of level
59 in the gear `gear_plan.py` picks for dungeon 9 (median world gear plus
Hyrule's), skills at 75%, 1,642 hit points, the leader with the Silver
Arrow. The tool now records Ganon's lowest health in a lost fight -- read
after it, he had already healed a tenth a pulse, and lost fights read
98-100% that had taken a fifth off.

| Hit points, fireballs, armour | Basis | Two | Three | Four |
| --- | --- | --- | --- | --- |
| 22,500, 250-305, -40 | unbuffed | lost 3 of 3 (15-17 s) | lost 4 of 4 (22-27 s; Ganon 96-98%) | lost 2 of 2 (29 s; 93%) |
| 22,500, 250-305, -40 | Hermie | -- | lost 2 of 2 (65 s; 69-71%) | lost 2 of 2 (94 s; 51-52%) |
| 9,000-12,000, 130-200, 0 or -20 | unbuffed | -- | lost all six (34-46 s; 82-89%) | -- |
| **12,000, 200-245, -40** | **Hermie** | **lost 2 of 2 (76-90 s; 44-51%)** | **won 1 of 2 (lost at 8%), 116-123 s** | **won 2 of 2, all four standing, 96-113 s** |

Each row gives the settings that trial used, on 2026-11-24, before the
per-player round share and the 15,000 hit points of 2026-11-25 below.

**No one fighter overwhelms him, and he has a quarter more health** (owner,
2026-11-24: "Misery is really destroying ganon now ... we need to
strengthen ganon"; 2026-11-25: "increase Ganon to about twice his hp or
time to kill", then "maybe 25%"). The table above is median warriors, who take about a
hundred off him a round each; one of the best-geared mortals takes several
times that and finished him alone. So he has **15,000 hit points**, and in
each round of combat (`violence_update`) one player, their pets and
servants counted with them, takes at most a fiftieth of his maximum (300,
never under 100) -- `ganon_round_share` in `src/fight.c`, keyed by player
serial; the rest of that round's blows land on nothing, with no message
(owner, 2026-11-25: no line about it in the fight). By the arithmetic, four of the best need
at least about forty seconds, a pair a minute and a half of fire, and one
alone over two and a half minutes of every fireball. Median groups are
under the share but now face a quarter more health than the table
measured, so a median trio will lose somewhat more often; not played again.
The Silver Arrow's finishing SHOOT is never held back, and CONSIDER caps
each player's side at the same share (`hyrule_ganon_round_cap`).

So from 2026-11-24 he had **12,000 hit points with four fireballs of
200-245** (about 122 through sanctuary), and since 2026-11-25 **15,000**
with the same fireballs. Unbuffed median players hardly hurt him at any setting
tried -- three did 30-40 a second between them and lasted under fifty
seconds even with his fire at 130-170 and his armour at 0 -- so the
basis is the one his 2026-11-18 tuning had: strong players, buffed. Better
geared players than these median warriors will find him easier; the
2026-11-18 table below was measured with the arrow's old share.

**CONFUSE does not work on any of Hyrule's guardians** (2026-11-18): it
stunned one for game hours, in which it threw nothing and barely fought
back, so one cast made Ganon a free kill. It is refused before the mana is
spent ("too vast to cloud").

The fireballs were first sized against a hero of 4,000 hit points, then cut
to 1,400-1,900 by the simulation below -- and nobody met them, because until
October 2026 Ganon's hit points overflowed a 16-bit field and he fell to the
first punch. Once he could fight, the owner, at level 70 with sanctuary, was
shown UNSPEAKABLE on every blow: one pulse through sanctuary (1,400-1,900
halved, twice) was more than the 1,640 hit points a typical level 59 holds,
and his 350-point blow added more. That simulation's win table no longer
describes him and has been taken out.

He was then retuned by hand, to two fireballs of 300-420 and a 200-point
blow (about 550 every four seconds to a soloist with sanctuary), which read
ERADICATE and ANNIHILATE rather than UNSPEAKABLE. On 2026-10-28 group
playtests set the numbers above. Every fireball still stays at or under 175
through sanctuary, so none reads UNSPEAKABLE: the fight got harder by more
fireballs and more hit points, not bigger ones.

Until 2026-11-24 a group wanted two Silver Arrows, since the arrow's share
of his health set the fight's length; the arrow now takes no share, so one
for the finishing SHOOT is enough, and a second only guards against a
DISARM. Both cellars refill at each reset.

Death Mountain requires all eight Triforce shards before its bombed entrance
can be used. Ganon's death hands each player it credits Golden Key `30243`,
Death Mountain's guardian key;
it opens Zelda's room and Ganon's great chest in it (`30648`), which holds the
final Triforce piece `30408` and the Master Sword. The room's portal `30217`
leads home.

### Guardian Fights

**The guardians are sized for players without Hermie** (owner, 2026-11-13:
tuned for players without Hermie's buffs). Hermie stands in the square only
after a restart that put players off, so players meet the guardians
unbuffed. A median player at the top of the band, unbuffed, wins about two
fights in three against the guardians of Levels 1-7; the ashen Gleeok is a
fight for two such players. Ganon was a fight for three such players until
2026-11-18; since then he is sized for three or four strong players buffed
by Hermie (see "Ganon's Fight").

Until then every guardian was sized for players buffed by Hermie --
EMPOWER, TITANIC (five or six times every pool), the defence and combat
groups: a median player lost alone and won two in three buffed. Unbuffed
they died in seconds having barely scratched it. On 2026-11-12 a level 40
died to Digdogger in about eight seconds, and the playtest below, unbuffed,
lost every first-seven fight in 6 to 23 seconds, the guardian left with
85-100% of its health.

The sizes were found by playing the fights, not only by simulating them. A
human warrior at the top of each band, with the skills at 75%, the hit points
of a typical player of that level, and average gear -- the Gear Finder's
median piece for each slot, or the Hyrule gear they would hold by then where
that is better (earlier guardians' weapons, Heart Guards, three random drops
each, and the map-room chests) -- fought each guardian in the live game,
unbuffed, autoattacking, with exactly one guardian in the room, the weapon
picked back up after a disarm, the Recorder played at Digdogger and a light
held in the last two chambers, as a player would. The saved player files
confirm that warrior is the median player: by level, its hitroll is the
files' median, its damroll a little under and its hit points a little over.
It uses no skills (kick, bash) and no potions, so a real player of the band
has a little more than it.

`tools/hyrule_playtest/playtest.py <dungeon> <gear_plan.json> <out.json>
guardians` plays the fights (`PLAYTEST_TRIES`, default 3; `PLAYTEST_HERMIE=1`
adds two buffed tries, the old basis); `PLAYTEST_RATES=<seconds>` first
plays one fight the player cannot lose and reads both sides' damage a
second, with what CONSIDER predicted beside it. A lost fight records the
guardian's health left. `ganon_group.py` plays a group, unbuffed unless
`PLAYTEST_HERMIE=1`; its leader fights Ganon with the Silver Arrow wielded
from the first blow (`GANON_ARROW=red` keeps his weapon until Ganon flashes
red, the tool's old way, which while the arrow took a share of his health
left the group wearing down all of it by hand).

Things the retune found and fixed on the way:

- **Digdogger could not be hurt after the first tune in its den.** The den
  holds a PLAY puzzle aimed at it (the resonant shell, object 30430), and
  PLAY RECORDER there took a third of its health without marking it
  shrunk, so every blow went on bouncing off. The puzzle now shrinks a
  digdogger exactly as the Recorder does (`hyrule_digdogger_shrink`;
  `tests/test_digdogger_recorder.py`).
- **Ganon was hidden** (the catalog's `Q`), which only detect hidden saw
  past: Hermie's detects gave it to everybody, and without her a group of
  fighters could not attack him. The hide is taken off.
- **Aquamentus had the catalog's sanctuary**, halving a level 8's blows:
  unbuffed, the first guardian took twenty minutes to wear down. It is
  taken off, as Gohma's was.
- **CONSIDER counted only melee** and told the level 40 Digdogger would need
  "about 12 rounds". It counts the guardian's own attack now (below).

Three things the old simulation got wrong, kept here so they are not
repeated:

- It scaled player damage by 2.5 to match the training yard's best runs.
  Median players hit about as hard as the unscaled model, so every guardian
  had been sized for players far above the median, and the first retune
  against Hermie's buffs came out several times too hard live.
- Manhandla's "tree" race is immune to bash, and Gohma was immune to slash
  twice over (her race and her own flags), so the tail-club Level 2 hands
  out did nothing to Manhandla at all. Manhandla is a plant and Gohma a
  "unique" now, with no weapon immunity (`GUARDIAN_RACE`,
  `GUARDIAN_IMMUNITIES_REMOVED`). Her arrow and Manhandla's fire weakness are
  their special rules, not immunity to what a player happens to carry.
- Gohma's catalog sanctuary made her impossible to wear down for a buffed
  solo player; it is stripped (`GUARDIAN_AFFECTS_REMOVED`). Only an arrow
  still finishes her, so the bow from Level 5 matters.

Each guardian has the attack the NES gave it, in `spec_hyrule_guardian`
(`src/special.c`): every four seconds a volley of spell blows at random
members of the fight that no parry stops. Manhandla spits from however many
of its four heads are left, Gleeok's heads fly loose below half its health,
and Digdogger splits in two below half, each half rolling for half. A patra,
Death Mountain's orbiting eye, lashes everyone fighting it each pulse
(`spec_hyrule_patra`).

CONSIDER counts the volley (owner, 2026-11-13): `gear_consider_fight` adds
`guardian_special_expected_per_round` (`src/special.c`) to the guardian's
melee -- the volley it would throw now (`hyrule_guardian_volley_now`, which
the special itself uses, or Ganon's fireballs), three quarters of a pulse's
a round (a round is three seconds, a pulse four), each blow through
`blow_landed_expected` and shared among the members of the fight, and says
"That counts its own attack too: about N a round of it lands on you." In
the playtests CONSIDER's rounds held to the fights: Gohma's 25 a round
predicted against 8.3 a second measured, Manhandla's 20.5 against 6.7.

Since 2026-11-13, unbuffed, from the playtests at these numbers (each try
a fresh guardian; "used" is the player's health spent in a win):

| Level | Guardian | Level | Hit points | Blow | Volley a pulse | Unbuffed, alone (live) | Fight |
| --- | --- | ---: | ---: | ---: | --- | --- | --- |
| 1 | Aquamentus | 10 | 180 | 9 | 3 fireballs 1-2 | won 5 of 6, 41-92% used | 75-115 s |
| 2 | Dodongo | 16 | 290 | 18 | a charge 10-14 | won 4 of 5, 51-87% used | 50-65 s |
| 3 | Manhandla | 23 | 620 | 22 | 4 heads 4-6 | won 4 of 6, 75-96% used; lost with 16 and 77 left | 70-100 s |
| 4 | Gleeok | 30 | 1,880 | 24 | 2 heads 5-8 | won 8 of 10, 62-100% used | 130-170 s |
| 5 | Digdogger | 36 | 2,000 (667 once the Recorder plays) | 29 | a roll 47-63, split two at half | won 5 of 6, 40-91% used | 35-65 s |
| 6 | Gohma | 43 | 2,200 | 34 | the eye 15-20 | won 3 of 6, 56-86% used; lost with 63-558 left | 90-120 s |
| 7 | ancient Aquamentus | 49 | 2,450 | 38 | 3 fireballs 8-12 | won 5 of 6, 62-82% used | 100-130 s |
| 8 | ashen Gleeok | 55 | 9,200 | 45 | 4 heads 12-18 | a pair won 3 of 4 (one left at 1-42); alone lost 2 of 2 | 150-185 s |
| 9 | Ganon | 64 | 67,500 in these trials (15,000 now) | 100 | 4 fireballs 130-170 in these trials (200-245 now) | with the Silver Arrow's old tenth a blow: a trio won 3 of 3 (one or two dead each time); a pair lost 2 of 2 | 20-40 s |

Across the first seven that is 34 wins in 45, a little over two in three;
single guardians sit between three in six and five in six, which six tries
cannot tell apart from two in three. Ganon's trio at four fireballs of
140-180 won one of two. Ganon's fight was short because the leader's
wielded Silver Arrow took a tenth of his health with each landed blow;
from 2026-11-18 it took a thirty-fifth, and since 2026-11-24 it takes no
share at all (see "Ganon's Fight").

Before 2026-11-13 (buffed basis):

| Level | Guardian | Hit points | Blow | Volley a pulse | Alone, unbuffed | Alone, buffed (live) |
| --- | --- | ---: | ---: | --- | --- | --- |
| 1 | Aquamentus | 1,590 | 19 | 3 fireballs 8-11 | lost in 20 s, the guardian at 1,585 | won 2 of 2, most of the health used |
| 2 | Dodongo | 3,300 | 59 | a charge 68-95 | lost in 10 s | won 2 of 2, ~80% used |
| 3 | Manhandla | 4,500 | 83 | 4 heads 26-35 | lost in 10 s | won 2 of 2, ~85% used |
| 4 | Gleeok | 6,000 | 75 | 2 heads 46-64 | lost in 18 s | won 2 of 2, 75-85% used |
| 5 | Digdogger | 7,500 | 195 | a roll 382-530 | lost in 6 s | won; a long fight |
| 6 | Gohma | 9,000 | 100 | the eye 119-168 | lost in 20 s | won 1 of 2, the win nearly spent |
| 7 | ancient Aquamentus | 9,500 | 116 | 3 fireballs 46-63 | lost in 23 s | won 2 of 2, one at 1% |
| 8 | ashen Gleeok | 35,000 | 212 | 4 heads 159-222 | lost | lost; a buffed pair lost, a trio won narrowly |
| 9 | Ganon | 67,500 | 350 | 4 fireballs 290-385 | lost | +50% on 2026-11-03; see "Half As Hard Again" |

#### The Last Two Guardians

The ashen Gleeok is a fight for two and Ganon for three (owner,
2026-10-28), by balance, not by rule: one may try, and should expect to
lose. Since 2026-11-13 (owner) the group is unbuffed, and the sizes are in
the table above: a pair of median level 52s beats the ashen Gleeok about
three times in four and one alone loses; a trio of level 59s beats Ganon
and a pair loses. What follows is how they were sized for buffed groups
before.

They were sized with `tools/hyrule_playtest/ganon_group.py`, which
plays any guardian against a group of the median warriors above, each
buffed by Hermie, grouped and attacking together (Ganon's leader carries
the Silver Arrow). First the point where the group just wins was found,
then 25% was added to hit points, blow and fire, because real players are
good and get good gear (owner).

| Guardian | Just won by | Played | Final, +25% |
| --- | --- | --- | --- |
| ashen Gleeok | a pair, at 28,000 hit points, blow 170, heads 127-178: won 2 of 2, each time one saved from death and the other left under 400 | a soloist lost in 93 s; at 18,000 a pair won with half its health left | 35,000, 212, 159-222: a pair lost, a trio won with 164 left on one |
| Ganon | a trio, at 36,000, blow 200, two fireballs 300-420: won with 242 left on one and two saved; a pair lost | three fireballs: a trio won, every save spent | 45,000, 250, three fireballs 250-350: a trio won with one dead and the others at 150 and 1; a four won |

#### Half As Hard Again

Ganon was made half as hard again on 2026-11-03 (owner), the way the first
quarter was added -- to hit points, blow and fire alike:

| | Before | Now |
| --- | --- | --- |
| Hit points | 45,000 | 67,500 |
| Fire a pulse | 3 fireballs 250-350, 900 on average | 4 fireballs 290-385, 1,350 on average |
| Average blow | 250 (5d39+150) | 350 (5d55+210) |

The blow stops at +40%: 375 would be 5d59+225, which can roll 520 --
UNSPEAKABLE through sanctuary. 5d55+210 tops out at 485 (242 through
sanctuary), and the biggest fireball at 192. The fire, which is the
fight, is the full half again, by adding a fireball as the owner's rule
asks. The Silver Arrow then took a tenth of his health a landed blow,
so ten of them ended it; the hit points weigh on everybody else's
blows.

Played with `tools/hyrule_playtest/ganon_group.py` (median level 59
warriors in the dungeon-9 gear plan, Hermie-buffed, the leader with the
Silver Arrow): a trio lost both tries, everyone dead in about four
minutes; a four lost both, in about five; a five won, four standing and
one at one hit point, each member's DIVINE PROTECTION spent. For median
players he is now a fight for five; the +25% above was added because real
players are better than the median, so a strong four may manage it.

The ashen Gleeok was meant for two and a soloist beat it on 2026-11-02
(Trentlin, level 53, buffed): out of a fight it did not heal, as Ganon
does, so three tries -- fleeing at 13% and 28% health, healing in town
and walking back -- wore its 35,000 hit points down, and the last try
needed only 9,615 of them. Since 2026-11-03 (owner) every guardian past
Level 6 heals as Ganon does, a tenth of its health every four seconds
once nobody is fighting it, so the ancient Aquamentus and the ashen
Gleeok are whole again before anyone is back from town. The guardians of
Levels 1-6 keep their wounds.

DIVINE PROTECTION, one of Hermie's buffs, spares each buffed player one
death at three quarters of their health, and the tool counts those saves.
Two things made earlier group results wrong, and are fixed in the tool:
it took any "is DEAD!!" for the guardian's, so a member's death ended the
fight and scored it a win (the old "a buffed pair beat Ganon" came from
that), and a second fight in one run is played in the relics the first
looted, so only a run's first fight measures anything. An instant kill
takes a tenth of the ashen Gleeok's health and a thirty-fifth of Ganon's
(`HYRULE_GANON_INSTANT_KILL_DIVISOR`, what one Silver Arrow blow took until
2026-11-24; `hyrule_defies_instant_death`),
so a lucky fatality cannot skip a fight sized for a group.

Hit points climb guardian by guardian to Ganon's, and no guardian's blow
reaches his; `tests/test_hyrule_progression.py` holds both. Four of the
breath weapons the catalog gave these monsters went long ago: dragon breath
hits for an eighth of the breather's own hit points. To retune, play the
fight: `tools/hyrule_playtest/gear_plan.py` builds the gear and
`tools/hyrule_playtest/playtest.py` plays a dungeon's fights in a throwaway
server. The simulation in this section's history is a guide, not the answer.

#### The Best Mortals Against Ganon

On 2026-11-18 (owner: "tweak ganon to die to a team of ~3-4 of the
highest geared mortals") the four best-geared mortals' own character files
-- Misery (thief), Alaric, Trentlin and Rockcrusher, as the state sync had
them -- were copied under synthetic names into throwaway worlds, without
their staff trust, creator flag or wizinvis, and played against a fresh
Ganon with Hermie's buffs (detects, EMPOWER, defence, combat, bless). The
thief opens with a backstab and fights with the Silver Arrow wielded,
using trip, dirt and confuse; the others fight with their own skills.
Nothing was written to `player/`.

On the numbers then (a tenth an arrow blow, fireballs 130-170) Misery won
alone in about half a minute: CONFUSE stunned Ganon for game hours, and a
hasted thief lands several arrow blows a round. Three things changed:
CONFUSE is refused by every guardian, a guardian throws at whoever fights
it whether or not it can see them, and the arrow's share and the fire were
tuned between two settings that missed:

| Arrow share, fireballs | Alone | Pair | Trio | Four |
| --- | --- | --- | --- | --- |
| a tenth, 130-170 | won | won | won | won |
| a fortieth, 280-340 | lost | -- | won 1 of 2 | won 1 of 2, three dead in the win |
| a thirtieth, 220-270 | lost (Ganon at 6%) | won 2 of 2, nobody dead | won 2 of 2 | won |
| **a thirty-fifth, 250-305** | **lost 2 of 2 (at 39% and 61%)** | **won 1 of 4 (lost at 26% and 15%; one stalled at 43%)** | **won 4 of 4, one or two dead, in 57-88 s** | **won 4 of 4, two or three dead each time, in 65-86 s** |

A pair of the very best can still sometimes win, at a cost; three or four
win most fights and lose members doing it; nobody wins alone. Ganon's
DISARM matters now that the fight is longer: the arrow-bearer must GET and
WIELD it again at once (and a second arrow in the group is worth more). The
script did not, at first: the four's first three fights won one, two ending
with the arrow on the floor, so the pair, trio and four rows above were
played again with it picked straight back up (the lone thief's two fights
were before that fix). Every
fireball stays at or under about 152 through sanctuary, so none reads
UNSPEAKABLE. The tool was a scratch script beside `ganon_group.py`; to
repeat it, plant a synced file as `plant()` there does for synthetic
fixtures and drop the `Tru`, `Trust`, `Creator`, `Invi` and `Inco` lines
and the wizinvis and holylight bits of `Act` -- a staff alt's wizinvis
made Ganon blind to him and spoiled the first runs.

### The Triforce

Nobody finds The Triforce (`30286`, level 58): it is made. It is named just
"The Triforce", capital T, wherever it is shown -- its short description,
COMBINE's messages, its achievement and HELP -- never "the complete Triforce".
`COMBINE TRIFORCE` -- the COMBINE command's one recipe, `combine_recipes` in
`src/act_info.c` -- takes the nine pieces from the inventory, one from each
guardian's chest, and gives the Triforce in their place; with fewer it says
how many you carry. `COMBINE` alone is still the inventory display toggle it
always was. The Triforce counts as every piece at every dungeon door.

The Triforce is an `ITEM_LIGHT`, so WEAR puts it
in the light slot. Its `value[2]` is 999, which `create_object` turns into the
-1 that never burns down (the file cannot say -1: `fread_flag` reads no minus
sign). Worn there it gives **the sight of a level 59 character with HOLYLIGHT
on**, and no more:

- `triforce_sight(ch)` in `src/handler.c` is the one test: a player, wearing
  object `OBJ_VNUM_HYRULE_TRIFORCE` in `WEAR_LIGHT`. Every place holylight
  grants sight asks it beside `PLR_HOLYLIGHT`: `can_see`, `can_see_obj`, the
  online roster, `check_blind`, and the dark-room checks in LOOK, READ and SCAN.
- `sight_trust(ch)` is `get_trust` raised to `TRIFORCE_SIGHT_LEVEL` (59) for
  the wearer, and is what `can_see`, the roster and the room listing compare
  against a wizinvis or cloak level. A wearer sees wizinvis 59 and nothing
  above it, exactly as a level 59 with holylight would. Permissions still ask
  `get_trust`.
- Mobiles never get it, so the shadowmeld rule holds: the meld check stays
  above the `IS_NPC(ch) && IS_IMMORTAL(ch)` shortcut, and against players a
  wearer finds a melded character as holylight does.

### Ganon Relics

Ganon's corpse contains his crown, his trident, three pieces of his drop
table (`HYRULE_BOSS_DROPS_PER_KILL`), and exactly one random relic from this
table; the Golden Key is not in it but handed to each player the kill
credits. All three random rewards
are usable below the immortal level boundary:

| Relic | Vnum | Level | Slot | Unique effect |
| --- | ---: | ---: | --- | --- |
| Hero's Tunic | `30577` | 54 | Body | Restores up to 5% maximum hp after the wearer personally kills an NPC, capped at twice the victim's level |
| Pegasus Boots | `30581` | 55 | Feet | Reduces movement spent traveling on foot by 25%, with a minimum cost of one |
| Mirror Shield | `30580` | 56 | Shield | Reduces nonphysical damage by 15% |

The **Red Ring of Hyrule** (`30579`, level 58, finger) used to be a fifth entry.
It is found now, not rolled for: it lies in Death Mountain's Red Ring Cellar
(`30645`), where the NES keeps it, in place of the catalog's plain red ring
(`30261`), which was removed in October 2026 -- nobody held one. It reduces all
incoming damage by 20%, and it gives permanent sanctuary while worn through an
`F` record (`A 0 0 H`), applied and lifted like the Master Sword's haste.

The Blue and Red Ring wards stack, multiplying to 28 percent worn together,
but only one of each may be worn: WEAR refuses a second (`unique_ring_twin`
in `handler.c`, keyed on `IS_UNIQUE_RING_VNUM`) and COMPARE never suggests
one. The Mirror Shield is a separate ward and combines with both. Pegasus Boots do not reduce a mount's movement cost.
The advanced `compare` model includes every relic passive and lists active
relic effects in its projected loadouts; it already reads object affect bits,
so it counts the sword's haste and the ring's sanctuary as well.

### What Enemies Drop

Ordinary enemies drop at random, rolled in `make_corpse` (`hyrule_enemy_drop()`
in `src/fight.c`), in the NES's spirit. A blade trap or a falling boulder
leaves nothing.

| Roll | Drop |
| ---: | --- |
| 15% | Gold coins: 1, 1, 2, 3, 5, 8, 12, 20, 30 by band |
| 5% | Five times that, as the NES's blue rupee was five |
| 12% | A recovery heart: a potion of cure light (bands 1-2), cure serious (3-4), cure critical (5-6), heal (7-8), heal and cure critical (9) |
| 3% | A bottled fairy: two cure serious, two cure critical, heal and cure critical, two heals, then three heals |
| 1% | A clock-flask: a potion of haste, the clock's "everything stops but you" |
| 64% | Nothing |

The heart, fairy and clock are one potion per band at
`OBJ_VNUM_HYRULE_HEART_FIRST` (`30600`), `_FAIRY_FIRST` (`30610`) and
`_CLOCK_FIRST` (`30620`) plus band - 1, at the bottom of the band to drink and
cast at its top. The coin drops start at one gold piece, as the NES's start
at a single rupee, and stay well under the coin an ordinary mobile of the band
carries; at band 1 a gold coin is worth far more than a level 5 mobile's
silver, which is what keeps Hyrule's own prices -- four bombs for 20 gold --
about forty kills away. (Hyrule said rupees until 2026-10-03; a rupee was a
gold coin all along, so only the word changed.) Bombs
are not a random drop. Level 8's old man says why: the tenth Hyrule enemy you
kill in a row without taking a wound leaves you a bomb (`hyrule_note_kill`,
reset by any wound in `damage()`), as the NES's kill streak did. These potions
have no reset source, so the area health check counts them under
`object-has-no-source`, like the relics before them.

## The NES Pass: Plan (October 2026)

This is the plan the October 2026 pass was built to, written before the
code. Each part says what changes, where it lives, and the anti-exploit
rule where there is one. Coordinates are written the guide way (`H8` is the
start screen) with the manifest's in brackets where they differ.

### Plan 1: Personal Prose

- **Rooms.** No two rooms read alike. The duplicated names go (eight
  "Treasure Chamber"s, six "Hidden Cellar"s, and four other pairs), the six
  old-man rooms that all opened "Two fires burn in" are rewritten, and the
  caves stop sharing text: today fourteen money caves share four entries,
  twelve shops three, seven potion shops one, nine door repairs one, five
  money games one and four warp halls one. Each gets its own entry in
  `data/hyrule_room_prose.json`, keyed `<kind>:<guide coordinate>`
  (`rupee:B8`, `shop:G7`, `potion_shop:I8`, `door_repair:D7`, `gamble:A2`,
  `warp_hall:D3`, `take_any:H5`, `hint:A8`), and a missing one stops the
  build. The one deliberate exception is the two mazes: the Lost Woods and
  Lost Hills repeat their screen because that is the puzzle.
- **Enemies.** Every enemy kind is written once per band it appears in --
  127 entries, `enemies.<kind>.<band>` in `data/hyrule_mob_prose.json` --
  so a band 9 lynel on Death Mountain is scarred, ash-dark and old, and a
  band 5 one is not. A missing pair stops the build.
- **People.** Everyone who is not an enemy gets a record of their own
  instead of sharing one: each dungeon old man, each cave old man and old
  woman, each merchant, each potion seller, each door-repair man, each
  gambler, both fountain fairies and Zelda. They live in the `npcs` table
  of `data/hyrule_mob_prose.json`, each with its own vnum from `30346` up,
  and an old man's room line carries the NES words he says.
  `is_hyrule_bystander()` covers the whole NPC range, so none of them can be
  farmed.
- **Hints in the right rooms.** Checked against the sources: Level 2's old
  man (Dodongo dislikes smoke) was missing and stands in its north-east
  hollow (`D2` [`D7`]); Level 6 has two (Gohma's eye at `C7` [`C2`],
  fairies at `D1` [`D8`]); Level 7's `A5` [`A4`] man sells a bigger bomb
  bag rather than repeating Level 5's Digdogger hint; Level 8's two hints
  were swapped; and in Level 9 "go to the next room" belongs to `G1`
  [`G8`], beside the stair it means, and "eyes of skull" to `D5` [`D4`].

### Plan 2: Maps And Compasses That Tell You Something

The nine maps and compasses already lie where the NES put them: every one
was checked against the sources by its position relative to the entrance
(table below, under Maps And Compasses). What changes is what they say.

- **The map** (`LOOK`, `EXAMINE` or `READ` it) draws its dungeon's floor
  plan from a plan the generator writes into the map: every room, and
  between neighbouring rooms what joins them -- an open way, a door shut
  now, or `!` for the way into the guardian's chamber. Bomb walls stay
  hidden until bombed, as on the NES map. It marks the entrance, the map
  and compass rooms, the cellar stairs, the guardian's chamber (`B`) and the
  locked treasure room (`T`), and under the plan names what the guardian's
  door needs ("the bow, from Level 5's chest") and that the guardian carries
  the chest's key. Inside its own dungeon it shows `@` where you stand, or
  the room above you in a cellar.
- **The compass**, inside its own dungeon, names the first step of the
  shortest path to the Triforce chest -- north, up the stair, or at a bare
  wall that needs a bomb -- and how many rooms away the chest is, and the
  guardian's chamber on the way. Outside its dungeon it will not settle.
  The path is breadth first over that dungeon's own exits, computed in C
  (`hyrule.c`), never leaving the dungeon's vnum range.
- Both read the dungeon's row of `hyrule_progress_gate`, so a map cannot
  disagree with the gate it describes.

### Plan 3: Boss Drop Tables

Each guardian keeps its Heart Guard, weapon, Heart Container and key, and
gains a table of five armour pieces across slots its Heart Guard does not
fill. Each kill drops two of the five at random, rolled in `make_corpse`
beside the enemy drops (`hyrule_boss_drops()`); Ganon drops two of his as
well as his relic. Every piece is at the top of its band (Ganon's at 58)
and scores 5-20% above the best piece any other source gives at that level
in that slot, measured with the Gear Finder's own scoring (`get_best_gear`
in `webadmin/server.py`, warrior weights); `tests/test_hyrule_boss_drops.py`
holds them in that window. Vnums `30650-30694`, five per guardian in level
order.

### Plan 4: The Silver Arrow

It stays where it is, because that is where the NES keeps it: Level 9's
item cellar under the far-west wizzrobe room (`A2` [`A7`]). The NES route is
the one the manifest already has -- stairs from `F1` [`F8`] behind the "go
to the next room" old man, west through the Patra room, its stair up to
`A3` [`A6`], bomb north into `A2` [`A7`], kill the wizzrobes and push the
centre block. Every other Level 9 landmark the sources place (map, compass,
Red Ring stair, Ganon, Zelda) sits on the same grid at the same spot, which
is what makes the arrow's position trustworthy.

### Plan 5: Secret Caves, Old Men And Their Rules

Anything that pays out once is remembered per character in one saved
field, `HyruleSecrets` (`pcdata->hyrule_secrets`, under `case 'H'` in
`fread_char`), a bit per cave.

| Cave (guide) | NES | MUD rule |
| --- | --- | --- |
| 14 "It's a secret to everybody" caves | A moblin gives 10, 30 or 100 gold | The moblin pays as you walk in, once per character for each cave. No coin pile lies on the floor, so nothing refills at a reset. |
| 9 door repairs | "Pay me for the door repair charge": 20 gold | Unchanged: charged on entry, once per character for each cave (the hidden receipt). |
| 5 money-making games | Pick one of three coin signs | NES odds: one sign wins 20 or 50, one loses 10, one loses 10 or 40, at random; you need 40 gold (the NES asked 10, but sent you off the screen between games -- a loss capped at a small purse made the game pay). Its expectation is nothing either way, the stake is bounded at 50, and it no longer counts toward the casino achievements, so neither the coin nor the achievements can be farmed. `GAMBLE LEFT|MIDDLE|RIGHT`, and each game costs a round of lag. |
| 7 potion shops | The old woman wants the Letter | Unchanged: she sells only to someone carrying the Letter. |
| 4 "Take any one you want" (`H5`, `L8`, `M3`, `P3`) | A Heart Container or a red potion | Take one and the other is refused, once per character for each cave. These were plain heart caves. |
| Heart Container on the `P6` dock | Lying on the dock, by stepladder | Taken once per character. |
| White Sword (`K1`) | Needs 5 hearts | Needs 5 hearts (below). |
| Magical Sword (`B3` grave) | Needs 12 hearts | The grave holds the Magical Sword again (the Master Sword stays Ganon's): level 38, 11d5 +3/+3, between the White Sword and Gohma's eye-lance. Needs 12 hearts. |
| Hint caves `A8` (open) and `K2` (behind the waterfall) | "Pay me and I'll talk" | GIVE her 10, 30 or 50 gold at `A8`: 10 is not enough, 30 buys the Lost Woods route, 50 buys only "boy, you're rich". GIVE 5, 10 or 20 at `K2`, where only 20 buys "go up, up, the mountain ahead". She keeps what she is paid, as on the NES; any other sum is handed back. |
| Hint caves `F8` (open) and `M2` (under an Armos) | "Meet the old man at the grave"; "secret is in the tree at the dead-end" | An old man says it. |
| Level 5 and Level 7 bomb bags | "I bet you'd like to have more bombs": 100 gold | `GET BAG` pays 100 for four more bombs' room, once each per character. |

**Hearts.** The NES counts hearts, and the MUD has hit points, so a heart is
counted the NES way: 3 to start, one for each of the Level 1-8 guardians you
have defeated (their achievements), and one for each Heart Container taken
from a take-any cave or the `P6` dock -- 16 at most, as on the NES. `HEARTS`
shows the count. The swords give a copy to each character who qualifies,
one at a time, and a copy is worth nothing to a shop, so neither cave is a
sword mine.

### Plan 6: Shops

The stock is the NES's, already right: candle shops (`G7`, `M1`, `O6`)
Magical Shield 160, Key 100, Blue Candle 60; arrow shops (`E5`, `F3`, `K5`,
`P7`) Shield 130, Bombs 20, Arrows 80; shield shops (`C2`, `G3`, `G5`, `N5`)
Shield 90, Bait 100, Heart 10; the ring shop (`E4`) Key 80, Blue Ring 250,
Bait 60; potion shops Blue Potion 40, Red Potion 68. What changes is that
every one of them now does something (Plan 8). Shops sell and never buy.

### Plan 7: Entrances

Every hidden way is secret until it is opened by the NES's act with the
NES's tool, and nothing else opens it: OPEN by keyword, PICK, DOORBASH and
UNLOCK are refused with a hint at what it needs, and a shutter stays shut
while its room's enemies live (`hyrule_seal_refuses()` in `act_move.c`).

| Way in | Needs |
| --- | --- |
| Cracked wall or rock (`BOMB CRACKED`) | A bomb, which it uses up |
| Bush or tree (`BURN BUSH`) | A lit candle in the light slot |
| Armos statue, grave, block (`PUSH`) | Nothing |
| Warp stone (`PUSH STONE`) | The Power Bracelet |
| Level 4 dock, `P3` dock (`ENTER RAFT`) | The raft |
| `P6` dock (`ENTER CROSSING`) | The stepladder |
| Level 7's lake (`PLAY RECORDER`) | The Recorder itself, not any whistle |
| Level 9 (`BOMB CRACKED`) | All eight Triforce pieces and a bomb |

`tools/build_directions.py` writes these as the act and what it needs, not
as `open <keyword>`, so a published route stays honest.

### Plan 8: What Every Item Does

| Item | What it does |
| --- | --- |
| Wooden, White, Magical Sword | Weapons; the White and Magical need hearts |
| Boomerang, Magical Boomerang | Wielded weapons; `SHOOT <enemy>` throws it: light damage and the enemy is stunned out of the fight for a moment; a keese or gel dies outright. The Magical one hits harder. |
| Bow + Arrows | `SHOOT <enemy>` in the room, with the bow wielded and the quiver carried: bow damage plus your damroll, a gold coin a shot, no Archery skill needed. An arrow kills a pols voice outright and finishes Gohma. |
| Bombs | `BOMB` a cracked wall (uses one), or `BOMB <enemy>` for fire damage (uses one); every Dodongo -- Level 2's guardian and those of Levels 5 and 7 -- swallows one for a quarter of its health, and the fourth it swallows kills it. Four to a purchase; the bag holds 8, 12 or 16. |
| Blue and Red Candle | Light; `BURN` a bush; `BURN <enemy>` for fire damage. The Blue Candle flares once a room, as on the NES (leaving the room renews it); the Red Candle burns hotter and as often as you like |
| Bait | `FEED` the hungry Goriya (used up), or `FEED BAIT` to set it down: the room's enemies stop fighting and turn to it for a while (kept; never a guardian) |
| Recorder | Drains Level 7's lake, shrinks every digdogger in the room to a third of its health, once each (Level 7's cannot be hurt at all until it has), and on the overworld its whirlwind carries you to a dungeon's screen: any whose Triforce piece you carry, and the one you are working on (`hyrule_next_level`). `PLAY RECORDER` goes to the next of those in turn -- the one being worked on first from a screen that is no dungeon's -- and `PLAY RECORDER <level>` straight to one. `BLOW` is the same command. A puzzle that wants the tune always gets it, a level or not |
| Magical Rod | A wand of acid blast; with the Magic Book carried its blast bursts into flame as well |
| Magic Book | Held armour; the Rod's fire |
| Letter | The potion shops sell only to its carrier |
| Blue and Red Potion | Two heals; the red turns blue when drunk, as on the NES |
| Power Bracelet | +2 strength worn; moves the warp stones |
| Raft, Stepladder | The crossings; the stepladder is worn armour too |
| Magical Key | Opens every small-key door without being used up |
| Small key | Opens one small-key door; kept through a quit now |
| Blue Ring of Hyrule (shop, `30551`, level 45) | Takes 10% off every blow; stacks with the Red Ring, one of each. Ganon used to roll a level 54 copy (`30578`); it was removed in October 2026, the Red Ring being the better ward by then |
| Magical Shield | Armour and saves; takes 10% off fire and magic, not with the Mirror Shield |
| Heart Container | Held for hit points; a taken one counts as a heart |
| Fairy, heart, clock | Drops, as before |
| Fountain fairy | Restores everyone at her pond who is not fighting |

## Maps And Compasses

Every dungeon contains one generated map and compass:

| Level | Map object and room | Compass object and room |
| --- | --- | --- |
| 1 | `30480` in `30409` | `30489` in `30406` |
| 2 | `30481` in `30425` | `30490` in `30423` |
| 3 | `30482` in `30448` | `30491` in `30441` |
| 4 | `30483` in `30466` | `30492` in `30458` |
| 5 | `30484` in `30485` | `30493` in `30488` |
| 6 | `30485` in `30516` | `30494` in `30503` |
| 7 | `30486` in `30548` | `30495` in `30537` |
| 8 | `30487` in `30580` | `30496` in `30568` |
| 9 | `30488` in `30628` | `30497` in `30618` |

Every one of them is where the NES put it. Checked against the sources by
position relative to the entrance (the walkthroughs' grids are cropped, so the
offset is the robust measure): Level 1's map 3 north, compass 2 north 1 east;
Level 2's 2 north 2 east and 1 north 2 east; Level 3's 3 north and 2 north 2
west; Level 4's 5 north and 1 north 1 east; Level 5's 3 north and 4 north 1
east; Level 6's 6 north and 1 north 1 west; Level 7's 6 north 1 west and 2
north 1 east; Level 8's 5 north and 2 north 1 east; Level 9's in the Patra room
at the far east and in the skull's right eye.

`LOOK`, `EXAMINE` or `READ` the map (`hyrule_show_map()` in `src/hyrule.c`) and
it draws the floor plan the generator wrote into it (the `hyrule-floor-plan`
extra description: eight rows of room vnums, the map and compass rooms, and
each cellar with the room above it):

```
Level 2: The Moon -- the dungeon map              N

      T+B
        !
        o o
        + |
        o+o
        |
        o-o
        |
        o-o
        +
        o+M
        |
    o+o-o+C
      | |
      @-o
  @ you    E entrance    M map    C compass    S stair to a cellar
  B the guardian's chamber    T the Triforce chest
  - | an open way    + a shut door    ! the way to the guardian
  ! The way to the guardian needs a small boomerang, from Level 1's chest.
  T The chest is locked; the guardian's death gives each of its foes a key.
```

Between rooms it shows what is there now: an open way, a door shut now, or
`!` for the way into the guardian's chamber; a bomb wall stays hidden until it
is bombed. `@` marks you inside the map's own dungeon (the room above, in a
cellar). The compass (`hyrule_show_compass()`) names the first step of the
shortest path to the Triforce chest -- breadth first over the dungeon's own
exits, stairs and cellars, never leaving its vnum range -- and how many rooms
away the chest and the guardian's chamber are; a first step through an
unbombed wall it calls "the bare wall". Outside its dungeon the needle will
not settle. Both read the guardian, the treasure room and the gate from the
dungeon's row of `hyrule_progress_gate`.

Map values use opcode `90`; compass values use opcode `91`. Values 1-4 contain
the boss vnum, first room, last room, and dungeon level.

## Hyrule Achievements

The permanent achievement catalog tracks arrival at screen `H1`, discovery of
all nine dungeon entrances, all maps and compasses, all eight Triforce shards,
the Master Sword, the Silver Arrow, The Triforce, each principal
dungeon boss, Ganon, and reaching Princess Zelda. Finishing all nine boss
achievements awards the `Hero of Hyrule` meta achievement.

Boss credit is shared with grouped player characters present in the boss
room, and since 2026-11-13 with any mortal in the room who struck the
guardian, grouped or not (`achievement_record_boss_strikers`); a guardian's
row also matches a death anywhere in its dungeon, and a chest claim records
the chest's row for each claimer.
The final hit still controls ordinary lifetime-kill credit, but healers and
support characters receive the dungeon achievement. Collection bits remain
earned after an item leaves the inventory. See [Achievement System](achievements.md)
for command syntax, migration rules, and save behavior.

## Overworld Secrets And Services

The generated overworld includes the complete major First Quest service set:

- 14 secret money caves with their original 10, 30, or 100 gold rewards
- 7 regular item shops and 5 hidden deluxe shops
- 7 potion shops, gated by Princess Zelda's Letter
- 9 one-time 20-gold door-repair charges
- 5 money-making games using the `gamble` command
- 4 Power Bracelet warp halls with the original west, center, and east routes
- 4 "take any one you want" caves and the Heart Container on the `P6` dock
- 4 hint caves, 2 Fairy Fountains
- Wooden, White, and Magical Sword caves, the Letter, and the Power Bracelet

All of it checked against the sources screen for screen (see Plan 5); the
take-any caves were plain heart caves and the four hint caves were missing.
The rules each cave follows, and what stops each from being farmed, are in
Plan 5 above. In short: the money caves pay on entry once per character
(`HyruleSecrets`); door repairs charge once per character per cave (a hidden,
non-droppable receipt); the money game is the NES's, with nothing to gain on
average and nothing counted toward the casino; the take-any and dock Heart
Containers are once per character and count as hearts; the swords, the Letter
and the Power Bracelet are a copy each, one at a time, worthless to a shop.

The regular shops source bombs and the Blue Candle inside Hyrule, so early
secrets do not depend on equipment imported from another area. Shop inventory
uses the original item groupings and prices. Potion shops offer the 40-gold
Life Potion and 68-gold 2nd Potion only while the character carries the Letter.

Warp stones require the Power Bracelet. Their route permutations are:

| Hall | West | Center | East |
| --- | --- | --- | --- |
| `D6` | `J4` | `J1` | `N7` |
| `J4` | `J1` | `N7` | `D6` |
| `J1` | `N7` | `D6` | `J4` |
| `N7` | `D6` | `J4` | `J1` |

## Puzzle Commands

| Command | Requirement | First Quest use |
| --- | --- | --- |
| `burn <target>` | A lit Blue or Red Candle in the light slot | Bushes, shops, hearts, repairs, Level 8; an enemy for fire |
| `bomb <target>` | A bomb, used up | Rock walls, caves, Level 9; an enemy for fire, Dodongo for a quarter of his health (four kill him) |
| `play recorder` | The Recorder itself | Level 7's lake, Digdogger, the whirlwind |
| `feed <guardian>`, `feed bait` | Enemy bait | Hungry Goriya; calming a room |
| `push <target>` | Context dependent | Blocks, Armos, the gravestone, warp stones |
| `gamble left\|middle\|right` | 40 gold in a money game | First Quest gambling caves |
| `shoot <enemy>` | The bow and a quiver (a gold coin a shot), or a boomerang | Pols voice, Gohma, stunning |
| `give <n> gold <old woman>` | 10/30/50 or 5/10/20 gold | The two "pay me and I'll talk" caves |
| `buy bag` | 100 gold | The Level 5 and Level 7 bomb bags |
| `hearts` | -- | The heart count the swords ask for |
| `list` | -- | In a cave with no shop: what it offers and how to have it |
| `enter <crossing>` | The raft or the stepladder | The two crossings and Level 4's raft (`enter gap`, `enter water`) |

Puzzle objects use `ITEM_MANIPULATION` type `31`. Generated overworld targets
use a zero destination plus dynamic-target flag `value[4] = 9`, allowing one
prototype to reveal the current room's exit. Bomb, burn, play, and feed use
opcodes 12, 11, 13, and 14 respectively.

Runtime rules add the behaviors the area format cannot express alone:

- Hyrule small keys -- the dungeons' own and the two the shops sell -- are
  consumed by the lock and kept through a quit; the Magical Key is reusable.
- A dungeon's map, its compass and the dungeons' own small keys (30227)
  crumble when the dungeon is left, by any way out (owner, 2026-11-12:
  `hyrule_crumble_update` in `src/hyrule.c`, once a pulse); so does a
  guardian's key once its holder has the chest's prize. The shops' keys,
  tools, pieces and everything else are kept, and the map's plan stays on
  the client's map (`AchMaps`). `tests/test_hyrule_crumble.py`.
- Shutters open when the room's Hyrule enemies are defeated (nothing in
  Hyrule is aggressive; `hyrule_room_has_guardian()`), and nothing
  opens them before: not OPEN, PICK, DOORBASH or a ghost's pass door.
- A puzzle's way is secret (`D` reset state 4) until its act opens it, and an
  opened way stays open while anyone is in Hyrule: the area's `D` resets skip
  a sealed exit with players about, because its puzzle object only returns
  with an `O` reset when the area is empty (`reset_area` in `src/db.c`).
- Dodongo takes bomb damage.
- Gohma requires Hyrule's short bow for the finishing hit (SHOOT GOHMA with
  it wielded). The Silver Arrow is Ganon's alone: SHOOT refuses it at
  anything else (2026-11-20).
- Ganon can be wounded by ordinary weapons, spells, poison, and lingering
  damage, but those effects and normal weapon attacks cannot kill him. Against
  Ganon only, normal Silver Arrow strikes use full weapon mastery and deal
  the arrow's own damage (they took at least a tenth of his maximum health,
  then a thirty-fifth, until 2026-11-24). In each combat round one player,
  with their pets and servants, takes at most a fiftieth of his maximum
  (`ganon_round_share`); the rest of that round's blows land on nothing,
  with no message. When protected from lethal
  damage, Ganon remains at one hit point, becomes stunned, and cannot recover.
  Combat immediately ends for everyone targeting him and his room-list
  appearance turns bright red. A level 54 or higher character must keep the
  Silver Arrow wielded and use `shoot ganon` in the same room. This dedicated
  finishing shot always lands, requires no Archery skill, and does not consume
  the Arrow. `Look ganon` repeats that instruction. Immortal `slay` remains an
  administrative override.
- Like Likes swallow the Magical Shield and nothing else (UpdateLikeLike);
  any other shield they spit out. Bubbles can disarm weapons, but never one
  that cannot be taken off.
- Bubbles and blade traps cannot be harmed: a blow passes through and the
  fight ends. They never hold a shutter shut.
- A patra's great eye cannot be touched while its ring of eight eyes
  orbits it: each landed blow cuts one down, and the ring lashes less hard
  for every eye gone (Z_04.asm:10044).
- Manhandla's heads decide its volley: as many fireballs as heads, half
  again harder for each head lost, and the last head twice a round.
- An instant kill -- Farslay, a death ray, a fatality -- is one hard blow
  (a tenth of the health; to Ganon a thirty-fifth) to Ganon and Gohma, never their death. Gohma
  dies only to an arrow (SHOOT with the bow), Ganon only to the Silver
  Arrow; staff SLAY is the override.
- An arrow at a pols voice and a boomerang at a keese or a gel kill
  outright, every time: the armour roll no longer saves one in six.
- Wallmasters can return a player to that dungeon's entrance.
- Raft and Stepladder crossings verify the corresponding item. The overworld
  has two: the raft from Lake Hylia's Eastern Dock (`P5`) to the Lonely Isle,
  and the stepladder onto the coast's Heart Container ledge (`P3`). Death
  Mountain's blue-barred stairs were read as 38 stepladder crossings until
  2026-10-25, and `A3`/`A4` as a raft crossing; the NES walks all of them
  (`LadderRoomsOW`, Z_07.asm:3175; docks only in rooms $3F and $55).
  `EDGE_OVERRIDES` in `scripts/build_hyrule_manifest.py` carries the
  corrections, and also removes `L6`/`L7`, which the NES does not join.

### What A Player Can Find By Looking

Owner, 2026-11-13, from the play logs: a stepladder holder at the coast
tried CROSS GAP, CROSS WATER and JUMP GAP and gave up; twenty tries at BOMB
and PUSH on Spectacle Rock's cracked left rock found nothing; LIST was
refused 21 times in the old men's caves; and rooms described stones,
statues and blocks LOOK could not find. All of it is generated or read
from the cave's own tables:

- **The crossings** (30538-30540) answer to the words their rooms use --
  gap, water, ledge, channel, cave, entrance -- after the first keyword the
  router names, carry a LOOK text, and their room lines say ENTER.
- **An overworld bomb seal answers to its surface**: `discoverability()` in
  the generator adds the words of `BOMB_SURFACE_WORDS` the room describes
  (rock, cliff, wall, crack...) to the sealed exit's keyword, after its
  first words, plus a room's `seal_keywords` in the prose (Spectacle Rock:
  rock, boulder, left, hollow, spectacle). BOMB takes a puzzle object, then
  a creature, then the sealed way by its keyword or direction
  (`bomb_puzzle_for_way` in `src/act_obj.c`); a refused word still costs no
  bomb.
- **Every noun a room names has a LOOK detail**: `NOUN_DETAILS` (crack,
  wall, door, shutter, block, statue, grave, bush, tree, rock, water, fire,
  stairs) adds one detail per row whose words the description uses and the
  room's prose extras do not answer. The text is chosen from the room as
  built -- its puzzle objects, locked doors, shutters, crossings and stairs
  -- so it names the act that works there (BOMB CRACK, PUSH BLOCK, BURN
  BUSH, UNLOCK SOUTH, ENTER RAFT) and says plainly where nothing will
  ("none of them will move"); a cave or cellar below a seal is told the
  seal's far side (`FAR_SIDE`). Generated details are written ahead of the
  prose's, because `load_rooms` links each `E` record at the head of the
  list: the prose's own detail answers a word first. Add a specific detail
  in `data/hyrule_room_prose.json`, never in the area file.
- **LOOK W is still west**: a room detail overrides a direction word only
  when one of its keywords is that word whole (`room_detail_names_word` in
  `src/act_move.c`), so details answering to WALL and STAIRS never hide
  LOOK W or LOOK S.
- **LIST where nobody keeps a shop** (`hyrule_list_cave` in `src/hyrule.c`,
  before `find_keeper`) says what the cave offers: the gifts lying there
  and GET word (`hyrule_claims`, with hearts asked and choices made), the
  paid hints' prices, the money cave's sum, the door repair's charge, the
  money-making game, a fairy's healing, or -- the dungeons' old men and the
  free hints -- the words they give for nothing. A real shop still lists.

`tests/test_hyrule_discoverability.py` holds the details to the room (no
detail promises an act the room cannot do), the seals to their surfaces,
and plays the crossing, the bomb, LOOK W and LIST live.

### What A Cleared Room Gives

The NES hides some items until a room's last enemy dies -- trigger 7 in its
room data, or a Stalfos or Gibdo carrying it (Z_05.asm:8226, Z_07.asm:832).
`CLEAR_REWARDS` in the generator lists them (31 items in 31 rooms: keys, the
Level 5-7 and 9 compasses, the Level 6 and 9 maps, both boomerangs); no
reset lays them out, and `hyrule_room_cleared` in `src/hyrule.c`, called by
`raw_kill` once a mobile is gone, makes each appear with a chime. Bubbles,
blade traps and people never count, as on the NES. Enemies come back only
at a reset, so each clearing after one gives the item again unless it is
still there. Rooms whose NES enemy is not ours yet (Level 2 `C5`, Level 7
`C5`, Level 8 `D6`) keep their item lying out. The old man's
"PATRA HAS THE MAP" is true: the Level 9 map appears when Patra dies.
`EXTRA_KEYS` in the manifest builder restores seven small keys the map
extraction missed.

### The Mazes

Both stand where the NES keeps them (`CheckMazes`, Z_01.asm:4828-4890) since
2026-10-25; they were at `E2` and `H7` before.

| Maze | Screen | Way through | Always leaves | Anything else |
| --- | --- | --- | --- | --- |
| Lost Woods | `B2` (guide B7, room $61) | north, west, south, west, out to `A2` | east, to `C2` | back to the first screen |
| Lost Hills | `L7` (guide L2, room $1B) | north four times, out to `L8` (Level 5) | west, to `K7` | back to the first screen |

Each step is a copy of the screen (`30750-30752`, `30753-30755`), named and
described exactly as the screen is, and entering from any side starts at the
first, because the NES checks the maze only on the way out. The old woman at
`A8` sells the woods' answer for 30 gold and the one behind the `K7`
waterfall the hills' for 20. `test_the_mazes_stand_where_the_nes_keeps_them`
in `tests/test_hyrule_nes.py` walks both. The secret return tree stays at
`E2` (guide E7), now an ordinary wood beside its potion shop.
- Warp stones verify the Power Bracelet.

## Regeneration

For normal work, regenerate from the checked-in manifest:

```bash
python scripts/build_hyrule_area.py
python -m unittest tests.test_hyrule_progression
```

The generator is idempotent. Running it twice must produce byte-identical area
files.

To rebuild the manifest from external reference assets, install Pillow and put
the labeled/background map pairs and sprite references under
`../zelda-reference`. Then run:

```bash
python scripts/extract_zelda_reference.py ../zelda-reference ../zelda-reference/extracted
python scripts/extract_zelda_entities.py ../zelda-reference/extracted/cells ../zelda-reference/sprites-complete ../zelda-reference/extracted/entities.json
python scripts/extract_zelda_doors.py ../zelda-reference ../zelda-reference/extracted/diagnostics.json ../zelda-reference/extracted
python scripts/build_hyrule_manifest.py --reference ../zelda-reference/extracted
python scripts/build_hyrule_area.py
```

Review extraction diagnostics and unmatched sprite composites before accepting
a rebuilt manifest. They are evidence for a human audit, not generated files to
commit.

## Validation

Run the focused test while editing Hyrule:

```bash
python -m unittest tests.test_hyrule_progression -v
```

Before publishing, run the complete repository suite:

```powershell
.\scripts\validate.ps1
```

The Hyrule tests verify:

- all 128 overworld screens and every canonical dungeon room
- reciprocal topology, non-overlapping ranges, and complete reachability
- all 56 marked bomb walls, including Death Mountain's exact 19 wall pairs
- reset counts derived from the NES encounters by the population rule, with
  every kind kept and no room crowded
- level bands that climb from Level 1 to 59 without gaps, and enemies statted
  inside the band they stand in
- each boss out-levelling its band and outlasting the one before, and carrying
  a weapon 10-20% better than the best existing one at that level, and the
  first eight a Heart Container at the top of their band
- the Master Sword in Ganon's great chest (`30648`), beating every weapon a mortal can get
  anywhere in the world at level 59 or below, with haste as an `F` record
- the Red Ring in Death Mountain's cellar with sanctuary, and the Triforce a
  light whose sight is wired into every holylight check
- Ganon's level, armour, hit points and `spec_ganon`, and the enemy drop
  potions present for every band at the vnums `src/merc.h` names
- every dungeon's key, magical door and locked chest, with the piece and the
  treasure inside and nowhere else; the gate table forming one chain from 1 to
  9 out of those chests; every guardian's volley matching `BOSS_VOLLEYS`; and
  COMBINE's recipe being exactly the nine pieces
- in a running game (`tests/test_hyrule_dungeon_chain_live.py`): the Eagle's
  key, door, chest and prize; a refusal at Level 2's entrance and its
  guardian's chamber, passing once the item is carried, and staff passing
  without it; and COMBINE TRIFORCE from eight pieces (refused) and nine
- room names free of grid labels, `Level N:` naming confined to the dungeons,
  and descriptions that fit a terminal and do not list occupants
- live-population reset caps, including a single Ganon across empty-area resets
- locked-door solvability using keys found in each dungeon
- Death Mountain passages, encounters, Ganon key, and Triforce gate
- every level from 1 through 59 having sourced weapon or armor, none above 59,
  and every item at or below the band it is found in
- maps, compasses, shops, gold coins, repairs, gambling, and warp routes
- teleport-only entry, recall blocked only in the dungeons, and a path back
  from every Hyrule room
- area-generator idempotence

The full validator also performs clean and strict-warning C builds, boots the
engine in area-check mode, validates all area references, runs area health, and
executes the complete Python test suite.

## Fidelity Boundary

The canonical topology, room counts, cardinal adjacency, dungeon silhouettes,
door classes, encounter kinds, major item locations, services, and route
permutations are data-derived. MUD combat is real-time rather than tile-based,
and one Zelda screen is represented by one text room rather than a pixel map.
Area resets make enemies and rewards replayable, and crowded rooms are thinned
(see Population). These are intentional engine adaptations; they do not alter
the crossing count or progression route.

The room prose was written from the NES screens and rooms with the manifest's
facts in hand -- terrain read off each screen's enemies, doors, stairs, block
cellars, and landmarks. It is approximate by design: the room shapes are
paraphrased from the game, not transcribed. Since the NES pass an old man's
hint is his own room line -- he says it, in the NES's few words -- and the
room describes the place; a room never lists its occupants.

The October 2026 rewrite of every room, enemy and boss description drew on
the sources that would load. Walkthrough sites mostly refuse automated
readers, so this is a record of what was actually used:

| Source | Result |
| --- | --- |
| legendsoflocalization.com, First Quest text comparison | Loaded; the NES wording of every old man, cave and shop line and which dungeon each hint belongs to |
| zeldauniverse.net walkthrough, all nine levels, shops, heart containers | Loaded; room-by-room detail (its Level 6 and 8 boss notes were muddled and not used) |
| zeldadungeon.net walkthrough | Index only; every level page 403 |
| nesmaps.com | Map pages load but carry no text; one level page is a bot check |
| Wikipedia | General summary only |
| strategywiki.org, gamefaqs.gamespot.com, zeldawiki.wiki, neoseeker | 403, raw MediaWiki variants included |
| zelda.fandom.com and other Fandom wikis | 402 |
| web.archive.org, ign.com | Refused by the fetch tool |

What none of them covered was written from knowledge of the game.

The NES pass (October 2026, the plan above) checked every cave, shop, map,
compass and the Silver Arrow again. What loaded that time:

| Source | Result |
| --- | --- |
| tartarus.rpgclassics.com, Zelda 1 shrine | Loaded; the best overworld source, on the same A-P / 1-8 grid with H8 the start: every cave, shop and price |
| en.wikibooks.org, the Zelda walkthrough (raw wikitext) | Loaded; room by room for Levels 1-9, screen by screen for the overworld; the four hint caves and how each opens |
| nintendoforever.com | Loaded through the fetch tool; an item legend per dungeon, on grids cropped to each dungeon |
| zeldauniverse.net | Loaded; the Level 9 route to the Silver Arrow |
| legendsoflocalization.com | Loaded; every English line |
| zeldacentral.com, thonky.com, Wikipedia | Loaded; general only |
| strategywiki.org, zeldadungeon.net, gamefaqs.gamespot.com, zeldawiki.wiki | 403 |
| zelda.fandom.com and its archive | 402 (the Level 2 waterfall prices came from a search summary of it, moderate confidence) |
| nesmaps.com | A bot check; no content |

The overworld agreed with the manifest screen for screen: all 14 money caves,
9 door repairs, 5 money games, 16 shops and potion shops and their stock, and
the swords, the Letter and the Power Bracelet. It did not have the four
"take any one you want" caves (they were plain heart caves) or the four hint
caves, and several old men's words were in the wrong rooms (Plan 1). Every
dungeon's map, compass and item cellar matched by its offset from the
entrance, and in Level 9 every landmark the sources place -- map, compass,
Red Ring stair, Ganon, Zelda and the Silver Arrow stair -- sits at the
manifest's own coordinates.

### The October 2026 Fidelity Audit

A third pass (2026-10-25/26) checked Hyrule against the game's own data: the
overworld's tile edges, docks and ladder rooms and the mazes from the
`zelda1-disassembly` source, and every dungeon room from the cartridge's
room tables (doors, enemies, items and the condition that shows each),
cross-checked against TheVGLC's maps. Walkthrough sites refused automated
readers again; three search summaries agreed with the decoded data. What it
changed is under Mazes, What A Cleared Room Gives, The Order Of The Dungeons
and Item Levels above, and in `CHANGELOG.md`.

Adaptations the audit kept, on purpose -- each a MUD stand-in for something
the NES does with its screen or its clock:

| NES | Here |
| --- | --- |
| A clock freezes every enemy on the screen | A clock-flask: a potion of haste |
| Hearts and a life bar | Hit points; hearts are counted for the swords and caves (`HEARTS`) |
| Rupees, capped at 255 | Gold, uncapped |
| The raft ferries you from a dock | `ENTER RAFT` at Level 4's island; a raft crossing from the Eastern Dock |
| A sword beam, a shield that turns shots | Melee and the game's own defences |
| Leaving the cave between money games | The game wants the worst sign's 40 gold instead |
| One-sided shutters | Shutters open from both sides once the room is clear |
| Up to eight of a kind in a room | At most three (Population) |
| The tools in the guardians' rooms' order | Each guardian's chamber still asks for one tool found before it (the plan table); kept as the campaign's gates (owner, 2026-10-26) |
| Second Quest | Not here, and nothing of it is |

The audit also corrected 18 rooms' enemies (darknut rooms the map
extraction had filled with zols, Level 4's vires, Level 7's lone
Digdogger, Level 9's E8) through `ROOM_ENTITY_OVERRIDES`, and six doors
through `DOOR_OVERRIDES` in the manifest builder: key doors at Level 4's
A8/B8 and A5/B5 and Level 5's C2/D2, Level 9's F4/G4 open, and its C3/D3
and D2/E2 walls. Still not here: the NES's mini-bosses in ordinary rooms
-- Moldorms (Levels 2 and 7), Manhandlas and blue Gohmas (Level 8), a
three-headed Gleeok (Level 6) -- and its rupee hoards; each would be a new
kind of enemy with prose for its band. They and the hoards stay out, and
the Blue Ring stays the level 45 shop ring rather than the NES's early
one (owner, 2026-10-26). Level 2's boss room keeps its
locked treasure door where the NES has a shutter (the chain above).

## Related Documentation

- [Player Guide](player-guide.md)
- [Player Command Reference](player-command-reference.md)
- [Area Building Guide](area-building-guide.md)
- [Validation And Area Health](validation-and-area-health.md)
- [Developer Guide](developer-guide.md)
