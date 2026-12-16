/*
 * dungeon_sets.h -- the dungeons' item sets (src/dungeon_sets.c; HELP
 * SETS). A set is a few epic or legendary pieces of one theme made for a
 * group of classes; wearing two, four and all of them gives bonuses as
 * affects of the non-player skill 'set bonus' (gsn_dungeon_set, merc.h).
 * The sets and their numbers are area/dungeon/sets.dat, read at the first
 * use and at DUNGEON SETS RELOAD, refused whole when anything is wrong.
 *
 * The power ceilings hold with a set: every set piece keeps back the full
 * set's share of its own ceiling (dungeon_loot.c's dl_make lowers its
 * base by it, as it does for a socket), and the bonuses a character wears
 * are that share of the summed ceilings of the pieces worn -- so a full
 * set with every socket filled still tops out at the legendary cap.
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_SETS_H
#define DUNGEON_SETS_H

/* A piece's set number (sets.dat's #SET), 0 for anything else. The mark
   is an object affect of gsn_dungeon_set whose level is the number; it
   saves as any affect does. */
int    dungeon_set_of          ( const OBJ_DATA *obj );
/* A piece of a set sets.dat still has: green in lists, [Set], (set). */
bool   dungeon_set_piece       ( const OBJ_DATA *obj );
/* The percent of its ceiling a set piece keeps back (SOCKET's check). */
double dungeon_set_reserve_pct ( const OBJ_DATA *obj );

/* The loot hook (dungeon_loot.c dungeon_roll_loot): whether this epic or
   legendary roll is a set piece, and if so the set, the slot it is for
   and the share it keeps back. 0 for an ordinary piece. */
int    dungeon_set_roll        ( CHAR_DATA *receiver, int cls, int quality, int run_id,
                                 const char **slot, double *reserve_pct );
/* Makes a just-rolled piece the set's piece for its slot: the mark, its
   name and keywords, the history's first line; a "set" row in the run's
   detail log when run_id names one. */
void   dungeon_set_mark        ( OBJ_DATA *obj, int set_id, int run_id, CHAR_DATA *receiver,
                                 int source );

/* Worn sets: refresh the bonuses after a piece goes on or comes off
   (handler.c equip_char / unequip_char), at login and each tick (any
   death or strip that took them is put right); quietly when `quiet`. */
void   dungeon_set_refresh     ( CHAR_DATA *ch, bool quiet );
void   dungeon_sets_tick       ( void );
/* The Gear Finder's score of the set bonuses ch wears (dungeon_compare.c
   dungeon_gear_score adds it). */
double dungeon_set_worn_score  ( CHAR_DATA *ch );
/* Preview the set-bonus affects ch would wear if gone1/gone2/gone3 were
   removed and added were equipped (any may be NULL). Pure, no mutation. */
int    dungeon_set_preview     ( CHAR_DATA *ch,
                                 const OBJ_DATA *gone1, const OBJ_DATA *gone2,
                                 const OBJ_DATA *gone3, const OBJ_DATA *added,
                                 AFFECT_DATA *out, int max );
/* save.c: the pools to save, without what worn sets add (never saved). */
void   dungeon_set_saved_pools ( CHAR_DATA *ch, int *hit, int *max_hit, long long *carry_hit,
                                 int *mana, int *max_mana, long long *carry_mana );
/* A full set's spell, now and then in a fight (fight.c violence_update). */
void   dungeon_set_round       ( CHAR_DATA *ch );
/* The card's set lines: LOOK, EXAMINE (dloot_card) and COMPARE. */
void   dungeon_set_card        ( CHAR_DATA *ch, OBJ_DATA *obj, bool reader );
/* DUNGEON SETS ... (staff; dungeon.c's dispatch). True when handled. */
bool   dungeon_sets_staff      ( CHAR_DATA *ch, const char *arg, char *argument );

/* dungeon_loot.c's side of it, for this file. */
OBJ_DATA *dloot_make_set_piece ( int cls, int level, int quality, const char *slot,
                                 double reserve_pct, const char *finder );
double dloot_affect_score      ( int cls, int location, int modifier );
const char *dloot_piece_slot_name ( const OBJ_DATA *obj );
double dloot_slot_ceiling      ( int cls, const char *slot, int level );
double dloot_fill_best_gems    ( OBJ_DATA *obj, int cls );
int    dloot_class_named       ( const char *name );
const char *dloot_class_word   ( int cls );

/* dungeon.c's side: the theme of a run, of a dungeon creature's run, and
   the themes there are. NULL / 0 when there is none. */
const char *dungeon_run_theme_key ( int run_id );
const char *dungeon_mob_theme_key ( const CHAR_DATA *mob );
int         dungeon_theme_count   ( void );
const char *dungeon_theme_key_at  ( int index );

#endif /* DUNGEON_SETS_H */
