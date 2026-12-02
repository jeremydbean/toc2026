# Places, Guilds And Trainers: Where Things Are

Where the guild halls, trainers, services and areas of Times of Chaos are,
and how to walk to each from the Oak Tree Square in Dresden. Every route here
starts at the centre of the square; WALKTO SQUARE takes you there from almost
anywhere. GAINLIST, PRACTICELIST and WALKTO in the game are always the final
word.

## How to read a route: r w 6;r s 4 means run west 6, then run south 4

Routes on this page are typed commands, separated by `;`, starting at the
centre of the Oak Tree Square (the great oak in Dresden).

- `r w 6` is RUN WEST 6: six rooms west. `r n 2` is RUN NORTH 2, and so on
  (n, e, s, w, u for up, d for down, ne, nw, se, sw).
- A single letter such as `s` or `u` is one step that way.
- `open gate`, `open door`, `open leaves` open a closed door on the way;
  `unlock gate` needs its key. `enter portal`, `enter berry` and the like step
  into a portal object in the room.
- "12 rooms" is how many rooms the walk is, not how dangerous the place is.

You need not type any of it: WALKTO <place> walks the same way for you, from
wherever you stand. SPEEDWALK and RUN help if you prefer to type routes.

## How do WALKTO and ROUTES work

WALKTO <place> finds the way from the room you are in and walks it, a room
every half second, opening doors that are shut but not locked. Name a place by
any part of its name: WALKTO TEMPLE, WALKTO MORIA, WALKTO NECRO GUILD MASTER,
WALKTO MAGE GUILD.

- WALKTO alone explains it; WALKTO GUILDS lists the guild halls and the guild
  clerk; WALKTO TRAINERS lists every guildmaster and trainer; WALKTO AREAS lists
  every area with how many rooms out it is; WALKTO QUEST heads for the area of
  your current quest; WALKTO STOP stops.
- You stop on arrival, when you type any other command, when a fight starts,
  when you sit, rest or sleep, when your movement runs out, or when the way is
  locked, guarded or gone.
- It never walks you into a death trap, past a guild guard who would turn you
  away, or through a portal that charges a fare. A few areas need a wait or a
  key it cannot manage; it says so.
- ROUTES (HELP ROUTES) is the published list of walking routes from the Oak
  Tree Square, also in the browser client's Routes panel and the website's
  Directions view. In Mudlet, WALK ROUTES then WALK <name> follows them.
- A route walks past whatever lives on the way, so a far area is no safe trip
  for a low-level character.

## Where is the Oak Tree Square, the Temple of Devota and the altar (recall and stash)

- **Oak Tree Square** (WALKTO SQUARE): the centre of Dresden, at the trunk of
  the great oak. Every route on this page starts here.
- **Temple of Devota** (WALKTO TEMPLE or WALKTO RECALL), room "Before the
  Altar": `r s 2;r w 3` (5 rooms). RECALL takes you here unless you moved your
  recall point with RECALL SET; WORD OF RECALL and recall scrolls always do.
  The Temple has a donation pit (DONATE).
- **Temple Altar** (WALKTO ALTAR or WALKTO STASH): `r s 2;r w 4` (6 rooms), one
  step west of where RECALL lands you. STASH GET and STASH BUY work only here.
  A healer stands at the altar (HEAL lists what is sold).

## Where are the bank, healer, pet shops, casino and questmaster in Dresden

All routes start at the centre of the Oak Tree Square.

- **Bank**: The First National Bank of Dresden, `r n 2;e;n;r e 3` (7 rooms).
  BALANCE, DEPOSIT, WITHDRAW and CONVERT work in a bank room; there is no BANK
  command. New Thalos has another bank: `r e 8;open gate;r e 13;open gate;r e
  5;n;w` (28 rooms).
- **Healer**: at the Temple altar, `r s 2;r w 4` (WALKTO ALTAR). The mage,
  cleric, thief, warrior and necromancer guild halls each have a healer too.
- **Questmaster**: Questor Thews, in the Questmaster's Globe above the oak:
  `r u 4` (WALKTO SQUARE, then UP four times). AQUEST REQUEST there.
- **Pet shops**: the Pet Shop of Exotic Creatures, `r s 5;e` (6 rooms; jaguar,
  raven, pseudodragon, imp, eagle). The Mercenary Guild, `r e 5;s` (6 rooms;
  mercenaries, scouts, bodyguards, warriors, a gladiator, and pony, pack mule
  and gelding mounts). LIST and BUY there.
- **Casino**: The Lucky Dragon Casino, south of the Market Plaza: `r n 2;r e
  3;s` (6 rooms, WALKTO CASINO). SLOTS, BET, ROULETTE, POKER.
- **Guild clerk**: Melancholy, in the treehouse up the oak: `r u 2;n;open
  leaves;n` (WALKTO MELANCHOLY).

## Where is the Hall of Heroes, the training yard and the Dungeon Warden

All three are under the great oak, reached by going DOWN from the centre of
the Oak Tree Square.

- **Hall of Heroes** entrance: `d` (1 room). Its plaque lists every hero and a
  black stone tablet names those reborn through REMORT. North of it, the Hall
  of Relaxation (`d;n`) and the Chamber of Training (`d;n;e`, where Freddy the
  training guru teaches hero abilities) admit heroes only, level 51 and up.
- **Training Dummy Yard**: `d;s` (2 rooms, WALKTO TRAINING DUMMY), south of
  the Hall's entrance. A dummy that cannot die, one fighter at a time (HELP
  DUMMY).
- **Dungeon Warden's hall**: `d;e` (2 rooms, WALKTO DUNGEONS), east of the
  Hall's entrance. Hollis Vane, the Dungeon Warden, runs the random dungeons
  for levels 5 to 59 (HELP DUNGEON; DUNGEON START with your group in the
  hall).

## How do I reach the Oracle

You do not walk to the Oracle. PRAY takes you to her sanctum from wherever
you are, one seeker at a time, and you return where you prayed when the
audience ends. Not in a fight, while something hunts you, or from a death
trap; after FLEE, PRAY waits three minutes, after a fight with a player, ten.
Ask with ASK <question> or simply SAY it; SAY DONE ends the audience (HELP
ORACLE).

## How do I join a guild: Melancholy the guild clerk

Melancholy the guild clerk is in the treehouse up the great oak: WALKTO
MELANCHOLY, or `r u 2;n;open leaves;n` (4 rooms) from the Oak Tree Square.

- JOIN alone tells you the fee: one gold coin. JOIN <mage|cleric|thief|warrior>
  joins, and gives that guild's free starting group.
- Only from level 3 (below that she says "Come back when you are more
  experienced") and before level 6, and only if you have never been in a guild.
- Any mage, cleric, thief or warrior still without a guild on reaching level 6
  is put in their own class's guild, free.
- Monks and necromancers cannot JOIN: she tells them their class's own guild
  (the monk guild or the necro guild) takes them in at level 6.
- Once, in your first life and at level 15 or below, JOIN SWITCH <guild>
  changes guild among the four (JOIN SWITCH <guild> CONFIRM does it).
- Before choosing: HELP GUILDS, and GAINLIST PREVIEW <class> <guild>.

## Where is each guild hall and how do I get there from the Oak Tree Square (mage, cleric, thief, warrior, monk, necro guild)

Six guild halls, all in Dresden. Only members may go in: the guard at the
door turns others away, and WALKTO will not walk you past him.

| Guild hall | Who may enter | WALKTO | Route from the square |
|---|---|---|---|
| University of Magic (mage guild), north-west Dresden | members of the mage guild | UNIVERSITY | `r n 2;r w 2;r n 2` (6 rooms) |
| Temple of Breas (cleric guild), Temple Boulevard, western Dresden | members of the cleric guild | BREAS | `r w 6;r n 2` (8 rooms) |
| House of Thieves (thief guild), off River Road | members of the thief guild | THIEVES | `r e 3;s;e;s;r e 2;n;open door;n` (10 rooms) |
| Citadel of War (warrior guild), off Battle Road, eastern Dresden | members of the warrior guild | CITADEL | `r e 7;r n 2` (9 rooms) |
| Palm of the Creator (monk guild), path south of Temple Road, near the west gate | monks of the monk guild | PALM | `r w 6;r s 4` (10 rooms) |
| Morgue of Dresden (necro guild), just inside the southern wall | necromancers of the necro guild | MORGUE | `r s 6;r w 2;r n 2` (10 rooms) |

WALKTO MAGE GUILD, CLERIC GUILD, THIEF GUILD and WARRIOR GUILD work too; for
the necromancers use WALKTO MORGUE (WALKTO NECRO goes to the Necromantic
Warrior inside it).

## Where are the mage guild trainers for full mages in the University of Magic (Danko, Flame, Tranis, Drixt)

In the University of Magic, the mage guild hall (WALKTO UNIVERSITY). These
four teach only mages who are in the mage guild. Routes start at the Oak Tree
Square.

- **Danko the mystic knight**: WALKTO DANKO, or `r n 2;r w 2;r n 4` (8 rooms). GAIN: mage protective, enchantment, beguiling. PRACTICE: cancellation, dispel magic, protection evil, sanctuary, shield, stone skin, major globe, rope trick, enchant armor, enchant weapon, enchant item, charm person, sleep, invis, mass invis. TRAIN too.
- **Flame the fire mage**: WALKTO FLAME, or `r n 2;r w 2;r n 4;u;w;open door;s` (11 rooms). GAIN: combat, mage maladictions, concoct, second attack. PRACTICE: blindness, curse, energy drain, poison, weaken, maze, acid blast, chain lightning, colour spray, fireball, shocking grasp, heat metal, concoct, second attack.
- **Tranis the Master Summoner**: WALKTO TRANIS, or `r n 2;r w 2;r n 4;u;e;open door;n;e` (12 rooms). GAIN: mage transport, enhancement. PRACTICE: fly, gate, pass door, summon, teleport, portal, haste, infravision, power gloves, slow, mana convert, fire shield, frost shield, force sword, haven. TRAIN too.
- **Drixt the golden dragon**: WALKTO DRIXT, or `r n 2;r w 2;r n 4;d;e;s;open door;s;open door;s;w` (14 rooms). A barred door on the way: you need PASS DOOR. GAIN: draconian, mage elemental, scribe. PRACTICE: acid breath, fire breath, frost breath, gas breath, lightning breath, cone of cold, blizzard, water burst, geyser, dust devil, vortex, meteor swarm, sunray, icicle, scribe.

## Where are the mage guild trainers for other classes in the University of Magic (Chamis, Creole, Kilar, Diemos)

In the University of Magic (WALKTO UNIVERSITY). Chamis, Creole and Kilar
teach members of the mage guild who are not mages (a warrior in the mage
guild, say). Diemos teaches any member. Routes start at the Oak Tree Square.

- **Chamis the master charmer**: WALKTO CHAMIS, or `r n 2;r w 2;r n 4;u;w;open door;n` (11 rooms). GAIN: guild protective, guild transportation. PRACTICE: cancellation, dispel magic, protection evil, sanctuary, shield, stone skin, fly, gate, pass door, summon, teleport. TRAIN too.
- **Creole the magician**: WALKTO CREOLE, or `r n 2;r w 2;r n 3;r e 2;open door;u` (10 rooms). GAIN: guild beguiling, guild enhancement. PRACTICE: charm person, sleep, invis, giant strength, haste, infravision, slow, mana convert. TRAIN too.
- **Kilar the mad magician**: WALKTO KILAR, or `r n 2;r w 2;r n 4;d;e;s;open door;s` (12 rooms). GAIN: guild combat, guild elemental, guild maladictions. PRACTICE: colour spray, fireball, shocking grasp, icicle, water burst, dust devil, sunray, blindness, curse, energy drain, poison, weaken.
- **Diemos the librarian**: WALKTO DIEMOS, or `r n 2;r w 2;r n 4;r u 2;s` (11 rooms). GAIN: detection, weather, meditation, staves, wands, dodge, second attack. PRACTICE: detect evil, detect hidden, detect invis, detect magic, detect poison, identify, know alignment, locate object, detect good, detect traps, call lightning, control weather, faerie fire, faerie fog, lightning bolt, meditation, dodge, staves, wands, second attack. TRAIN too.

## Where are the cleric guild trainers for full clerics in the Temple of Breas (Dominic, Eriak, Tempora)

In the Temple of Breas, the cleric guild hall (WALKTO BREAS). These three
teach only clerics who are in the cleric guild. Routes start at the Oak Tree
Square.

- **Dominic the master of ceremonies**: WALKTO DOMINIC, or `r w 6;r n 4;open door;r n 2;w;open door;n` (14 rooms). GAIN: attack, healing, cleric protective, second attack. PRACTICE: demonfire, dispel evil, dispel good, earthquake, flamestrike, heat metal, spiritual hammer, cancellation, dispel magic, protection evil, sanctuary, shield, stone skin, mass sanctuary, major globe, rope trick, cure light, cure serious, cure critical, heal, mass healing, second attack, divine intervention. TRAIN too.
- **Eriak the crypt thing**: WALKTO ERIAK, or `r w 6;r n 2;e;open door;r e 2;open trapdoor;d` (12 rooms). GAIN: harmful, cleric maladictions, cleric transportation. PRACTICE: blindness, curse, energy drain, plague, poison, weaken, maze, cause critical, cause light, cause serious, harm, fly, gate, pass door, summon, teleport, word of recall, portal, haven.
- **Tempora the high priestess**: WALKTO TEMPORA, or `r w 6;r n 4;open door;r n 3` (13 rooms). GAIN: cleric elemental, benedictions, concoct. PRACTICE: icicle, cone of cold, water burst, geyser, dust devil, vortex, sunray, bless, calm, frenzy, holy word, remove curse, aid, mana convert, raise dead, concoct, fire shield, frost shield. TRAIN too.

## Where are the cleric guild trainers for other classes in the Temple of Breas (Fredar, Grill, Lunk)

In the Temple of Breas (WALKTO BREAS). These three teach members of the
cleric guild who are not clerics. Routes start at the Oak Tree Square.

- **Fredar the hero of breas**: WALKTO FREDAR, or `r w 6;r n 4` (10 rooms). GAIN: guild transportation, guild attack, second attack, shield block. PRACTICE: fly, gate, pass door, summon, teleport, demonfire, dispel evil, dispel good, flamestrike, spiritual hammer, second attack, shield block. TRAIN too.
- **Grill the missionary of breas**: WALKTO GRILL, or `r w 6;r n 3` (9 rooms). GAIN: guild healing, guild benedictions, guild maladictions. PRACTICE: cure light, cure serious, cure critical, heal, bless, calm, mana convert, remove curse, aid, holy word, blindness, curse, energy drain, poison, weaken, charm person, sleep, invis. TRAIN too.
- **Lunk the gardener**: WALKTO LUNK, or `r w 6;r n 2;e;r n 6;open door;e` (16 rooms). GAIN: guild elemental, guild harmful, guild protective. PRACTICE: icicle, water burst, dust devil, sunray, cause critical, cause light, cause serious, cancellation, dispel magic, protection evil, sanctuary, shield, stone skin. TRAIN too.

## Where are the cleric guild trainers for any member in the Temple of Breas (Silius, Qualo)

In the Temple of Breas (WALKTO BREAS). Silius and Qualo teach any member of
the cleric guild; a stat trainer stands by Silius at the Cherry Tree. Routes
start at the Oak Tree Square.

- **Silius the convert magician**: WALKTO SILIUS, or `r w 6;r n 3;w;r n 6;w` (17 rooms). GAIN: detection, creation, weather, meditation, wands, staves. PRACTICE: continual light, create food, create spring, create water, call lightning, control weather, faerie fire, faerie fog, lightning bolt, detect evil, detect hidden, detect invis, detect magic, detect poison, identify, know alignment, locate object, detect good, detect traps, meditation, wands, staves. TRAIN too.
- **Qualo the healer**: WALKTO QUALO, or `r w 6;r n 4;open door;r n 2;w` (13 rooms). GAIN: curative, dodge. PRACTICE: cure blindness, cure disease, cure poison, cure nightmare, dodge, resurrection. TRAIN too.
- **Guildmaster (at the Cherry Tree)**: WALKTO GUILDMASTER TEMPLE, or `r w 6;r n 3;w;r n 6;w` (17 rooms). TRAIN only (stats, hit points, mana).

## Where are the thief guild trainers in the House of Thieves (Mizry, Ni Hi, Quickfingers, Picky, Stout, Suma, Warder)

In the House of Thieves, the thief guild hall off River Road (WALKTO
THIEVES). Mizry teaches only thieves in the thief guild; the rest teach any
member. Routes start at the Oak Tree Square.

- **Mizry the assassin**: WALKTO MIZRY, or `r e 3;s;e;s;r e 2;n;open door;r n 2;e;r n 2;w;open door;n;open secret;d;open door;e;s` (19 rooms). GAIN and PRACTICE: fatality, stealth, dual wield, track.
- **Ni Hi the ninja master**: WALKTO NI HI, or `r e 3;s;e;s;r e 2;n;open door;r n 2;e;open door;s` (13 rooms). GAIN and PRACTICE: dirt kicking, second attack, trip, backstab. TRAIN too.
- **Quickfingers the pickpocket**: WALKTO QUICKFINGERS, or `r e 3;s;e;s;r e 2;n;open door;r n 2;open door;w` (12 rooms). GAIN and PRACTICE: steal, peek, search, aggrostab. TRAIN too.
- **Picky the locksmith**: WALKTO PICKY, or `r e 3;s;e;s;r e 2;n;open door;r n 2;open door;n` (12 rooms). GAIN and PRACTICE: pick lock. TRAIN too.
- **Stout the Fence**: WALKTO STOUT, or `r e 3;s;e;s;r e 2;n;open door;r n 2;u` (12 rooms). GAIN and PRACTICE: parry, lore. TRAIN too.
- **Suma the chef**: WALKTO SUMA, or `r e 3;s;e;s;r e 2;n;open door;r n 2;e;open door;e;s` (14 rooms). GAIN and PRACTICE: haggle, sleight of hand, dodge.
- **Warder the nightmaster**: WALKTO WARDER, or `r e 3;s;e;s;r e 2;n;open door;r n 2;e;r n 2;w;open door;w` (16 rooms). GAIN and PRACTICE: hide, sneak, listen at door. TRAIN too.

## Where are the warrior guild trainers in the Citadel of War (Vladamir, Geko, Dolonar, Breark)

In the Citadel of War, the warrior guild hall off Battle Road (WALKTO
CITADEL). Vladamir teaches only warriors in the warrior guild; Geko, Dolonar
and Breark teach any member. Routes start at the Oak Tree Square.

- **Vladamir the veteran**: WALKTO VLADAMIR, or `r e 7;r n 5;open door;n;e;u;n;r w 2;open door;w` (19 rooms). GAIN and PRACTICE: destruction, third attack, door bash, smite. Also PRACTICE: heroic grip. TRAIN too.
- **Geko the gladiator**: WALKTO GEKO, or `r e 7;r n 4` (11 rooms). GAIN and PRACTICE: bash, berserk, dirt kicking, dodge, shield block. TRAIN too.
- **Dolonar the blacksmith**: WALKTO DOLONAR, or `r e 7;r n 3;w;n;w` (13 rooms). GAIN and PRACTICE: disarm, dodge, enhanced damage, rescue, parry. Also PRACTICE: heroic grip. TRAIN too.
- **Breark the troll**: WALKTO BREARK, or `r e 7;r n 3;w;open door;w;u` (13 rooms). GAIN and PRACTICE: hand to hand, kick, second attack, fast healing, danger sense. Also PRACTICE: heroic grip.

## Where are the monk guild trainers in the Palm of the Creator (Silent Master, Master of Movement, Grand Monk)

In the Palm of the Creator, the monk guild hall (WALKTO PALM): `r w 6;r s 4`
from the Oak Tree Square. Only monks may enter, and these teach monks only.

- **The Silent Master**: WALKTO SILENT MASTER, or `r w 6;r s 4;e` (12 rooms). GAIN and PRACTICE: nerve damage, steel fist, stunning blow, fast healing, hand to hand, kick, dodge, parry, dirt kicking, enhanced damage, provoke, still mind. Also PRACTICE: trip. TRAIN too.
- **The Master of Movement**: WALKTO MASTER OF MOVEMENT, or `r w 6;r s 4;w` (12 rooms). GAIN and PRACTICE: blinding fists, crane dance, fists of fury, herbal brewing, iron skin, levitate, disarm, meditation, second attack, bash. TRAIN too.
- **The Grand Monk**: WALKTO GRAND MONK, or `r w 6;r s 4;n` (12 rooms). TRAIN only (stats, hit points, mana).

## Where are the necromancer guild trainers in the Morgue of Dresden (Necro Guild Master, Soul Trapper, Undead Spirit, Marilith)

In the Morgue of Dresden, the necro guild hall (WALKTO MORGUE): `r s 6;r w
2;r n 2` from the Oak Tree Square. Only necromancers may enter, and these teach
necromancers only.

- **Necro Guild Master**: WALKTO NECRO GUILD MASTER, or `r s 6;r w 2;r n 5` (13 rooms). GAIN: necromancy, necro maladictions, corpse craft. PRACTICE: armor, embalm, skeletal hands, vampiric touch, evil eye, animate parts, curse, poison, tentacles, cause light, chill touch, butcher, bewitch weapon, neutrality field, shock sphere, remove curse, plague, maze, weaken, blindness, cause serious, corpse burst. TRAIN too.
- **Soul Trapper**: WALKTO SOUL TRAPPER, or `r s 6;r w 2;r n 3` (11 rooms). GAIN: life & undeath, necro protective, wands. PRACTICE: create skeleton, create wraith, create vampire, energy drain, raise dead, trap the soul, haven, shield, shroud, sanctuary, major globe, rope trick, ghostly presence, cancellation, wands. TRAIN too.
- **Undead Spirit**: WALKTO UNDEAD SPIRIT, or `r s 6;r w 2;r n 2;e;open east;e;open down;d;e;d;open east;e` (16 rooms). GAIN: necro transportation, scrolls, scribe. PRACTICE: fly, pass door, earth travel, scrolls, scribe. TRAIN too.
- **Marilith**: WALKTO MARILITH, or `r s 6;r w 2;r n 2;e;open east;e;open down;d;e;r n 2;open north;n` (17 rooms). GAIN: necro elemental, necro enhancement, concoct. PRACTICE: icicle, cone of cold, moonbeam, dust devil, vortex, infravision, mana convert, death shroud, force sword, concoct. TRAIN too.
- **Necromantic Warrior**: WALKTO NECROMANTIC WARRIOR, or `r s 6;r w 2;r n 2;w` (11 rooms). GAIN and PRACTICE: dodge, meditation, staves. TRAIN too.

## Where are the class guildmasters in Dresden town: Gioli (mage), David (cleric), Tia (thief), Kalak (warrior)

Each teaches its own class, whatever guild you are in, and stands in the
streets of Dresden, not in a guild hall. Routes start at the Oak Tree Square.

- **Gioli the magician**: WALKTO GIOLI, or `r n 2;r w 3` (5 rooms). Corner of Wizards Way and Magic Street. For mages only. GAIN: night vision, spellguard. PRACTICE: magic missile, chill touch, detect invis, refresh, armor, fly, faerie fire, giant strength, burning hands, shield, identify, lightning bolt, wands, scrolls, infravision, mana ward. TRAIN too.
- **David the missionary of Devota**: WALKTO DAVID, or `r w 4` (4 rooms). Temple Boulevard. For clerics only. GAIN: night vision, mending, warding, angelic watch. PRACTICE: detect evil, detect good, cure light, cause light, cure serious, bless, refresh, armor, scrolls, staves, spiritual hammer, flamestrike, locate object, infravision, resurrection, renewal, aegis, guardian angel. TRAIN too.
- **Tia the ninja master**: WALKTO TIA, or `r e 3;s;e` (5 rooms). River Road. For thieves only. GAIN: night vision, hamstring, circle, throat jab, tumble, smokecraft. PRACTICE: backstab, sneak, pick lock, steal, search, hide, infravision, hamstring, circle, throat jab, tumble, smoke cloud. TRAIN too.
- **Kalak the dwarven blacksmith**: WALKTO KALAK, or `r n 4;r e 4` (8 rooms). The Smithy. For warriors only. GAIN: night vision, provoke, hamstring, sweeping strike, bulwark, headsman's blow, war cry, throat jab. PRACTICE: shield block, parry, kick, rescue, disarm, infravision, provoke, hamstring, sweeping strike, bulwark, headsman's blow, war cry, throat jab. TRAIN too.

## Where are the trainers for every class in Dresden: Rakar, Seraloi, Jazair, Dawn, Vesper, Fingers, Maliki

These teach anyone, of any class or guild. Routes start at the Oak Tree
Square.

- **Rakar the weaponsmaster**: WALKTO RAKAR, or `w` (1 room). Western Oak Tree Square. GAIN and PRACTICE: archery, shove, despair. Also PRACTICE: axe, dagger, flail, mace, polearm, spear, sword, whip. TRAIN too.
- **Seraloi, the lost**: WALKTO SERALOI, or `u` (1 room). Climbing the oak. GAIN and PRACTICE: ride. TRAIN too.
- **Jazair the merchant**: WALKTO JAZAIR, or `r n 2;e;n` (4 rooms). A nomad's tent. GAIN and PRACTICE: shove. Also PRACTICE: bash.
- **Dawn the Wand Maker**: WALKTO DAWN, or `r n 2;r w 2;n` (5 rooms). Outside the doors to the University of Magic. GAIN: arcane studies, scribe. PRACTICE: wands, staves, scrolls, scribe, earthquake, plague, harm, major globe, vortex. TRAIN too.
- **Vesper the illusionist**: WALKTO VESPER, or `r n 2;r e 4;n;e;n` (9 rooms). The Dark Alley. GAIN: trickery. PRACTICE: ventriloquate, lure, disguise, smoke cloud. TRAIN too.
- **Fingers the shopkeeper**: WALKTO FINGERS, or `r n 4;r e 2;n` (7 rooms). The Trinket Shop. PRACTICE: sneak, hide, recall.
- **Maliki**: WALKTO MALIKI, or `r n 4;r w 2;n` (7 rooms). Maliki's Wands and Things. TRAIN only (stats, hit points, mana).

## Where is Freddy the training guru (hero abilities)

Freddy Krugar, the training guru, is in the Chamber of Training in the Hall
of Heroes under the great oak: WALKTO GURU (or FREDDY), or `d;n;e` (3 rooms)
from the Oak Tree Square. The Hall's inner rooms admit heroes only (level 51
and up), and he refuses GAIN and PRACTICE of his abilities below level 51.

- **Freddy**: WALKTO GURU, or `d;n;e` (3 rooms). GAIN and PRACTICE: frozen tomb, vanish, divine refuge, feign death, soul exchange, intimidating roar, last stand, spellsurge, hymn of renewal, shadow dance, bladestorm, touch of karma, seven-sided strike, army of the dead, heroism. TRAIN too.

## Where are the Mud School trainers and Salir the Monk on the Astral Plane

Routes start at the Oak Tree Square.

- **Adept of Eclipse**: WALKTO ADEPT OF ECLIPSE, or `r s 2;r w 3;u;n;w` (8 rooms). Eclipse's Training Room, Mud School. TRAIN only (stats, hit points, mana).
- **Adept of Soulcrusher**: WALKTO SOULCRUSHER, or `r s 2;r w 3;u;n;e` (8 rooms). Soulcrusher's Guild Room, Mud School. Practises anyone in the basics. PRACTICE: magic missile, chill touch, detect invis, fly, faerie fire, giant strength, scrolls, burning hands, wands, sleep, detect evil, detect good, cure light, cause light, bless, refresh, armor, staves, dodge, recall, sneak, pick lock, steal, search, backstab, shield block, parry, rescue, sword, mace, dagger, hand to hand, kick, trip.
- **Salir the Monk**: WALKTO SALIR, or `r w 7;open gate;w;r n 3;r e 2;r n 2;r u 7;n;open gate;r n 2;d;n;u;n;u;w;open west;r w 2;open up;r u 2;open up;u` (36 rooms). Study of the Sage, the Astral Plane. Practises the psionic powers to those who have them; sells nothing. PRACTICE: astral walk, clairvoyance, confuse, ego whip, mindbar, mindblast, nightmare, project, psionic armor, psychic shield, shift, telekinesis, torment, transfusion, mind leech, enervate, pyrotechnics, psychic scream, dominate mind, psionic storm, ascendance.

## Where can I TRAIN stats outside Dresden (New Thalos, Midgaard, Emerald Forest, Prison)

TRAIN spends training sessions on an attribute, hit points or mana, at any
trainer. Nearly every guildmaster on this page also trains; these only train.
Routes start at the Oak Tree Square.

- **Guildmaster, Tournament and Practice Yard, New Thalos**: WALKTO TOURNAMENT, or `r e 8;open gate;r e 13;open gate;e;r s 2;e` (25 rooms). TRAIN only (stats, hit points, mana).
- **Guildmaster, Cleric's Sanctum, New Thalos**: WALKTO SANCTUM, or `r e 8;open gate;r e 13;open gate;r e 2;r n 3;w;r s 2;d` (30 rooms). TRAIN only (stats, hit points, mana).
- **Guildmaster, The Secret Yard, New Thalos**: WALKTO SECRET YARD, or `r e 8;open gate;r e 13;open gate;r e 10;s;open secret;e;s;d` (35 rooms). TRAIN only (stats, hit points, mana).
- **Guildmaster, The Mage's Laboratory, New Thalos**: WALKTO LABORATORY, or `r e 8;open gate;r e 13;open gate;r e 12;r n 2;w;u` (37 rooms). TRAIN only (stats, hit points, mana).
- **Pirate, the Levee, Ruins of Midgaard**: WALKTO PIRATE, or `r w 7;open gate;r w 8;r s 2;w;s;w;s;r w 2;r s 2;r w 4;n` (30 rooms). TRAIN only (stats, hit points, mana).
- **Ancient Ranger Lord, the Woodkeepers' Outpost, Emerald Forest**: WALKTO RANGER LORD, or `r s 6;open gate;r s 3;w;s;open secret;w;r u 2;r s 2;w;s;r e 2` (20 rooms). TRAIN only (stats, hit points, mana).
- **Muslim Cleric, the Cleric's Hold, the Prison**: WALKTO MUSLIM CLERIC, or `r e 8;open gate;r e 2;r n 2;unlock gate;open gate;r n 7;open up;u` (20 rooms). Needs the Prison's gate key. TRAIN only (stats, hit points, mana).

In Dresden, Maliki and the Grand Monk (monks only) train and teach nothing; in
Mud School, the Adept of Eclipse.

## How do I get to areas close to the Oak Tree Square (2 to 12 rooms away)

Dresden, the city around the square, has no route of its own. Walking routes from the centre of the Oak Tree Square; WALKTO <area name> walks it for you. Rooms is the walk's length, not difficulty; levels are the rough guide the AREAS list gives.

- The Dungeons (ToC): 2 rooms, all levels, `d;e`
- Training Dummy Yard (ToC): 2 rooms, all levels, `d;s`
- Limbo (Diku): 6 rooms, `r s 5;e`
- Mud School (Hatchet): 6 rooms, levels 1-5, `r s 2;r w 3;u`
- Social Club (KasChel): 6 rooms, all levels, `r w 5;s`
- The Lucky Dragon Casino (Graves): 6 rooms, levels 20-60, `r n 2;r e 3;s`
- Continental Drift (Graves): 7 rooms, all levels, `r s 2;r w 3;u;w`
- Arena of ole Midgaard (Klute): 8 rooms, levels 1-51, `r w 5;n;w;n`
- Froboz Factory (CAW): 8 rooms, levels 1-8, `r s 2;r w 3;u;e;enter mouth`
- Miden'nir (Copper): 8 rooms, levels 5-15, `r s 6;open gate;r s 2`
- Smurf Village (Generic): 8 rooms, levels 1-10, `r s 2;r w 3;u;w;enter berry`
- Gangland (Raff): 9 rooms, levels 5-15, `r e 3;s;e;s;r e 3`
- Haon Dor (Diku): 9 rooms, levels 5-10, `r w 7;open gate;r w 2`
- Strange Campus (CAW/SC): 9 rooms, levels 15-35, `r s 2;r w 3;r u 3;enter portal`
- The Chessboard (Aten): 9 rooms, levels 2-15, `r s 2;r w 3;r u 3;n`
- Mob Factory (PinkF): 10 rooms, levels 5-15, `r n 2;r e 4;n;e;n;e`
- Sewer (Diku): 11 rooms, levels 5-30, `r n 2;r e 4;n;e;r n 2;open down;d`
- The Prison (Flar): 11 rooms, levels 5-50, `r e 8;open gate;r e 2;n`
- Moria (Alfa): 12 rooms, levels 5-15, `r s 6;open gate;r s 2;r e 2;r n 2`
- Thalos (Drkside): 12 rooms, levels 10-25, `r e 8;open gate;r e 3;s`
- The Emerald Forest (FeaR): 12 rooms, levels 10-50, `r s 6;open gate;r s 3;w;s;open secret;w`
- The Rats Lair (Hatchet): 12 rooms, levels 2-10, `r e 3;s;e;s;r e 2;s;w;open down;r d 2`
- Werith's Wayhouse (CAW/SC): 12 rooms, levels 5-30, `r w 7;open gate;r w 3;r s 2`

## How do I get to areas 13 to 20 rooms from the Oak Tree Square

Walking routes from the centre of the Oak Tree Square; WALKTO <area name> walks it for you. Rooms is the walk's length, not difficulty; levels are the rough guide the AREAS list gives.

- Coven (Lok): 13 rooms, levels 25-35, `r w 7;open gate;r w 5;n`
- Troll Den (Merc): 13 rooms, levels 10-15, `r s 6;open gate;r s 5;d;s`
- Holy Grove (Alfa): 14 rooms, levels 5-20, `r e 8;open gate;e;r n 3;r e 2`
- Plains of the North (Copper): 14 rooms, levels 1-20, `r w 7;open gate;w;r n 3;r e 2;n`
- The Ashen Wastes (Graves): 14 rooms, hero levels (51+), `r e 8;open gate;r e 3;s;se;e`
- Azeroth (Crane): 15 rooms, levels 15-60, `r s 6;open gate;r s 3;w;r s 5`
- Gnome Village (Vougon): 15 rooms, levels 5-15, `r e 8;open gate;r e 5;s;e`
- Sands of Sorrow (Anon): 15 rooms, levels 15-25, `r e 3;s;e;s;r e 2;s;e;r s 2;r e 3`
- The Shire (Poohb): 15 rooms, levels 5-35, `r e 8;open gate;r e 5;r n 2`
- Fire Newts (DAWS): 16 rooms, levels 5-15, `r e 8;open gate;r e 3;s;se;ne;e;se`
- The Astral Plane (Andi): 17 rooms, levels 15-35, `r w 7;open gate;w;r n 3;r e 2;r n 2;r u 2`
- The Glitter Palace (Morgan): 17 rooms, levels 10-60, `r e 8;open gate;r e 3;r n 2;nw;w;s;enter portal`
- The Underdark (Trin): 17 rooms, levels 10-23, `r n 2;r e 4;n;e;r n 2;open down;d;w;d;w;n;w;open ozone;d`
- Assassins Guild (Graves): 20 rooms, levels 45-60, `r w 7;open gate;r w 10;r n 3`
- Hyrule (Killum): 20 rooms, levels 1-70, `r s 2;r w 3;r u 3;enter portal;r e 4;r n 4;r e 2;enter cabinet`
- Old Thalos (Kahn): 20 rooms, levels 1-30, `r e 8;open gate;e;r n 3;r e 4;n;r e 2;n`
- the Upper Argo (Morgan): 20 rooms, levels 30-44, `r w 7;open gate;w;r n 3;r e 2;r n 7`

## How do I get to areas 21 to 24 rooms from the Oak Tree Square

Walking routes from the centre of the Oak Tree Square; WALKTO <area name> walks it for you. Rooms is the walk's length, not difficulty; levels are the rough guide the AREAS list gives.

- Crystalmir Lake (Strahd): 21 rooms, levels 5-45, `r w 7;open gate;r w 4;r s 2;e;s;e;r s 2;w;s;d`
- New Thalos (Anon): 21 rooms, levels 10-35, `r e 8;open gate;r e 13`
- The Tombs of Tarin (Unknown): 21 rooms, levels 30-55, `r w 7;open gate;r w 10;r n 2;r w 2`
- Drow City (Drkside): 22 rooms, levels 15-25, `r n 2;r e 4;n;e;r n 2;open down;d;w;d;w;n;w;open ozone;d;r e 5`
- Dwarven Kingdom (Anon): 22 rooms, levels 10-25, `r n 2;r e 4;n;e;r n 2;open down;d;w;d;w;n;w;open ozone;d;w;r s 3;u`
- Elemental Canyon (Raff): 22 rooms, levels 5-30, `r w 7;open gate;w;r n 3;r e 2;r n 5;r w 2;nw;n`
- Kerofk (CAW): 22 rooms, levels 25-55, `r w 7;open gate;w;r n 3;r e 2;r n 5;r w 2;r n 2`
- Faerie Ring (Lok): 23 rooms, levels 10-15, `r e 8;open gate;r e 5;s;r e 3;r s 6`
- Wyvern's Tower (Tyrst): 23 rooms, levels 10-30, `r e 8;open gate;r e 3;r s 4;r e 2;s;r e 2;d;s;e`
- The Dark Forest (Dazed): 24 rooms, levels 10+, `r w 7;open gate;r w 10;r n 2;r w 2;r s 3`
- The Keep of Mahn-Tor (Chris): 24 rooms, levels 5-35, `r n 2;r e 4;n;e;r n 2;open down;d;w;d;w;n;w;open ozone;d;r w 3;r n 2;r u 2`
- The Land of Oz (Shop): 24 rooms, levels 5-45, `r w 7;open gate;r w 10;s;r w 2;n;w;n;enter portal`
- Town Of Solace (Strahd): 24 rooms, levels 5-35, `r w 7;open gate;r w 4;r s 2;e;s;e;r s 2;w;s;r d 2;w;n`

## How do I get to areas 25 to 28 rooms from the Oak Tree Square

Walking routes from the centre of the Oak Tree Square; WALKTO <area name> walks it for you. Rooms is the walk's length, not difficulty; levels are the rough guide the AREAS list gives.

- Ancalador (CAW): 25 rooms, levels 10-25, `r w 7;open gate;r w 8;r s 2;w;s;e;r s 2;r w 3`
- Arachnos (Mahatma): 25 rooms, levels 15-30, `r w 7;open gate;r w 10;s;r w 2;n;w;r u 3`
- Dwarven Catacombs (Raff): 25 rooms, levels 10-20, `r n 2;r e 4;n;e;r n 2;open down;d;w;d;w;n;w;open ozone;d;w;r s 4;r u 3`
- Gelidia (Shop): 25 rooms, levels 5-25, `r w 7;open gate;w;r n 3;r e 2;r n 8;u;e;u;n`
- Mushroom Grove (Trin): 25 rooms, levels 20+, `r n 2;r e 4;n;e;r n 2;open down;d;w;d;w;n;w;open ozone;d;r w 8`
- Ofcol (Alfa): 26 rooms, all levels, `r w 7;open gate;w;r n 3;r e 2;r n 3;e;r n 2;r e 2;n;e;r n 3`
- Old Marsh (Generic): 26 rooms, levels 15-25, `r w 7;open gate;r w 8;r s 2;w;s;w;s;r w 2;r s 3`
- Valley of the Elves (Hatchet): 26 rooms, levels 5-20, `r e 8;open gate;r e 5;r n 5;r w 6;r n 2`
- Ruins of Midgaard (Drakk): 27 rooms, levels 15+, `r w 7;open gate;r w 8;r s 2;w;s;w;s;r w 2;r s 2;r w 2`
- Glass Fortress (Mahatma): 28 rooms, levels 20-35, `r w 7;open gate;w;r n 3;r e 2;r n 8;u;e;r u 3;r n 2`
- The Great Pyramid (Andi): 28 rooms, levels 5-35, `r e 3;s;e;s;r e 2;s;e;r s 2;r e 14;r s 2`
- The HighLands (Karl): 28 rooms, levels 15-25, `r e 3;s;e;s;r e 2;r s 3;w;n;w;n;w;n;w;s;r w 7;s;d`

## How do I get to areas 29 to 39 rooms from the Oak Tree Square

Walking routes from the centre of the Oak Tree Square; WALKTO <area name> walks it for you. Rooms is the walk's length, not difficulty; levels are the rough guide the AREAS list gives.

- Dragon Tower (Wench): 29 rooms, levels 5-30, `r n 2;r e 4;n;e;r n 2;open down;d;w;d;w;n;w;open ozone;d;r w 3;r n 2;ne;r e 2;se;e;r u 2`
- Dwarven Day Care (Sandman): 29 rooms, levels 1-5, `r e 8;open gate;r e 3;r s 4;r e 2;s;r e 2;d;r n 3;e;s;e;r s 2`
- High Tower of Sorcery (Anon): 29 rooms, levels 10-30, `r w 7;open gate;r w 8;r s 2;w;s;w;s;r w 2;r s 2;w;sw;w;n`
- Rome (Onivel): 29 rooms, levels 8-40, `r w 7;open gate;w;r n 3;r e 2;r n 3;e;r n 2;r e 4;r s 6`
- Olympus (Generic): 32 rooms, levels 5-50, `r w 7;open gate;r w 10;s;r w 2;r s 2;w;s;r w 3;n;w;n;nw;n`
- Galaxy (Doctor): 33 rooms, levels 20-30, `r w 7;open gate;r w 8;r s 2;w;s;w;s;r w 2;r s 2;w;sw;w;r n 3;r e 2`
- Ultima (Casret): 34 rooms, levels 5-50, `r w 7;open gate;r w 8;r s 2;w;s;w;s;r w 2;r s 2;w;sw;w;r n 5;enter red`
- Forsaken Clanhall (Kyrus): 35 rooms, `r n 2;r e 4;n;e;r n 2;open down;d;w;d;w;n;w;open ozone;d;r e 6;open north;n;d;r n 2;u;n;d;open north;n;e;n;open down;d;n`
- The Abandoned Cathedral (CAW): 35 rooms, levels 9-45, `r e 8;open gate;e;r n 3;r e 4;n;r e 2;n;e;s;r w 2;s;r w 3;open gate;r w 4;r n 2;e`
- The Lonely Mountain (Graves): 35 rooms, hero levels (51+), `r w 7;open gate;r w 10;s;r w 2;r s 2;w;s;r w 3;n;w;n;nw;r w 2;nw;n`
- Camelot (Lok): 37 rooms, levels 25-52, `r w 7;open gate;r w 8;r s 2;w;s;w;s;r w 2;r s 5;r e 2;s;e;s;r w 2;n;w`
- Korzath's Fortress (Haze): 39 rooms, levels 5-50, `r e 8;open gate;r e 13;open gate;r e 6;r n 6;open gate;r n 6`
- Tritia (BB): 39 rooms, levels 25-50, `r w 7;open gate;r w 8;r s 2;w;s;w;s;r w 2;r s 2;r w 4;r n 2;r w 2;r s 3;r w 3`

## How do I get to areas 40 to 61 rooms from the Oak Tree Square

Walking routes from the centre of the Oak Tree Square; WALKTO <area name> walks it for you. Rooms is the walk's length, not difficulty; levels are the rough guide the AREAS list gives.

- City Of LUD (Haze): 40 rooms, hero levels (51+), `r w 7;open gate;r w 8;r s 2;w;s;w;s;r w 2;r s 2;r w 4;r n 2;r w 2;r s 3;r w 3;n`
- Redferne's Residence (Diku): 40 rooms, levels 20-30, `r w 7;open gate;w;r n 3;r e 2;r n 3;e;r n 2;r e 2;n;e;r n 4;r e 5;open east;r e 4;s;r u 3`
- Mega-City One (Glop): 41 rooms, levels 5-35, `r w 7;open gate;w;r n 3;r e 2;r n 5;r w 2;nw;n;r u 4;n;d;n;w;r n 4;w;r n 2;e;u;n;enter portal`
- Mid-World (Haze): 41 rooms, levels 15+, `r w 7;open gate;r w 8;r s 2;w;s;w;s;r w 2;r s 2;r w 4;r n 2;r w 2;r s 3;r w 3;n;jump jagged`
- Pirate Ship (Lance): 41 rooms, levels 35-60, `r e 8;open gate;r e 13;open gate;r e 12;open gate;r e 6;r n 2`
- Voyage Across Sea (Haze): 41 rooms, levels 10-25, `r e 8;open gate;r e 13;open gate;r e 12;open gate;r e 6;n;e`
- Battleground (Haze): 43 rooms, hero levels (51+), `r e 8;open gate;r e 13;open gate;r e 6;r n 6;open gate;r n 9;n` (a barred door: needs PASS DOOR)
- The Ice Keep (Shop): 43 rooms, levels 15-55, `r w 7;open gate;w;r n 3;r e 2;r n 8;u;e;u;n;open north;r n 2;e;ne;r n 2;nw;r n 2;r e 2;ne;r n 4;open north;r n 2`
- Dylan's Area (DAWS): 44 rooms, levels 15-25, `r w 7;open gate;w;r n 3;r e 2;r n 3;e;r n 2;r e 2;n;e;r n 4;r e 5;open east;r e 4;s;r u 6;s`
- Sea of Serenity (Eclipse): 50 rooms, levels 35-50, `r e 8;open gate;r e 13;open gate;r e 6;r s 5;d;r w 13;r n 4`
- Descent to Hell (Strahd): 61 rooms, levels 30-50, `r w 7;open gate;w;r n 3;r e 2;r n 3;e;r n 2;r e 2;n;e;r n 4;r e 5;open east;r e 4;s;r u 6;s;u;e;n;d;n;w;r n 3;r w 2;d;s;climb rope;r s 2;enter pool`

## How do I get to the farthest areas (65 to 121 rooms from the Oak Tree Square)

Walking routes from the centre of the Oak Tree Square; WALKTO <area name> walks it for you. Rooms is the walk's length, not difficulty; levels are the rough guide the AREAS list gives.

- The Abyss (Anon): 65 rooms, levels 30-50, `r w 7;open gate;w;r n 3;r e 2;r n 3;e;r n 2;r e 2;n;e;r n 4;r e 5;open east;r e 4;s;r u 6;s;u;e;n;d;n;w;r n 3;r w 2;d;s;climb rope;r s 2;enter pool;w;d;w;d`
- Valhalla (Elrond): 121 rooms, levels 51-70, `r w 7;open gate;w;r n 3;r e 2;r n 3;e;r n 2;r e 2;n;e;r n 4;r e 5;open east;r e 4;s;r u 6;s;u;e;n;d;n;w;r n 3;r w 2;d;s;climb rope;r s 2;enter pool;w;d;w;open gates;r w 5;r d 2;e;s;r e 2;n;r e 2;s;r e 2;n;e;r d 2;s;w;n;r w 2;s;r w 4;n;r w 2;r d 2;r e 2;s;open door;e;n;e;open freezer;r e 2;s;e;n;e;open door;e;r s 2;r d 4;open CLOSED;r u 2`
