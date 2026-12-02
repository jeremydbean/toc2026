/*
 * dungeon_map.c -- the random dungeons' floors on a Mudlet map, phase 3a
 * (wiki/dungeon-design.md, sections 10 and 12; AGENTS.md, "Dungeons phase
 * 3a: Mudlet maps").
 *
 * Owner's decisions (2026-12-02): the map is revealed as the floor is
 * explored -- only rooms the character has entered on it, each with the
 * exits it has; the stair down once seen open; a vault or the boss's
 * chamber once entered or seen through an exit of a room entered. Each
 * floor of each run is a map area of its own, "Dungeon <run>-<floor>",
 * which the package deletes when the floor is left or the run ends, so a
 * dungeon never stays in the player's saved map. Nothing here writes text
 * to the player: a screen reader hears no difference.
 *
 * Only to a client whose Core.Supports names "Dungeon" (the package says
 * "Dungeon 1"); others, GMCP or not, are sent nothing new, and Room.Info
 * for them is as it was. All of it hangs off gmcp_send_room, after a
 * Room.Info went out (a move, or a change to the room stood in -- a door,
 * the stair opening):
 *
 *   Dungeon.Map  {"run","floor","floors","name","area","here","rooms":[R...]}
 *                the whole revealed floor, when the client holds no map of
 *                this floor (arrival, a new connection, a package reload);
 *   Dungeon.Room {"run","floor","area","here","rooms":[R...]}
 *                the room stood in and any vault or boss chamber it shows;
 *   Dungeon.End  {"run","floor","area","reason"}
 *                the floor the client holds is left: "floor" (down the
 *                stair), "left" (out of the run: LEAVE, death, staff),
 *                "ended" (the run collapsed or was closed).
 *
 * R is {"num","name","x","y","z","environment","kind","visited"} and, for
 * a room entered, "exits" and "doors" as Room.Info names them. x and y are
 * the floor's grid (dungeon_rules.c's layout, north up), z 0; kind is
 * "room", "entry", "stairs", "vault", "shrine" or "boss".
 *
 * Which rooms a character has entered is kept here by name, a record per
 * character, for the floor they are on: a link lost and found again, a
 * death and DUNGEON RETURN keep it; a new floor starts it afresh.
 */
#include <stdio.h>
#include <string.h>

#include "merc.h"
#include "dstring.h"
#include "telnet_proto.h"
#include "dungeon_map.h"

#define DMAP_RECORDS   ( 4 * 128 )     /* a party of four in every run slot */
#define DMAP_JSON_MAX  32768            /* thirty rooms fit many times over */

typedef struct dmap_record
{
    char          name[32];
    int           run_id;
    int           floor;                /* 0-based */
    uint32_t      visited;              /* a bit a room index */
    bool          stairs_found;
    unsigned long used;
} DMAP_RECORD;

static DMAP_RECORD dmap_records[DMAP_RECORDS];
static unsigned long dmap_clock;

static const char *const dmap_dir[10] =
{
    "n", "e", "s", "w", "u", "d", "ne", "nw", "se", "sw"
};

static uint32_t dmap_bit( int index )
{
    return index >= 0 && index < 32 ? (uint32_t) 1 << index : 0;
}

/* The character's record for this floor; a record for another floor is
   started afresh. A full table gives up a record of a run that is over,
   else the one used longest ago. */
static DMAP_RECORD *dmap_record( const char *name, int run_id, int floor )
{
    DMAP_RECORD *r, *spare = NULL;
    int i;

    if ( name == NULL || name[0] == '\0' )
        return NULL;
    for ( i = 0; i < DMAP_RECORDS; i++ )
    {
        r = &dmap_records[i];
        if ( r->name[0] != '\0' && !str_cmp( r->name, name ) )
        {
            spare = r;
            break;
        }
    }
    if ( spare == NULL )
    {
        for ( i = 0; i < DMAP_RECORDS && spare == NULL; i++ )
            if ( dmap_records[i].name[0] == '\0'
            ||   !dungeon_map_run_live( dmap_records[i].run_id ) )
                spare = &dmap_records[i];
        for ( i = 0; i < DMAP_RECORDS && spare == NULL; i++ )
            if ( spare == NULL || dmap_records[i].used < spare->used )
                spare = &dmap_records[i];
        if ( spare == NULL )
            spare = &dmap_records[0];
        memset( spare, 0, sizeof(*spare) );
        toc_strlcpy( spare->name, name, sizeof(spare->name) );
        spare->run_id = -1;
    }
    if ( spare->run_id != run_id || spare->floor != floor )
    {
        spare->run_id = run_id;
        spare->floor = floor;
        spare->visited = 0;
        spare->stairs_found = false;
    }
    spare->used = ++dmap_clock;
    return spare;
}

static void dmap_area( int run_id, int floor, char *buf, size_t size )
{
    snprintf( buf, size, "Dungeon %d-%d", run_id, floor );
}

static bool dmap_is_stairs( const DUNGEON_MAP_FLOOR *fl, int i )
{
    return i == fl->layout->stairs;
}

static bool dmap_is_vault( const DUNGEON_MAP_FLOOR *fl, int i )
{
    return fl->layout->room[i].feature == DFEAT_VAULT;
}

/* A room shown before it is entered: a vault, or the boss's chamber. */
static bool dmap_seen_kind( const DUNGEON_MAP_FLOOR *fl, int i )
{
    return dmap_is_vault( fl, i ) || ( fl->last && dmap_is_stairs( fl, i ) );
}

static const char *dmap_kind( const DUNGEON_MAP_FLOOR *fl, const DMAP_RECORD *rec, int i )
{
    if ( dmap_is_stairs( fl, i ) )
        return fl->last ? "boss" : rec->stairs_found ? "stairs" : "room";
    if ( i == fl->layout->entry )
        return "entry";
    if ( dmap_is_vault( fl, i ) )
        return "vault";
    if ( fl->layout->room[i].feature == DFEAT_SHRINE )
        return "shrine";
    return "room";
}

/* Whether a room the character entered has a way into room i. */
static bool dmap_seen( const DUNGEON_MAP_FLOOR *fl, const DMAP_RECORD *rec, int i )
{
    int j, d;

    if ( !dmap_seen_kind( fl, i ) )
        return false;
    for ( j = 0; j < fl->layout->count; j++ )
        if ( ( rec->visited & dmap_bit( j ) ) != 0 )
            for ( d = 0; d < 4; d++ )
                if ( fl->layout->room[j].exits[d] == i )
                    return true;
    return false;
}

static bool dmap_shown( const DUNGEON_MAP_FLOOR *fl, const DMAP_RECORD *rec, int i )
{
    return ( rec->visited & dmap_bit( i ) ) != 0 || dmap_seen( fl, rec, i );
}

/* An exit the map may draw: as Room.Info's, and the stair down only once
   the character has seen it open. */
static const EXIT_DATA *dmap_exit( const DUNGEON_MAP_FLOOR *fl, const DMAP_RECORD *rec,
                                   const ROOM_INDEX_DATA *room, int i, int d )
{
    const EXIT_DATA *pexit = room->exit[d];

    if ( pexit == NULL || pexit->u1.to_room == NULL || IS_SET(pexit->exit_info, EX_SECRET) )
        return NULL;
    if ( d == DIR_DOWN && dmap_is_stairs( fl, i ) && !rec->stairs_found )
        return NULL;
    return pexit;
}

static bool dmap_room_json( DString *out, const DUNGEON_MAP_FLOOR *fl,
                            const DMAP_RECORD *rec, int i )
{
    const ROOM_INDEX_DATA *room = fl->rooms[i];
    const DLAYOUT_ROOM *lr = &fl->layout->room[i];
    bool visited = ( rec->visited & dmap_bit( i ) ) != 0, ok, first;
    int d;

    ok = dstring_printf( out, "{\"num\":%d,\"name\":", room->vnum )
      && gmcp_json_quote_onto( out, room->name )
      && dstring_printf( out, ",\"x\":%d,\"y\":%d,\"z\":0,\"environment\":", lr->x, -lr->y )
      && gmcp_json_quote_onto( out, gmcp_sector_text( room->sector_type ) )
      && dstring_append_cstr( out, ",\"kind\":" )
      && gmcp_json_quote_onto( out, dmap_kind( fl, rec, i ) )
      && dstring_append_cstr( out, visited ? ",\"visited\":true" : ",\"visited\":false" );
    if ( ok && visited )
    {
        ok = dstring_append_cstr( out, ",\"exits\":{" );
        for ( first = true, d = 0; ok && d < 10; d++ )
        {
            const EXIT_DATA *pexit = dmap_exit( fl, rec, room, i, d );

            if ( pexit == NULL )
                continue;
            ok = dstring_printf( out, "%s\"%s\":%d", first ? "" : ",", dmap_dir[d],
                                 pexit->u1.to_room->vnum );
            first = false;
        }
        ok = ok && dstring_append_cstr( out, "},\"doors\":{" );
        for ( first = true, d = 0; ok && d < 10; d++ )
        {
            const EXIT_DATA *pexit = dmap_exit( fl, rec, room, i, d );

            if ( pexit == NULL || !IS_SET(pexit->exit_info, EX_ISDOOR) )
                continue;
            ok = dstring_printf( out, "%s\"%s\":\"%s\"", first ? "" : ",", dmap_dir[d],
                                 IS_SET(pexit->exit_info, EX_LOCKED) ? "locked"
                                 : IS_SET(pexit->exit_info, EX_CLOSED) ? "closed" : "open" );
            first = false;
        }
        ok = ok && dstring_append_char( out, '}' );
    }
    return ok && dstring_append_char( out, '}' );
}

/* The head both messages share: run, floor, (floors and name), area, here. */
static bool dmap_head( DString *out, const DUNGEON_MAP_FLOOR *fl, int here, bool whole )
{
    char area[48];

    dmap_area( fl->run_id, fl->floor + 1, area, sizeof(area) );
    return dstring_printf( out, "{\"run\":%d,\"floor\":%d", fl->run_id, fl->floor + 1 )
        && ( !whole || ( dstring_printf( out, ",\"floors\":%d,\"name\":", fl->floors )
                         && gmcp_json_quote_onto( out, fl->name ) ) )
        && dstring_append_cstr( out, ",\"area\":" )
        && gmcp_json_quote_onto( out, area )
        && dstring_printf( out, ",\"here\":%d,\"rooms\":[", here );
}

static bool dmap_send( DESCRIPTOR_DATA *d, const char *package, DString *out, bool ok )
{
    bool sent = ok && !out->truncated && dstring_append_cstr( out, "]}" )
             && telnet_send_gmcp_large( d, package, dstring_cstr( out ), DMAP_JSON_MAX );

    dstring_free( out );
    return sent;
}

/* Every room shown on the floor. */
static bool dmap_send_map( DESCRIPTOR_DATA *d, const DUNGEON_MAP_FLOOR *fl,
                           const DMAP_RECORD *rec, int here )
{
    DString out;
    bool ok, first = true;
    int i;

    dstring_init_limit( &out, DMAP_JSON_MAX );
    ok = dmap_head( &out, fl, here, true );
    for ( i = 0; ok && i < fl->layout->count; i++ )
    {
        if ( fl->rooms[i] == NULL || !dmap_shown( fl, rec, i ) )
            continue;
        ok = ( first || dstring_append_char( &out, ',' ) ) && dmap_room_json( &out, fl, rec, i );
        first = false;
    }
    return dmap_send( d, "Dungeon.Map", &out, ok );
}

/* The room stood in, and a vault or boss chamber it shows. */
static bool dmap_send_room( DESCRIPTOR_DATA *d, const DUNGEON_MAP_FLOOR *fl,
                            const DMAP_RECORD *rec, int here )
{
    DString out;
    bool ok;
    int dir;

    dstring_init_limit( &out, DMAP_JSON_MAX );
    ok = dmap_head( &out, fl, here, false ) && dmap_room_json( &out, fl, rec, fl->index );
    for ( dir = 0; ok && dir < 4; dir++ )
    {
        int j = fl->layout->room[fl->index].exits[dir];

        if ( j < 0 || j >= fl->layout->count || fl->rooms[j] == NULL
        ||   ( rec->visited & dmap_bit( j ) ) != 0 || !dmap_seen_kind( fl, j ) )
            continue;
        ok = dstring_append_char( &out, ',' ) && dmap_room_json( &out, fl, rec, j );
    }
    return dmap_send( d, "Dungeon.Room", &out, ok );
}

static void dmap_send_end( DESCRIPTOR_DATA *d, const char *reason )
{
    char area[48], json[160];

    dmap_area( d->dungeon_map_run, d->dungeon_map_floor, area, sizeof(area) );
    snprintf( json, sizeof(json), "{\"run\":%d,\"floor\":%d,\"area\":\"%s\",\"reason\":\"%s\"}",
              d->dungeon_map_run, d->dungeon_map_floor, area, reason );
    telnet_send_gmcp( d, "Dungeon.End", json );
    d->dungeon_map_run = 0;
    d->dungeon_map_floor = 0;
}

static bool dmap_client( const DESCRIPTOR_DATA *d )
{
    return d != NULL && d->gmcp_enabled && d->gmcp_dungeon && d->connected == CON_PLAYING;
}

bool dungeon_map_place( const DESCRIPTOR_DATA *d, const ROOM_INDEX_DATA *room,
                        char *area, size_t size, int *x, int *y, int *z )
{
    DUNGEON_MAP_FLOOR fl;
    char name[48];

    if ( !dmap_client( d ) || area == NULL || size == 0 || x == NULL || y == NULL || z == NULL
    ||   !dungeon_map_floor( room, &fl ) )
        return false;
    /* Into a buffer of a known size, then copied: the caller's may be any. */
    dmap_area( fl.run_id, fl.floor + 1, name, sizeof(name) );
    toc_strlcpy( area, name, size );
    *x = fl.layout->room[fl.index].x;
    *y = -fl.layout->room[fl.index].y;
    *z = 0;
    return true;
}

void dungeon_map_room_sent( DESCRIPTOR_DATA *d, ROOM_INDEX_DATA *room )
{
    DUNGEON_MAP_FLOOR fl;
    DMAP_RECORD *rec;
    CHAR_DATA *ch;
    bool inside;

    if ( !dmap_client( d ) || ( ch = d->character ) == NULL || IS_NPC(ch) || room == NULL )
        return;
    inside = dungeon_map_floor( room, &fl );

    /* The floor the client holds, left: it takes that map away. */
    if ( d->dungeon_map_run != 0
    &&   ( !inside || fl.run_id != d->dungeon_map_run || fl.floor + 1 != d->dungeon_map_floor ) )
        dmap_send_end( d, !dungeon_map_run_live( d->dungeon_map_run ) ? "ended"
                          : inside && fl.run_id == d->dungeon_map_run ? "floor" : "left" );
    if ( !inside || fl.index < 0 || fl.index >= fl.layout->count
    ||   ( rec = dmap_record( ch->name, fl.run_id, fl.floor ) ) == NULL )
        return;

    rec->visited |= dmap_bit( fl.index );
    if ( dmap_is_stairs( &fl, fl.index ) && !fl.last && room->exit[DIR_DOWN] != NULL )
        rec->stairs_found = true;

    if ( d->dungeon_map_run == 0 )
    {
        if ( dmap_send_map( d, &fl, rec, room->vnum ) )
        {
            d->dungeon_map_run = fl.run_id;
            d->dungeon_map_floor = fl.floor + 1;
        }
    }
    else
        dmap_send_room( d, &fl, rec, room->vnum );
}
