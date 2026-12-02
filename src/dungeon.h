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
int   dungeon_saved_room     ( CHAR_DATA *ch, int vnum );   /* save.c */
int   dungeon_loaded_room    ( int vnum );                  /* save.c */
ROOM_INDEX_DATA *dungeon_corpse_room ( int vnum );          /* corpses.c */
const char *dungeon_where_text ( CHAR_DATA *viewer, CHAR_DATA *victim );
bool  dungeon_where_hidden   ( CHAR_DATA *viewer, CHAR_DATA *victim );

/* Rules the rest of the game asks. */
bool  dungeon_pk_refused     ( CHAR_DATA *ch, CHAR_DATA *victim );  /* is_safe */
bool  dungeon_travel_refuses ( CHAR_DATA *ch, ROOM_INDEX_DATA *to );
bool  dungeon_move_refused   ( CHAR_DATA *ch, int door );           /* move_char */
bool  dungeon_award_kill     ( CHAR_DATA *gch, CHAR_DATA *victim, int members );
void  dungeon_death          ( CHAR_DATA *victim, CHAR_DATA *killer ); /* raw_kill */
void  dungeon_login          ( CHAR_DATA *ch );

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
/* A gem drop (wave B); wave A returns NULL. */
OBJ_DATA *dungeon_roll_gem   ( CHAR_DATA *receiver, int level, int source );
/* A member's gear factor g, 0 (median gear or worse) to 1 (best in every
   slot), by the Gear Finder's model (section 2, "Gear scaling"). Wave A
   returns 0, so enemies are not scaled by gear yet. */
double    dungeon_gear_factor ( CHAR_DATA *ch );
/* A row of a run's detail log, log/dungeons/<yyyymmdd>-<run>.tsv (section
   9). Wave A writes nothing; the public summary row is written anyway. */
void      dungeon_log_event  ( int run_id, const char *kind, const char *fields );

#endif /* DUNGEON_H */
