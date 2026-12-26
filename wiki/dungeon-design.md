# Dungeons: Diablo-style random dungeons -- design (2026-12-01)

**Status:** This is the owner-approved design for Times of Chaos's random dungeons. **Wave A is built (2026-12-02), switched off at launch**: phase 0 and the core of phase 1 -- the DUNGEON commands, Normal mode, floors made on arrival from a seed, one-way stairs, collapse, the saved-room and corpse rules, experience with the cap, quest points with the daily cap, the first-tier achievements, live tuning with the overrides file, the staff commands and log/dungeons.tsv (AGENTS.md, "Dungeons: wave A"). Wave B is built too (2026-12-02, behind the same switch): loot, gems, sockets and the jeweler (AGENTS.md, "Dungeons: wave B loot and gems"), and COMPARE (tooltip, Diablo compare, one-liners, colour-off and screenreader modes), gear scaling and the per-run detail logs with tools/dungeon_report.py (AGENTS.md, "Dungeons: wave B compare, scaling, logging"). **Phase 2b is built (2026-12-02):** COMBINE and COMBINE ALL, GEMS, SALVAGE and SALVAGE ALL, ADD SOCKET, Mirabel's gem shop and the loot, gem and jeweler achievements (AGENTS.md, "Dungeons phase 2b"); the jeweler's ids (a piece's run number and serial) are shown to staff only. **Phase 2a is built (2026-12-02)**: Hard mode (opens to a character after their first Normal clear), four more themes -- cave, frost (under Mahn-Tor), ember (under the Ashen Wastes) and drowned (a sunken temple), beside the crypt, one drawn per run from its seed by the `themes` row -- the six boss affixes, and party scaling's damage and caps and the section 8 achievements that need them (theme-cave, -frost, -ember, -drowned, theme-all, hard-first, hard-10, solo-hard, fast-hard) (AGENTS.md, "Dungeons phase 2a"). **Phase 3 is built (2026-12-02):** 3a the Mudlet floor maps and the tattered dungeon map (AGENTS.md, "Dungeons phase 3a"); 3b the town portal (DUNGEON PORTAL, rules in section 10), dungeon items in GMCP's Char.Items with the package's quality colours (1.5.22), the web admin's Dungeons page and the Oracle's live dungeon context (AGENTS.md, "Dungeons phase 3b"). **Renown is built (2026-12-02):** Dungeon Marks paid a floor and a run (more for Hard, a party, a Nightmare tier and the day's first run, under a daily cap), Hollis Vane's shop for them, REFORGE at Mirabel's bench and three daily and one weekly bounty a character, all in `src/dungeon_renown.c` and the `renown.*` rows below (AGENTS.md, "Dungeons: Marks, Warden's shop, reforge, bounties"). It brings together every owner ruling through 2026-12-02:
- the command is DUNGEON, and delves pay ordinary quest points at every level, banking them while levelling
- runs are large, rescale floor by floor, and give at most 5 levels a run
- most XP comes from bosses, and ordinary enemies drop gear
- heavy logging with live tuning
- a sixth quality tier (epic), achievements, WoW-style names with ToC flavour, Diablo-style COMPARE, and gems with a jeweler
- loot and gems aim at the class of the character they drop for (2026-12-02, section 5, "Aimed at the receiver's class")
- a signature gem for each class; enemies scaled by the party's gear; a switch, off at launch, to roll lower tiers a level or two low; live tuning kept in a backed-up overrides file, with an optional nightly auto-balancer later (all 2026-12-02)

Every file:line refers to the tree at ~/toc2026-live as read on 2026-12-01. Measured figures come from the local log/ copies (progress.tsv, toc.log); the samples are small and mostly remorted characters.

## 1. What the player sees
- **The command is `DUNGEON`.** The only commands starting "du" are the staff commands `dump` and `duel` (interp.c:410, 506), which mortals never match, so "dun" is unambiguous.
  - No DELVE alias: one word is simpler, and "del" already lands on DELET/DELETE (interp.c:203-204).
  - Player subcommands: `DUNGEON START [hard]`, `JOIN <leader>`, `LEAVE`, `RETURN`, `STATUS`. Bare `DUNGEON` shows status.
- **Who can enter.** Levels 5 to 59, including heroes and remorts. At entry the run level is the highest member's; everyone must be within 5 levels of it (3 below level 20). Groups of 1-4.
- **Where.** Hollis Vane, the Dungeon Warden, and Mirabel Ashgrove, jewel-wright, stand side by side in Dresden near the questmaster.
- **Other rules.** A new run can start at most once every 20 minutes, and not while an AQUEST contract is out.
- **The dungeon grows with you.** Each floor, with its enemies, mini-boss, vaults and (on the last floor) the boss, is generated **when the party first steps onto it**, at the highest member's level at that moment. A party entering at level 10 might meet floors at 10, 11, 12 and 13 and leave at about 14-15.

| Mode | Floors | Rooms per floor | Rooms per run | Typical time | Hard limit |
|---|---|---|---|---|---|
| Normal | 4 | 20-30 | 80-120 | ~45 min | 90 min |
| Hard (+3 levels, +40% enemy HP) | 5 | 20-30 | 100-150 | ~60 min | 110 min |

- **What each floor holds:**
  - About 22 ordinary enemies, 0-4 levels below the floor's level.
  - A mini-boss at the floor's level guarding the stairs down.
  - 1-2 treasure vaults; the key drops from the mini-boss or lies on the floor.
    - **A guardian's key is won by its death (settled 2026-12-02).** "Drops from the mini-boss" means at its death: a live test had a charmed guardian ORDERed to GIVE its key and the vault opened and was looted with the guardian standing. So no mortal charms, dominates or bottles any dungeon creature, STEAL takes nothing from one but coins, and a creature gives, drops or puts away nothing while it lives (`can_drop_obj`). A key lying on the floor is anyone's to pick up, as before.
  - Half the time, a shrine giving a 10-minute buff.
  - 1-2 trapped corridors using the existing trap effects.
  - The last floor ends in the boss chamber.
- **Stairs are one-way.** The floor above is cleared away once nobody is left on it.
- **A run's creatures leave it only by dying (2026-12-02).** Trap the soul bottled guardians and bosses, and the tick took a missing guardian for dead (the stair opened) and a missing boss for slain (the run completed and paid). Now only a death marks a guardian or boss dead; one gone from the world without a kill (a staff PURGE, any route but a death) stands again at its post at the next tick -- a guardian with a new vault key if its run's key went with it -- logged and said on WIZINFO, with nothing opened or paid. Mortals cannot bottle, charm or dominate a dungeon creature, steal from one (coins aside) or Farslay one from outside its run (inside, Farslay is an instant kill like a fatality; a boss takes it as one hard blow). Staff keep PURGE, SLAY, TRANSFER and CLEAR, and `DUNGEON RECOVER <run> [OPEN|FINISH]`: alone it reports the floor and stands a vanished one up; OPEN opens the guardian's stair with no drop, experience or floor quest points (its key left on the floor); FINISH, on the last floor, completes the run with its completion rewards (quest points, achievements; no boss drop) -- the only mode that pays.
- **Leaving.** After the boss dies, a light opens home. `DUNGEON LEAVE` works any time. Recall does not work inside.
- **Death** is an ordinary death. `DUNGEON RETURN` brings you back to the start of the current floor. A corpse on a floor being cleared away is carried down to the current floor's stairs. A wipe means the dungeon collapses in 5 minutes; anything already paid is kept.
- **What others see.** WHERE shows "in a dungeon (Sunken Crypt, floor 2)". No PK inside.
- **Status line:** "Sunken Crypt, floor 2 of 4 at level 12 (14/23 cleared), 61 min left. This run: +1.8 levels (cap 5). Hero: 2,410/7,000 quest points (34%). Best Normal clear: 38 min."

## 2. How a dungeon is generated
**Making and removing rooms at runtime already has a precedent.** Pocket rooms (ROPE TRICK, HAVEN) are allocated, put into the room hash only, and own their exits (magic2.c:5320-5355). When they expire, everyone and everything is moved out, `was_in_room` is fixed, and `extract_room` frees them (update.c:3978-4031, handler.c:4892-4933). Dungeons copy this exactly.

**Room numbers and memory.**
- Reserve **40000-59999** for runtime rooms. No area file uses anything above vnum 32378.
- Each run takes a 160-vnum slot, so **125 runs at once**. Templates go in **39800-39999** (200 vnums: 70 gems need the room) in a new `area/dungeon.are`: about 17 item templates (one is the monks' fist wraps), 70 gems, mob templates and the entrance hall.
- Sizes measured by compiling `sizeof` against merc.h outside the tree: room 168 bytes, exit 40, character 1,080, object 296.
- A room is about 0.8 KB with exits and description; only the current floor has enemies (about 30). That is about **150 KB per run**: about 19 MB in the worst case of 125 runs, about 1.5 MB for a typical 10.

**Keep generated rooms out of random travel.** Rooms go into the hash only, never `room_index_link` (db.c:345-353). Otherwise `random_room_where` (db.c:379), which feeds portals, the goblin and the black market, would pick them. They skip `create_room`, so `top_room` and the map cache (maps.c:209) are untouched.

**Layout.**
- Per floor, a grid of 6×6 to 8×8 cells. A randomized depth-first walk carves 20-30 rooms, then 2-4 extra links make loops.
- The stairs go in the room farthest from the entry; dead ends become vaults, shrines or traps. Every floor is checked for reachability.
- Each run has its own generator (xorshift, separate streams for layout, enemies and loot) seeded per run, so a seed reproduces its map, and retuning loot never changes the map.

**Themes** are `area/dungeon/themes/<theme>.dat` (`#NAMES`, `#OPEN`, `#DETAIL`, `#RACES`, `#BOSSNAME`, `#EPITHET`, `#FEATURES`). Boot strings are never freed (db.c:6200-6203).
  - Built (phase 2a): crypt, cave, frost, ember and drowned. A file may also have `#KINDS` (a look must name one), `#NOT` (a look naming one is never used) and `#POSE` (how the boss waits). Each run's theme is drawn from its seed by the `themes` row's weights (0 never comes up); `DUNGEON THEME <name>` (staff) sets the next run's.
  - Five more themes (built 2026-12-02): fungal (caverns under the drow's mushroom forest), forge (a dwarven forge-hold), jungle (a serpent cult's temple), bandit (a robbers' fortress) and void (where the stars went out). Every theme now has `#BOSSES` (`name|epithet|flavour`, 3-5 bosses, the flavour told to the party as the last floor is made; it replaced `#BOSSNAME`/`#EPITHET`, which an older file may still use) and `#UNIQUES` (`words|short|long|ability|line`, 2-3 named creatures a floor holds now and then -- the `uniques` row: chance 10 a floor, at most 2 a run, never one twice; a guardian's strength, experience and drop, but no stair held; a signature spell, burst, drain or frenzy every 3 rounds). Details in AGENTS.md, "Dungeons: five more themes".

**Room flags.** Every room is `ROOM_NO_RECALL` (merc.h:2147) and belongs to one dungeon area, which must be excluded from `achievement_room_counts` (achievements.c:2278) and `quest_area_is_excluded` (quest.c:2228).

**Enemies.**
- The look comes from a pool built at boot from `area/bestiary.dat` (bestiary.c:4-9), keyed by theme race and by level within 10 of the floor. Exclusions as in quest.c:2200-2230, plus Hyrule and holiday creatures.
- Each enemy is created from a **template, never the source vnum**:
  - `create_mobile` counts instances on the prototype (db.c:~4525) and resets stop at that cap (db.c:2753), so cloning a source vnum would stop its home area from repopulating.
  - Quests credit kills by vnum (quest.c:974-1016).
  - The bestiary credits kills by vnum (achievements.c:2071).
- Stats are set after creation, as the training dummy does (dummy.c:645-660):
  - Hit points: `dummy_typical_hp` (dummy.c:381) × role (ordinary 0.8, mini-boss 2.5, boss 6).
  - Damage: Hyrule's `DAMAGE_CURVE` (scripts/build_hyrule_area.py:368).
  - Party scaling per extra member: +40% ordinary HP, +60% boss HP, +1 enemy per room for every 2 extra members. Decided in phase 2a (the design named no damage or cap): +10% damage a member for the guardians and the boss, none for ordinary enemies (`party.dmg`), and each party multiplier capped (`party.cap hp 3 dmg 1.5`). The party is the members in the game when the floor is made.
  - **Gear scaling** (owner, 2026-12-02), so a dungeon stays a fight for a well-geared farmer. At run start and at each floor's generation every member's worn gear is scored with the Gear Finder's model under their own class (the same per-class `gear_item_score` and weights as the loot ceilings), summed over the worn slots, and placed between two marks for their class and level: the **median** world gear (the sum over slots of the median score of the mobile-carried pieces wearable at that level, built at boot with the ceilings) and the **best** (the sum of the ceilings). A member's gear factor is `g = (score - median) / (best - median)`, clamped to 0..1: median gear or worse is 0, best in every slot is 1 (Hyrule's pieces above the ceiling still count as 1). The party's g is the mean of its members'. Enemies on that floor then get `HP × (1 + 0.40 g)` and `damage × (1 + 0.25 g)`, on top of party scaling and Hard mode. `gear_pc_round` and toughness (gear_compare.c:2317) are logged beside it as a check on the model.
  - Gear scaling changes neither XP nor loot: a better-geared party clears as before for the same reward, only it works for it. It is capped (`gearscale` in tuning.dat), so best-in-slot is at most +40% HP and +25% damage.
- **Bosses.** Affixes Extra Strong, Stoneskin, Fire Enchanted, Vampiric, Summoner, Frenzied: one below level 20, two from 20, three from 40. Built in phase 2a, rolled from the seed (`boss.affixes`, `boss.affix.weight`), announced to the party when the last floor is made and shown by DUNGEON STATUS, each use logged (`affix` rows): Extra Strong ×1.3 damage; Stoneskin -4 armour a level and weapons a third less; Fire Enchanted a fire burst on the party every 3 rounds (half a blow); Vampiric a drain of half a blow every 2 rounds, healing what it took; Summoner a creature of the theme every 4 rounds, up to 3, half an ordinary one's hit points, paying and dropping nothing; Frenzied one more blow a round, two below 30% (each an `affix.<name>` row). The volleys of `spec_dungeon_boss` were not built: the affixes act through a round hook in violence_update instead.
  - A new `spec_dungeon_boss` fires volleys like `spec_hyrule_guardian` (special.c:~700).
  - Instant kills count as one hard blow (wiki/hyrule-area.md:1361).

**The band and the gear factor are re-checked at every new floor**; the band as a logged warning only, the gear factor rescaling that floor's enemies. Every reward is a fraction of the member's **own** level, so being carried gains nothing.

**Collapse** happens 10 minutes after the boss falls, 5 after a wipe or the last player leaving, or at the limit. Players and player corpses go to the entrance hall, `was_in_room` is repointed (update.c:3994-3997), and the rooms are freed.

## 3. Experience: bosses carry it, a cap of 5 levels a run
**How levelling costs today.**
- Below 50 every level costs the same: `exp_per_level` = 2000 + class_mult (100-250) + guild (0-250) (skills.c:587-601, const.c:483-510). The next level is at `(level+1) × exp_per_level`. **About 2,300 XP a level from 1 to 50.**
- Hero levels cost 15k (51→52) up to 50k (58→59) (merc.h:368).
- Experience stops at 50 (update.c:758-761) and caps at 54 plus remorts.

**Best spots** (top quartile of base XP per active hour, by area and band, progress.tsv), against dungeons:

| Band | Best areas measured | Top-quartile XP/h | Levels/h | 75% target | Dungeons (4.6 levels a run, 1.2 runs/h) | Dungeons as % of best |
|---|---|---|---|---|---|---|
| 5-19 | mushroom, school | 33,900 | 14.7 | 11.0 lv/h | 5.5 lv/h (the cap decides) | 37% |
| 20-39 | pirate, korzath1 | 53,700 | 23.3 | 17.5 lv/h | 5.5 lv/h (the cap decides) | 24% |
| 40-49 | pirate (one area) | 20,900 | 9.1 | 6.8 lv/h | 5.5 lv/h | 61% |
| 51-59 | korzath2, hyrule, glitter | 11,600 | 0.2-0.6 | 8,700 XP/h | 8,700 XP/h (7,250 a run) | **75%** |

- Below 50 the owner's 5-level cap decides. The budget sits just under it at **4.6 levels a Normal run (4.9 Hard)**, so the cap is a safety net. For heroes the 75% target decides.
- Levelling 10 to 50 purely in dungeons takes about **7.3 hours**, against about 6 hours average in the world (remorted, measured) and about 3 hours at the best spots.

**XP weights (rebalanced Dec 3, 2026):** ordinary enemy 1, mini-boss (guardian) 3, boss 8. Ordinary kills paid about 30 XP each, which felt like nothing (owner: 100+ is what players look for in levelling), so the guardians and the boss give up most of their share to the ordinary kills. One Normal run is 88×1 + 4×3 + 8 = 108 units (110 by the tuning's nominal 90 creatures), so **one unit is about 0.042 of a level** below 50, or **86 XP** for heroes. Hero XP a run went from 7,250 to **9,500** (Hard 8,700 to 11,400), about the best spots' rate, so an ordinary kill at your own level pays well over 100.

| Kill (below 50, as a fraction of your own level) | Normal | XP at 2,300 a level | Hero (51-59) |
|---|---|---|---|
| Ordinary enemy (average of the band; at your own level x1.43) | 0.042 | ~96 (~138 at your level) | ~86 (~124 at your level) |
| Mini-boss | 0.125 | ~290 | ~260 |
| Boss | 0.33 | ~770 | ~690 |
| Whole run | **4.6** (Hard 4.9) | | **9,500** (Hard 11,400) |

Every kill also pays at least **100 XP** (`DUNGEON_XP_KILL_FLOOR`, still under the run's cap), so a creature drawn a few levels under you is never a 12-XP kill.

Before Dec 3, 2026 the weights were 0.2 / 6 / 10 (ordinary ~41 XP below 50, ~28 hero; guardian 0.53 of a level; boss 0.89) and heroes 7,250 a run (Hard 8,700).

**Hard and Nightmare experience (Dec 6, 2026; owner: "increase the default xp in the hard and nightmare dungeons on a reasonable amount").** Hard paid only 4.9 levels a run against Normal's 4.6 (+6.5%) and 11,400 hero XP against 9,500 (+20%), and its budget sat almost on the shared 5-level cap. Now Hard pays **5.75 levels** a run (1.25× Normal) and **13,300** hero XP (1.4×), under a cap of its own, **xp.cap.hard 6.25** (the taper starts at 5.0; Normal keeps xp.cap.levels 5). A Nightmare tier multiplies a kill's experience by **1 + 0.03 × tier, at most 1.3** (`xp.nightmare per 0.03 cap 1.3`), and that run's cap by the same factor (`dungeon.c` `dungeon_xp_factor`, `dungeon_xp_cap`). The kill's gap still takes Hard's and the tier's creature levels off, so a tier pays more only through this capped factor. `tools/dungeon_report.py`'s autotune limits and levels-a-run band follow (Hard 4.4-6.25; Nightmare's band up to 1.3× that).

- Kills at lower levels are weighted by `xp_compute`'s level-gap table (fight.c:4270-4290) and normalised.
- Extra enemies from party scaling share the floor's ordinary-enemy XP, so groups cannot multiply it.
- **The cap is applied smoothly:**
  - No single kill pays more than 1.0 of a level.
  - From 4 levels gained this run, each kill's XP shrinks linearly to nothing at 5.0.
  - Anything beyond, rested XP (fight.c:4207) included, is cut without spending the rested pool, and an `xp-cut` row is logged.
  - Levels apply one at a time through `gain_exp` (update.c:794).

## 4. Loot: six qualities, at the character's own level
**Every drop is rolled at the member's level when it drops**, so it is always wearable and keeps pace as the floors rescale.
- **A switch, off at launch: `loot.level_offset`** (owner, 2026-12-02). When on, junk, common, magic and rare drops roll 1-2 levels below the member (`loot.level_offset  junk 0 common 0 magic 0 rare 0` ships as zeros; e.g. `1 1 2 2`, never below level 1). Epics and legendaries always roll at the member's full level. It exists in case dungeon gear outpaces the world's.
- **What would turn it on.** `tools/dungeon_report.py drift` compares the gear score (the Gear Finder model under each character's class, as gear scaling uses) of dungeon-equipped characters with characters at the same level and class who have not run dungeons, from the run logs' `run` rows and a periodic gear snapshot of everyone online (a `gear` row in log/dungeons.tsv every 30 minutes: uid, level, class, gear score, share of it from dungeon items). Drift over 10% for a band, held for a week, is flagged. The first lever is the rare and epic share of the ceiling (`ceiling` in tuning.dat); the offset switch is the second.

**The ceiling at the item's level, for the receiver's class.** The best piece any mobile carries by reset for that slot and level (the 5- then 10-level window of `black_market_gear_for_level`, blackmarket.c:746-800), **as the receiver's class sees it** (2026-12-02).
- Scored with the Gear Finder's own model (`gear_item_score` and `CLASS_WEIGHTS`, webadmin/server.py) under the class the piece is rolled for, filtered by `bm_sellable` (blackmarket.c:382). `bm_gear_score` stays the black market's. Weapons are also held to Hyrule's average-dice-plus-damroll rule (wiki/hyrule-area.md:403).
- Built at boot like `bm_build_gear` (blackmarket.c:411), one table per class (6 classes × 13 slots × 59 levels); interpolated where a level has nothing in a slot.
- So every share below ("96-104% of the best item at that level") is measured for the class the piece is aimed at; see section 5, "Aimed at the receiver's class".

**Personal and shared drops.** Ordinary enemies drop into their corpse for the group. Mini-boss, vault and boss drops are one roll per eligible member, tagged with `obj->owner`. Who is eligible (settled 2026-12-02): a mini-boss's or the boss's drop goes to the members standing inside the run at the kill, on any floor and link-dead or not; a member out of the game, or up in the warden's hall, gets none. A vault's goes to every member of the run: one out of the game when the floor is made is owed it, and the roll (at their level then) is made into the vault's chest when they come back down (DUNGEON RETURN, or JOIN again). A floor already freed takes its vaults with it, as it does anybody's unclaimed roll; runs do not outlive a reboot, so nothing owed is journalled. Only the owner may take a personal drop until they pick it up; that needs a new clause next to `loot_refusal` (act_obj.c:154-200).

| Quality (colour) | Share of ceiling, gems included | Base roll (before gems) | Affixes | Sockets: weapon / body / head | Other armour | Ring / neck |
|---|---|---|---|---|---|---|
| Junk (grey) | 30-55% | same | 0 | 0 | 0 | 0 |
| Common (white) | 55-72% | 53-70% | 0 | 0-1 | 0-1 | 0 |
| Magic (blue) | 70-82% | 66-78% | 1-2 | 0-1 | 0-1 | 0-1 |
| Rare (yellow) | 82-90% | 78-86% | 3-4 | 0-2 | 0-1 | 0-1 |
| Epic (purple) | 90-96% | 85-91% | 4 | 1-2 (two-handed up to 3) | 1 | 1 |
| Legendary (orange) | 96-104% | 90-98% | 4 + 1 power | 1-3 | 1-2 | 1 |

**Drop rates.**

| Source | Junk | Common | Magic | Rare | Epic | Legendary | Extras |
|---|---|---|---|---|---|---|---|
| Ordinary enemy (25% a kill drops gear; 13% until Dec 5, 2026) | 32 | 40 | 24.6 | 3 | 0.35 | 0.05 | 45% a consumable (10% until Dec 6, 2026; most of them healing and mana draughts, each giving back 30% of the most hit points or mana), normal coin, 1.5% a gem |
| Mini-boss / vault (1 a member) | 20 | 37 | 33 | 8 | 1.7 | 0.3 (from level 10) | 15% / 25% a gem |
| Boss (1 a member) | 0 | 20 | 45 | 26 | 5 (Hard 7) | 4 (Hard 6) | 1 gem guaranteed |

- **Per Normal run per member:** about 1.4 rares, 0.28 epics (one every 3-4 runs) and 0.07 legendaries (one every ~14 runs, ~12 hours). The top tiers stay near the earlier targets; ordinary enemies yield about 11 items a run, mostly junk to magic.
- **Consumables** are existing potions and scrolls chosen by level (cure light/serious/critical, heal at high levels, refresh, identify). Coin is the normal kill wealth (`black_market_kill_value`, blackmarket.c:263).
- **Sale value stays low.** `cost` is 1 kill's worth for junk and common, 2 for magic, 4 for rare, 6 for epic and legendary. Shops price from cost (act_obj.c:5483).
- **Affixes** are drawn by the receiver's class weights (section 5, "Aimed at the receiver's class") and are amounts scaled by item level, rolled at 60/80/90/95-100% of the level's value for magic/rare/epic/legendary, then trimmed to the base-roll ceiling.
  - A legendary's power is detect invisible, detect hidden, infravision or fly, from level 20, chosen for the receiver's class (section 5, "Aimed at the receiver's class"). Never haste or sanctuary.
  - The clover's `CLOVER_RARE_STEP` (merc.h:5065) adds luck; 10 boss kills without a rare guarantee the next.
- **Saving works without a format change.** About 17 affect-less templates (prototype affects apply on top, handler.c:536, 652).
  - `fwrite_obj` saves names, flags, level, cost, values and every object affect (save.c:1903-1935, 1990-2010).
  - `fread_obj` rebuilds through `create_object(idx,-1)` (save.c:5750-5870).
- **Three gotchas:**
  - Create with `create_object(t,-level)`, or the 1999 random affects fire (db.c:4980-5050).
  - Set `level` afterwards, because creation caps it at 52 (db.c:4811).
  - `extra_flags2` is never saved per object, so it must come from the template.
- **Enchanting is refused.** ENCHANT WEAPON/ARMOR on dungeon items would add random affects past the ceiling (magic.c:~2700-2960), so it is refused with a line of its own.
- **Binding.** Legendary and epic items bind on pickup: NODROP plus a check like `hyrule_bound_object` (hyrule.c:748), so remove curse cannot unbind them (magic.c:4739-4806). Rare and below trade freely. Because they bind, epics and legendaries are always aimed wholly at their receiver; only rare and below can be rolled for another class (section 5, "Aimed at the receiver's class").
- **What a piece was aimed at** is part of its history line (below): "made for a thief". SOCKET's check and COMPARE's ceiling line read it.
- **History line.** An extra description with keyword `provenance`: finder, run, floor, date, serial and the class it was made for (`ExDe`, save.c:2018).

**Names: WoW's style, ToC's words.** Word pools live in `area/dungeon/names/` and every name is kept to 36 characters or fewer.
- `quality.dat`: junk prefixes (Battleworn, Rusted, Frayed, Cracked, Moth-eaten) and common prefixes (Fine, Sturdy, Sound, Plain).
- `affixes.dat`: each line is `prefix|suffix word slots apply min@1 max@59 war thf monk cle mage necro`, the last six the class weights (section 5, "Aimed at the receiver's class").
  - Magic prefixes: Grim (damroll), Keen (hitroll), Stout (hit points), Arcane (mana), Warding (armour), Lucky (saves), Superior, Champion's.
  - Stat suffixes: of the Bear (str), Fox (dex), Owl (wis), Sage (int), Ox (con), Boar (str+con), Hawk (dex+hit), the Oak (hit points).
  - ToC suffixes: of Devota (wis+mana), Draga (damroll), Branani (saves), Elestair (mana), Breas (hit points+armour), Valhalla (hit+dam), Mahn-Tor (frost), the Abyss (vampiric), the Wastes (flaming). Devota, Draga, Branani and Elestair are Dresden's gods; Breas has a temple statue; Mahn-Tor, Valhalla, the Abyss and the Ashen Wastes are areas.
- `rare.dat`: first halves (Doom, Grim, Ash, Bone, Storm, Night, Iron, Blood, Gloom, Thorn, Rune, Wrath, Dusk, Grave, Ember, Hollow, Raven, Mire, Oak, Rime) and second halves by slot (weapon -bite/-fang/-reaver/-edge, head -brow/-crown, body -shroud/-mail/-hide, hands -grasp/-grip, feet -stride/-tread, ring -coil/-loop, neck -charm, shield -wall/-ward, about -mantle).
- `epic.dat`: a rare-style name + "of <ToC place or god>".
- `legendary.dat`: about 60 curated names, each with a one-line lore blurb.
- No WoW proper names or near-copies are used.

**Sample names (45):**
- **Junk:** a Battleworn shortsword · a rusted iron helm · a frayed wool cloak · a cracked bone ring · a Moth-eaten jerkin
- **Common:** a Fine longsword · a sturdy oak buckler · a Sound leather belt · a plain silver ring
- **Magic:** a Grim longsword of the Bear · a Keen dagger of the Fox · Stout greaves of the Oak · an Arcane circlet of Elestair · Warding gauntlets of Breas · a Lucky ring of Branani · a Superior mace of Valhalla · Champion's boots of the Hawk
- **Rare:** Doomgrasp gauntlets · Gravebrow, a helm · Emberfang, a dagger · Thornstride boots · Gloomcoil, a ring · Ravenshroud, a robe · Mirewall, a tower shield · Duskreaver, an axe · Runeloop, a band · Hollowmantle, a cloak
- **Epic:** Ironwake of Mahn-Tor · Ashcrown of the Wastes · Stormbite of Draga · Nightward of Devota · Bonecharm of the Abyss · Oakstride of Dresden · Wrathgrip of Valhalla · Rimemantle of Breas
- **Legendary, with lore:**
  - Oakheart, Last Bough of Dresden: "cut from the great oak before the square was paved"
  - Devota's Vigil: "the ring of the Temple's first keeper"
  - The Cold Crown of Mahn-Tor: "still rimed after a thousand thaws"
  - Breas' Unyielding Wall: "it stood where the temple's doors once did"
  - Draga's Red Promise: "a blade that keeps every oath in blood"
  - Elestair's Open Hand: "gloves that gave more than they took"
  - Branani's Long Watch: "an amulet that never sleeps"
  - Shroud of the Ashen King: "his last cloak, still warm"
  - The Abyssal Tithe: "a dagger that collects what is owed"
  - Valhalla's Unfinished Song: "a horn-hilted axe, waiting for its final verse"

## 5. Gems and the jeweler
**Owner ruling (2026-12-01): items never drop with gems in them.** Every generated item drops with its sockets empty. Gems are separate drops, Diablo-style: low grades at low levels, combined into higher grades as a character levels, and moved freely between items (unsocket and resocket).

**What gems are.** Seven types: ruby, sapphire, emerald, topaz, amethyst, diamond, and gloomstone (from the Abyss). **Ten grades**, a long ladder like Diablo's, with ToC names (no Diablo grade names): chipped, flawed, cut, clear, flawless, perfect, radiant, brilliant, exalted, and **Devotan** (Devota's grade, the top). That is 70 prototypes, one per type and grade.
- Gems are ordinary objects. The engine has no real stacking, but identical objects are already shown as one line, "( 3) a flawed ruby" (act_info.c:155-203, COMM_COMBINE), so the prototypes read cleanly.
- A grade can only go into an item at or above its level: chipped 1, flawed 6, cut 12, clear 18, flawless 24, perfect 30, radiant 36, brilliant 42, exalted 48, Devotan 54.

**Bonus per gem: a signature stone for each class** (owner, 2026-12-02: "every gem should be someone's best"). A row gives whole points of a stat, hitroll or damroll on a ladder k, plus a grade-scaled part on h, so every grade is a step up:

| Grade | chipped | flawed | cut | clear | flawless | perfect | radiant | brilliant | exalted | Devotan |
|---|---|---|---|---|---|---|---|---|---|---|
| min level | 1 | 6 | 12 | 18 | 24 | 30 | 36 | 42 | 48 | 54 |
| k (whole points) | 1 | 1 | 1 | 1 | 1 | 1 | 2 | 2 | 2 | 3 |
| h = ⌈u/2⌉ (u = 1 2 3 4 5 6 8 10 12 14) | 1 | 1 | 2 | 2 | 3 | 3 | 4 | 5 | 6 | 7 |

| Gem (whose) | In a weapon | In armour | In a ring, amulet or bracer |
|---|---|---|---|
| Ruby (warrior) | damroll k, hit points h | strength k, hit points ⌊h/2⌋ | strength k |
| Emerald (thief) | hitroll k: landing the stab | dexterity k | dexterity k |
| Amethyst (monk) | hitroll ⌊k/2⌋, damroll ⌊k/2⌋; **in fist wraps: hitroll k, damroll ⌈k/2⌉** | armour -2k, saves -k | armour -2k, saves -k |
| Topaz (cleric) | damroll k, mana 2k+h; flaming from perfect | wisdom k, mana k+h | wisdom k, mana k+h |
| Sapphire (mage) | mana 2k; frost from perfect | mana 5k+h | intelligence k, mana 3k+h |
| Gloomstone (necromancer) | mana 4k+h; vampiric from Devotan | mana 3k+h, saves -k, hit points k | as armour |
| Diamond (everyone's backup) | mana k, saves -k | mana 2k, saves -k | mana 2k, saves -k |

**Each class's signature stone scores highest for it in its key places at every grade, chipped to Devotan**, by the Gear Finder's corrected `CLASS_WEIGHTS` (`gear_item_score`; checked by a script over all ten grades and six classes, to become a test with `gems.dat`). Score of the best and the second stone, flawless and Devotan:

| Class | Weapon (fist wraps for a monk) | Armour | Ring, amulet, bracer |
|---|---|---|---|
| Warrior | **ruby** 4.6 / 13.4; topaz 4 / 12 | **ruby** 2.7 / 8.1; amethyst 2.4 / 7.2 | **ruby** 2.5 / 7.5; amethyst 2.4 / 7.2 |
| Thief | **emerald** 4 / 12; ruby 3.6 / 10.4 | **emerald** 3 / 9; amethyst 2.4 / 7.2 | **emerald** 3 / 9; amethyst 2.4 / 7.2 |
| Monk | **amethyst** 8 / 20; topaz 5 / 14.6 | **amethyst** 2.4 / 7.2; ruby 2 / 6 | **amethyst** 2.4 / 7.2; emerald 2 / 6 |
| Cleric | **topaz** 4 / 11; gloomstone 3.5 / 9.5 | **topaz** 4.5 / 12.5; sapphire 4 / 11 | **topaz** 4.5 / 12.5; gloomstone 3.95 / 10.85 |
| Mage | **gloomstone** 4.2 / 11.4; topaz 3.1 / 8.1 | **sapphire** 4.8 / 13.2; gloomstone 4.58 / 12.54 | **sapphire** 5.2 / 14.4; gloomstone 4.58 / 12.54 |
| Necromancer | **gloomstone** 4.2 / 11.4; topaz 3.1 / 8.1 | **sapphire** 4.8 / 13.2; gloomstone 4.58 / 12.54 | **sapphire** 5.2 / 14.4; gloomstone 4.58 / 12.54 |

- **Mage and necromancer have identical weights** (the Gear Finder's), so one stone wins a place for both: their signatures split the places. The sapphire is the casters' armour and jewellery stone (the mage's key places), the gloomstone their weapon stone (the necromancer's key place: a dagger it never swings) and second everywhere else.
- **Diamond is never the best anywhere**, for anyone: saves and a little mana, a backup that always fits.
- **Fist wraps.** Monks do not wield (bare hands outdo any weapon's dice, and STEEL FIST forbids one). The hands piece a monk gets in place of a weapon is a fist wraps template with a weapon's socket count, and a gem in it gives its weapon row, except the amethyst, which has a fist row of its own. Anyone may wear fist wraps; they are scored for whoever wears them, so the ceiling still holds.
- **Second places** stay sensible: a warrior's second weapon stone is the cleric's topaz (damroll and mana), a thief's the ruby, everyone's second armour stone a neighbour's.

**Staying under the ceiling.**
- Each quality's share includes gems, measured for the class the piece was made for. The base roll leaves room for them (the base-roll column in section 4).
- SOCKET checks the total with the Gear Finder's score under the class the piece was made for (its history line; the socketer's class for a piece without one) and refuses a stone that would carry the piece past its quality's top share ("this stone would overwhelm the piece").
- **A fully gemmed legendary is at most 104%.** Hyrule's guardian pieces (≥105%, wiki/hyrule-area.md:1068) and the Master Sword stay on top.
- **Decided (owner left it to judgement, 2026-12-02): (a), each socket reserves its room.** The 6% allowance cannot hold with whole-number gems. Measured against the Gear Finder's best piece at each grade's minimum level (cut to Devotan), a full legendary set of the class's signature stone adds: warrior 17-26% of a weapon, 13-26% of a body, 18-34% of other armour, 11-19% of a ring; thief about the same; cleric 24-40 / 21-51 / 36-68 / 13-24%; mage and necromancer 50-109 / 25-63 / 43-66 / 15-31% (casters' daggers score little); a monk's fist wraps 76-116% of the best gloves. One point of damroll is already 4 of a warrior's points, about 2-8% of a piece; even a single top-grade ruby in a level-54 weapon is 7.7%. The 6% figure came from the earlier, unchecked unit ladder (u up to 14 damroll-halves), which was further over. Two ways to keep a fully gemmed legendary at 104% or less:
  - **(a, recommended) Each socket reserves its room.** The base roll's top falls by the measured share of a signature stone of the best grade allowed, per socket (a table built at boot with the ceilings, per class and slot). A three-socket legendary weapon then rolls about 75-85% before gems; gems are a real part of a top piece, Diablo-like. `gem.allowance` becomes `gem.reserve measured`.
  - **(b) Keep 6% per piece.** SOCKET refuses past 6%, which today refuses most single top-grade stones in fighters' pieces; for 6% to admit full sets the rows would shrink to hit points, mana and armour slivers, and no stat, hitroll or damroll point could appear below about Devotan, so the classes' stones could not differ (warriors, thieves and monks weigh hp, armour and saves alike).
  Chosen: (a). The rows above stand, the base roll reserves each socket's share, and SOCKET still enforces the quality's top share (104% for a legendary) as a backstop.

**Saving works without a format change.** A socket is an object affect of a new non-player skill `socket`, added the way empower/titanic/petrify were (const.c:3857, db.c:233). Its index must not be 0, because `fread_obj` drops an `AffD` with sn 0 (save.c:5845).
- Empty socket: location `APPLY_NONE`, modifier 0, level 0.
- Filled socket: location is the gem's apply, modifier its bonus, level the gem's id (type×10 + grade). A weapon flag from a gem is recorded in `bitvector2` so UNSOCKET can lift it.
- The duration is permanent (-1), so the expiry pass (update.c:2585-2596) never touches it.
- `fwrite_obj` writes these as `AffD 'socket' …` (save.c:2000-2008) and `fread_obj` reads them back (save.c:5832-5870).
- COMPARE already counts object affects (`gear_apply_item`, gear_compare.c:606), so gems appear there with no extra work.

**Where gems come from.**
- 1.5% from each ordinary enemy kill, 15% per mini-boss member roll, 25% per vault roll, and one guaranteed per member from the boss.
- The type is weighted to the receiver's class ("Aimed at the receiver's class", below); the boss's guaranteed gem is always one of that class's types.
- **Drops stay low; combining is how you climb.** A drop is at most two grades below the highest grade the floor's level allows (level 5-17: chipped or flawed; 18-29: flawed to clear; 30-41: cut to perfect; 42-53: clear to radiant; 54-59: flawless to brilliant), weighted toward the lowest. Exalted and Devotan never drop: they are made only by combining, as Diablo's top gems are.
- Not from the wider world in the MVP.

**Mirabel Ashgrove, jewel-wright.** Prices are in kills' worth at the gem's or item's level (blackmarket.c:263).
- `SOCKET <gem> <item>`: free.
- `UNSOCKET <item> [n]`: 5 kills; **the gem is returned** whole, so gems move from item to item as a character upgrades gear.
- `SOCKET <gem> <item> <n>` into a filled socket swaps them: the old gem comes back (the unsocket fee applies).
- `COMBINE <gem> [count]`: three of a grade make one of the next; COMBINE ALL <type> climbs as far as the stones and gold allow. Fees rise with grade (2, 4, 7, 10, 15, 20, 30, 45, 60 kills' worth for each step).
- `GEMS` lists the gems you carry by type and grade, and what three of each would make.
- `SALVAGE <item>` (owner ruling, 2026-12-01): breaks a **rare, epic or legendary** dungeon item down for gems and coin, to speed gem levelling with gear that has been outgrown. Bound epics and legendaries may be salvaged (it is the only thing to do with them once outgrown). Any gems in its sockets come back first, whole.
  - Rare: 1 gem, coin worth 3 kills.
  - Epic: 2 gems, coin worth 5 kills.
  - Legendary: 3 gems, one of them a grade higher, coin worth 8 kills.
  - Gem grade: the grade a drop at the item's level would roll (never exalted or Devotan, which stay combine-only). Type: the type of a gem already socketed, or else drawn from the **salvager's** class table ("Aimed at the receiver's class", below), with the same 30% chance of any type; a bound epic or legendary's gems come from the salvager's table only.
  - Asks to confirm for epic and legendary (`SALVAGE <item> CONFIRM`), and logs every salvage in the dungeon summary log.
- **Junk, common and magic items** salvage for coin only (owner ruling, 2026-12-01: "let the salvage just do the coin for you"): the same coin a shop would pay (their cost, section 4), so no trip to a shop is needed. Shops still buy them too.
- `SALVAGE <junk|common|magic|rare>` and `SALVAGE ALL.<quality>` salvage every carried (not worn) piece of that exact quality in one go (owner fix, 2026-12-08); `SALVAGE ALL <junk|common|magic|rare>` and `SALVAGE <quality> ALL` salvage that quality and lower, with a total ("12 items: 340 gold and 2 flawed gems"). Never epic or legendary in bulk; those are one at a time with CONFIRM. Items with gems socketed give the gems back first.
- `IDENTIFY <item>` (2026-12-07): reveals a hidden affix on a rare, epic or legendary dungeon piece for 3 kills' worth of coin at the item's level (`dloot_identify_fee`).
- `ADD SOCKET <item>`: 60 kills (the black market's standard markup, blackmarket.c:280). Up to the quality's maximum, never on junk or common.
- `LIST` / `BUY`: chipped and flawed gems of every type.
- Tuning: `salvage  junk 0 1  common 0 1  magic 0 2  rare 1 3  epic 2 5  legendary 3 8  legendary_up 1` in tuning.dat (gems, kills' worth of coin).

**Interactions.**
- Gems in a bound legendary or epic come back unbound when unsocketed.
- Shops refuse an item with gems in it ("unsocket it first"), a hook in `do_sell` (act_obj.c:5778).
- A gem's sale value is one kill's worth per grade.

**MVP or later.** Sockets, gem drops, SOCKET, UNSOCKET, swapping, COMBINE and GEMS go in the MVP: combining is how gems climb, so it is part of the core loop. ADD SOCKET, the gem shop and the gem achievements beyond the first come in phase 2, tuned from the first weeks' drop logs.

### Aimed at the receiver's class
**Owner ruling (2026-12-02): loot and gems aim at the receiver's class.** "Tweak the random statted gear and jewels to all target the different classes", using each class's focus in wiki/gear-guide.md ("What each class should look for"). And, because epics and legendaries bind on pickup, "the best legendary and such should best target them". Every roll below is made for **the member it drops for** (for a shared drop from an ordinary enemy, the member whose kill it was), and logged with that class.

**Bound tiers are aimed wholly; tradeable tiers mostly.**

| Quality | Made for the receiver's class | Made for another class (a trade good) |
|---|---|---|
| Junk, common, magic, rare | 90% | 10%: one of the other five classes at random, and the whole roll (base, affixes, sockets, ceiling) is that class's, so it is a good piece for someone else |
| Epic, legendary (bind on pickup) | **100%**: the receiver's class weights, a base the class uses (never a weapon for a monk), affixes from its column only, its legendary power, its gem types, its ceiling | never |

The off-class share is `aim.offclass` in tuning.dat, applied only to the tradeable tiers: bound pieces could never reach the class they would suit, so they never roll for one. A remort changes class; a bound piece keeps the aim of the life that earned it, and SALVAGE turns it into gems drawn for the new class.

**Scoring and ceilings use the receiver's class.**
- The weights are the Gear Finder's `CLASS_WEIGHTS` (webadmin/server.py, corrected 2026-12-02 from the gear guide), copied into tuning.dat as `weights.<class>` rows; a test holds the two equal, so the website, COMPARE's ceiling line and the dungeon agree on what "best" means.
- The ceiling table is per class (section 4). "96-104% of the best item at that level" means 96-104% of the best piece **that class** could wear in that slot, by that class's weights. The trim to the ceiling removes the affixes that class weighs least first.
- The gem allowance (section 5) is measured with the class's own signature stone at the best grade allowed.

**Item bases.** A slot is chosen as now, then the base:

| Class | Weapon bases (weapon skill levels, const.c:3287-3353) | Slot changes |
|---|---|---|
| Warrior | sword 30, axe 20, polearm 15 (two-handed often), mace 10, flail 10, spear 10, whip 5 | none |
| Thief | dagger 75, sword 15, whip 10. A thief's dagger rolls its dice in the top third of the base's range, and the trim to the ceiling takes damroll before dice: **the dagger's dice are the stab** | shields half as often (dual wield wants a second dagger) |
| Cleric | mace 70, flail 30 | none |
| Mage, necromancer | dagger only | weapons half as often (a dagger is a stat stick: its affixes and a diamond, not its dice) |
| Monk | **never a weapon** | the weapon roll becomes hands (60, the fist wraps) or arms (40), with a weapon's socket count |

**Affix weights.** `affixes.dat` gains a column per class: 6 favoured, 3 normal, 1 rare, 0 never. Weapon-flag suffixes only roll on weapons.

| Affix (apply) | Warrior | Thief | Monk | Cleric | Mage | Necro |
|---|---|---|---|---|---|---|
| Grim (damroll), of Draga (damroll) | 6 | 3 | 6 | 3 | 1 | 0 |
| Keen (hitroll) | 6 | 6 | 6 | 3 | 1 | 0 |
| of Valhalla (hit+dam) | 6 | 6 | 6 | 3 | 0 | 0 |
| of the Hawk (dex+hit) | 3 | 6 | 6 | 1 | 0 | 0 |
| of the Fox (dex) | 1 | 6 | 6 | 1 | 1 | 1 |
| of the Bear (str) | 6 | 3 | 3 | 3 | 0 | 0 |
| of the Boar (str+con) | 3 | 1 | 1 | 1 | 0 | 0 |
| Stout, of the Oak (hit points) | 3 | 1 | 3 | 3 | 3 | 3 |
| Warding (armour), of Breas (hp+armour) | 3 | 3 | 6 | 3 | 3 | 3 |
| Lucky, of Branani (saves) | 1 | 1 | 1 | 3 | 6 | 6 |
| Arcane, of Elestair (mana) | 0 | 0 | 1 | 6 | 6 | 6 |
| of Devota (wis+mana) | 0 | 0 | 1 | 6 | 6 | 6 |
| of the Owl (wis) | 0 | 0 | 1 | 6 | 3 | 3 |
| of the Sage (int) | 0 | 0 | 0 | 1 | 6 | 6 |
| of the Ox (con) | 1 | 1 | 1 | 1 | 3 | 3 |
| of Mahn-Tor (frost), of the Abyss (vampiric), of the Wastes (flaming); weapons | 3 | 3 | none | 1 | 0 | 0 |
| Superior, Champion's (quality words) | 3 | 3 | 3 | 3 | 3 | 3 |

Why, from the gear guide: casters' damage is set by level and skill, so their gear buys casts and survival (mana, INT, WIS, saves, hp, AC), and hitroll and damroll are near worthless to a mage and useless to a necromancer, who has no melee skills. Clerics are half casters with a mace: WIS and mana, then hitroll and damroll. Thieves want DEX and the hitroll that lands the stab, and damroll less, since backstab multiplies dice and never damroll. Warriors want STR, hitroll, damroll and hp. Monks want hitroll, damroll (both count on every fist blow), DEX and AC; CON feeds only their hit points. A 0 never rolls for that class; a piece made for another class (the 10%) uses that class's column.

**Gems aimed by class.** The best stones per class are in section 5's table (each class's signature stone, by its Gear Finder weights, at every grade). Drop and salvage type weights (`aim.gem.<class>`), signature heaviest:

| Class | Signature | Type weights (the class-weighted 70%) | Boss's guaranteed gem |
|---|---|---|---|
| Warrior | ruby | ruby 45, amethyst 20, topaz 15, emerald 10, gloomstone 5, diamond 5 | ruby |
| Thief | emerald | emerald 45, ruby 20, amethyst 20, topaz 5, gloomstone 5, diamond 5 | emerald |
| Monk | amethyst | amethyst 45, emerald 20, ruby 20, topaz 5, gloomstone 5, diamond 5 | amethyst |
| Cleric | topaz | topaz 45, gloomstone 20, sapphire 20, diamond 10, amethyst 5 | topaz |
| Mage | sapphire | sapphire 45, gloomstone 30, topaz 10, diamond 10, amethyst 5 | sapphire or gloomstone, 60/40 |
| Necromancer | gloomstone | gloomstone 45, sapphire 30, topaz 10, diamond 10, amethyst 5 | gloomstone or sapphire, 60/40 |

- **A drop's type:** 70% from the receiver's class weights above, 30% any of the seven evenly (`aim.gem`), so every type still turns up and gems trade. The boss's guaranteed gem is the class's signature (for the casters, who share a pair, one of their top two); the gems of a bound piece's salvage use the class weights only.
- **Salvage** draws types the same way for the salvager's class (section 5, SALVAGE); a socketed gem still comes back as itself.
- **The shop** keeps every type (chipped and flawed), for anyone who wants another.

**Legendary powers by class** (from level 20; never haste or sanctuary): warrior fly or infravision; thief detect hidden or infravision; monk fly or detect hidden; cleric detect invisible or fly; mage detect invisible or detect hidden; necromancer infravision or detect invisible. Even odds within the pair.

**Achievements** are unchanged: none counts by class. **Logging** (section 9) records the aim on every `loot` and `gem` row, and the report checks it.

## 6. Diablo-style comparison
**Reused from gear_compare.c:**
- `gear_find_worn_match` (1192), which picks what the item would replace (the weaker of two rings or bracers; the wielded or dual-wielded weapon).
- `gear_evaluate` (1174), `gear_measure` (1100) and `gear_score` (1161) for damage per round and toughness.
- `gear_item_usable` (373) for why an item can't be worn.
- The stat-difference walk of `gear_send_changes` (1338).

**New in `dungeon_compare.c`:**
- `dungeon_tooltip(obj)`: quality colour, name, quality word, item level, then every stat line: dice and average, hitroll, damroll, armour, hit points, mana, each stat, saves, weapon flags, sockets with their gems, the legendary power, provenance.
- `dungeon_compare(ch, obj, worn)`: the two side by side, one line per stat with a change: green "+N" for better, red "-N" for worse, unchanged lines dimmed. It closes with "Overall: +14% damage per round, -3 armour, 1% tougher: an upgrade." from the existing scores.
- With colour off, each line says "+2 better" or "-2 worse".
- With `SCREENREADER` on (pcdata->screenreader, merc.h:2890), each stat is a sentence: "Hitroll 5 against 3, better by 2." Labels are plain words, no box drawing.
- Plain text works in the web client and in Mudlet. A GMCP item message can come later.
- **Automatic one-liners** when a personal drop lands and on GET: "Upgrade: +9% damage per round over your longsword." or "Not an upgrade: -4% toughness over your helm." Only for items you could wear.
- **LOOK and EXAMINE** on a dungeon item show its tooltip, hooked by the template vnum range. `COMPARE <item>` on a dungeon item uses the Diablo layout; other gear keeps today's.

## 7. Quest points (one currency with AQUEST) and the hero track
**What AQUEST pays.**
- The code: base pay 20-30 since Dec 11, 2026, 10-40 before (QUEST_POINTS_MIN/MAX, quest.c); emergency 5% ×5, rush 19% ×2 (quest.c:1879-1915); streak bonus +10% a quest in a row, up to +50% (quest_streak_bonus); the gamble is a fair coin; cooldown 5 minutes at 50+, 15 below (quest.c:924); hero 7000/5000 at level 50 (quest.c:45-46, 1482-1490).
- Measured: **232 an hour at 50+ (30.2 hours to hero)**. Below 50: about **145 an hour**, derived from the code.

**Below 50, quest points are paid for levels gained.** At each floor clear (mini-boss dead and 75% of ordinary enemies dead), a member gets **105 quest points per level of dungeon XP gained on that floor**. That counts XP after the cap and without rested XP; remorted characters get ×0.71.
- There is no XP lock in the game, so this is bounded per life: about 40 × 105.
- A member who earns no XP on a floor gets no points for it.
- About 480 a run while levelling, which cannot be farmed because you level out of it.

**At 50 and above** (Dec 11, 2026), each guardian pays as it falls, the boss as the last floor's: floor *n* pays quest 30 × unit 0.3 × (*n* + 2), ×1 in Hard (27, 36, 45, 54, 63: **225 for a five-floor Hard run of about an hour, level with AQUEST**), ×0.6 in Normal (about 97 for four floors, under questing), and ×(1.25 + 0.05 a tier) in a Nightmare tier (293 at tier 1, 394 at tier 10). The daily cap applies only here: the first 1,000 at full rate, the next 600 at half, then nothing.

| Path | Quest points at 50 | Still needed | Hard at 225/h before daily caps |
|---|---|---|---|
| First life, levels 10→50 in dungeons (~7.3 h) | ≈ **4,200 (60% of 7000)** | 2,800 | ~12.4 h |
| Remorted, levels 5→50 in dungeons | ≈ **3,350 (67% of 5000)** | 1,650 | ~7.3 h |
| Levelled elsewhere | 0 | 7,000 | 31 h of dungeons, or 30 h of AQUEST |

- **Streaks, gamble and achievements are untouched.** Points go through `add_quest_points` (quest.c:205), `diary_quest_points` (diary.c:948) and `watch_log`. Never the streak, the gamble or `achievement_record_quest` (quest.c:869-874), so the quest-count and streak achievements (achievements.c:199-207, 347-349) stay honest.
- **Quest shop inflation.** Practices at 500, potions at 450, Farslay at 600, sanctuary at 150, the heroes' boon/trophy/cache at 750/600/500 (quest.c:47-49, 1516-1646).
  - At 50+ the cap bounds income at 1,300 a day; below 50 the bound is about 4,200 a life.
  - Dungeon bosses resist Farslay.

## 8. Achievements
A new category, `ACH_CAT_DUNGEON`, joins the list at achievements.c:22-33.
- New requirement types use the existing counters (`achievement_count`, achievements.c:2251) and sets (`achievement_set_add`, :1861).
- The theme rows are built at boot like the bestiary's (`achievement_catalog_build`, :1751). Points follow the existing 5-150 scale.

| Key | Name | Condition | Points |
|---|---|---|---|
| dungeon-first | Into the Dark | Complete a dungeon (boss slain) | 5 |
| dungeon-10 / -50 / -100 / -250 | Regular Below / Deep Regular / Dungeon Crawler / Lives Underground | Complete 10 / 50 / 100 / 250 | 10 / 25 / 40 / 75 |
| floors-25 / -100 / -500 | Stairs Down / Hundred Floors / Bottomless | Clear 25 / 100 / 500 floors | 10 / 25 / 50 |
| boss-first, boss-25, boss-100 | Crowned in Bone / Kingslayer / Throne Breaker | Slay 1 / 25 / 100 dungeon bosses | 5 / 20 / 50 |
| theme-<name> (×5) | Crypt Cleared, Cave Cleared, ... | Complete a run of that theme | 10 each |
| theme-all | Every Dark Place | Every theme | 30 |
| hard-first / hard-10 | Harder Still / Glutton for Punishment | Complete Hard 1 / 10 | 20 / 40 |
| deathless | Not a Scratch Lost | Complete with no party member dying | 15 |
| solo / solo-hard | Alone in the Dark / Nobody Needed | Complete solo / Hard solo | 20 / 50 |
| no-shrine | Unblessed | Complete without using a shrine | 10 |
| full-clear | Nothing Left Behind | Every enemy and vault on every floor | 20 |
| party-four | Full Company | Complete with four players | 10 |
| fast-normal / fast-hard | Swift Descent / Through Like Fire | Normal under 30 min / Hard under 40 | 20 / 35 |
| last-light (hidden) | Last Light | Kill the boss with under a minute left | 10 |
| grew-down | Grew Up Down There | Gain 5 levels in one run | 15 |
| loot-magic / -rare / -epic / -legendary | Something Blue / Golden Find / Purple Patch / The Real Thing | First item of that quality | 5 / 10 / 20 / 40 |
| epic-5 / epic-25 | Epic Collector / Epic Hoard | 5 / 25 epics found | 30 / 60 |
| legendary-5 | Living Legend | 5 legendaries found | 75 |
| matched-set | Matched Set | Rare or better worn in every armour slot at once | 40 |
| early-fortune (hidden) | Early Fortune | A legendary at level 20 or below | 15 |
| gem-first / gem-perfect / gem-devotan | First Facet / Flawless Taste / Devota's Own | First gem / first perfect / first Devotan | 5 / 20 / 40 |
| full-sockets | Set in Stone | Every socket filled on a worn epic or better | 15 |
| combine-50 (phase 2) | Patient Hands | Combine 50 gems | 20 |

- The personal best clear time is kept in pcdata and shown on the status line.
- These are separate from the quest-count achievements, which stay honest.

## 9. Logging and live tuning (part of the MVP)
**Precedents.**
- `hyrulelog.c` writes log/hyrule.tsv: key=value rows, mortals only, names allowed, nothing anyone said.
- Telemetry rows are written with one `write()` each, torn rows are cut back off, and files are trimmed by size (playlog.c:208-240). `progress_kill` records each fight's ledger (playlog.c:1993-2030).
- toc-state-sync commits log/ to the public repository every few minutes.

**Files.**
- **`log/dungeons.tsv`**: one summary row per run, plus jeweler events (socket, unsocket, combine, add-socket, buy) and tuning changes. Uses `TELEMETRY_LOG_INIT`, trimmed at 20,000 rows to 10,000. Public; log_report gets a `== dungeons` section.
- **`log/dungeons/<yyyymmdd>-<run>.tsv`**: the full record for one run, excluded from the public sync and pulled over `ssh toc-oracle`.
  - Pruned to 1,000 runs or 300 MB; capped at 4 MB a run.
  - A 64 KB buffer per run, written in one `write()` at 48 KB, at each floor's end, at run end and every 60 seconds. No fsync per row.
  - Nothing is written for staff or wizinvis characters; `DUNGEON START TEST` writes to an unsynced test/ folder.

**What a run file records.** Each row is `epoch_ms kind key=value…`, with characters identified by uid.

| Row kind | Fields |
|---|---|
| `run` | seed, tuning version and hash, the overrides' version and hash, theme, entry level, mode, the party (uid, level, class, guild, remorts, damage per round from `gear_pc_round` (gear_compare.c:2317), toughness, gear tier, gear score with its median and best marks, gear factor g), the party's g and the HP and damage scale applied |
| `room` | vnum, floor, x, y, exits, feature |
| `floor-gen` | floor, run level, each member's level, band warnings, each member's gear score and g, the party's g, the HP and damage scale applied |
| `mob` | id, template, source vnum, role, level, hp, damage, affixes |
| `fight` | start/end ms, rounds; per participant: dealt, taken, healed, mana, top 8 skills/spells; flees; outcome |
| `death` | uid, cause, killer, the last 10 rounds of hp, room |
| `loot` | serial or vnum, source, owner, owner's class, aim (the class it was made for), offclass (0/1), quality, item level, slot, base, sockets, score, ceiling and ratio (both for the aim's class), affixes, name |
| `gem` | grade, type, source, owner, owner's class, aimed (0 for the 30% any-type roll) |
| `item` | serial, then pickup/drop/give/sell/sac/wear |
| `floor` | enter and clear ms, kills, XP and level fraction per uid, quest points per uid |
| `xp-cut` | uid, amount cut by the cap or the taper |
| `idle` | uid, seconds idle over 60 |
| `trap`, `shrine`, `vault` | who, effect |
| `end` | reason, level per floor, time per floor, totals |
| `error` | generation retries, an unreachable floor, an empty pool, `bug()` |

**Analysing right after a session: `tools/dungeon_report.py`.**
- `fetch` over ssh, or `--dir`.
- Per-run summary and aggregates by band, theme, mode, party size and tuning version.
- Flags anything outside its target:
  - levels a run outside 3.5-5
  - hero XP a run off 9,500 (7,250 before Dec 3, 2026) by more than 15%
  - more than 0.3 deaths per run, or wipes over 15%
  - quality or gem rates off target by more than 3 standard deviations
  - per class: the share of tradeable drops made for the receiver off 90%, any bound drop not made for its receiver, a ratio outside its quality's share for the aim's class, or a gem type socketed by a class whose table never names it
  - quest points an hour off target by more than 15%
  - boss fights outside 8-30 rounds
  - floor time outside 0.5-1.5× its target
  - gear drift: dungeon-equipped characters' gear score more than 10% above non-dungeon characters' at the same level and class (`drift`, above)
  - gear scaling: deaths or floor times by gear factor, to show whether +40% / +25% is right
- In game: `DUNGEON RUNS [n]`, `DUNGEON REPORT <run>` (staff).

**Tuning without code: `area/dungeon/tuning.dat`.**
```
version 17
floors            normal 4 hard 5
rooms             20 30
features          vaults 1 2  shrine 50  traps 1 2
trash             per_room 0.7  levels -4 0
role.hp           trash 0.48 mini 1.75 boss 6
role.dmg          trash 0.85 mini 1.3 boss 1.5
party             trash_hp 0.4 boss_hp 0.6 extra_mobs 0.5
hard              levels 3 hp 1.4 qp 1
rescale           per_floor 1
xp.weight         trash 1 mini 3 boss 8
xp.run.levels     normal 3.68 hard 4.6
xp.run.hero       normal 9500 hard 13300
xp.kill.max       1.0
xp.cap.levels     0
xp.cap.taper      0.8
xp.cap.hard       0
xp.nightmare      per 0.03 cap 1.3
loot.trash        chance 25 junk 32 common 40 magic 24.6 rare 3 epic 0.35 legendary 0.05
loot.trash.extra  consumable 28 coin 1.0 gem 1.5
loot.draught      restore 30
tier.mini         junk 20 common 37 magic 33 rare 8 epic 1.7 legendary 0.3 gem 15
tier.vault        same_as mini gem 25
tier.boss         junk 0 common 20 magic 45 rare 26 epic 5 legendary 4 hard_epic 7 hard_legendary 6 gem 100
loot.hard         drop 1.8 rare 2 epic 3 legendary 3 top 0.4 extra 30 tier_drop 0.15 tier_top 0.05 tier_extra 7 tier_ceil 1.5
ceiling           junk 30 55 common 55 72 magic 70 82 rare 82 90 epic 90 96 legendary 96 104
gem.allowance     6
sockets           weapon 0 1 1 2 2 3  body 0 1 1 2 2 3  other 0 1 1 1 1 2  jewel 0 0 1 1 1 1
gems              k 1 1 1 1 1 1 2 2 2 3  h 1 1 2 2 3 3 4 5 6 7  minlevel 1 6 12 18 24 30 36 42 48 54
jeweler           unsocket 5 combine 2 4 7 10 15 20 30 45 60 add_socket 60
salvage           junk 0 1 common 0 1 magic 0 2 rare 1 3 epic 2 5 legendary 3 8 legendary_up 1
gem.shop          chipped 5 flawed 3
cost.kills        junk 1 common 1 magic 2 rare 4 epic 6 legendary 6 gem 1
qp.below50        per_level 185 remort 0.71
qp.hero           quest 30 unit 0.3 normal 0.6 nightmare 1.25 tier 0.05 daily_full 1000 daily_half 600
timers            start_cooldown 20 limit_normal 240 limit_hard 270 collapse_boss 10 collapse_empty 5
band              width 5 width_low 3 min_level 5
gearscale         hp 0.15 dmg 0.10 floor 0 cap 1
loot.level_offset junk 0 common 0 magic 0 rare 0
weights.warrior     hitroll 4 damroll 4 str 2.5 dex 1 saves 0.4 con 0.3 hp 0.2 wis 0.1 int 0.1 mana 0
weights.thief       hitroll 4 damroll 3 dex 3 str 1.8 saves 0.4 con 0.3 hp 0.2 int 0.2 wis 0.2 mana 0
weights.monk        hitroll 4 damroll 4 dex 2 str 1.8 con 0.4 saves 0.4 wis 0.3 hp 0.2 mana 0.2 int 0.2
weights.cleric      wis 2.5 hitroll 1.5 damroll 1.5 str 0.8 saves 0.8 mana 0.5 dex 0.3 int 0.3 con 0.25 hp 0.15
weights.mage        int 1.6 wis 1 saves 0.8 mana 0.6 dex 0.4 con 0.35 hp 0.18 hitroll 0.1 damroll 0.1 str 0.1
weights.necromancer int 1.6 wis 1 saves 0.8 mana 0.6 dex 0.4 con 0.35 hp 0.18 hitroll 0.1 damroll 0.1 str 0.1
weights.all         armour 1 weapon_dice 0.5x_damroll
aim.offclass        junk 10 common 10 magic 10 rare 10 epic 0 legendary 0
aim.gem             class 70 any 30 boss_class 100 bound_salvage_class 100
aim.gem.warrior     ruby 45 amethyst 20 topaz 15 emerald 10 gloomstone 5 diamond 5  boss ruby
aim.gem.thief       emerald 45 ruby 20 amethyst 20 topaz 5 gloomstone 5 diamond 5  boss emerald
aim.gem.monk        amethyst 45 emerald 20 ruby 20 topaz 5 gloomstone 5 diamond 5  boss amethyst
aim.gem.cleric      topaz 45 gloomstone 20 sapphire 20 diamond 10 amethyst 5  boss topaz
aim.gem.mage        sapphire 45 gloomstone 30 topaz 10 diamond 10 amethyst 5  boss sapphire 60 gloomstone 40
aim.gem.necromancer gloomstone 45 sapphire 30 topaz 10 diamond 10 amethyst 5  boss gloomstone 60 sapphire 40
aim.base.warrior    sword 30 axe 20 polearm 15 mace 10 flail 10 spear 10 whip 5
aim.base.thief      dagger 75 sword 15 whip 10 dagger_dice_top 33 shield 0.5
aim.base.cleric     mace 70 flail 30
aim.base.mage       dagger 100 weapon 0.5
aim.base.necromancer dagger 100 weapon 0.5
aim.base.monk       weapon 0 hands 60 arms 40
aim.power           warrior fly infravision  thief detect_hidden infravision  monk fly detect_hidden  cleric detect_invis fly  mage detect_invis detect_hidden  necromancer infravision detect_invis
party.dmg         trash 0 boss 0.1
party.cap         hp 3 dmg 1.5
boss.affixes      count 1 2 3 levels 1 20 40
boss.affix.weight strong 1 stoneskin 1 fire 1 vampiric 1 summoner 1 frenzied 1
affix.strong      dmg 1.3
affix.stoneskin   ac 4 resist 1
affix.fire        every 3 burst 0.5
affix.vampiric    every 2 drain 0.5 heal 1
affix.summoner    every 8 max 2 hp 0.35
affix.frenzied    blows 1 below 30
themes            crypt 1 cave 1 frost 1 ember 1 drowned 1 fungal 1 forge 1 jungle 1 bandit 1 void 1
uniques           chance 10 max 2 every 3
layout.weight     classic 30 winding 14 caverns 14 halls 14 wings 14 ring 14
secret            chance 45 second 25 cache 60
bonus             chance 6 rooms 5 9 foes 0.6
modifier          normal 30 hard 50
modifier.weight   darkness 1 bountiful 1 cursed 1 frenzied 1 haunted 1 treasure 1 echoing 1
mod.bountiful     foes 1.3 drop 40
mod.cursed        dmg 1.15 regen 1 drop 30
mod.haunted       foes 0.3
mod.treasure      chests 2 3
mod.echoing       draw 2
renown.marks      floor 4 run 10 hard 50 party 25 tier 25 first_day 15 daily_cap 300
renown.shop       pouch 40 pouch_gems 3 token 150 scroll 30 cache 250 cache_epic 10 draught 10 draughts 3 title 100
renown.reforge    marks 40 step 20 most 0 kills 2 floor_pct 50
renown.bounty     marks 30 weekly 120 gems 1 weekly_gems 3 qp 10 weekly_qp 40 fast_minutes 50
nightmare         max 10 hp 0.15 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 130 limit_step 3 limit_min 90
nightmare.loot    rare 0.18 epic 0.25 legendary 0.25 cap 3
event.floor       champion 35 elite 15 patrol 40 runner 8 merchant 12 challenge 15 lore 40 chest 35
event.room        ambush 10 trap 10 ambush_max 2 ambush_near 3 trap_max 2 chest_mimic 35 chest_cursed 30 trap_damage 10 trap_floor 30 trap_spot 50
event.size        champion 3 5 champion_first 2 3 elite 2 4 patrol 2 3 ambush 2 4 ambush_solo 1 2 solo 1 2 wave 3 4 challenge 5 5 alarm 2 2 merchant 3 4
event.power       lesser 0.5 elite 0.75 champion_hp 1.5 champion_dmg 0.85 elite_hp 3 elite_dmg 1.2 elite_affixes 2 3 mimic_hp 2.5 runner_hp 2 challenge_hp 0.6
event.timers      runner 8 merchant 100 challenge 30 wave 20 patrol 4 blessing 10
event.reward      champion 35 runner 6 mimic 3 chest 2 challenge 3 price 2
event.shrine      bless 2 speed 1 protection 1 power 1 fortune 1 fortune_kills 1
```
- The `weights.*` rows mirror `CLASS_WEIGHTS` in webadmin/server.py, and a test holds the shipped file equal to it; change both together. Affix weights per class live in `affixes.dat`'s class columns, not here.
- **`DUNGEON RELOAD`** checks every range and rejects the whole file on any error, keeping the old table. Runs already going keep their table; the reload is logged (who, old and new, each changed key) and goes to WIZINFO.
- **`DUNGEON TUNE <key> <value>`** makes a logged in-memory experiment (version `10+t1`); `TUNE SHOW` prints the diff for tuning.dat.

**Defaults in the repository, live changes on the host** (owner, 2026-12-02: rescale without publishing, and keep it backed up).
- `area/dungeon/tuning.dat` in the repository holds the **defaults**. Live changes go to a separate **overrides file**, `area/dungeon/tuning.live.dat`, which holds only the keys that differ, with its own `version` line.
- **`DUNGEON TUNE SAVE`** writes the in-memory experiment to the overrides file (TUNE alone stays an in-memory experiment, lost at reboot). **`DUNGEON TUNE RESET [key]`** clears the overrides file or one key from it. Both are logged and go to WIZINFO.
- At boot and at `DUNGEON RELOAD` the overrides are layered over the defaults and the result is range-checked as a whole; a bad overrides file is rejected with the old table kept, as a bad defaults file is. A key the defaults no longer have is dropped from the overrides with a log line.
- Every run record carries both versions and hashes (`run` row), so a run is always traceable to defaults plus overrides.
- **`DUNGEON TUNE SHOW`** prints each override beside its default, as `tuning.dat` lines, so a change that proves itself can be copied into the repository defaults and its override cleared.
- **Backed up to GitHub:** `deploy/windows-vm/toc-state-sync` adds `area/dungeon/tuning.live.dat` to `STATE_FILES` (it copies each existing file into the state repository and `git add -f`s it). `deploy/windows-vm/toc-deploy`'s `sync_code` rsync gets `--exclude 'area/dungeon/tuning.live.dat'` beside `area/custom.are`, so a deploy never overwrites or deletes it. `deploy/toc-restore` needs no change: it builds from the GitHub checkout, which holds the last synced copy (as it does `area/custom.are`), and `deploy/toc-restore-state` lays only the state directories. A test in the toc-state-sync suite checks all three. The switch (`area/dungeon_switch.txt`) and the open-run journal (`area/dungeon_runs.txt`) are backed up the same way (2026-12-02): in `STATE_FILES`, in `toc-deploy`'s and `scripts/toc_sync_area.sh`'s `runtime_txt` (their `area/*.txt` copy-back skips them), excluded by `toc-auto-deploy`, `validate.yml` and `scripts/ci/classify.py`; a restore boots with the switch as it was and any run open at the loss closed as a crash, its members' wait refunded at login (`tests/test_dungeon_vaults.py`).

**A nightly auto-balancer (phase 4, off until two weeks of data).** `tools/dungeon_report.py --autotune`, run by a host timer, nudges only a few safe keys toward their targets: `xp.run.levels` and `xp.run.hero` (levels and hero XP a run), the tier drop rates (`loot.trash`, `tier.*`), and the `role.hp` / `role.dmg` multipliers (boss fight length, deaths a run).
- Each nudge is bounded: at most 5% of a key's value a night and never outside an absolute range kept in the tool (for example `role.hp boss` 4-8, `tier.boss legendary` 2-6), and only when the measure has at least 30 runs behind it and is outside its target band.
- It writes to the overrides file (never the defaults) through the same checks as `DUNGEON RELOAD`, with a logged reason per key ("boss rounds 34 > 30 over 41 runs: role.hp boss 6.0 → 5.7") and a WIZINFO line; the game reloads it.
- `DUNGEON AUTOTUNE OFF|ON|SHOW` (staff) disables it, re-enables it and lists what it changed; the flag lives in the overrides file, so it survives a reboot and a restore.
- **Built 2026-12-02, shipped OFF** (AGENTS.md, "Dungeons phase 4: auto-balancer (off)"). As built: `DUNGEON AUTOTUNE [ON|OFF|STATUS]` (SHOW is STATUS), and the flag lives in its own runtime file, `area/dungeon_autotune.txt` (OFF when missing), not in the overrides -- the game drops an override key the defaults lack, and TUNE SAVE/RESET rewrite that file. It is backed up and never deployed over like the dungeon switch. The keys and limits are `AUTOTUNE_LIMITS` in the tool; "30 runs" means 30 runs ended (not crashed or closed) under the tuning in force (the `end` rows' `tuning=` and `overrides=` versions equal the files', and the `tuning=` row's hash equals the effective tuning's hash that `merc --dungeon-tune-check` gives for the files -- so an edit to tuning.dat's values that keeps its version, as d9a21d0f6 did on Dec 4, 2026, starts fresh evidence; experiments excluded), so after a change the next night waits for fresh evidence. Measures and keys: levels a run -> `xp.run.levels`, hero XP a run -> `xp.run.hero`, deaths a run and wipes -> `role.dmg` (only eased), floor time -> `role.hp trash`, boss fight rounds -> `role.hp boss` (dormant until the boss's `kill` row logs `rounds=`), rare/epic/legendary drops a member a run (1.4/0.28/0.07, 3 standard deviations) -> those weights of `loot.trash`, `tier.mini`, `tier.boss`; clear rate, quest points and experience an hour are reported only. The proposal is checked by `merc --dungeon-tune-check` (the game's parser and validator), written atomically with `# autotune-why` lines, and loaded by the game at the next tick (never over an unsaved TUNE experiment) or at RELOAD, each reason on WIZINFO. Host timer: `toc-dungeon-autotune.timer`, 04:20 nightly, as toc, Nice 19.
- **`DUNGEON SIMULATE <run|seed> [level] [mode]`** rebuilds a run from its seed under the current tuning without creating rooms. `dungeon_report.py simulate --runs N` boots a test server like tools/hyrule_playtest and compares tunings.

## 10. Integration
- **Hyrule** is never a source of enemies or items.
- **No PK inside:** a new clause in `is_safe` (fight.c:2597).
- **Staff commands:** LIST, STAT, GOTO, CLOSE (refunds the cooldown), SEED, LOOT <level> <quality> [slot], OFF/ON, RUNS, REPORT, RELOAD, TUNE, SIMULATE, START TEST.
- **Help pages:** `HELP DUNGEON`, `HELP GEMS`, `HELP JEWELER`, `HELP LOOT QUALITY`, plus additions to `HELP HEROLEVELS` (toc.are:217), `HELP AQUEST` and `HELP COMPARE`.
- **Later phases:** the town portal, GMCP floor maps (hyrule.c:465), and the Oracle.
- **Town portal (phase 3b, built 2026-12-02; the rules filled in, the design having named it only):** DUNGEON PORTAL inside a run -- a member, standing, not fighting, the boss alive -- opens a portal to the warden's hall, once a floor for each member; it waits 10 ticks (minutes) and holds the run open as if its member were inside; DUNGEON PORTAL or RETURN in the hall takes them back to the very room they left (if that floor is gone, the start of the party's floor), once. Vault keys and the tattered map are left in that room (they never leave a run). Each open, return and expiry is a `portal` row of the run's detail log.
- **GMCP items (phase 3b):** a dungeon item's Char.Items entry gains `dungeon` (quality, rank, bound, binds, sockets, power; a gem's name, type, grade, level) for a client whose Core.Supports names `Dungeon`; the Mudlet package colours its Items pane by quality.
- **Web admin (phase 3b):** a read-only, token-gated Dungeons page: the switch, the open runs from the journal (by serial), recent runs from log/dungeons.tsv, tuning defaults beside the live overrides, and tools/dungeon_report.py's flags and drift.
- **The Oracle (phase 3b):** each question's STATE carries the asker's run and standing (mode, theme, floor, party, time left, the boss and its affixes once its floor is made, a waiting portal, the cooldown, Hard mode open, hero quest points today); the poller turns it into one line for that asker and never caches an answer built on it.

## 11. Risks and edge cases
- **Crash or reboot with players inside.**
  - A saved room that no longer exists sends the player to Limbo today (save.c:5162-5168). Fix: save the entrance hall instead, as `oracle_saved_room` does (save.c:1366-1375).
  - Corpses whose room is gone go to the altar (corpses.c:1360-1368); add a dungeon rule for the entrance hall.
  - XP and quest points are paid as earned, the cooldown is refunded, and the run file is closed with `reason=crash` at the next boot.
- **Linkdead players** go to the void (update.c:2176-2178), and collapse repoints `was_in_room`.
- **Memory and CPU:** about 150 KB per run with one floor of enemies alive, at most 125 runs.
- **Log growth:** full run files stay on the host; only summaries are public.
- **Duplication:** every epic and legendary has a serial, and an audit tool can flag duplicates.
- **Farming:**
  - Below 50, quest points are tied to levels gained, so they are bounded per life.
  - At 50+ there is the daily cap.
  - Floor pay needs the mini-boss and 75% of ordinary enemies dead.
  - Plus the start cooldown, one character per connection address, and party scaling.
- **Code that strips object affects.** Paths that clear or remove affects on objects (handler.c:2957, 3060, the enchant spells) must skip `socket` affects. A test covers each.
- **[RISK] Below 50 the cap holds dungeons to 24-61% of the best spots.** If it feels slow, raise `xp.cap.levels` and `xp.run.levels` together.
- **[RISK] Thin samples.** The best spots in 40-49 rest on one area; the first-life levelling time is unmeasured. The report tool rechecks within days.
- **[RISK] Loot and gem volume.** Watch inventory clutter, sale income and gem inflation.
- **[RISK] Gear scaling punishes the geared.** It is capped at +40% HP / +25% damage and changes no reward; the report shows deaths and floor times by gear factor so the cap can be lowered.
- **[RISK] Dungeon gear outpacing the world.** Measured by the drift report; levers are the rare and epic shares, then `loot.level_offset`.
- **[RISK] Live tuning drifting from the repository.** Overrides are backed up and stamped in every run; TUNE SHOW makes promoting them to the defaults a copy. The auto-balancer only moves a few keys within hard bounds, and staff can switch it off.
- **[RISK] Top-tier strength.** Epics and legendaries are bound; legendaries reach at most 104% with gems, for the class they were made for.
- **[RISK] Aim and remorts.** A bound piece stays aimed at the class of the life that earned it; after a remort it is salvage. Off-class trade goods are only 10% of tradeable drops, so the market for a rare class's rares may stay thin; `aim.offclass` is the lever.

## 12. Build plan
| Phase | Scope | Size |
|---|---|---|
| 0 | `dungeon.are` templates (items, 70 gems, mobs, hall), crypt theme, name pools, `affixes.dat`, `gems.dat`, `tuning.dat`, test scaffolds | ~2 days |
| 1 (MVP) | **Dungeon core (`src/dungeon.c`):** the DUNGEON commands, levels 5-59, Normal mode with features, floors generated on arrival, one-way stairs, collapse, saved-room and corpse fixes. **Loot (`dungeon_loot.c`):** six qualities, affixes, names, ceilings, provenance, binding, ordinary-enemy drops, consumables, sockets, gem drops, the enchant refusal. **Jeweler (`jeweler.c`):** SOCKET and UNSOCKET. **Compare (`dungeon_compare.c`):** tooltip, Diablo compare, one-liners, colour-off and screenreader modes. **Progression:** XP weights, taper and the 5-level cap; quest points per level below 50 and per floor at 50+ with the cap; the first-tier achievements. **Gear scaling** (median and best marks built with the ceilings, the gear factor per floor). **Logging and tuning:** all of section 9 (`dungeonlog.c`, tools/dungeon_report.py with `drift`), the `loot.level_offset` key (shipped at zero), the overrides file with TUNE SAVE/RESET and its backup (toc-state-sync `STATE_FILES`, toc-deploy exclude). **Tests:** reachability across 1,000 seeds; item, socket and gem save and reload; collapse with corpses; reboot inside; ceilings at levels 10/30/50 with a full set of gems against the Gear Finder, for every class; bound drops always made for their receiver and never a weapon for a monk; tuning.dat's weights equal to `CLASS_WEIGHTS`; the cap with taper; floor rescaling; gear scaling at median and best-in-slot gear; `loot.level_offset` never touching epics and legendaries; overrides layered over defaults, a bad overrides file rejected, and the file surviving a deploy; loot never above the owner's level; COMPARE output in all three modes; reload rejecting a bad file; a seed reproducing its layout | ~4,200 lines C, ~800 lines Python, hooks in save.c, fight.c, quest.c, achievements.c, act_obj.c, act_info.c, gear_compare.c, magic.c and toc-state-sync |
| 2 | Hard mode, 4 more themes, boss affixes, party scaling (2a, built 2026-12-02), COMBINE, ADD SOCKET, the gem shop, the remaining achievements. **2b built 2026-12-02:** COMBINE, GEMS, SALVAGE, ADD SOCKET, the gem shop (`gem.shop` row: chipped 5, flawed 3 kills' worth at the stone's level) and the loot/gem/jeweler achievements; the Hard and theme achievements came with 2a | ~1,300 lines + data |
| 3 | Town portal, GMCP maps and items, Oracle, web admin page (**built 2026-12-02**: 3a the maps, 3b the rest) | ~600 lines |
| 4 | Retune after 1-2 weeks with the report tool; then, if wanted, the nightly auto-balancer (`--autotune`, its host timer, `DUNGEON AUTOTUNE`). **The auto-balancer's tooling was built 2026-12-02 and ships switched OFF** (`DUNGEON AUTOTUNE ON` once two weeks of data are in) | overrides and defaults; ~300 lines Python |

## 13. Decisions made (owner can override)
1. **[RISK, hard to undo]** One currency with AQUEST (owner's call). The daily cap at 50+ starts at 1,000.
2. Command DUNGEON with no alias. "dun" is unambiguous, and "del" already lands on DELETE.
3. Levels 5-59, a 5-level entry band, re-checked per floor as a warning. Rewards are own-level fractions, so carrying gains nothing.
4. Normal 4×20-30 rooms, Hard 5 floors, limits 240 and 270 minutes (120 and 140 until Dec 18, 2026; 90 and 110 until Dec 5, 2026), floors generated on arrival, one-way stairs. Large, keeps pace with the party, and keeps memory flat.
5. XP weights 1 / 3 / 8 (0.2 / 6 / 10 until Dec 3, 2026, when ordinary kills paid ~30 XP), 4.6 levels a run below 50 with a smooth taper to the 5-level cap; heroes 9,500 a run (7,250 until Dec 3, about 75% of the best spots then, about the best spots' rate now). Every kill feels worth it, no overshoot.
6. Below 50, 105 quest points per level gained; at 50+, guardian and boss payments total 97 in Normal, 225 in Hard and 293–394 in Nightmare before daily caps.
7. Six qualities with epic at 90-96% and per-run rates of about 1.4 rare, 0.28 epic and 0.07 legendary. Excitement without flooding the top.
8. **[RISK, hard to undo]** Epics and legendaries bind on pickup. Binding can't be added later to items already handed around.
9. **[RISK]** Ceilings include gems; a fully gemmed legendary is at most 104%, below Hyrule.
10. Gems return on UNSOCKET (for a fee). Sockets, drops, SOCKET and UNSOCKET in the MVP; COMBINE, ADD SOCKET and the shop in phase 2. Gems must be usable at launch; the economy levers are tuned from data.
11. WoW-style naming built from ToC's gods and places, with no Blizzard proper names. Names are capped at 36 characters.
12. Diablo-style COMPARE for dungeon items only, built on gear_compare's scores, with plain-word and screenreader modes. Existing COMPARE users see no change.
13. Detailed run logs stay on the host; summaries are public. One tuning file with live reload and version stamps.
14. No PK inside, and enemy looks are borrowed through templates.
15. Loot and gems aim at the receiver's class (owner, 2026-12-02): bases, affixes, gem types, legendary powers and ceilings by the Gear Finder's class weights. Bound epics and legendaries are always the receiver's; rare and below are 10% for another class, for trading. Every gem is someone's best (2026-12-02): ruby the warrior's, emerald the thief's, amethyst the monk's (with a fist row for fist wraps), topaz the cleric's, sapphire the mage's, gloomstone the necromancer's; diamond is everyone's backup. Gems are not held to 6% of a piece; instead each socket reserves its measured share of the base roll, so a fully gemmed legendary still tops out at 104% (section 5; decided 2026-12-02).
16. Gear scaling (owner, 2026-12-02): enemies gain up to +40% HP and +25% damage as the party's gear goes from the world's median to best in every slot, measured with the Gear Finder model per class; rewards unchanged.
17. `loot.level_offset` (owner, 2026-12-02) ships off: junk to rare can roll 1-2 levels low, epics and legendaries never. Turned on only if the drift report shows dungeon gear more than 10% ahead of the world's for a week and the rare and epic shares have been tried first.
18. Live tuning without a deploy (owner, 2026-12-02): repository defaults plus a host overrides file written by TUNE SAVE, backed up by toc-state-sync, untouched by deploys, stamped in every run. A nightly auto-balancer may come in phase 4, bounded and switchable.

## 14. Healing rooms, Hermie's rescue and longer runs (Dec 5, 2026)

A level 51 solo thief with weak gear kept running out of time without ever
dying: 24 minutes on one guardian, 10- and 16-minute rests on the next floor,
and the 90 minutes ran out on floor 3 of 4. The owner asked for more time, a
healing room on each floor, and Hermie to help anyone struggling.

- **Healing room.** One a floor, never on the vault level. `dheal_pick`
  (dungeon_rules.c) walks the floor breadth first from the entry and draws,
  on its own stream (`DRNG_HEAL`), one plain room among the nearest 15% of the
  floor's rooms (`DHEAL_NEAR_PCT`), the entry not counted. If none of those
  is plain, it takes the nearest plain room at all. It becomes
  `DFEAT_HEALING`, so nothing that takes plain or listed rooms puts anything
  there: no trash, extras, unique, vault key, crawlway, or event (event
  creatures walk an allowlist that leaves it out). `dungeon_healing_room`
  names it "A Healing Room" and gives it both regeneration flags (twice the
  hit points and mana a tick, as any healing room in the world). It also
  places a spring (fountain, obj 39806) and a wicker basket (39807) holding
  two loaves (39808, 48 hours of food: a full meal) per member, plus one. The
  map draws it `H` with a key line, the Mudlet map's kind is `healing`, and
  DUNGEON STAT names its vnum. Quitting there banks no rested experience
  (`rest_room_ok` refuses every dungeon room first).
- **Hermie's rescue** (`dungeon_hermie_round`, every combat round). Standard
  runs only: not Hard, not a Nightmare tier, not complete or collapsing.
  Any sign of struggle counts: under a quarter of hit points, three flights
  on the floor (`dungeon_note_flee`, from do_flee), a death in the run, or a
  floor open over 30 minutes. She casts haste and sanctuary (whichever they
  lack, at most 10 ticks), says one of four lines about the dungeons and
  their gear, points to the healing room, pats them on the head and flies
  off. Once a member a floor, never to someone asleep. Logged as a `hermie`
  row (member, floor, why, what was cast). Tests turn her off with
  `TOC_NO_DUNGEON_HERMIE` (tests/live_mud.py sets it unless a test clears
  it).
- **Tuning version 17.** limit_normal 90 -> 120, limit_hard 110 -> 140,
  nightmare limit 100 -> 130 and limit_min 70 -> 90, and role.hp mini
  2.5 -> 2.0. The built-in defaults in dungeon_rules.c and
  dungeon_tiers_rules.c match.
- **Ambushes kept off the start** (later Dec 5; owner, after a solo level
  51 thief met four ambushers four seconds into a run). `event.room
  ambush_near 3`: `dungeon_events_floor_made` rolls no ambush in a room
  within 3 steps of the entry (`dev_steps`, breadth first by compass
  ways). `event.size ambush_solo 1 2`: when an ambush springs and the run
  has one member inside (`dungeon_event_members`), it drops 1-2, not 2-4;
  the log row's `party=` says which. Still tuning version 17 (two fields
  in rows it has). DUNGEON EVENTS lists each ambush room's steps in. A
  staff-made ambush (DUNGEON EVENT AMBUSH) is placed where staff stand.


## 15. Why Normal players kept dying, and the warding shrine (Dec 6, 2026)

Owner: "Just figure out why people keep dying so bad and fix that.  Let's
just add haste and sanc to the shrine at the beginning and make sure people
see it", then "maybe no ambushes unless in a group?", "or ambushes can
happen in hard or nightmare", "the 2 creatures that attack you at the same
time should only start appearing on floor 4".

**What the logs showed.** Every Normal death since the Dec 3 damroll fix
was to two or three creatures at once: a solo level 14 monk to a 2-creature
ambush on top of the creature already in the room, then to a patrol of
three that followed him through three flights (two minutes after Hermie's
haste and sanctuary); a solo level 51 thief nearly died to four ambushers
in his first seconds. One at a time, an ordinary creature was about a
world creature's worth: hit points 0.55 of `dummy_typical_hp`, blow from
`dungeon_curve_damage` x 0.85. Measured against the world (the loader
raises every mobile's damage bonus to at least 3/4 of its level), that
blow is the world's median up to level 20, but 1.4x at 30, 1.5x at 40 and
about 2x at 49-55.

**Changes (Normal only: not Hard, no Nightmare tier).**
- Ordinary creatures (an event's too) strike at most
  `dummy_typical_blow(level)` x `DUNGEON_TRASH_WORLD_BLOW` (1.0) x the
  party/gear multiplier. `dummy_typical_blow` (dummy.c) is the median of
  dice average plus bonus over every prototype within a level, as loaded,
  cached per level. Guardians and bosses keep the curve. A code constant,
  not a tuning field: main tuning rows require every field, so a new one
  would make an older `tuning.live.dat` (the nightly auto-balancer's)
  refuse to load.
- A warding shrine (obj 39809, `OBJ_VNUM_DUNGEON_WARD`, a fixture) stands
  in each floor's entry room (not the vault level). DUNGEON SHRINE there:
  haste and sanctuary for `DUNGEON_WARD_TICKS` (60; first 30) ticks, once a floor
  for each member (`DUNGEON_MEMBER.ward[]`), lengthening a shorter one;
  it does not count as using a shrine for the no-shrine achievement. Each
  member arriving where one stands that has not warded them on that floor
  is told so in yellow (`dungeon_ward_notice`, from `dungeon_move` and
  `move_char`). The log row is `ward`. Hermie now names it too.
- A member alone (`dungeon_event_members` <= 1): no ambush rooms are
  placed (the rolls are still drawn, so the floor's other rolls do not
  move) and one that springs does nothing (`dev_solo_normal`). Groups,
  Hard and Nightmare keep ambushes (solo Hard still `ambush_solo 1 2`).
- Alone, patrols, champion packs, alarms and an elite's band are held by
  `event.size solo 1 2` (`dev_size`): 1 on floors 1-3, at most 2 from
  floor 4 (`DEV_SOLO_PAIR_FLOOR`); an elite counts in his band. One draw
  either way.
- Alone, on floors 1-3 and the vault level, only the creature the member
  is fighting strikes them: any other dungeon creature on them holds its
  blows (`dungeon_waits_turn`, checked at the top of `multi_hit`) until
  that one falls (`DUNGEON_SOLO_PAIR_FLOOR` 4).
- A staff test run (DUNGEON START TEST, `run->test`) keeps the old event
  sizes, ambushes and blows-at-once, so staff can still see every event.
- Still tuning version 17: `solo` is a new field in an `event.*` row,
  which is laid over its default field by field.

### 15a. A Normal run can be finished alone (Dec 6, 2026)

No boss had ever been killed, and nobody had finished a run. The owner:
"we just need ot make sure the entry level normal dungeon is completable by
the players who have tried thusfar" (a monk who played it at levels 10 to
14 and a level 51 thief; Hard and Nightmare stay as they are).

Measured in the test world: a synthetic monk with a player's toughness and
roughly a player's damage, Hermie off, fighting one at a time.

- Ordinary creatures were fine one at a time: about 28 hit points of 150 a
  fight at level 14, about 16 warded. Both monk deaths had been to two or
  three at once, which section 15 ended.
- The floor guardian (2x a creature's hit points, 1.3x the curve's blow)
  left a full-health level 10 or 14 monk at 1 hit point unwarded; warded,
  with a third to two thirds left. Half an hour of ward ran out before
  most floors' guardian (floors took 16 to 49 minutes).
- The boss (6x hit points, 1.5x the curve's blow, one affix below level
  20, two from 20, three from 40) killed the monk every time, warded or
  not: at level 14 a 1,224 hit point boss striking 31 was at two thirds
  of its life when he fell.

So, Normal only (`!run->hard && dungeon_run_tier == 0`, in
`dungeon_mob_new`):

- A boss has `DUNGEON_NORMAL_BOSS_HP` (0.4) of `role.hp boss`: 2.4x a
  creature's hit points, the guardian 2.
- Guardians and bosses strike at most `dummy_typical_blow(level)` x
  `DUNGEON_NORMAL_BIG_BLOW` (1.15) x dmg_mult (x Extra Strong's for a
  boss). At level 51: a guardian's blow 165 -> 67, the boss's 190 -> 67,
  its hit points 25,650 -> 10,260.
- A boss has no affix below `DUNGEON_NORMAL_AFFIX_LEVEL` (20) and one at
  most from it (truncated after `dboss_affix_roll`, so no other draw
  moves). Staff test runs keep `boss.affixes`, as they keep the events.
- The ward lasts 60 ticks (an hour).

Warded, the level 14 monk then beat the boss five fights in five with 47
to 86 of 150 left; at level 10, 81 to 87 of 110; at level 12, 28 of 130.
Unwarded the boss still beats a player with little gear, which is what the
ward and Hermie are for. Constants, not tuning rows: `role.hp` and
`role.dmg` are shared with Hard, and a new field in a main row would break
an older `tuning.live.dat`.

## 16. Hidden affixes on rare, epic and legendary loot (Dec 7, 2026)

Rare, epic and legendary dungeon pieces now roll one extra hidden affix
when created (`dl_add_hidden` in `src/dungeon_loot.c`), giving `identify`
a real purpose alongside `COMPARE`.

- **Roll & scaling (`src/dungeon_loot.h`):** one apply chosen from a
  class-suited weighted pool for the piece's aimed class (`dloot_aim_class`):
  stats (`STR`/`DEX`/`INT`/`WIS`/`CON`), `HITROLL`, `DAMROLL`, `HIT`, `MANA`,
  `SAVING_SPELL`, or `AC`, scaled with `dl_standard` and `dl_scaled` by item
  level and quality factor:
  - Rare: `DLOOT_HIDDEN_PCT_RARE` = `0.45` (small)
  - Epic: `DLOOT_HIDDEN_PCT_EPIC` = `0.70` (medium)
  - Legendary: `DLOOT_HIDDEN_PCT_LEGENDARY` = `1.00` (large)
- **Storage (no player-file format change):** uses the existing `gsn_socket`
  object affect (`AffD 'socket'`) with `level = DLOOT_HIDDEN_LEVEL_BASE + apply`
  (`300 + apply`), `location = APPLY_NONE`, `modifier = real_modifier`,
  `duration = -1`, `bitvector = 0`. Because `location == APPLY_NONE` and
  `level >= 300`, it survives save/load, quit, rent and death while adding
  nothing to character stats, `COMPARE`, `dloot_score`, or `dloot_socket_fits`,
  and is never counted as a socket or reforged while hidden. Existing player
  items are untouched.
- **Revealing (`dloot_reveal_hidden`):** converts the affect in place to a
  normal `type = -1` live affect (calling `affect_modify` immediately if the
  piece is worn) and prints `"Identifying it awakens a hidden power: +N <stat>."`
  Triggered by:
  1. `cast identify <item>` (`spell_identify` in `src/magic.c`; works on
     carried or worn items);
  2. reading a scroll of identify (`do_recite`, including the dungeon's
     `"scroll of plain sight"`);
  3. Mirabel Ashgrove's `IDENTIFY <item>` command (`do_identify` in
     `src/jeweler.c`), for `DLOOT_IDENTIFY_FEE_KILLS` = `3` kills' worth of
     coin at the piece's level (`dloot_identify_fee`).
- **LORE (`do_lore` in `src/magic2.c`):** never reveals the hidden affix,
  instead printing `"You sense something more lies hidden in it."`
- **Display, tooltip card & GMCP:** `LOOK` / `dloot_card` prints `"A hidden
  power waits to be identified."` while hidden; `COMPARE` and pickup upgrade
  lines rate the piece without the hidden affix and append `(+1 hidden)`.
  From Dec 8, 2026 (`98ce2deb0`), `cast identify` works on carried, worn, and
  floor items, prints a COMPARE-style tooltip card (`identify_card` in
  `src/dungeon_compare.c`) with summed stats and a live `COMPARE` verdict
  (`dq_verdict`), and characters who know `identify` see `(Upgrade)` beside
  gear upgrades in `LOOK`, `INVENTORY`, and `EXAMINE` (`identify_upgrade`).
  `Char.Items` (`src/dungeon_gmcp.c`) adds `"hidden":true/false` in
  `"dungeon"`; Mudlet package `1.5.26` (`tocMudlet.itemNote`) appends
  `"hidden"` in the Items pane.
