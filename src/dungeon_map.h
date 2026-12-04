/*
 * dungeon_map.h -- Mudlet floor maps for the random dungeons, phase 3a
 * (wiki/dungeon-design.md, sections 10 and 12; AGENTS.md, "Dungeons phase
 * 3a: Mudlet maps").
 *
 * A client whose Core.Supports names "Dungeon" is sent the floor it stands
 * on as it is explored: Dungeon.Map (the whole revealed floor) on arrival,
 * Dungeon.Room (the room stood in and what it reveals) on every change of
 * Room.Info within the floor, Dungeon.End when the client's floor is left
 * or the run is over. Only rooms the character has entered on the floor
 * are sent, with their exits; the stair down once it was seen open; a
 * vault or the boss's chamber once entered or seen through an exit.
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_MAP_H
#define DUNGEON_MAP_H

#include "dungeon_rules.h"

/* A floor as dungeon.c holds it, read through dungeon_map_floor. */
typedef struct dungeon_map_floor
{
    int              run_id;
    int              floor;         /* 0-based */
    int              floors;
    int              index;         /* the room's index on the floor, or -1 */
    bool             last;          /* the boss's floor */
    bool             stairs_open;
    const char      *name;          /* the run's theme name */
    const DLAYOUT   *layout;
    ROOM_INDEX_DATA *const *rooms;  /* layout->count of them */
    bool             bonus;         /* Dec 2026: the run's vault level */
    int              parent;        /* the floor (0-based) it lies below */
} DUNGEON_MAP_FLOOR;

/* dungeon.c (its phase 3a hook): the floor a runtime room is on, and
   whether a run is still open. */
bool  dungeon_map_floor      ( const ROOM_INDEX_DATA *room, DUNGEON_MAP_FLOOR *out );
bool  dungeon_map_run_live   ( int run_id );

/* dungeon_map.c: gmcp_send_room calls these. */
/* Room.Info's "map" for a dungeon room, for a client that takes the maps. */
/* *whole: the character holds this run's map (the client is told, so a
   map taken up or put away changes Room.Info and the floor is sent again). */
bool  dungeon_map_place      ( const DESCRIPTOR_DATA *d, const ROOM_INDEX_DATA *room,
                               char *area, size_t size, int *x, int *y, int *z,
                               bool *whole );
/* After a Room.Info went out: End, Map or Room as the floor needs. */
void  dungeon_map_room_sent  ( DESCRIPTOR_DATA *d, ROOM_INDEX_DATA *room );

/* ------------------------------------------- the tattered dungeon map */
/* One ordinary enemy of each run's first floor carries it (owner,
   2026-12-02): ITEM_MAP, value[0] 0 so save.c never writes it, value[1]
   the run it maps. Held, every floor of that run is shown whole; LOOK or
   READ draws the floor stood on. It crumbles when it would leave the run. */
#define OBJ_VNUM_DUNGEON_MAP    39804
#define DRNG_MAP                4u      /* its own stream: no other roll moves */

/* dungeon.c's hook block: whether a creature is one of a run's ordinary
   enemies. */
bool  dungeon_map_trash_of   ( const CHAR_DATA *mob, int run_id );

bool  dungeon_map_item_is    ( const OBJ_DATA *obj );
/* dungeon_make_floor, first floor: the map to one ordinary enemy. */
void  dungeon_map_item_place ( int run_id, uint32_t seed, ROOM_INDEX_DATA *const *rooms,
                               int count );
/* dungeon_death: the carrier's map is the killer's to take. */
void  dungeon_map_item_found ( CHAR_DATA *victim, CHAR_DATA *receiver );
void  dungeon_map_item_claim ( CHAR_DATA *victim, int run_id, ROOM_INDEX_DATA *const *rooms,
                               int count );
/* A map crumbles (with a line to whoever holds it) and is extracted; true
   when obj was one. dungeon_strip_keys asks it of everything it strips. */
bool  dungeon_map_item_strip ( OBJ_DATA *obj );
/* Every map a character carries, at any depth (a death in the run). */
void  dungeon_map_item_strip_char ( CHAR_DATA *ch );
/* LOOK and READ (hyrule_look_tool): the floor drawn; true when handled. */
bool  dungeon_map_item_look  ( CHAR_DATA *ch, char *argument );

/* ------------------------------------- phase 3b: dungeon items in GMCP */
/* dungeon_gmcp.c: a dungeon item's ,"dungeon":{...} for its Char.Items
   entry (quality, binding, sockets and gems, a legendary's power; a gem's
   name and grade), for a client that takes the maps (d->gmcp_dungeon).
   Nothing for an ordinary item; false only when out refused the text. */
bool  dungeon_item_gmcp      ( const OBJ_DATA *obj, struct dstring *out );

#endif /* DUNGEON_MAP_H */
