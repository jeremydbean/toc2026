/*
 * dungeon.h -- Diablo-style random dungeons (wiki/dungeon-design.md).
 *
 * Wave A (2026-12-02) is the core: DUNGEON START/JOIN/LEAVE/RETURN/
 * STATUS, floors made on arrival from a seed, one-way stairs, collapse,
 * the saved-room and corpse rules, experience and quest points, the first
 * achievements, live tuning and the staff commands, all behind a switch
 * that is off at boot. Wave B fills the stubs at the end of this file:
 * loot, gems, gear scaling and the per-run detail log.
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_H
#define DUNGEON_H

/* Vnums. Templates and the hall are area/dungeon.are; runtime rooms are
   made in a slot of DUNGEON_SLOT vnums a run, and no area file may use
   them (tests/test_dungeon_core.py). */
#define DUNGEON_TEMPLATE_LO     39800
#define DUNGEON_TEMPLATE_HI     39999
#define DUNGEON_ROOM_LO         40000
#define DUNGEON_ROOM_HI         59999
#define DUNGEON_SLOT            160
#define DUNGEON_MAX_RUNS        125
#define DUNGEON_MAX_FLOORS      5
#define DUNGEON_MAX_PARTY       4
/* Dec 2026: a run's vault level, below a floor's side passage, is floor
   index DUNGEON_MAX_FLOORS: the slot's last DLAYOUT_BONUS_ROOMS vnums. */
#define DUNGEON_BONUS_FLOOR     DUNGEON_MAX_FLOORS
#define DUNGEON_FLOOR_SLOTS     ( DUNGEON_MAX_FLOORS + 1 )

#define DUNGEON_AREA_FILE       "dungeon.are"
#define ROOM_VNUM_DUNGEON_HALL  39800
#define MOB_VNUM_DUNGEON_WARDEN 39800
#define MOB_VNUM_DUNGEON_JEWELER 39801
#define MOB_VNUM_DUNGEON_TRASH  39810
#define MOB_VNUM_DUNGEON_MINI   39811
#define MOB_VNUM_DUNGEON_BOSS   39812
#define OBJ_VNUM_DUNGEON_KEY    39800
#define OBJ_VNUM_DUNGEON_SHRINE 39801
#define OBJ_VNUM_DUNGEON_CHEST  39802
#define OBJ_VNUM_DUNGEON_LIGHT  39803
/* A floor's healing room (owner, Dec 5, 2026): its spring, its basket and
   the bread in it (dungeon.are). */
#define OBJ_VNUM_DUNGEON_SPRING 39806
#define OBJ_VNUM_DUNGEON_BASKET 39807
#define OBJ_VNUM_DUNGEON_BREAD  39808
/* Normal's warding shrine at each floor's entry: haste and sanctuary, once
   a floor for each member (owner, Dec 6, 2026). */
#define OBJ_VNUM_DUNGEON_WARD   39809
/* A draught's kind, in its value[4] (owner, Dec 6, 2026): healing and
   mana draughts give back a share of the drinker's most hit points or
   mana as well as casting their spell, Diablo's potions in ToC. */
#define DRAUGHT_HEAL 1
#define DRAUGHT_MANA 2
void  dungeon_draught_quaffed ( CHAR_DATA *ch, int kind );   /* do_quaff */
/* Item template stubs for wave B's loot: 39820 weapon to 39836 stone. */
#define OBJ_VNUM_DUNGEON_ITEM_LO 39820
#define OBJ_VNUM_DUNGEON_ITEM_HI 39836

/* Boot and the clock. */
void  dungeon_boot           ( void );  /* tuning, themes, pools, switch (db.c) */
void  dungeon_boot_recover   ( void );  /* runs a crash left open (comm.c) */
void  dungeon_update         ( void );  /* each tick (update.c) */

/* Where things are. */
bool  dungeon_vnum           ( int vnum );   /* the runtime range */
bool  dungeon_room           ( const ROOM_INDEX_DATA *room );
void  dungeon_ward_notice    ( CHAR_DATA *ch );      /* move_char: the entry's warding shrine */
bool  dungeon_waits_turn     ( const CHAR_DATA *ch, const CHAR_DATA *victim );   /* multi_hit */
bool  dungeon_guardian_mob   ( const CHAR_DATA *ch );     /* shown (Guardian) */
bool  dungeon_boss_mob       ( const CHAR_DATA *ch );     /* the run's final boss */
void  dungeon_arrival_mark   ( CHAR_DATA *ch, const ROOM_INDEX_DATA *room );
void  dungeon_arrival_tick   ( CHAR_DATA *ch );
bool  dungeon_arrival_grace  ( const CHAR_DATA *mob, const CHAR_DATA *victim );
int   dungeon_saved_room     ( CHAR_DATA *ch, int vnum );   /* save.c */
int   dungeon_loaded_room    ( int vnum );                  /* save.c */
ROOM_INDEX_DATA *dungeon_corpse_room ( int vnum );          /* corpses.c */
const char *dungeon_where_text ( CHAR_DATA *viewer, CHAR_DATA *victim );
const char *dungeon_room_where ( const ROOM_INDEX_DATA *room );
bool  dungeon_where_hidden   ( CHAR_DATA *viewer, CHAR_DATA *victim );

/* Rules the rest of the game asks. */
bool  dungeon_pk_refused     ( CHAR_DATA *ch, CHAR_DATA *victim );  /* is_safe */
bool  dungeon_travel_refuses ( CHAR_DATA *ch, ROOM_INDEX_DATA *to );
bool  dungeon_move_refused   ( CHAR_DATA *ch, int door );           /* move_char */
/* A run's vault door, shut and locked: only its key (do_doorbash). */
bool  dungeon_vault_lock     ( const ROOM_INDEX_DATA *room, const EXIT_DATA *pexit );
bool  dungeon_is_fixture     ( const OBJ_DATA *obj );   /* run-bound: never leaves a floor */
/* A vault key opens only the run that made it (has_key). */
bool  dungeon_key_fits       ( const OBJ_DATA *key, const ROOM_INDEX_DATA *room );
bool  dungeon_award_kill     ( CHAR_DATA *gch, CHAR_DATA *victim, int members );
/* Dec 2026: SEARCH (no argument, or ROOM/WALLS/HERE) in a run's room looks
   for a secret room's hidden way (do_search); true when it answered. */
bool  dungeon_search         ( CHAR_DATA *ch, const char *arg );
void  dungeon_death          ( CHAR_DATA *victim, CHAR_DATA *killer ); /* raw_kill */
void  dungeon_login          ( CHAR_DATA *ch );

/* Mob protection (Dec 2, 2026): a run's creatures leave it only by dying.
   Each refusal is said to ch and is true; staff are never refused. */
bool  dungeon_creature       ( const CHAR_DATA *ch );   /* tagged by a run */
bool  dungeon_trash_mob      ( const CHAR_DATA *ch );   /* regular dungeon trash (not boss/guardian/unique) */
/* trap the soul, charm person, dominate mind (msg NULL: the default). */
bool  dungeon_creature_kept  ( CHAR_DATA *ch, CHAR_DATA *victim, const char *msg );
/* Farslay at one from outside its run (spell_vengence, do_recite). */
bool  dungeon_farslay_refused( CHAR_DATA *ch, CHAR_DATA *victim );
/* STEAL of anything but coins from one (do_steal). */
bool  dungeon_steal_refused  ( CHAR_DATA *ch, CHAR_DATA *victim, const char *what );
/* And one lets go of nothing while it lives: can_drop_obj (handler.c). */

/* Phase 2a: a boss's affixes each round of its fight (violence_update),
   an instant kill as one hard blow to a boss (raw_kill), and whether a
   run is a Hard one (dungeon_loot.c's boss rates). */
void  dungeon_boss_round     ( CHAR_DATA *ch );
bool  dungeon_boss_cheats_death ( CHAR_DATA *killer, CHAR_DATA *victim );
/* Whom a dungeon creature's blow on the whole room passes over: not a
   member of its run, whatever the levels (dungeon.c). */
bool  dungeon_area_spares    ( CHAR_DATA *ch, CHAR_DATA *vch );
/* damage(): a blow landed on a dungeon boss (what Farslay noted is stale);
   Farslay, before it sets a boss's hit points to one: what it had. */
void  dungeon_boss_struck    ( const CHAR_DATA *ch );
void  dungeon_boss_before_instant_kill ( const CHAR_DATA *ch );
/* raw_kill: a creature's corpse on a dungeon floor holds only untouched
   things (dungeon_spill) until a player takes them out. */
void  dungeon_corpse_untouched ( OBJ_DATA *corpse );
bool  dungeon_run_hard       ( int run_id );

/* ---------------------------------------------------- wave B's stubs */

/* Where a drop came from, for loot and gems. */
#define DLOOT_TRASH   1
#define DLOOT_MINI    2
#define DLOOT_VAULT   3
#define DLOOT_BOSS    4

/* Qualities, junk to legendary. */
#define DQUALITY_JUNK       0
#define DQUALITY_COMMON     1
#define DQUALITY_MAGIC      2
#define DQUALITY_RARE       3
#define DQUALITY_EPIC       4
#define DQUALITY_LEGENDARY  5

/* One drop for `receiver` (wave B: dungeon_loot.c, sections 4-5). `level`
   is the level to roll at, `source` a DLOOT_ value, `quality` a
   DQUALITY_ value or -1 to roll one. Wave A returns NULL: nothing drops. */
OBJ_DATA *dungeon_roll_loot  ( CHAR_DATA *receiver, int level, int source, int quality );
/* A pile of coin worth `copper`, in the largest coin that keeps it to 1%
   (dungeon.c); NULL under a silver. */
OBJ_DATA *dungeon_coin_object( long copper );
/* A gem drop (wave B); wave A returns NULL. */
OBJ_DATA *dungeon_roll_gem   ( CHAR_DATA *receiver, int level, int source );
/* A member's gear factor g, 0 (median gear or worse) to 1 (best in every
   slot), by the Gear Finder's model (section 2, "Gear scaling"). Wave A
   returns 0, so enemies are not scaled by gear yet. */
double    dungeon_gear_factor ( CHAR_DATA *ch );
/* A row of a run's detail log, log/dungeons/<yyyymmdd>-<run>.tsv (section
   9). Wave A writes nothing; the public summary row is written anyway. */
void      dungeon_log_event  ( int run_id, const char *kind, const char *fields );
/* Hermie's rescue in a standard run (owner, Dec 5, 2026): a member's flight
   counted (fight.c, do_flee), and the round's look for anyone struggling
   (update.c, update_round). */
void      dungeon_note_flee  ( CHAR_DATA *ch );
void      dungeon_hermie_round ( void );

/* ------------------------- wave B: compare, gear scaling and the logs */
/* dungeon_compare.c (section 6 and the gear scaling of section 2) and
   dungeonlog.c (section 9). */

/*
 * An item's quality: a DQUALITY_ value, or -1 for anything that is not
 * dungeon loot. The ONE accessor COMPARE, LOOK, the one-liners, the logs,
 * the jeweler and the loot itself read and write; only these two bodies
 * (dungeon_compare.c) know how a quality is kept -- the "Quality: <q>"
 * line of the item's history (its "provenance" extra description).
 */
int         dungeon_item_quality     ( const OBJ_DATA *obj );
void        dungeon_item_set_quality ( OBJ_DATA *obj, int quality );
const char *dungeon_quality_name     ( int quality );   /* "Rare" */
/*
 * An item's name as a list shows it to ch (inventory, the floor, LOOK IN a
 * container or corpse, EQUIPMENT, a shop's LIST, a stash): plain (its
 * short or long description) in its quality's colour, or "[Rare] " before
 * it with colour off, or " (rare)" after it for a screen reader. Written
 * into out; an ordinary item gets plain back, the same pointer.
 */
const char *dungeon_item_list_name   ( CHAR_DATA *ch, const OBJ_DATA *obj,
                                       const char *plain, char *out, size_t size );

/* What COMPARE measures, for dungeon_compare.c (gear_compare.c fills it:
   the item on in place of what is in that slot, all else as it stands). */
typedef struct gear_figures
{
    double melee, spell, toughness;     /* damage a round, mana, eff. hp */
    double spell_share;                 /* 0..1 of the damage from spells */
    int    hitroll, damroll, max_hit, max_mana, max_move;
    int    average_ac, saving_throw;
    int    stat[MAX_STATS];
} GEAR_FIGURES;

/* gear_compare.c: obj against what it would replace (the weaker of a
   pair), or against the empty slot. False when it is worn nowhere. *worn
   is the piece it replaces or NULL; *score is above zero for an upgrade
   (COMPARE's verdict), *damage and *tough the fractional changes. */
bool  gear_compare_figures   ( CHAR_DATA *ch, OBJ_DATA *obj, OBJ_DATA **worn,
                               GEAR_FIGURES *a, GEAR_FIGURES *b, double *score,
                               double *damage, double *tough, bool *usable );
/* A character's weapon damage a round and toughness as they stand. */
void  gear_char_figures      ( CHAR_DATA *ch, double *melee, double *toughness );
/* COMPARE's Diablo layout for a dungeon item (do_compare calls it once it
   has measured; false leaves today's layout). */
bool  dungeon_compare_show   ( CHAR_DATA *ch, OBJ_DATA *obj1, OBJ_DATA *obj2,
                               const GEAR_FIGURES *a, const GEAR_FIGURES *b,
                               double score, double damage, double tough,
                               bool usable1, const char *why1 );
/* A quality's colour escape for this viewer, "" with colour off. */
const char *dungeon_quality_colour( CHAR_DATA *ch, int quality );
/* LOOK and EXAMINE on a dungeon item (act_move.c). */
void  dungeon_tooltip        ( CHAR_DATA *ch, OBJ_DATA *obj );
/* IDENTIFY's card for any item (dungeon_compare.c, Dec 8, 2026). */
void  identify_card          ( CHAR_DATA *ch, OBJ_DATA *obj );
/* Would COMPARE call it an upgrade, for one who knows IDENTIFY? */
bool  identify_upgrade       ( CHAR_DATA *ch, OBJ_DATA *obj );
/* Whether carried item obj is a wearable upgrade for ch (better score, or
   equal score with higher dungeon rarity); sets *score_out when non-NULL. */
bool  gear_item_is_upgrade   ( CHAR_DATA *ch, OBJ_DATA *obj, double *score_out );
/* "Upgrade: +9% damage per round over your longsword." on GET and when a
   personal drop lands; nothing for an item you could not wear. */
void  dungeon_upgrade_line   ( CHAR_DATA *ch, OBJ_DATA *obj );

/* Gear scaling: the Gear Finder's score of a piece for a class (its
   CLASS_WEIGHTS, read from tuning.dat's weights rows), of a character's
   worn gear, and the median and best marks for a class and level. */
double dungeon_item_score    ( OBJ_DATA *obj, int cls );
double dungeon_gear_score    ( CHAR_DATA *ch, double *dungeon_part );
void   dungeon_gear_marks    ( int cls, int level, double *median, double *best );
/* key=value text of a member for the run and floor-gen rows: serial,
   level, class, remorts, damage a round, toughness, score, marks, g. */
void   dungeon_gear_fields   ( CHAR_DATA *ch, char *buf, size_t size );
/* DUNGEON GEAR (staff): marks, scores and the factor. */
void   dungeon_gear_staff    ( CHAR_DATA *ch, char *argument );

/* The detail log (dungeonlog.c). A run's file is opened at its start and
   closed at its end; test runs write under log/dungeons/test/. */
void  dungeon_log_begin      ( int run_id, bool test );
void  dungeon_log_finish     ( int run_id );
void  dungeon_log_tick       ( void );      /* each tick: flush, gear rows */
void  dungeon_log_item       ( int run_id, const char *kind, CHAR_DATA *owner,
                               OBJ_DATA *obj, int source );
void  dungeon_log_item_with  ( int run_id, const char *kind, CHAR_DATA *owner,
                               OBJ_DATA *obj, int source, const char *extra );
void  dungeon_log_report     ( CHAR_DATA *ch, char *argument );   /* REPORT */
void  dungeon_log_simulate   ( CHAR_DATA *ch, char *argument );   /* SIMULATE */
/* dungeon.c: a public row of log/dungeons.tsv, and the tuning in force. */
void  dungeon_summary_row    ( const char *kind, int run_id, const char *fields );
const struct dungeon_tuning *dungeon_tuning_now  ( void );
bool  dungeon_is_open        ( void );       /* the switch (dungeon_herald.c) */
bool  dungeon_ran_today      ( CHAR_DATA *ch );  /* in a run, or started one today */
#define MOB_VNUM_DUNGEON_HERALD 2411            /* dresden.are: walks Dresden */
bool  dungeon_herald_mob     ( const CHAR_DATA *ch );  /* is_safe, is_safe_spell */
/* move_char: a player walked in on the herald, or he on them -- his bell
   and his pamphlet, once a character (dungeon_herald.c). */
void  dungeon_herald_entered ( CHAR_DATA *ch );
#define OBJ_VNUM_DUNGEON_PAMPHLET 39805         /* dungeon.are: the herald's pamphlet */
const struct dtune_table    *dungeon_tuning_table( void );

/* GMCP Dungeon.Status (Dec 7, 2026): the floor's progress, as DUNGEON
   says it, to a client that takes "Dungeon"; sent when it changes. */
void  dungeon_gmcp_status    ( struct descriptor_data *d );

#endif /* DUNGEON_H */
