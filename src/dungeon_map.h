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
} DUNGEON_MAP_FLOOR;

/* dungeon.c (its phase 3a hook): the floor a runtime room is on, and
   whether a run is still open. */
bool  dungeon_map_floor      ( const ROOM_INDEX_DATA *room, DUNGEON_MAP_FLOOR *out );
bool  dungeon_map_run_live   ( int run_id );

/* dungeon_map.c: gmcp_send_room calls these. */
/* Room.Info's "map" for a dungeon room, for a client that takes the maps. */
bool  dungeon_map_place      ( const DESCRIPTOR_DATA *d, const ROOM_INDEX_DATA *room,
                               char *area, size_t size, int *x, int *y, int *z );
/* After a Room.Info went out: End, Map or Room as the floor needs. */
void  dungeon_map_room_sent  ( DESCRIPTOR_DATA *d, ROOM_INDEX_DATA *room );

#endif /* DUNGEON_MAP_H */
