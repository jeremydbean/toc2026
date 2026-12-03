/*
 * dungeon_events.h -- the random dungeons' encounters and events: champion
 * packs, rare elites, patrols, ambushes, mimic and cursed chests, the
 * treasure runner, blessing shrines, corridor traps, the wandering
 * merchant, lore books and the challenge room (dungeon_events.c).
 *
 * dungeon.c owns the runs; this file keeps only plain numbers about them
 * (no pointer to a character or an object outlives a call) and reads a
 * floor through the accessors at the end of this header, which dungeon.c
 * defines in its "dungeon events" block. Every event is a row of the
 * run's detail log (kind "event").
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_EVENTS_H
#define DUNGEON_EVENTS_H

#include "dungeon_rules.h"

/* Templates (area/dungeon.are). */
#define OBJ_VNUM_DEVENT_CHEST       39870   /* a plain treasure chest */
#define OBJ_VNUM_DEVENT_MIMIC       39871   /* the same, a mimic */
#define OBJ_VNUM_DEVENT_CURSED      39872   /* the same, cursed */
#define OBJ_VNUM_DEVENT_LORE        39873   /* a lore book */
#define OBJ_VNUM_DEVENT_RUNES       39874   /* the challenge room's runes */
#define OBJ_VNUM_DEVENT_PRIZE       39875   /* the challenge's prize chest */
#define MOB_VNUM_DEVENT_MERCHANT    39870   /* the wandering merchant (a shop) */
#define MOB_VNUM_DEVENT_RUNNER      39871   /* the treasure runner */

/* The events' own random stream (dungeon_rules.h: never the layout's,
   the enemies' or any other's). */
#define DEVENT_STREAM  DRNG_EVENTS

/* What a creature of an event is (CHAR_DATA.dungeon_event: kind, group,
   affixes). */
#define DEV_NONE       0
#define DEV_CHAMPION   1
#define DEV_ELITE      2        /* the rare elite itself */
#define DEV_MINION     3        /* its followers */
#define DEV_PATROL     4
#define DEV_AMBUSH     5
#define DEV_MIMIC      6
#define DEV_RUNNER     7
#define DEV_MERCHANT   8
#define DEV_WAVE       9        /* a cursed chest's guardians */
#define DEV_CHALLENGER 10       /* the challenge room's */
#define DEV_ALARM      11       /* come running at a trap's alarm */
#define DEV_KINDS      12

#define DEV_KIND( e )    ( (e) & 31 )
#define DEV_GROUP( e )   ( ( (e) >> 5 ) & 31 )
#define DEV_AFFIXES( e ) ( ( (e) >> 10 ) & 63 )
#define DEV_MAKE( kind, group, affixes ) \
    ( (kind) | ( (group) << 5 ) | ( (affixes) << 10 ) )

/* Hooks, each one call in the file named. */
void  dungeon_events_boot        ( void );                           /* dungeon_boot */
void  dungeon_events_floor_made  ( int run_id, int f );              /* dungeon.c */
void  dungeon_events_floor_freed ( int run_id, int f );              /* dungeon.c */
void  dungeon_events_cleared     ( int run_id, int f );              /* DUNGEON CLEAR */
void  dungeon_events_death       ( CHAR_DATA *victim, CHAR_DATA *receiver,
                                   int run_id, int f );              /* dungeon_death */
void  dungeon_events_fight_round ( CHAR_DATA *ch );                  /* dungeon_boss_round */
void  dungeon_events_round       ( void );                           /* update_round */
void  dungeon_events_entered     ( CHAR_DATA *ch );                  /* move_char */
bool  dungeon_events_open        ( CHAR_DATA *ch, OBJ_DATA *obj );   /* do_open */
bool  dungeon_events_bless       ( CHAR_DATA *ch, OBJ_DATA *shrine );/* dungeon_shrine */
const char *dungeon_events_blessing ( const OBJ_DATA *shrine );      /* its log word */
bool  dungeon_events_detect_traps( CHAR_DATA *ch );                  /* spell_detect_traps */
bool  dungeon_events_search      ( CHAR_DATA *ch, const char *arg, int chance ); /* do_search */
void  dungeon_events_status      ( CHAR_DATA *ch );                  /* dungeon_status */
bool  dungeon_events_command     ( CHAR_DATA *ch, const char *arg, char *argument );
/* A champion's or a rare elite's line in a room's list: plain in the
   colour of its kind, "[Champion] " before it, or " (champion)" after it
   for a screen reader (show_char_to_char_0). Anything else: plain back. */
const char *dungeon_event_list_name ( CHAR_DATA *viewer, const CHAR_DATA *victim,
                                      const char *plain, char *out, size_t size );
bool  dungeon_event_runner       ( const CHAR_DATA *ch );   /* lure, holds, dazes */
bool  dungeon_event_refuses_hold ( CHAR_DATA *ch, CHAR_DATA *victim );
bool  dungeon_event_harmless     ( const CHAR_DATA *ch );   /* never strikes back */
/* The tuning's event rows checked whole (every path that commits a table). */
bool  dungeon_events_tune_check  ( const DTUNE_TABLE *t, char *err, size_t errsz );

/* ------------------------- dungeon.c's side: a floor, read and peopled */

typedef struct devent_floor
{
    int    run_id, slot, floor, floors;
    int    level, foe;                  /* the floor's level; its creatures' */
    bool   hard, test;
    uint32_t seed;
    char   theme[DTHEME_KEY];
    char   name[64];                    /* the run's name, for the loot */
    int    count, entry, stairs, guard;
    int    feature[DLAYOUT_MAX_ROOMS];
    ROOM_INDEX_DATA *room[DLAYOUT_MAX_ROOMS];
} DEVENT_FLOOR;

/* A floor that is made and not freed; false otherwise. */
bool  dungeon_event_floor        ( int run_id, int f, DEVENT_FLOOR *out );
/* The floor a room is on, and the room's index there. */
bool  dungeon_event_floor_at     ( const ROOM_INDEX_DATA *room, DEVENT_FLOOR *out, int *idx );
/* A world creature's look from the run's theme, near a level. */
MOB_INDEX_DATA *dungeon_event_look ( int run_id, DRNG *r, int level );
/* A creature of the floor, scaled as every one is (party, gear, Hard). A
   DROLE_TRASH one is counted with the floor's (its experience shared). */
CHAR_DATA *dungeon_event_mob     ( int run_id, int f, int role, int level,
                                   MOB_INDEX_DATA *look, ROOM_INDEX_DATA *room );
/* DTAG of the run, floor and role, for a creature made here. */
int   dungeon_event_tag          ( int run_id, int f, int role );
/* Takes n creatures that left the floor (not slain) off its count. */
void  dungeon_event_uncount      ( int run_id, int f, int n );
/* An active member of the run, a player. */
bool  dungeon_event_member       ( int run_id, const CHAR_DATA *ch );
/* Each member of the run inside it, for rewards: up to max into out. */
int   dungeon_event_members      ( int run_id, CHAR_DATA **out, int max );
/* The boss's affix code, for any creature: what its affixes do this
   round, each use at `strength` (1 the boss's). */
void  dungeon_event_affixes      ( CHAR_DATA *ch, const int *affix, int n, int round,
                                   double strength );
void  dungeon_event_party        ( int run_id, const char *text );

#endif /* DUNGEON_EVENTS_H */
